#include "phasar/ops/baseline.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <sstream>

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"

namespace phasar::ops {

BaselineEstimate find_baseline(const float* profile, std::size_t nbin, double duty_cycle) {
    BaselineEstimate est;
    if (profile == nullptr || nbin == 0) {
        return est;
    }
    if (duty_cycle <= 0.0 || duty_cycle > 1.0) {
        throw Error(ErrorCode::InvalidArgument, "duty_cycle must be in (0, 1]");
    }

    const std::size_t width =
        std::clamp<std::size_t>(static_cast<std::size_t>(std::lround(duty_cycle * nbin)), 1, nbin);

    // Circular sliding window sum to locate lowest-mean off-pulse segment in O(nbin)
    double cur_sum = 0.0;
    for (std::size_t i = 0; i < width; ++i) {
        cur_sum += static_cast<double>(profile[i]);
    }
    double      best_sum   = cur_sum;
    std::size_t best_start = 0;

    for (std::size_t start = 1; start < nbin; ++start) {
        cur_sum -= static_cast<double>(profile[start - 1]);
        cur_sum += static_cast<double>(profile[(start + width - 1) % nbin]);
        if (cur_sum < best_sum) {
            best_sum   = cur_sum;
            best_start = start;
        }
    }

    const double mean = best_sum / static_cast<double>(width);
    double       var  = 0.0;
    for (std::size_t i = 0; i < width; ++i) {
        const double diff = static_cast<double>(profile[(best_start + i) % nbin]) - mean;
        var += diff * diff;
    }
    const double denom = (width > 1) ? static_cast<double>(width - 1) : 1.0;

    est.mean      = mean;
    est.rms       = std::sqrt(var / denom);
    est.start_bin = best_start;
    est.width     = width;
    return est;
}

ProfileStats compute_profile_stats(const float* profile, std::size_t nbin, double duty_cycle) {
    ProfileStats st;
    if (profile == nullptr || nbin == 0) {
        return st;
    }

    double sum = 0.0;
    st.min_val = profile[0];
    st.max_val = profile[0];
    st.peak_bin = 0;
    for (std::size_t i = 0; i < nbin; ++i) {
        const float v = profile[i];
        sum += static_cast<double>(v);
        if (v < st.min_val) st.min_val = v;
        if (v > st.max_val) {
            st.max_val  = v;
            st.peak_bin = i;
        }
    }
    st.mean = sum / static_cast<double>(nbin);

    double var = 0.0;
    for (std::size_t i = 0; i < nbin; ++i) {
        const double d = static_cast<double>(profile[i]) - st.mean;
        var += d * d;
    }
    st.rms      = std::sqrt(var / static_cast<double>(nbin));
    st.baseline = find_baseline(profile, nbin, duty_cycle);

    if (st.baseline.rms > 0.0) {
        // Integrated signal-to-noise over bins above baseline
        double      on_sum   = 0.0;
        std::size_t on_count = 0;
        for (std::size_t i = 0; i < nbin; ++i) {
            const double excess = static_cast<double>(profile[i]) - st.baseline.mean;
            if (excess > 0.0) {
                on_sum += excess;
                ++on_count;
            }
        }
        if (on_count > 0) {
            st.snr = on_sum / (st.baseline.rms * std::sqrt(static_cast<double>(on_count)));
        }
    }
    return st;
}

void remove_baseline(Archive& arch, const BaselineOptions& opt, const ExecutionContext&) {
    arch.validate();
    if (!arch.has_data()) {
        throw Error(ErrorCode::InvalidState, "Cannot remove baseline from header-only Archive");
    }

    log::detail::ScopedTimer timer("ops", "remove_baseline");
    timer.dismiss();

    const std::size_t nsub  = arch.nsub();
    const std::size_t npol  = arch.npol();
    const std::size_t nchan = arch.nchan();
    const std::size_t nbin  = arch.nbin();

    for (std::size_t isub = 0; isub < nsub; ++isub) {
        for (std::size_t ichan = 0; ichan < nchan; ++ichan) {
            if (arch.weight(isub, ichan) <= 0.0f) {
                continue;
            }
            // Use total intensity / pol 0 off-pulse window for all polarizations
            const BaselineEstimate base0 =
                find_baseline(arch.profile_ptr(isub, 0, ichan), nbin, opt.duty_cycle);

            for (std::size_t ipol = 0; ipol < npol; ++ipol) {
                float* prof = arch.profile_ptr(isub, ipol, ichan);
                double mean = 0.0;
                for (std::size_t i = 0; i < base0.width; ++i) {
                    mean += static_cast<double>(prof[(base0.start_bin + i) % nbin]);
                }
                mean /= static_cast<double>(base0.width);
                const float offset = static_cast<float>(mean);
                for (std::size_t ibin = 0; ibin < nbin; ++ibin) {
                    prof[ibin] -= offset;
                }
            }
        }
    }

    arch.state.baseline_removed = true;
    if (opt.record_history) {
        std::ostringstream oss;
        oss << "{\"duty_cycle\":" << opt.duty_cycle << "}";
        arch.record_history("remove_baseline", oss.str());
    }

    PHASAR_LOG_INFO("ops", "remove_baseline: duty_cycle={:.3f} ({:.2f} ms)",
                    opt.duty_cycle, timer.elapsed_ms());
}

} // namespace phasar::ops
