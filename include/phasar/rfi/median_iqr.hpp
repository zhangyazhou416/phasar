#pragma once

#include <cstddef>

#include "phasar/core/archive.hpp"
#include "phasar/rfi/mask.hpp"

namespace phasar::rfi {

struct MedianZapOptions {
    std::size_t window         = 11;    // Rolling median window in channels (odd recommended)
    double      threshold      = 4.0;   // MAD-sigma rejection threshold
    bool        use_rms        = true;  // Inspect channel profile RMS (true) or mean power (false)
    bool        record_history = true;
};

struct IqrZapOptions {
    double threshold      = 3.0;   // Multiplier on IQR above Q3 / below Q1
    bool   use_rms        = true;  // Inspect channel profile RMS (true) or mean power (false)
    bool   record_history = true;
};

/// Detect narrowband RFI using a sliding median + robust MAD threshold along channels.
TimeFrequencyMask detect_median(const Archive& arch, const MedianZapOptions& opt = {});

/// Detect outlier channels per subintegration using Interquartile Range (IQR).
TimeFrequencyMask detect_iqr(const Archive& arch, const IqrZapOptions& opt = {});

/// Detect and immediately apply median-filter zapping; returns count of newly flagged cells.
std::size_t zap_median(Archive& arch, const MedianZapOptions& opt = {});

/// Detect and immediately apply IQR zapping; returns count of newly flagged cells.
std::size_t zap_iqr(Archive& arch, const IqrZapOptions& opt = {});

} // namespace phasar::rfi
