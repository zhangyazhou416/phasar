// Profile statistics and width measurements (replaces PSRCHIVE psrstat
// profile attributes).

#include "phasar/ops/profile_stats.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"
#include "phasar/ops/baseline.hpp"

namespace phasar::ops {

WidthMeasurements measure_widths(const float* profile, std::size_t nbin,
                                 double duty_cycle) {
    WidthMeasurements result;
    if (profile == nullptr || nbin == 0) {
        return result;
    }
    const BaselineEstimate baseline = find_baseline(profile, nbin, duty_cycle);

    std::vector<double> excess(nbin);
    double peak_excess = -std::numeric_limits<double>::infinity();
    std::size_t peak_bin = 0;
    double integral = 0.0;
    for (std::size_t ibin = 0; ibin < nbin; ++ibin) {
        excess[ibin] = static_cast<double>(profile[ibin]) - baseline.mean;
        integral += excess[ibin];
        if (excess[ibin] > peak_excess) {
            peak_excess = excess[ibin];
            peak_bin = ibin;
        }
    }
    result.peak_excess = peak_excess;
    result.peak_phase =
        (static_cast<double>(peak_bin) + 0.5) / static_cast<double>(nbin);
    result.excess_integral = integral;
    if (peak_excess > 0.0) {
        result.equivalent_width_phase =
            integral / peak_excess / static_cast<double>(nbin);
    }

    // Distance in bins from the peak to the threshold crossing in one
    // direction (+1 = higher bin index, -1 = lower), with linear interpolation
    // between the last bin above the threshold and the first one below.
    auto crossing_offset = [&](double threshold, int direction) -> double {
        std::size_t current_bin = peak_bin;
        double current_value = excess[current_bin];
        for (std::size_t step = 1; step <= nbin; ++step) {
            const std::size_t next_bin =
                (direction > 0) ? (current_bin + 1) % nbin
                                : (current_bin + nbin - 1) % nbin;
            const double next_value = excess[next_bin];
            if (next_value <= threshold) {
                const double denominator = current_value - next_value;
                const double fraction =
                    denominator > 0.0 ? (current_value - threshold) / denominator
                                      : 0.0;
                const double offset = static_cast<double>(step - 1) + fraction;
                return direction > 0 ? offset : -offset;
            }
            current_bin = next_bin;
            current_value = next_value;
        }
        return direction > 0 ? static_cast<double>(nbin)
                             : -static_cast<double>(nbin);
    };

    auto full_width = [&](double fraction) -> double {
        if (!(peak_excess > 0.0)) {
            return 0.0;
        }
        const double threshold = fraction * peak_excess;
        const double left = crossing_offset(threshold, -1);
        const double right = crossing_offset(threshold, +1);
        const double width_bins = std::min(right - left, static_cast<double>(nbin));
        return std::max(0.0, width_bins) / static_cast<double>(nbin);
    };

    result.w50_phase = full_width(0.5);
    result.w10_phase = full_width(0.1);
    return result;
}

ProfileSummary summarize_profile(const float* profile, std::size_t nbin,
                                 double duty_cycle) {
    ProfileSummary summary;
    if (profile == nullptr || nbin == 0) {
        return summary;
    }
    const ProfileStats stats = compute_profile_stats(profile, nbin, duty_cycle);
    summary.peak = stats.max_val;
    summary.peak_phase =
        (static_cast<double>(stats.peak_bin) + 0.5) / static_cast<double>(nbin);
    summary.mean = stats.mean;
    summary.rms = stats.rms;
    summary.offpulse_mean = stats.baseline.mean;
    summary.offpulse_rms = stats.baseline.rms;
    summary.snr = stats.snr;
    summary.widths = measure_widths(profile, nbin, duty_cycle);
    summary.excess_integral = summary.widths.excess_integral;
    return summary;
}

std::vector<float> integrated_profile(const Archive& arch) {
    arch.validate();
    if (!arch.has_data()) {
        PHASAR_THROW(InvalidState, "integrated_profile requires a data archive");
    }
    const std::size_t nbin = arch.nbin();
    std::vector<float> integrated(nbin, 0.0f);
    if (nbin == 0) {
        return integrated;
    }
    for (std::size_t isub = 0; isub < arch.nsub(); ++isub) {
        for (std::size_t ichan = 0; ichan < arch.nchan(); ++ichan) {
            const float weight = arch.weight(isub, ichan);
            if (weight <= 0.0f) {
                continue;
            }
            const float* profile = arch.profile_ptr(isub, 0, ichan);
            for (std::size_t ibin = 0; ibin < nbin; ++ibin) {
                integrated[ibin] +=
                    static_cast<float>(static_cast<double>(weight) *
                                       static_cast<double>(profile[ibin]));
            }
        }
    }
    return integrated;
}

ArchiveSummary summarize_archive(const Archive& arch, double duty_cycle) {
    arch.validate();
    ArchiveSummary summary;
    summary.nsub = arch.nsub();
    summary.npol = arch.npol();
    summary.nchan = arch.nchan();
    summary.nbin = arch.nbin();
    if (!arch.has_data()) {
        PHASAR_THROW(InvalidState, "summarize_archive requires a data archive");
    }
    for (std::size_t isub = 0; isub < arch.nsub(); ++isub) {
        for (std::size_t ichan = 0; ichan < arch.nchan(); ++ichan) {
            if (arch.weight(isub, ichan) > 0.0f) {
                ++summary.profiles_used;
            }
        }
    }
    const std::vector<float> integrated = integrated_profile(arch);
    summary.integrated =
        summarize_profile(integrated.data(), integrated.size(), duty_cycle);
    return summary;
}

} // namespace phasar::ops