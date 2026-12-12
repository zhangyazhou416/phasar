#pragma once

#include <cstddef>

#include "phasar/core/archive.hpp"

namespace phasar::ops {

/// Rotate a single 1D profile in the Fourier domain by phase_turns.
/// Positive phase_turns shifts the pulse left (earlier in bin index),
/// matching PSRCHIVE Profile::rotate_phase.
void rotate_profile(float* profile, std::size_t nbin, double phase_turns);

/// Rotate every profile in an Archive by phase_turns (OpenMP-parallelized).
void rotate_phase(Archive& arch, double phase_turns, const ExecutionContext& ctx = {},
                  bool record_history = true);

} // namespace phasar::ops
