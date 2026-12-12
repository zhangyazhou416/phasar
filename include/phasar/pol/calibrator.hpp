#pragma once

#include <cstddef>
#include <vector>

#include "phasar/core/archive.hpp"

namespace phasar::pol {

/// Single-axis noise-diode calibration (ideal-feed model, per channel).
///
/// A noise diode coupled into ONE linear feed injects a pure differential
/// signal: the ideal on-minus-off Stokes vector is (I, 0, 0, 0) with
/// I = diode power. A receiver with differential gain g and feed phase phi
/// between the two receptors turns it into
///
///   Q = g·I·cos(phi)     U = g·I·sin(phi)     V = 0
///
/// so the measured on-minus-off vector directly reveals both parameters:
///
///   g   = hypot(Q, U) / I        phi = atan2(U, Q)
///
/// The correction applied to pulsar data undoes the same receiver response
/// (division in gain, rotation by -phi in the Q-U plane).
struct SingleAxisChannel {
    double differential_gain  = 1.0;   // amplitude imbalance between feeds
    double differential_phase = 0.0;   // feed phase (radians)
    double diode_power        = 0.0;   // mean on-minus-off Stokes I
};

struct SingleAxisOptions {
    /// Off-pulse fraction used for baseline means of the on/off profiles.
    double baseline_duty_cycle = 0.15;
};

/// Estimate the per-channel single-axis response from CAL on / CAL off
/// observations. Both archives must be 4-pol with equal shape; they may be
/// the same archive when the diode state is already differenced.
/// Requires Stokes representation (converts Coherence input automatically).
std::vector<SingleAxisChannel> estimate_single_axis(const Archive& cal_on,
                                                    const Archive& cal_off,
                                                    const SingleAxisOptions& opt = {});

/// Apply a per-channel single-axis correction (inverse of the receiver
/// response estimated by estimate_single_axis) to a 4-pol Stokes archive.
/// Channels beyond the correction table are left untouched.
void apply_single_axis(Archive& arch, const std::vector<SingleAxisChannel>& correction,
                       bool record_history = true);

} // namespace phasar::pol
