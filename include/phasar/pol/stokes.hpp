#pragma once

#include "phasar/core/archive.hpp"

namespace phasar::pol {

/// Convert the polarization representation of an archive between states.
///
/// Supported conversions (mirroring PSRCHIVE Integration::convert_state /
/// PolnProfile::convert_state, PSR/IEEE pulsar convention):
///
///   Coherence (A, B, Re[A·B*], Im[A·B*])  ->  Stokes (I, Q, U, V):
///     I = A + B          Q = A - B
///     U = 2·Re[A·B*]     V = 2·Im[A·B*]
///   Stokes -> Coherence is the exact inverse:
///     A = (I + Q)/2      B = (I - Q)/2
///     Re[A·B*] = U/2     Im[A·B*] = V/2
///
/// For circular-feed archives (ReceiverInfo::Basis::Circular, e.g. LLRRCRCI)
/// the intermediate [I, V, Q, U] arrangement is permuted into [I, Q, U, V]
/// exactly as PSRCHIVE does for the circular basis.
///
/// PPQQ conversion keeps only the two auto-correlations: from Coherence it
/// drops the cross terms; from Stokes it converts through Coherence first.
/// Intensity converts through pscrunch semantics (see ops::pscrunch).
///
/// Requires npol == 4 for Coherence <-> Stokes and the archive to carry data.
/// Zero-weight channels are converted like any other (weights are untouched).
void convert_state(Archive& arch, PolState target);

/// Replace Stokes Q and U with the linear polarization and position angle:
///   L(f) = sqrt(Q^2 + U^2)  written into pol 1,
///   PA(f) = 0.5 * atan2(U, Q) [radians] written into pol 2.
/// Total intensity (pol 0) and V (pol 3) are left untouched.
/// Requires the archive to be in Stokes state with npol == 4.
void stokes_to_lpa(Archive& arch);

} // namespace phasar::pol
