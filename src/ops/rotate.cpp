#include "phasar/ops/rotate.hpp"

#include <cmath>
#include <sstream>

#ifdef _OPENMP
#include <omp.h>
#endif

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"
#include "phasar/ops/fft.hpp"

namespace phasar::ops {

void rotate_profile(float* profile, std::size_t nbin, double phase_turns) {
    if (profile == nullptr || nbin <= 1) {
        return;
    }
    FftWorkspace ws(nbin);
    ws.rotate_phase(profile, phase_turns);
}

void rotate_phase(Archive& arch, double phase_turns, const ExecutionContext& ctx,
                  bool record_history) {
    arch.validate();
    if (!arch.has_data()) {
        throw Error(ErrorCode::InvalidState, "Cannot rotate header-only Archive");
    }
    if (!std::isfinite(phase_turns)) {
        throw Error(ErrorCode::InvalidArgument, "rotate_phase requires finite phase_turns");
    }

    log::detail::ScopedTimer timer("ops", "rotate_phase");
    timer.dismiss();

    const std::size_t nsub  = arch.nsub();
    const std::size_t npol  = arch.npol();
    const std::size_t nchan = arch.nchan();
    const std::size_t nbin  = arch.nbin();

    if (nsub == 0 || npol == 0 || nchan == 0 || nbin <= 1) {
        return;
    }

    const std::size_t total_profs = nsub * npol * nchan;
    const int         threads     = (ctx.num_threads > 0) ? ctx.num_threads : 0;

#ifdef _OPENMP
#pragma omp parallel if (total_profs >= 16) num_threads(threads > 0 ? threads : omp_get_max_threads())
    {
        FftWorkspace ws(nbin);
#pragma omp for schedule(static)
        for (std::size_t idx = 0; idx < total_profs; ++idx) {
            const std::size_t isub  = idx / (npol * nchan);
            const std::size_t rem   = idx % (npol * nchan);
            const std::size_t ipol  = rem / nchan;
            const std::size_t ichan = rem % nchan;
            if (arch.weight(isub, ichan) > 0.0f) {
                ws.rotate_phase(arch.profile_ptr(isub, ipol, ichan), phase_turns);
            }
        }
    }
#else
    (void)threads;
    FftWorkspace ws(nbin);
    for (std::size_t isub = 0; isub < nsub; ++isub) {
        for (std::size_t ipol = 0; ipol < npol; ++ipol) {
            for (std::size_t ichan = 0; ichan < nchan; ++ichan) {
                if (arch.weight(isub, ichan) > 0.0f) {
                    ws.rotate_phase(arch.profile_ptr(isub, ipol, ichan), phase_turns);
                }
            }
        }
    }
#endif

    if (record_history) {
        std::ostringstream oss;
        oss << "{\"phase_turns\":" << phase_turns << "}";
        arch.record_history("rotate", oss.str());
    }

    PHASAR_LOG_INFO("ops", "rotate_phase: turns={:.6f} backend={} ({:.2f} ms)",
                    phase_turns, fft_backend_name(), timer.elapsed_ms());
}

} // namespace phasar::ops
