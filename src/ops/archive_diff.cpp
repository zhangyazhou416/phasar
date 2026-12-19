// Profile-by-profile comparison of two archives (replaces PSRCHIVE psrdiff).

#include "phasar/ops/archive_diff.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"
#include "phasar/ops/baseline.hpp"

namespace phasar::ops {

namespace {

struct Accumulator {
    double chi_squared_sum = 0.0;
    std::size_t profiles = 0;
    double difference_squared_sum = 0.0;
    std::size_t bins = 0;
    double max_abs_difference = 0.0;

    void add(double chi_squared, double difference_squared_sum_profile,
             double max_abs_profile, std::size_t nbin) {
        chi_squared_sum += chi_squared;
        difference_squared_sum += difference_squared_sum_profile;
        max_abs_difference = std::max(max_abs_difference, max_abs_profile);
        bins += nbin;
        ++profiles;
    }

    DifferenceStatistics finish() const {
        DifferenceStatistics out;
        out.profiles_compared = profiles;
        out.reduced_chisq = profiles > 0
                                ? chi_squared_sum / static_cast<double>(profiles)
                                : 0.0;
        out.rms_difference = bins > 0 ? std::sqrt(difference_squared_sum /
                                                  static_cast<double>(bins))
                                      : 0.0;
        out.max_abs_difference = max_abs_difference;
        return out;
    }
};

} // namespace

ArchiveDifference compare_archives(const Archive& data, const Archive& reference,
                                   const DifferenceOptions& opt) {
    data.validate();
    reference.validate();
    if (!data.has_data() || !reference.has_data()) {
        PHASAR_THROW(InvalidState, "compare_archives requires data archives");
    }
    if (data.nsub() != reference.nsub() || data.npol() != reference.npol() ||
        data.nchan() != reference.nchan() || data.nbin() != reference.nbin()) {
        PHASAR_THROW(InvalidArgument,
                     "compare_archives: shape mismatch data=({},{},{},{}) "
                     "reference=({},{},{},{})",
                     data.nsub(), data.npol(), data.nchan(), data.nbin(),
                     reference.nsub(), reference.npol(), reference.nchan(),
                     reference.nbin());
    }
    const std::size_t nsub = data.nsub();
    const std::size_t npol = data.npol();
    const std::size_t nchan = data.nchan();
    const std::size_t nbin = data.nbin();

    ArchiveDifference result;
    result.nsub = nsub;
    result.npol = npol;
    result.nchan = nchan;
    result.nbin = nbin;
    if (nbin == 0) {
        return result;
    }

    Accumulator total;
    std::vector<Accumulator> by_pol(npol);
    std::vector<Accumulator> by_chan(nchan);

    for (std::size_t isub = 0; isub < nsub; ++isub) {
        for (std::size_t ipol = 0; ipol < npol; ++ipol) {
            for (std::size_t ichan = 0; ichan < nchan; ++ichan) {
                if (data.weight(isub, ichan) <= 0.0f ||
                    reference.weight(isub, ichan) <= 0.0f) {
                    continue;
                }
                const float* amplitudes = data.profile_ptr(isub, ipol, ichan);
                const float* reference_amplitudes =
                    reference.profile_ptr(isub, ipol, ichan);

                // Off-pulse noise variance of each profile (divisor 1 when
                // unweighted or when both baselines are noise-free).
                double variance_sum = 1.0;
                if (opt.weight_by_noise) {
                    const BaselineEstimate baseline_data = find_baseline(
                        amplitudes, nbin, opt.baseline_duty_cycle);
                    const BaselineEstimate baseline_reference = find_baseline(
                        reference_amplitudes, nbin, opt.baseline_duty_cycle);
                    variance_sum = baseline_data.rms * baseline_data.rms +
                                   baseline_reference.rms * baseline_reference.rms;
                    if (!(variance_sum > 0.0)) {
                        variance_sum = 1.0;
                    }
                }

                double difference_squared = 0.0;
                double max_abs = 0.0;
                for (std::size_t ibin = 0; ibin < nbin; ++ibin) {
                    const double difference = static_cast<double>(amplitudes[ibin]) -
                                              static_cast<double>(reference_amplitudes[ibin]);
                    difference_squared += difference * difference;
                    max_abs = std::max(max_abs, std::fabs(difference));
                }
                const double chi_squared =
                    difference_squared / (static_cast<double>(nbin) * variance_sum);

                total.add(chi_squared, difference_squared, max_abs, nbin);
                by_pol[ipol].add(chi_squared, difference_squared, max_abs, nbin);
                by_chan[ichan].add(chi_squared, difference_squared, max_abs, nbin);
            }
        }
    }

    result.total = total.finish();
    result.per_pol.resize(npol);
    for (std::size_t ipol = 0; ipol < npol; ++ipol) {
        result.per_pol[ipol] = by_pol[ipol].finish();
    }
    result.per_chan.resize(nchan);
    for (std::size_t ichan = 0; ichan < nchan; ++ichan) {
        result.per_chan[ichan] = by_chan[ichan].finish();
    }

    PHASAR_LOG_DEBUG("ops", "compare_archives: {} profiles, reduced_chisq={:.4g}",
                     result.total.profiles_compared, result.total.reduced_chisq);
    return result;
}

} // namespace phasar::ops