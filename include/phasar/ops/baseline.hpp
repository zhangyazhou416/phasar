#pragma once

#include <cstddef>

#include "phasar/core/archive.hpp"

namespace phasar::ops {

struct BaselineEstimate {
    double      mean      = 0.0;
    double      rms       = 0.0;
    std::size_t start_bin = 0;
    std::size_t width     = 0;
};

struct ProfileStats {
    double           mean     = 0.0;
    double           rms      = 0.0;
    float            min_val  = 0.0f;
    float            max_val  = 0.0f;
    std::size_t      peak_bin = 0;
    BaselineEstimate baseline;
    double           snr      = 0.0;  // Integrated off-pulse-subtracted S/N
};

struct BaselineOptions {
    double duty_cycle     = 0.15;  // Off-pulse window width fraction in (0, 1]
    bool   record_history = true;
};

/// Locate minimum-mean circular off-pulse window of width ~duty_cycle * nbin.
BaselineEstimate find_baseline(const float* profile, std::size_t nbin,
                               double duty_cycle = 0.15);

/// Compute summary statistics and integrated S/N for a single 1D profile.
ProfileStats compute_profile_stats(const float* profile, std::size_t nbin,
                                   double duty_cycle = 0.15);

/// Subtract off-pulse baseline mean from every non-zero-weight profile in arch.
void remove_baseline(Archive& arch, const BaselineOptions& opt = {},
                     const ExecutionContext& ctx = {});

} // namespace phasar::ops
