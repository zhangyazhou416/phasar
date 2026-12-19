#pragma once

#include <cstddef>
#include <vector>

#include "phasar/core/archive.hpp"

namespace phasar::ops {

/// Dynamic spectrum (PSRCHIVE psrflux): flux density of every
/// (sub-integration, frequency channel) cell obtained by fitting each
/// profile against a standard profile.
struct DynamicSpectrumOptions {
    /// Fit a circular phase shift between every profile and the standard
    /// before the linear scale/offset fit. When false, the profiles must
    /// already be aligned with the standard.
    bool fit_shift = true;

    /// Off-pulse fraction of the standard used to measure its flux
    /// normalisation (mean amplitude above the off-pulse baseline).
    double baseline_duty_cycle = 0.15;
};

struct DynamicSpectrumCell {
    bool valid = false;        ///< false when the channel weight is zero
    double flux = 0.0;         ///< scale * standard flux normalisation
    double flux_error = 0.0;   ///< formal 1-sigma uncertainty of flux
    double scale = 0.0;        ///< best-fit amplitude ratio data / standard
    double offset = 0.0;       ///< best-fit additive offset
    double shift_turns = 0.0;  ///< fitted shift of the standard (turns, positive = later)
    double residual_rms = 0.0; ///< RMS of the linear-fit residual
};

struct DynamicSpectrumResult {
    std::size_t nsub = 0, nchan = 0, nbin = 0;
    /// Sub-integration midpoint relative to the first sub-integration
    /// (minutes).
    std::vector<double> time_minutes;
    /// Channel centre frequency from the first sub-integration (MHz).
    std::vector<double> frequency_mhz;
    /// Cells in row-major order: cells[isub * nchan + ichan].
    std::vector<DynamicSpectrumCell> cells;

    const DynamicSpectrumCell& at(std::size_t isub, std::size_t ichan) const {
        return cells[isub * nchan + ichan];
    }
};

/// Circular cross-correlation shift between two equal-length profiles:
/// returns the lag in turns in (-0.5, 0.5], positive when `profile` arrives
/// later (higher bin index) than `standard`. The integer-bin correlation
/// peak is refined by parabolic interpolation.
double estimate_profile_shift_turns(const float* profile, const float* standard,
                                    std::size_t nbin);

/// Compute the dynamic spectrum: polarization 0 of every (sub-integration,
/// channel) profile is fitted with
///   data(bin) = scale * standard(bin shifted by -shift_turns) + offset
/// by linear least squares (optionally after the cross-correlation shift
/// fit). The flux is scale * stdfac, where stdfac is the mean of the
/// standard profile above its off-pulse baseline, matching PSRCHIVE's
/// StandardFlux: a profile identical to the standard has flux stdfac.
DynamicSpectrumResult dynamic_spectrum(const Archive& arch,
                                       const std::vector<float>& standard_profile,
                                       const DynamicSpectrumOptions& opt = {});

/// Convenience overload using the archive's own integrated profile
/// (ops::integrated_profile) as the standard ("self-standard").
DynamicSpectrumResult dynamic_spectrum(const Archive& arch,
                                       const DynamicSpectrumOptions& opt = {});

} // namespace phasar::ops