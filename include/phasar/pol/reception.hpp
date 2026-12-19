#pragma once

#include <array>
#include <cstddef>
#include <vector>

#include "phasar/core/archive.hpp"

namespace phasar::pol {

// ---------------------------------------------------------------------------
// Instrumental reception model (per frequency channel)
// ---------------------------------------------------------------------------
//
// An imperfect dual-receptor receiving system transforms the true
// incident Stokes vector S_true = (I,Q,U,V)^T into the observed Stokes
// vector S_obs via a 4×4 Mueller matrix M:
//
//   S_obs(chan) = M(chan) · S_true(chan)
//
// The Mueller matrix is built from the 2×2 Jones matrix J of the
// receptors.  For near-ideal linearly-polarised feeds with small
// cross-coupling and phase errors, the first-order parametrisation of
// J (and therefore M) is:
//
//   gain_a, gain_b        — absolute voltage gains
//   differential_phase    — φ = arg(J_BB) - arg(J_AA)  [rad]
//   leakage_ab            — fraction of A signal leaking into B
//   leakage_ba            — fraction of B signal leaking into A
//   absolute_angle        — PA of receptor A w.r.t. celestial N  [rad]
//
// These parameters are the free variables estimated by `estimate_reception`
// from a noise-diode calibration pair (cal-on / cal-off) and corrected by
// `correct_reception`.
// ---------------------------------------------------------------------------

struct ReceptionParameters {
    double gain_a = 1.0;               // voltage gain, receptor A
    double gain_b = 1.0;               // voltage gain, receptor B
    double differential_phase = 0.0;   // arg(J_BB) - arg(J_AA)  [rad]
    double leakage_ab = 0.0;           // fractional leakage A → B
    double leakage_ba = 0.0;           // fractional leakage B → A
    double absolute_angle = 0.0;       // PA offset of receptor A  [rad]
};

/// Options controlling how the instrumental parameters are estimated
/// from a noise-diode calibration observation.
struct ReceptionEstimateOptions {
    /// Off-pulse baseline fraction.
    double baseline_duty_cycle = 0.15;

    /// True Stokes parameters of the calibration signal injected by the
    /// noise diode (in the frame of the receptors).  For a pure noise
    /// diode coupled into receptor A of a perfectly aligned linear-feed
    /// system:  I_c = Q_c = diode_power, U_c = V_c = 0.
    double cal_stokes_i = 1.0;
    double cal_stokes_q = 1.0;
    double cal_stokes_u = 0.0;
    double cal_stokes_v = 0.0;
};

/// Estimate per-channel reception parameters from a noise-diode
/// calibration pair (CAL-ON and CAL-OFF).  The calibration signal
/// should have known Stokes parameters (see ReceptionEstimateOptions);
/// the on-minus-off Stokes vector of each channel is compared with the
/// injected cal-Stokes to solve for the Mueller matrix elements and,
/// from them, the reception parameters.
///
/// Currently this extends the single-axis solution (differential gain
/// and phase) with rough leakage estimates that are correct to first
/// order when the leakages are small (< ~20%).
std::vector<ReceptionParameters> estimate_reception(
    const Archive& cal_on, const Archive& cal_off,
    const ReceptionEstimateOptions& opt = {});

/// Build the 4×4 Mueller matrix (Stokes → Stokes, row-major) from
/// reception parameters.  The matrix is normalised such that
/// M[0][0] = 1 (the gain factors are factored out and must be applied
/// separately through flux calibration if absolute units are needed).
std::array<double, 16> reception_mueller(const ReceptionParameters& params);

/// Apply the inverse of the instrumental response to each channel of a
/// Stokes archive:
///   S_corrected(chan) = M^{-1}(chan) · S_obs(chan)
/// The correction works on all sub-integrations.  Channels without
/// corresponding parameters (index out of range) are left untouched.
/// The archive state is marked as polarisation-calibrated.
void correct_reception(Archive& arch,
                       const std::vector<ReceptionParameters>& params,
                       bool record_history = true);

} // namespace phasar::pol