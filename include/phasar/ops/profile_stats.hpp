#pragma once

#include <cstddef>
#include <vector>

#include "phasar/core/archive.hpp"

namespace phasar::ops {

/// Width measurements of a 1D pulse profile (all phases in turns).
struct WidthMeasurements {
    double peak_phase = 0.0;             ///< phase of the maximum (bin centre)
    double peak_excess = 0.0;            ///< maximum amplitude above the off-pulse baseline
    double w50_phase = 0.0;              ///< full width at half maximum
    double w10_phase = 0.0;              ///< full width at 10% of the peak excess
    double equivalent_width_phase = 0.0; ///< excess integral / peak excess (turns)
    double excess_integral = 0.0;        ///< sum of (profile - baseline mean)
};

/// Statistics of one 1D profile (polarization 0 / total intensity).
struct ProfileSummary {
    double peak = 0.0;                   ///< maximum raw amplitude
    double peak_phase = 0.0;             ///< phase of the maximum (turns)
    double mean = 0.0;                   ///< mean over all phase bins
    double rms = 0.0;                    ///< RMS about the mean over all bins
    double offpulse_mean = 0.0;          ///< mean in the off-pulse window
    double offpulse_rms = 0.0;           ///< RMS in the off-pulse window
    double excess_integral = 0.0;        ///< sum of (profile - off-pulse mean)
    double snr = 0.0;                    ///< integrated on-pulse S/N
    WidthMeasurements widths;
};

/// Width measurements about the profile maximum: W50 and W10 are full widths
/// at 50% and 10% of the peak excess, measured by walking in both directions
/// from the peak until the profile falls below the threshold and linearly
/// interpolating between the bracketing bins. The profile is treated as
/// circular over phase. If the profile never falls below the threshold the
/// width is capped at one full turn.
WidthMeasurements measure_widths(const float* profile, std::size_t nbin,
                                 double duty_cycle = 0.15);

/// Complete profile statistics: max amplitude, mean, RMS, off-pulse mean/RMS
/// and integrated S/N (from ops::find_baseline / ops::compute_profile_stats)
/// plus the width measurements.
ProfileSummary summarize_profile(const float* profile, std::size_t nbin,
                                 double duty_cycle = 0.15);

/// Integrated total-intensity profile: weighted sum of polarization 0 over
/// every sub-integration and channel with positive weight (unit weights give
/// a straight coherent sum over the archive).
std::vector<float> integrated_profile(const Archive& arch);

/// Archive shape plus the statistics of its integrated profile.
struct ArchiveSummary {
    std::size_t nsub = 0, npol = 0, nchan = 0, nbin = 0;
    std::size_t profiles_used = 0; ///< number of weighted profiles summed
    ProfileSummary integrated;
};

ArchiveSummary summarize_archive(const Archive& arch, double duty_cycle = 0.15);

} // namespace phasar::ops