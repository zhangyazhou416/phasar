#include "phasar/rfi/sum_threshold.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"

namespace phasar::rfi {

namespace {

constexpr double kMadToSigma = 1.482602218505602;

double median_copy(std::vector<double> vals) {
    if (vals.empty()) return 0.0;
    const std::size_t mid = vals.size() / 2;
    std::nth_element(vals.begin(), vals.begin() + static_cast<std::ptrdiff_t>(mid), vals.end());
    double med = vals[mid];
    if (vals.size() % 2 == 0) {
        const double lo = *std::max_element(
            vals.begin(), vals.begin() + static_cast<std::ptrdiff_t>(mid));
        med = 0.5 * (med + lo);
    }
    return med;
}

void run_1d_sum_threshold(const std::vector<double>& values,
                          std::vector<std::uint8_t>& flags,
                          double first_thr, double rho, std::size_t max_window) {
    const std::size_t n = values.size();
    if (n == 0) return;

    std::size_t win = 1;
    double      thr = first_thr;

    while (win <= max_window && win <= n) {
        std::vector<std::uint8_t> new_flags = flags;

        double sum = 0.0;
        for (std::size_t i = 0; i < win; ++i) {
            sum += flags[i] ? thr : values[i];
        }
        if (sum > thr * static_cast<double>(win)) {
            for (std::size_t i = 0; i < win; ++i) {
                new_flags[i] = 1;
            }
        }

        for (std::size_t start = 1; start + win <= n; ++start) {
            const std::size_t out_idx = start - 1;
            const std::size_t in_idx  = start + win - 1;
            sum -= flags[out_idx] ? thr : values[out_idx];
            sum += flags[in_idx] ? thr : values[in_idx];
            if (sum > thr * static_cast<double>(win)) {
                for (std::size_t i = start; i < start + win; ++i) {
                    new_flags[i] = 1;
                }
            }
        }

        flags.swap(new_flags);
        win *= 2;
        thr /= rho;
    }
}

} // namespace

TimeFrequencyMask detect_sum_threshold(const Archive& arch, const SumThresholdOptions& opt) {
    arch.validate();
    if (!arch.has_data()) {
        throw Error(ErrorCode::InvalidState, "detect_sum_threshold requires full data archive");
    }
    if (opt.first_threshold <= 0.0 || opt.rho <= 1.0) {
        throw Error(ErrorCode::InvalidArgument,
                    "SumThreshold requires first_threshold > 0 and rho > 1.0");
    }

    TimeFrequencyMask mask  = TimeFrequencyMask::from_archive(arch);
    const std::size_t nsub  = arch.nsub();
    const std::size_t nchan = arch.nchan();
    const std::size_t nbin  = arch.nbin();
    if (nsub == 0 || nchan == 0 || nbin == 0) {
        return mask;
    }

    // Build 2D dynamic spectrum of profile RMS per (isub, ichan)
    const bool sum_aa_bb =
        (arch.npol() >= 2 &&
         (arch.state.pol_state == PolState::Coherence || arch.state.pol_state == PolState::PPQQ));

    std::vector<double> dyn(nsub * nchan, 0.0);
    std::vector<double> valid_vals;
    valid_vals.reserve(nsub * nchan);

    for (std::size_t is = 0; is < nsub; ++is) {
        for (std::size_t ic = 0; ic < nchan; ++ic) {
            if (mask.is_flagged(is, ic)) continue;
            const float* p0  = arch.profile_ptr(is, 0, ic);
            const float* p1  = sum_aa_bb ? arch.profile_ptr(is, 1, ic) : nullptr;
            double       sum = 0.0;
            for (std::size_t b = 0; b < nbin; ++b) {
                sum += static_cast<double>(p0[b]) + (p1 ? static_cast<double>(p1[b]) : 0.0);
            }
            const double mean = sum / static_cast<double>(nbin);
            double       var  = 0.0;
            for (std::size_t b = 0; b < nbin; ++b) {
                const double v =
                    static_cast<double>(p0[b]) + (p1 ? static_cast<double>(p1[b]) : 0.0);
                const double d = v - mean;
                var += d * d;
            }
            const double rms    = std::sqrt(var / static_cast<double>(nbin));
            dyn[is * nchan + ic] = rms;
            valid_vals.push_back(rms);
        }
    }

    if (valid_vals.size() < 4) {
        return mask;
    }

    // Robust global standardization: z = |val - median| / (1.4826 * MAD)
    const double med = median_copy(valid_vals);
    for (double& v : valid_vals) {
        v = std::fabs(v - med);
    }
    const double sigma = kMadToSigma * median_copy(valid_vals);
    if (sigma <= 0.0) {
        return mask;
    }

    for (double& v : dyn) {
        v = std::fabs(v - med) / sigma;
    }

    // Pass 1: Along frequency axis for each subint
    if (opt.along_freq && nchan >= 2) {
        std::vector<double>       line(nchan);
        std::vector<std::uint8_t> line_flags(nchan);
        for (std::size_t is = 0; is < nsub; ++is) {
            for (std::size_t ic = 0; ic < nchan; ++ic) {
                line[ic]       = dyn[is * nchan + ic];
                line_flags[ic] = mask.is_flagged(is, ic) ? 1 : 0;
            }
            run_1d_sum_threshold(line, line_flags, opt.first_threshold, opt.rho, opt.max_window);
            for (std::size_t ic = 0; ic < nchan; ++ic) {
                if (line_flags[ic] != 0) mask.set_flagged(is, ic, true);
            }
        }
    }

    // Pass 2: Along time axis for each channel
    if (opt.along_time && nsub >= 2) {
        std::vector<double>       line(nsub);
        std::vector<std::uint8_t> line_flags(nsub);
        for (std::size_t ic = 0; ic < nchan; ++ic) {
            for (std::size_t is = 0; is < nsub; ++is) {
                line[is]       = dyn[is * nchan + ic];
                line_flags[is] = mask.is_flagged(is, ic) ? 1 : 0;
            }
            run_1d_sum_threshold(line, line_flags, opt.first_threshold, opt.rho, opt.max_window);
            for (std::size_t is = 0; is < nsub; ++is) {
                if (line_flags[is] != 0) mask.set_flagged(is, ic, true);
            }
        }
    }

    PHASAR_LOG_DEBUG("rfi", "detect_sum_threshold: flagged {}/{} cells (thr={:.2f}, max_win={})",
                     mask.flagged_count(), mask.total_cells(), opt.first_threshold, opt.max_window);
    return mask;
}

std::size_t zap_sum_threshold(Archive& arch, const SumThresholdOptions& opt) {
    const TimeFrequencyMask mask = detect_sum_threshold(arch, opt);
    return mask.apply(arch, opt.record_history, "sum_threshold");
}

} // namespace phasar::rfi
