#pragma once

#include <cstddef>
#include <vector>

#include "phasar/core/archive.hpp"

namespace phasar::ops {

/// Per-channel total flux above the off-pulse baseline (PSRCHIVE psrsp
/// total_flux spectrum). The caller should time- and polarization-scrunch
/// the archive first (so that nsub = 1 and npol = 1); the function
/// operates on the (single) total-intensity sub-integration.
struct TotalFluxEstimate {
    double frequency_mhz = 0.0;
    double flux = 0.0;       ///< sum over phase bins of (profile - off-pulse mean)
    double flux_error = 0.0; ///< sqrt(nbin) * off-pulse RMS
};

std::vector<TotalFluxEstimate> total_flux_spectrum(const Archive& arch,
                                                   double duty_cycle = 0.15);

/// Per phase-bin spectral slope of the baseline-corrected profile amplitude
/// versus frequency (weighted by the inverse per-channel off-pulse
/// baseline variance). This mirrors PSRCHIVE psrsp's bin_flux panel.
struct BinFluxSlope {
    double phase = 0.0;       ///< phase centre of the bin (turns)
    double slope = 0.0;       ///< flux per MHz (arbitrary amplitude units)
    double slope_error = 0.0; ///< formal 1-sigma uncertainty of the slope
    double intercept = 0.0;   ///< flux at zero frequency
};

std::vector<BinFluxSlope> bin_flux_spectrum(const Archive& arch,
                                            double duty_cycle = 0.15);

} // namespace phasar::ops