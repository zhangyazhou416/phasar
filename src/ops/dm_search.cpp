#include "phasar/ops/dm_search.hpp"

#include <cmath>
#include <sstream>

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"
#include "phasar/ops/baseline.hpp"
#include "phasar/ops/dispersion.hpp"
#include "phasar/ops/fft.hpp"
#include "phasar/ops/scrunch.hpp"
#include <cstring>

namespace phasar::ops {

DmSearchResult dm_search(const Archive& arch, const DmSearchOptions& opt,
                         const ExecutionContext& ctx) {
    arch.validate();
    if (!arch.has_data()) {
        PHASAR_THROW(InvalidState, "dm_search requires a data archive");
    }
    if (opt.dm_step <= 0.0 || opt.dm_max <= opt.dm_min) {
        PHASAR_THROW(InvalidArgument,
                     "dm_search requires dm_step > 0 and dm_max > dm_min "
                     "(step={}, range=[{}, {}])", opt.dm_step, opt.dm_min, opt.dm_max);
    }

    log::detail::ScopedTimer timer("ops", "dm_search");
    timer.dismiss();

    DmSearchResult result;
    for (double dm = opt.dm_min; dm <= opt.dm_max + 0.5 * opt.dm_step; dm += opt.dm_step) {
        result.dm_grid.push_back(dm);
    }

    // Work on a copy: pscrunch to total intensity for S/N measurement.
    Archive work = arch;
    ops::pscrunch(work, false);

    const std::size_t nbin = work.nbin();
    const std::size_t nchan = work.nchan();
    const std::size_t npol = work.npol();

    for (std::size_t it = 0; it < result.dm_grid.size(); ++it) {
        const double dm = result.dm_grid[it];

        // Reset work archive phases to original, then dedisperse with this DM.
        // This is done by re-rotating each channel from the original archive.
        // For efficiency, we work from the original data each time.
        for (std::size_t isub = 0; isub < work.nsub(); ++isub) {
            const double pfold = work.folding_periods[isub];
            if (pfold <= 0.0) continue;

            for (std::size_t ichan = 0; ichan < nchan; ++ichan) {
                const double freq = work.freq_mhz(isub, ichan);
                if (work.weight(isub, ichan) <= 0.0f || freq <= 0.0) continue;

                // Rotation needed: (dm_target - dm_original) delay / folding_period.
                // We rotate relative to the original data state (before any dedisp).
                const double delay_target = dispersion_delay_sec(dm, freq, arch.meta.centre_freq_mhz);
                const double delay_current = arch.state.dedispersed
                    ? dispersion_delay_sec(arch.state.applied_dm, freq, arch.state.applied_dm_ref_mhz)
                    : 0.0;
                const double shift = (delay_target - delay_current) / pfold;

                for (std::size_t ipol = 0; ipol < npol; ++ipol) {
                    // We need the original profile each time. So we copy from arch,
                    // not from work (which accumulates rotations).
                    std::memcpy(work.profile_ptr(isub, ipol, ichan),
                                arch.profile_ptr(isub, ipol, ichan),
                                nbin * sizeof(float));
                    FftWorkspace ws(nbin);
                    ws.rotate_phase(work.profile_ptr(isub, ipol, ichan), shift);
                }
            }
        }

        // Phase-integrate to get total intensity profile
        std::vector<double> profile(nbin, 0.0);
        double wsum = 0.0;
        for (std::size_t isub = 0; isub < work.nsub(); ++isub) {
            for (std::size_t ichan = 0; ichan < nchan; ++ichan) {
                const float w = work.weight(isub, ichan);
                if (w <= 0.0f) continue;
                const float* p = work.profile_ptr(isub, 0, ichan);
                for (std::size_t i = 0; i < nbin; ++i) {
                    profile[i] += static_cast<double>(w) * p[i];
                }
                wsum += w;
            }
        }
        if (wsum > 0.0) {
            for (auto& v : profile) v /= wsum;
        }

        // Measure S/N
        std::vector<float> prof_f(profile.begin(), profile.end());
        const auto stats = compute_profile_stats(prof_f.data(), nbin, opt.baseline_duty_cycle);
        result.snr.push_back(stats.snr);
        if (stats.snr > result.best_snr) {
            result.best_snr = stats.snr;
            result.best_dm  = dm;
        }
    }

    PHASAR_LOG_INFO("ops",
                    "dm_search: best_dm={:.4f} snr={:.2f} grid=[{:.1f}, {:.1f}] step={:.2f} "
                    "trials={} ({:.2f} ms)",
                    result.best_dm, result.best_snr, opt.dm_min, opt.dm_max, opt.dm_step,
                    result.dm_grid.size(), timer.elapsed_ms());
    return result;
}

} // namespace phasar::ops
