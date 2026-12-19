#pragma once

#include <cstddef>
#include <vector>

#include "phasar/core/archive.hpp"

namespace phasar::ops {

/// Options for comparing two archives profile by profile (PSRCHIVE psrdiff).
struct DifferenceOptions {
    /// Off-pulse fraction used to measure the baseline noise variance of
    /// each profile.
    double baseline_duty_cycle = 0.15;

    /// Weight every profile pair by the inverse of the sum of the two
    /// off-pulse baseline variances (PSRCHIVE psrdiff -W). When false the
    /// variance divisor is 1 (unweighted mean-square difference).
    bool weight_by_noise = true;
};

struct DifferenceStatistics {
    /// Mean per-profile reduced chi-square.
    double reduced_chisq = 0.0;
    /// RMS of (data - reference) over all compared phase bins.
    double rms_difference = 0.0;
    /// Largest absolute bin difference.
    double max_abs_difference = 0.0;
    /// Number of profile pairs compared.
    std::size_t profiles_compared = 0;
};

struct ArchiveDifference {
    std::size_t nsub = 0, npol = 0, nchan = 0, nbin = 0;
    /// All polarizations and channels combined.
    DifferenceStatistics total;
    /// Breakdown by polarization (size npol).
    std::vector<DifferenceStatistics> per_pol;
    /// Breakdown by frequency channel (size nchan).
    std::vector<DifferenceStatistics> per_chan;
};

/// Compare two archives profile by profile: every (subint, pol, channel)
/// pair whose channel weight is non-zero in both archives is compared with
///   chi2 = sum_bins (data - reference)^2 / (nbin * (var_data + var_reference))
/// where variance_sum = var_data + var_reference (the off-pulse baseline
/// variances of the respective profiles; 1 when weight_by_noise is false or
/// when the summed variance is zero). The reduced chi-square is the mean of
/// the per-profile chi-square values.
/// Both archives must have identical dimensions and contain data.
ArchiveDifference compare_archives(const Archive& data, const Archive& reference,
                                   const DifferenceOptions& opt = {});

} // namespace phasar::ops