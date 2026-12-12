#pragma once

#include <cstddef>
#include <vector>

#include "phasar/core/archive.hpp"

namespace phasar::ops {

/// Concatenate archives along the time (subintegration) axis.
Archive merge_time(const std::vector<const Archive*>& archives, bool sort_by_epoch = true);

/// Concatenate archives along the frequency (channel) axis.
Archive merge_freq(const std::vector<const Archive*>& archives);

/// Split an archive into chunks of at most subints_per_chunk subintegrations.
std::vector<Archive> split_time(const Archive& arch, std::size_t subints_per_chunk);

/// Split an archive into chunks of at most chans_per_chunk frequency channels.
std::vector<Archive> split_freq(const Archive& arch, std::size_t chans_per_chunk);

} // namespace phasar::ops
