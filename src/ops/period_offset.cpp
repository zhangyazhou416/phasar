// Folding-period offset search: sweep trial period corrections, apply
// progressive phase shifts proportional to the sub-integration epoch
// offsets, and measure the integrated profile S/N (replaces PSRCHIVE
// pdmp's period-search dimension).

#include "phasar/ops/period_offset.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"
#include "phasar/ops/baseline.hpp"
#include "phasar/ops/rotate.hpp"
#include "phasar/ops/scrunch.hpp"

namespace phasar::ops {

std::vector<PeriodOffsetTrial> search_period_offset(
    const Archive& arch, const PeriodOffsetOptions& opt) {
    arch.validate();
    if (!arch.has_data()) {
        PHASAR_THROW(InvalidState,
                     "search_period_offset requires a data archive");
    }
    const std::size_t nsub  = arch.nsub();
    const std::size_t nchan = arch.nchan();
    const std::size_t nbin  = arch.nbin();
    if (nsub < 2) {
        PHASAR_LOG_WARN("ops",
                        "search_period_offset: nsub = {} (need ≥ 2 for a "
                        "meaningful period drift); returning empty sweep",
                        nsub);
        return {};
    }
    if (!(opt.range_us > 0.0 && opt.step_us > 0.0)) {
        PHASAR_THROW(InvalidArgument,
                     "search_period_offset: range and step must be > 0 "
                     "(got range={} step={})",
                     opt.range_us, opt.step_us);
    }

    // Reference epoch and period.
    const double t0 =
        arch.epochs[0].to_double_days() * 86400.0; // seconds
    // Use the mean folding period.
    double p_ref = 0.0;
    for (std::size_t isub = 0; isub < nsub; ++isub)
        p_ref += arch.folding_periods[isub];
    p_ref /= static_cast<double>(nsub);
    if (!(p_ref > 0.0)) {
        PHASAR_THROW(InvalidState,
                     "search_period_offset: folding periods are zero");
    }

    // Reciprocal squared period used in the phase-drift formula.
    const double inv_p2 = 1.0 / (p_ref * p_ref);

    const int nsteps =
        static_cast<int>(std::round(2.0 * opt.range_us / opt.step_us)) + 1;
    std::vector<PeriodOffsetTrial> results;
    results.reserve(static_cast<std::size_t>(nsteps));

    PHASAR_LOG_INFO("ops",
                    "search_period_offset: {} sub-ints, P_ref={:.10f} s, "
                    "sweep ±{:.2f} µs / {:.4f} µs step → {} trials",
                    nsub, p_ref, opt.range_us, opt.step_us, nsteps);

    for (int k = 0; k < nsteps; ++k) {
        const double delta_p_us =
            -opt.range_us + k * opt.step_us;
        const double delta_p_sec = delta_p_us * 1.0e-6;

        // Clone the original so that each trial starts clean.
        Archive trial = arch;

        // Phase-drift correction per sub-integration:
        //   δφ_i = −(t_i − t_0) · ΔP / P²   [turns]
        for (std::size_t isub = 0; isub < nsub; ++isub) {
            if (trial.weight(isub, 0) <= 0.0f &&
                trial.weight(isub, nchan > 0 ? nchan - 1 : 0) <= 0.0f)
                continue;
            const double t_i =
                trial.epochs[isub].to_double_days() * 86400.0;
            const double dt_sec = t_i - t0;
            const double phase_shift =
                -dt_sec * delta_p_sec * inv_p2;
            // Apply the same phase shift to all polarisations and
            // channels.
            for (std::size_t ipol = 0; ipol < trial.npol(); ++ipol) {
                for (std::size_t ichan = 0; ichan < nchan; ++ichan) {
                    if (trial.weight(isub, ichan) <= 0.0f) continue;
                    rotate_profile(trial.profile_ptr(isub, ipol, ichan),
                                   nbin, phase_shift);
                }
            }
        }

        // Collapse to a single total-intensity profile and measure S/N.
        TscrunchOptions topt;
        topt.record_history = false;
        tscrunch(trial, topt);
        fscrunch(trial, {0, false, false});
        pscrunch(trial, false);

        const ProfileStats stats =
            compute_profile_stats(trial.profile_ptr(0, 0, 0), nbin,
                                  opt.baseline_duty_cycle);

        results.push_back({delta_p_us, stats.snr});

        PHASAR_LOG_DEBUG("ops",
                         "period_offset ΔP={:+.3f} µs → S/N={:.4g}",
                         delta_p_us, stats.snr);
    }

    // Identify the best offset.
    double best_snr = results[0].snr;
    double best_offset = results[0].period_offset_us;
    for (const auto& trial : results) {
        if (trial.snr > best_snr) {
            best_snr = trial.snr;
            best_offset = trial.period_offset_us;
        }
    }
    PHASAR_LOG_INFO("ops",
                    "period_offset: best S/N={:.4g} at ΔP={:+.3f} µs",
                    best_snr, best_offset);

    return results;
}

} // namespace phasar::ops