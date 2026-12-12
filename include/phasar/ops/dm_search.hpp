#pragma once

#include <cstddef>
#include <vector>

#include "phasar/core/archive.hpp"

namespace phasar::ops {

/// Result of a dispersion-measure search.
struct DmSearchResult {
    double best_dm      = 0.0;   // DM (pc cm^-3) maximizing integrated S/N
    double best_snr     = 0.0;   // Integrated S/N at best DM
    std::vector<double> dm_grid; // Trial DM values
    std::vector<double> snr;     // S/N at each trial DM
};

struct DmSearchOptions {
    double dm_min  = 0.0;
    double dm_max  = 1000.0;
    double dm_step = 1.0;       // Trial DM grid step (pc cm^-3)
    double baseline_duty_cycle = 0.15;  // For S/N estimation
};

/// Sweep DM over a grid, dedisperse (total intensity only), and measure
/// the integrated S/N of the phase-integrated profile at each trial.
/// The archive is NOT modified — the search operates on a temporary copy.
DmSearchResult dm_search(const Archive& arch, const DmSearchOptions& opt = {},
                         const ExecutionContext& ctx = {});

} // namespace phasar::ops
