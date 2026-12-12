#include "phasar/pol/calibrator.hpp"

#include <cmath>
#include <sstream>

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"
#include "phasar/ops/baseline.hpp"
#include "phasar/pol/stokes.hpp"

namespace phasar::pol {

namespace {

constexpr double kLightSpeedMhzM = 299.792458;  // (unused here; kept local)

/// Baseline-subtracted mean of one polarization profile over the off-pulse
/// window located on total intensity.
double baseline_mean(const float* profile, const float* intensity,
                     std::size_t nbin, double duty_cycle) {
    const ops::BaselineEstimate base =
        ops::find_baseline(intensity, nbin, duty_cycle);
    double sum = 0.0;
    for (std::size_t i = 0; i < base.width; ++i) {
        sum += static_cast<double>(profile[(base.start_bin + i) % nbin]);
    }
    return sum / static_cast<double>(base.width);
}

} // namespace

std::vector<SingleAxisChannel> estimate_single_axis(const Archive& cal_on,
                                                    const Archive& cal_off,
                                                    const SingleAxisOptions& opt) {
    cal_on.validate();
    cal_off.validate();
    if (!cal_on.has_data() || !cal_off.has_data()) {
        PHASAR_THROW(InvalidState, "estimate_single_axis requires data archives");
    }
    if (cal_on.nsub() != cal_off.nsub() || cal_on.nchan() != cal_off.nchan() ||
        cal_on.nbin() != cal_off.nbin()) {
        PHASAR_THROW(InvalidArgument,
                     "CAL on/off shape mismatch: on=({}, {}, {}, {}) off=({}, {}, {}, {})",
                     cal_on.nsub(), cal_on.npol(), cal_on.nchan(), cal_on.nbin(),
                     cal_off.nsub(), cal_off.npol(), cal_off.nchan(), cal_off.nbin());
    }

    Archive on = cal_on;
    Archive off = cal_off;
    if (on.state.pol_state != PolState::Stokes) {
        convert_state(on, PolState::Stokes);
    }
    if (off.state.pol_state != PolState::Stokes) {
        convert_state(off, PolState::Stokes);
    }
    if (on.npol() != 4 || off.npol() != 4) {
        PHASAR_THROW(InvalidState,
                     "estimate_single_axis requires npol == 4 (on npol={}, off npol={})",
                     on.npol(), off.npol());
    }

    const std::size_t nbin = on.nbin();
    std::vector<SingleAxisChannel> correction(on.nchan());

    for (std::size_t ichan = 0; ichan < on.nchan(); ++ichan) {
        // Accumulate the on-minus-off Stokes over all (weighted) subints.
        double sum_i = 0.0, sum_q = 0.0, sum_u = 0.0, sum_v = 0.0;
        double weight_sum = 0.0;

        for (std::size_t isub = 0; isub < on.nsub(); ++isub) {
            const float w = on.weight(isub, ichan) * off.weight(isub, ichan);
            if (w <= 0.0f) {
                continue;
            }
            const float* intensity = on.profile_ptr(isub, 0, ichan);
            const double diff[4] = {
                baseline_mean(on.profile_ptr(isub, 0, ichan), intensity, nbin,
                              opt.baseline_duty_cycle) -
                    baseline_mean(off.profile_ptr(isub, 0, ichan),
                                  off.profile_ptr(isub, 0, ichan), nbin,
                                  opt.baseline_duty_cycle),
                baseline_mean(on.profile_ptr(isub, 1, ichan), intensity, nbin,
                              opt.baseline_duty_cycle) -
                    baseline_mean(off.profile_ptr(isub, 1, ichan),
                                  off.profile_ptr(isub, 1, ichan), nbin,
                                  opt.baseline_duty_cycle),
                baseline_mean(on.profile_ptr(isub, 2, ichan), intensity, nbin,
                              opt.baseline_duty_cycle) -
                    baseline_mean(off.profile_ptr(isub, 2, ichan),
                                  off.profile_ptr(isub, 2, ichan), nbin,
                                  opt.baseline_duty_cycle),
                baseline_mean(on.profile_ptr(isub, 3, ichan), intensity, nbin,
                              opt.baseline_duty_cycle) -
                    baseline_mean(off.profile_ptr(isub, 3, ichan),
                                  off.profile_ptr(isub, 3, ichan), nbin,
                                  opt.baseline_duty_cycle),
            };
            const double wd = static_cast<double>(w);
            sum_i += wd * diff[0];
            sum_q += wd * diff[1];
            sum_u += wd * diff[2];
            sum_v += wd * diff[3];
            weight_sum += wd;
        }

        if (weight_sum <= 0.0) {
            // No usable CAL data in this channel: identity correction.
            continue;
        }
        sum_i /= weight_sum;
        sum_q /= weight_sum;
        sum_u /= weight_sum;
        sum_v /= weight_sum;

        SingleAxisChannel& ch = correction[ichan];
        ch.diode_power        = sum_i;
        ch.differential_gain  = (sum_i > 0.0) ? std::hypot(sum_q, sum_u) / sum_i : 1.0;
        ch.differential_phase = std::atan2(sum_u, sum_q);
    }

    PHASAR_LOG_INFO("pol", "estimate_single_axis: {} channel(s) solved from CAL on/off",
                    on.nchan());
    return correction;
}

void apply_single_axis(Archive& arch, const std::vector<SingleAxisChannel>& correction,
                       bool record_history) {
    arch.validate();
    if (!arch.has_data()) {
        PHASAR_THROW(InvalidState, "apply_single_axis requires a data archive");
    }
    if (arch.state.pol_state != PolState::Stokes) {
        if (arch.npol() != 4) {
            PHASAR_THROW(InvalidState,
                         "apply_single_axis requires npol == 4 (got npol={})", arch.npol());
        }
        convert_state(arch, PolState::Stokes);
    }
    if (correction.empty()) {
        return;
    }

    log::detail::ScopedTimer timer("pol", "apply_single_axis");
    timer.dismiss();

    const std::size_t nbin = arch.nbin();
    for (std::size_t isub = 0; isub < arch.nsub(); ++isub) {
        for (std::size_t ichan = 0; ichan < arch.nchan() && ichan < correction.size();
             ++ichan) {
            if (arch.weight(isub, ichan) <= 0.0f) {
                continue;
            }
            const SingleAxisChannel& ch = correction[ichan];
            if (ch.differential_gain <= 0.0) {
                continue;
            }
            // Inverse receiver response: rotate Q,U by -phi and undo the
            // differential gain (preserving total intensity).
            const double phi = ch.differential_phase;
            const double c = std::cos(phi);
            const double s = std::sin(phi);
            const double inv_g = 1.0 / ch.differential_gain;

            float* q = arch.profile_ptr(isub, 1, ichan);
            float* u = arch.profile_ptr(isub, 2, ichan);
            for (std::size_t i = 0; i < nbin; ++i) {
                const double qv = static_cast<double>(q[i]);
                const double uv = static_cast<double>(u[i]);
                // Rotate by -phi, then rescale by 1/g.
                q[i] = static_cast<float>((qv * c + uv * s) * inv_g);
                u[i] = static_cast<float>((-qv * s + uv * c) * inv_g);
            }
        }
    }

    arch.state.poln_calibrated = true;
    if (record_history) {
        std::ostringstream oss;
        oss << "{\"model\":\"single_axis\",\"channels\":" << correction.size() << "}";
        arch.record_history("apply_single_axis", oss.str());
    }

    PHASAR_LOG_INFO("pol", "apply_single_axis: corrected {} channel(s) ({:.2f} ms)",
                    correction.size(), timer.elapsed_ms());
}

} // namespace phasar::pol
