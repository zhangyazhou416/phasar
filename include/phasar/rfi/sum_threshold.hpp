#pragma once

#include <cstddef>

#include "phasar/core/archive.hpp"
#include "phasar/rfi/mask.hpp"

namespace phasar::rfi {

struct SumThresholdOptions {
    double      first_threshold = 6.0;   // Sigma threshold for window size 1
    double      rho             = 1.5;   // Offringa (2010) threshold decay factor per doubling
    std::size_t max_window      = 16;    // Maximum power-of-two window length
    bool        along_freq      = true;  // Run 1D SumThreshold along frequency axis
    bool        along_time      = true;  // Run 1D SumThreshold along time axis
    bool        record_history  = true;
};

/// Detect 2D broadband/narrowband RFI on the [nsub, nchan] dynamic spectrum via SumThreshold.
TimeFrequencyMask detect_sum_threshold(const Archive& arch,
                                       const SumThresholdOptions& opt = {});

/// Detect and apply SumThreshold zapping; returns count of newly flagged cells.
std::size_t zap_sum_threshold(Archive& arch, const SumThresholdOptions& opt = {});

} // namespace phasar::rfi
