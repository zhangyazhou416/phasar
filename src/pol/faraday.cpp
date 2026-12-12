#include "phasar/pol/faraday.hpp"

#include <cmath>
#include <complex>
#include <sstream>
#include <vector>

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"
#include "phasar/ops/baseline.hpp"
#include "phasar/pol/stokes.hpp"

namespace phasar::pol {

namespace {

/// Speed of light in MHz·metres (lambda[m] = kLightSpeedMhzM / f[MHz]).
constexpr double kLightSpeedMhzM = 299.792458;

/// Apply the Stokes-domain rotation of angle 2·delta_chi to one (Q, U) pair.
inline void rotate_qu(double& q, double& u, double two_delta_chi) {
    const double c = std::cos(two_delta_chi);
    const double s = std::sin(two_delta_chi);
    const double q_out = q * c + u * s;
    const double u_out = -q * s + u * c;
    q = q_out;
    u = u_out;
}

} // namespace

void defaraday(Archive& arch, const DefaradayOptions& opt, const ExecutionContext& /*ctx*/) {
    arch.validate();
    if (!arch.has_data()) {
        PHASAR_THROW(InvalidState, "defaraday requires a data archive");
    }
    if (arch.state.pol_state != PolState::Stokes) {
        if (arch.npol() != 4) {
            PHASAR_THROW(InvalidState,
                         "defaraday requires npol == 4 (got npol={}); convert to Stokes "
                         "first with pol::convert_state", arch.npol());
        }
        convert_state(arch, PolState::Stokes);
    }

    log::detail::ScopedTimer timer("pol", "defaraday");
    timer.dismiss();

    const double target_rm = opt.rm.value_or(arch.state.rm);
    const double target_ref =
        opt.ref_freq_mhz.value_or(arch.meta.centre_freq_mhz > 0.0
                                      ? arch.meta.centre_freq_mhz
                                      : arch.weighted_centre_freq_mhz());
    if (target_ref <= 0.0) {
        PHASAR_THROW(InvalidState,
                     "defaraday requires a positive reference frequency (MHz)");
    }

    // Differential correction: undo what was applied before (if anything),
    // then apply the target RM onto the target reference frequency — exactly
    // the composition rule ops::dedisperse uses for dispersion.
    const double prev_rm  = arch.state.faraday_corrected ? arch.state.applied_rm : 0.0;
    const double prev_ref = (arch.state.faraday_corrected && arch.state.applied_rm_ref_mhz > 0.0)
                                ? arch.state.applied_rm_ref_mhz
                                : target_ref;

    const double lambda_ref2 = std::pow(kLightSpeedMhzM / target_ref, 2);
    const double lambda_prev_ref2 = std::pow(kLightSpeedMhzM / prev_ref, 2);

    const std::size_t nbin = arch.nbin();
    std::size_t rotated_cells = 0;

    for (std::size_t isub = 0; isub < arch.nsub(); ++isub) {
        for (std::size_t ichan = 0; ichan < arch.nchan(); ++ichan) {
            if (arch.weight(isub, ichan) <= 0.0f) {
                continue;
            }
            const double freq = arch.freq_mhz(isub, ichan);
            if (freq <= 0.0) {
                continue;
            }

            // delta_chi_total = (RM_target - RM_prev) * lambda^2(f)
            //                  - (RM_target * lambda_ref^2 - RM_prev * lambda_prev_ref^2)
            // such that a channel at the target reference frequency is untouched
            // and previously applied corrections are exactly undone.
            const double lambda2 = std::pow(kLightSpeedMhzM / freq, 2);
            const double delta_chi =
                (target_rm * (lambda2 - lambda_ref2)) - (prev_rm * (lambda2 - lambda_prev_ref2));
            if (std::fabs(delta_chi) < 1e-15) {
                continue;
            }

            float* q = arch.profile_ptr(isub, 1, ichan);
            float* u = arch.profile_ptr(isub, 2, ichan);
            for (std::size_t i = 0; i < nbin; ++i) {
                double qv = static_cast<double>(q[i]);
                double uv = static_cast<double>(u[i]);
                rotate_qu(qv, uv, 2.0 * delta_chi);
                q[i] = static_cast<float>(qv);
                u[i] = static_cast<float>(uv);
            }
            ++rotated_cells;
        }
    }

    arch.state.rm                 = target_rm;
    arch.state.faraday_corrected  = true;
    arch.state.applied_rm         = target_rm;
    arch.state.applied_rm_ref_mhz = target_ref;

    if (opt.record_history) {
        std::ostringstream oss;
        oss << "{\"rm\":" << target_rm << ",\"ref_freq_mhz\":" << target_ref
            << ",\"rotated_channels\":" << rotated_cells << "}";
        arch.record_history("defaraday", oss.str());
    }

    PHASAR_LOG_INFO("pol", "defaraday: rm={:.4f} ref={:.3f}MHz channels_rotated={}/{} ({:.2f} ms)",
                    target_rm, target_ref, rotated_cells,
                    arch.nsub() * arch.nchan(), timer.elapsed_ms());
}

RmSynthesisResult rm_synthesis(const Archive& arch, const RmSynthesisOptions& opt,
                               const ExecutionContext& /*ctx*/) {
    arch.validate();
    if (!arch.has_data()) {
        PHASAR_THROW(InvalidState, "rm_synthesis requires a data archive");
    }
    if (arch.state.pol_state != PolState::Stokes || arch.npol() != 4) {
        PHASAR_THROW(InvalidState,
                     "rm_synthesis requires a 4-pol Stokes archive (state='{}', npol={})",
                     to_string(arch.state.pol_state), arch.npol());
    }
    if (opt.rm_step <= 0.0 || opt.rm_max <= opt.rm_min) {
        PHASAR_THROW(InvalidArgument,
                     "rm_synthesis requires rm_step > 0 and rm_max > rm_min "
                     "(step={}, range=[{}, {}])", opt.rm_step, opt.rm_min, opt.rm_max);
    }

    log::detail::ScopedTimer timer("pol", "rm_synthesis");
    timer.dismiss();

    // Phase-integrated complex polarization per channel:
    //   p(f) = sum_bins [Q(f) - meanQ_off] + i·sum_bins [U(f) - meanU_off]
    // The off-pulse means are taken over the lowest-mean circular window of
    // the total-intensity profile, so uncalibrated DC offsets in Q/U do not
    // swamp the Faraday-rotated pulse polarization.
    // Channels with zero weight or non-positive frequency are excluded.
    struct ChannelSample {
        std::complex<double> polarization;
        double lambda2;   // lambda^2 in m^2
        double weight;
    };
    std::vector<ChannelSample> samples;
    samples.reserve(arch.nsub() * arch.nchan());

    const std::size_t nbin = arch.nbin();
    for (std::size_t isub = 0; isub < arch.nsub(); ++isub) {
        for (std::size_t ichan = 0; ichan < arch.nchan(); ++ichan) {
            const float w = arch.weight(isub, ichan);
            const double freq = arch.freq_mhz(isub, ichan);
            if (w <= 0.0f || freq <= 0.0) {
                continue;
            }
            const float* q = arch.profile_ptr(isub, 1, ichan);
            const float* u = arch.profile_ptr(isub, 2, ichan);

            double mean_q = 0.0;
            double mean_u = 0.0;
            if (opt.subtract_baseline) {
                // Locate the off-pulse window on total intensity (pol 0) and
                // measure the Q/U means over the same bins.
                const ops::BaselineEstimate baseline =
                    ops::find_baseline(arch.profile_ptr(isub, 0, ichan), nbin,
                                       opt.baseline_duty_cycle);
                for (std::size_t i = 0; i < baseline.width; ++i) {
                    const std::size_t b = (baseline.start_bin + i) % nbin;
                    mean_q += static_cast<double>(q[b]);
                    mean_u += static_cast<double>(u[b]);
                }
                mean_q /= static_cast<double>(baseline.width);
                mean_u /= static_cast<double>(baseline.width);
            }

            std::complex<double> p(0.0, 0.0);
            for (std::size_t i = 0; i < nbin; ++i) {
                p += std::complex<double>(static_cast<double>(q[i]) - mean_q,
                                          static_cast<double>(u[i]) - mean_u);
            }
            samples.push_back(ChannelSample{p, std::pow(kLightSpeedMhzM / freq, 2),
                                            static_cast<double>(w)});
        }
    }
    if (samples.size() < 2) {
        PHASAR_THROW(InvalidState,
                     "rm_synthesis requires at least 2 usable channels (got {})",
                     samples.size());
    }

    // Build the trial RM grid.
    RmSynthesisResult result;
    for (double rm = opt.rm_min; rm <= opt.rm_max + 0.5 * opt.rm_step; rm += opt.rm_step) {
        result.rm_grid.push_back(rm);
    }
    result.amplitude.assign(result.rm_grid.size(), 0.0);

    double total_weight = 0.0;
    for (const ChannelSample& s : samples) {
        total_weight += s.weight;
    }

    // Coherent sum over the RM grid (standard Burn & Lawson RM synthesis):
    //   S(RM) = sum_k w_k · p_k · e^{-2i·RM·lambda^2_k} / sum_k w_k
    // The MINUS sign undoes the +RM·lambda^2 Faraday phase the ISM imprints
    // on the position angle, matching the defaraday rotation sense above.
    // Direct evaluation keeps the grid independent of channel spacing (works
    // for irregular frequency layouts too); trials x channels is small.
    for (std::size_t it = 0; it < result.rm_grid.size(); ++it) {
        const double rm  = result.rm_grid[it];
        std::complex<double> sum(0.0, 0.0);
        for (const ChannelSample& s : samples) {
            const double phase = 2.0 * rm * s.lambda2;
            sum += s.weight * s.polarization * std::polar(1.0, -phase);
        }
        result.amplitude[it] = std::abs(sum) / total_weight;
        if (result.amplitude[it] > result.peak_amplitude) {
            result.peak_amplitude = result.amplitude[it];
            result.best_rm        = rm;
        }
    }
    result.channels_used = samples.size();

    PHASAR_LOG_INFO("pol",
                    "rm_synthesis: best_rm={:.2f} rad/m^2 peak={:.4g} channels={} "
                    "grid=[{:.1f}, {:.1f}] step={:.2f} ({:.2f} ms)",
                    result.best_rm, result.peak_amplitude, result.channels_used,
                    opt.rm_min, opt.rm_max, opt.rm_step, timer.elapsed_ms());
    return result;
}

} // namespace phasar::pol
