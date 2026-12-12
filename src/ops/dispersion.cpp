#include "phasar/ops/dispersion.hpp"

#include <cmath>
#include <sstream>

#ifdef _OPENMP
#include <omp.h>
#endif

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"
#include "phasar/ops/fft.hpp"

namespace phasar::ops {

void dedisperse(Archive& arch, const DedisperseOptions& opt, const ExecutionContext& ctx) {
    arch.validate();
    if (!arch.has_data()) {
        PHASAR_THROW(InvalidState, "Cannot dedisperse header-only Archive");
    }

    log::detail::ScopedTimer timer("ops", "dedisperse");
    timer.dismiss();

    const double target_dm  = opt.dm.value_or(arch.state.dm);
    const double target_ref =
        opt.ref_freq_mhz.value_or(arch.meta.centre_freq_mhz > 0.0
                                      ? arch.meta.centre_freq_mhz
                                      : arch.weighted_centre_freq_mhz());
    if (target_ref <= 0.0) {
        PHASAR_THROW(InvalidState, "dedisperse requires a positive reference frequency (MHz)");
    }

    const double prev_dm  = arch.state.dedispersed ? arch.state.applied_dm : 0.0;
    const double prev_ref = (arch.state.dedispersed && arch.state.applied_dm_ref_mhz > 0.0)
                                ? arch.state.applied_dm_ref_mhz
                                : target_ref;

    const std::size_t nsub  = arch.nsub();
    const std::size_t npol  = arch.npol();
    const std::size_t nchan = arch.nchan();
    const std::size_t nbin  = arch.nbin();

    if (nsub > 0 && npol > 0 && nchan > 0 && nbin > 1) {
        const std::size_t total_cells = nsub * nchan;
        const int         threads     = (ctx.num_threads > 0) ? ctx.num_threads : 0;

#ifdef _OPENMP
#pragma omp parallel if (total_cells >= 16) num_threads(threads > 0 ? threads : omp_get_max_threads())
        {
            FftWorkspace ws(nbin);
#pragma omp for schedule(static)
            for (std::size_t cell = 0; cell < total_cells; ++cell) {
                const std::size_t isub  = cell / nchan;
                const std::size_t ichan = cell % nchan;
                const float       w     = arch.weight(isub, ichan);
                const double      freq  = arch.freq_mhz(isub, ichan);
                const double      pfold = arch.folding_periods[isub];
                if (w <= 0.0f || freq <= 0.0 || pfold <= 0.0) {
                    continue;
                }
                const double dt_target = dispersion_delay_sec(target_dm, freq, target_ref);
                const double dt_prev   = dispersion_delay_sec(prev_dm, freq, prev_ref);
                const double shift     = (dt_target - dt_prev) / pfold;
                if (std::fabs(shift) < 1e-15) {
                    continue;
                }
                for (std::size_t ipol = 0; ipol < npol; ++ipol) {
                    ws.rotate_phase(arch.profile_ptr(isub, ipol, ichan), shift);
                }
            }
        }
#else
        (void)threads;
        FftWorkspace ws(nbin);
        for (std::size_t isub = 0; isub < nsub; ++isub) {
            const double pfold = arch.folding_periods[isub];
            if (pfold <= 0.0) {
                continue;
            }
            for (std::size_t ichan = 0; ichan < nchan; ++ichan) {
                const float  w    = arch.weight(isub, ichan);
                const double freq = arch.freq_mhz(isub, ichan);
                if (w <= 0.0f || freq <= 0.0) {
                    continue;
                }
                const double dt_target = dispersion_delay_sec(target_dm, freq, target_ref);
                const double dt_prev   = dispersion_delay_sec(prev_dm, freq, prev_ref);
                const double shift     = (dt_target - dt_prev) / pfold;
                if (std::fabs(shift) < 1e-15) {
                    continue;
                }
                for (std::size_t ipol = 0; ipol < npol; ++ipol) {
                    ws.rotate_phase(arch.profile_ptr(isub, ipol, ichan), shift);
                }
            }
        }
#endif
    }

    arch.state.dm                 = target_dm;
    arch.state.dedispersed        = true;
    arch.state.applied_dm         = target_dm;
    arch.state.applied_dm_ref_mhz = target_ref;

    PHASAR_LOG_DEBUG("ops",
                     "dedisperse state: applied_dm {} -> {}, ref {} -> {} MHz "
                     "(previous applied: dm={}, ref={} MHz)",
                     (arch.state.dedispersed ? prev_dm : 0.0), target_dm,
                     prev_ref, target_ref, prev_dm, prev_ref);

    if (opt.record_history) {
        std::ostringstream oss;
        oss << "{\"dm\":" << target_dm << ",\"ref_freq_mhz\":" << target_ref << "}";
        arch.record_history("dedisperse", oss.str());
    }

    PHASAR_LOG_INFO("ops", "dedisperse: dm={:.6f} ref={:.3f}MHz backend={} ({:.2f} ms)",
                    target_dm, target_ref, fft_backend_name(), timer.elapsed_ms());
}

} // namespace phasar::ops
