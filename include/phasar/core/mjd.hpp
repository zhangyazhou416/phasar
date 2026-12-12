#pragma once

#include <cstdint>
#include <string>

namespace phasar {

/// High-precision Modified Julian Date stored in 3 parts matching PSRFITS
/// (STT_IMJD, STT_SMJD, STT_OFFS), preserving sub-femtosecond precision.
struct MJD {
    static constexpr int64_t kSecondsPerDay = 86400;

    int64_t int_day  = 0;    // Integer MJD day
    int32_t int_sec  = 0;    // Seconds within day, normalized to [0, 86400)
    double  frac_sec = 0.0;  // Fractional seconds, normalized to [0.0, 1.0)

    MJD() = default;
    MJD(int64_t day, int32_t sec, double frac) noexcept
        : int_day(day), int_sec(sec), frac_sec(frac) {
        normalize();
    }

    static MJD from_double_days(double mjd_days) noexcept;

    /// Normalize int_sec into [0, 86400) and frac_sec into [0.0, 1.0).
    void normalize() noexcept;

    /// Signed difference (*this - other) in seconds.
    double diff_seconds(const MJD& other) const noexcept;

    /// Return a new MJD shifted by dt seconds while preserving fractional precision.
    MJD add_seconds(double dt_seconds) const noexcept;

    /// Convert to single double MJD (for display or coarse calculations only).
    double to_double_days() const noexcept;

    /// Format as "<int_day>.<frac_day>" with high precision.
    std::string to_string(int precision = 12) const;

    bool operator==(const MJD& rhs) const noexcept;
    bool operator!=(const MJD& rhs) const noexcept { return !(*this == rhs); }
    bool operator<(const MJD& rhs) const noexcept;
    bool operator<=(const MJD& rhs) const noexcept { return !(rhs < *this); }
    bool operator>(const MJD& rhs) const noexcept { return rhs < *this; }
    bool operator>=(const MJD& rhs) const noexcept { return !(*this < rhs); }
};

} // namespace phasar
