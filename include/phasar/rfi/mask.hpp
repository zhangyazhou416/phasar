#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "phasar/core/archive.hpp"

namespace phasar::rfi {

/// 2D [nsub, nchan] time-frequency RFI flag mask (1 = flagged/zapped, 0 = clean).
class TimeFrequencyMask {
public:
    TimeFrequencyMask() = default;
    TimeFrequencyMask(std::size_t nsub, std::size_t nchan);

    static TimeFrequencyMask from_archive(const Archive& arch);

    std::size_t nsub()  const noexcept { return nsub_; }
    std::size_t nchan() const noexcept { return nchan_; }
    std::size_t total_cells() const noexcept { return flags_.size(); }

    bool is_flagged(std::size_t isub, std::size_t ichan) const noexcept {
        return flags_[isub * nchan_ + ichan] != 0;
    }
    void set_flagged(std::size_t isub, std::size_t ichan, bool flagged = true) noexcept {
        flags_[isub * nchan_ + ichan] = flagged ? 1 : 0;
    }

    void flag_channel(std::size_t ichan) noexcept;
    void flag_channel_range(std::size_t begin, std::size_t end_inclusive) noexcept;
    void flag_subint(std::size_t isub) noexcept;
    void flag_subint_range(std::size_t begin, std::size_t end_inclusive) noexcept;

    /// Flag all (isub, ichan) whose freq_mhz lies inside [freq_min_mhz, freq_max_mhz].
    /// Works identically for ascending or descending (OBSBW < 0) frequency grids.
    void flag_freq_range(const Archive& arch, double freq_min_mhz, double freq_max_mhz) noexcept;

    /// Flag fractional band edges on both ends of the channel array (e.g. 0.05 = 5% each edge).
    void flag_edge_fraction(double fraction) noexcept;

    /// Logical OR with another mask of matching dimensions.
    void merge_or(const TimeFrequencyMask& other);

    std::size_t flagged_count() const noexcept;
    double      flagged_fraction() const noexcept;

    /// Apply mask to Archive by setting arch.weight(isub, ichan) = 0 for all flagged cells.
    /// Returns number of newly zeroed cells.
    std::size_t apply(Archive& arch, bool record_history = true,
                      const std::string& method_label = "mask") const;

private:
    std::size_t               nsub_  = 0;
    std::size_t               nchan_ = 0;
    std::vector<std::uint8_t> flags_;
};

} // namespace phasar::rfi
