#include "phasar/rfi/median_iqr.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"

namespace phasar::rfi {

namespace {

constexpr double kMadToSigma = 1.482602218505602;

double compute_cell_metric(const Archive& arch, std::size_t isub, std::size_t ichan,
                           bool use_rms) {
    const std::size_t nbin = arch.nbin();
    const float*      p0   = arch.profile_ptr(isub, 0, ichan);
    const bool        sum_aa_bb =
        (arch.npol() >= 2 &&
         (arch.state.pol_state == PolState::Coherence || arch.state.pol_state == PolState::PPQQ));
    const float* p1 = sum_aa_bb ? arch.profile_ptr(isub, 1, ichan) : nullptr;

    double sum = 0.0;
    for (std::size_t i = 0; i < nbin; ++i) {
        sum += static_cast<double>(p0[i]) + (p1 != nullptr ? static_cast<double>(p1[i]) : 0.0);
    }
    const double mean = sum / static_cast<double>(nbin);
    if (!use_rms) {
        return mean;
    }

    double var = 0.0;
    for (std::size_t i = 0; i < nbin; ++i) {
        const double v =
            static_cast<double>(p0[i]) + (p1 != nullptr ? static_cast<double>(p1[i]) : 0.0);
        const double d = v - mean;
        var += d * d;
    }
    return std::sqrt(var / static_cast<double>(nbin));
}

double median_of(std::vector<double>& vals) {
    const std::size_t n = vals.size();
    if (n == 0) return 0.0;
    const std::size_t mid = n / 2;
    std::nth_element(vals.begin(), vals.begin() + static_cast<std::ptrdiff_t>(mid), vals.end());
    double med = vals[mid];
    if (n % 2 == 0) {
        const double lower = *std::max_element(
            vals.begin(), vals.begin() + static_cast<std::ptrdiff_t>(mid));
        med = 0.5 * (med + lower);
    }
    return med;
}

} // namespace

TimeFrequencyMask detect_median(const Archive& arch, const MedianZapOptions& opt) {
    arch.validate();
    if (!arch.has_data()) {
        throw Error(ErrorCode::InvalidState, "detect_median requires full data archive");
    }
    if (opt.threshold <= 0.0) {
        throw Error(ErrorCode::InvalidArgument, "MedianZapOptions::threshold must be > 0");
    }

    TimeFrequencyMask mask = TimeFrequencyMask::from_archive(arch);
    const std::size_t nsub  = arch.nsub();
    const std::size_t nchan = arch.nchan();
    if (nsub == 0 || nchan < 3 || arch.nbin() == 0) {
        return mask;
    }

    const std::size_t half_win = std::max<std::size_t>(1, opt.window / 2);

    std::vector<double> metric(nchan);
    std::vector<double> residual(nchan);
    std::vector<double> scratch;
    scratch.reserve(nchan);

    for (std::size_t is = 0; is < nsub; ++is) {
        for (std::size_t ic = 0; ic < nchan; ++ic) {
            metric[ic] = (arch.weight(is, ic) > 0.0f)
                             ? compute_cell_metric(arch, is, ic, opt.use_rms)
                             : 0.0;
        }

        std::vector<double> abs_res;
        abs_res.reserve(nchan);

        for (std::size_t ic = 0; ic < nchan; ++ic) {
            if (arch.weight(is, ic) <= 0.0f) {
                residual[ic] = 0.0;
                continue;
            }
            const std::size_t lo = (ic > half_win) ? (ic - half_win) : 0;
            const std::size_t hi = std::min(nchan - 1, ic + half_win);
            scratch.clear();
            for (std::size_t j = lo; j <= hi; ++j) {
                if (arch.weight(is, j) > 0.0f) {
                    scratch.push_back(metric[j]);
                }
            }
            if (scratch.size() < 3) {
                residual[ic] = 0.0;
                continue;
            }
            const double local_med = median_of(scratch);
            residual[ic]           = metric[ic] - local_med;
            abs_res.push_back(std::fabs(residual[ic]));
        }

        if (abs_res.size() < 3) {
            continue;
        }
        const double mad_sigma = kMadToSigma * median_of(abs_res);
        if (mad_sigma <= 0.0) {
            continue;
        }

        for (std::size_t ic = 0; ic < nchan; ++ic) {
            if (arch.weight(is, ic) > 0.0f &&
                std::fabs(residual[ic]) > opt.threshold * mad_sigma) {
                mask.set_flagged(is, ic, true);
            }
        }
    }

    PHASAR_LOG_DEBUG("rfi", "detect_median: flagged {}/{} cells (window={}, thr={:.2f})",
                     mask.flagged_count(), mask.total_cells(), opt.window, opt.threshold);
    return mask;
}

TimeFrequencyMask detect_iqr(const Archive& arch, const IqrZapOptions& opt) {
    arch.validate();
    if (!arch.has_data()) {
        throw Error(ErrorCode::InvalidState, "detect_iqr requires full data archive");
    }
    if (opt.threshold <= 0.0) {
        throw Error(ErrorCode::InvalidArgument, "IqrZapOptions::threshold must be > 0");
    }

    TimeFrequencyMask mask = TimeFrequencyMask::from_archive(arch);
    const std::size_t nsub  = arch.nsub();
    const std::size_t nchan = arch.nchan();
    if (nsub == 0 || nchan < 4 || arch.nbin() == 0) {
        return mask;
    }

    std::vector<double> metric(nchan);
    std::vector<double> sorted;
    sorted.reserve(nchan);

    for (std::size_t is = 0; is < nsub; ++is) {
        sorted.clear();
        for (std::size_t ic = 0; ic < nchan; ++ic) {
            if (arch.weight(is, ic) > 0.0f) {
                metric[ic] = compute_cell_metric(arch, is, ic, opt.use_rms);
                sorted.push_back(metric[ic]);
            }
        }
        if (sorted.size() < 4) {
            continue;
        }

        std::sort(sorted.begin(), sorted.end());
        const double q1  = sorted[sorted.size() / 4];
        const double q3  = sorted[(3 * sorted.size()) / 4];
        const double iqr = q3 - q1;
        if (iqr <= 0.0) {
            continue;
        }

        const double lo_bound = q1 - opt.threshold * iqr;
        const double hi_bound = q3 + opt.threshold * iqr;

        for (std::size_t ic = 0; ic < nchan; ++ic) {
            if (arch.weight(is, ic) > 0.0f &&
                (metric[ic] < lo_bound || metric[ic] > hi_bound)) {
                mask.set_flagged(is, ic, true);
            }
        }
    }

    PHASAR_LOG_DEBUG("rfi", "detect_iqr: flagged {}/{} cells (thr={:.2f})",
                     mask.flagged_count(), mask.total_cells(), opt.threshold);
    return mask;
}

std::size_t zap_median(Archive& arch, const MedianZapOptions& opt) {
    const TimeFrequencyMask mask = detect_median(arch, opt);
    return mask.apply(arch, opt.record_history, "median");
}

std::size_t zap_iqr(Archive& arch, const IqrZapOptions& opt) {
    const TimeFrequencyMask mask = detect_iqr(arch, opt);
    return mask.apply(arch, opt.record_history, "iqr");
}

} // namespace phasar::rfi
