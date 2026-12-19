#pragma once

#include <cstddef>
#include <vector>

#include "phasar/core/archive.hpp"

namespace phasar::pol {

// ---------------------------------------------------------------------------
// Flux density calibration (PSRCHIVE fluxcal / StandardFlux)
// ---------------------------------------------------------------------------
//
// Converts archive profiles from their internal (arbitrary) units to
// Jansky by comparing the integrated pulse flux of a standard source
// observation with the known flux density of that source.
//
// The standard source should have a known flux density S_std(ν) in Jy
// that may follow a power-law spectrum:
//
//   S_std(ν) = S_ref * (ν / ν_ref)^α        [Jy]
//
// The integrated on-pulse excess of the standard observation in archive
// units, E_chan (sum of baseline-subtracted profile), is measured per
// frequency channel.  The per-channel flux scale factor is then:
//
//   scale_jy(chan) = S_std(ν_chan) / E_chan
//
// After applying the scale factor to every profile bin, the archive
// amplitudes are in units of Jy (Jansky).
// ---------------------------------------------------------------------------

struct FluxCalibrationOptions {
    /// Known flux density of the standard source at the reference
    /// frequency [Jy].
    double reference_flux_jy = 1.0;

    /// Reference frequency of the flux density measurement [MHz].
    double reference_freq_mhz = 1400.0;

    /// Spectral index α of the standard source: S ∝ ν^α.
    double spectral_index = 0.0;

    /// Off-pulse baseline fraction for the integrated flux measurement.
    double baseline_duty_cycle = 0.15;
};

struct FluxCalibrationResult {
    /// Per-channel multiplicative scale factors (raw units → Jy).
    std::vector<double> scale_factors_jy;

    /// Integrated flux of the standard observation in Jy·MHz?
    double integrated_flux_jy = 0.0;
};

/// Measure the per-channel flux scale factors from an observation of a
/// standard source with known flux density.  The archive should be time-
/// and polarisation-scrunched to total intensity first (the function
/// averages over sub-integrations automatically).
///
/// Channels whose weight is zero or whose integrated excess is zero /
/// negative are assigned a scale factor of zero (they will not be
/// calibrated).
FluxCalibrationResult calibrate_flux(const Archive& standard_obs,
                                     const FluxCalibrationOptions& opt = {});

/// Apply per-channel multiplicative flux scale factors to an archive in
/// place, converting its amplitudes from internal units to Jy.  The
/// archive's flux_scale state is set to Jansky.
void apply_flux_scale(Archive& arch, const std::vector<double>& scale_jy,
                      bool record_history = true);

} // namespace phasar::pol