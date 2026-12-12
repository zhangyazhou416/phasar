#pragma once

#include <string_view>

namespace phasar {

enum class PolState {
    Coherence,     // AABBCRCI / XXYYCRCI / LLRRCRCI
    Stokes,        // STOKE (I, Q, U, V)
    Intensity,     // INTEN / AA+BB (total intensity)
    PPQQ,          // AABB / XXYY / LLRR (2-pol auto-correlations)
    Invariant,     // INVAR (invariant interval)
    Uncalibrated,
};

enum class FluxScale {
    Uncalibrated,          // FluxDen (uncalibrated)
    ReferenceFluxDensity,  // RefFlux
    Jansky,                // Jansky (calibrated)
};

inline std::string_view to_string(PolState s) noexcept {
    switch (s) {
        case PolState::Coherence:    return "Coherence";
        case PolState::Stokes:       return "Stokes";
        case PolState::Intensity:    return "Intensity";
        case PolState::PPQQ:         return "PPQQ";
        case PolState::Invariant:    return "Invariant";
        case PolState::Uncalibrated: return "Uncalibrated";
    }
    return "Unknown";
}

inline std::string_view to_string(FluxScale s) noexcept {
    switch (s) {
        case FluxScale::Uncalibrated:         return "FluxDen";
        case FluxScale::ReferenceFluxDensity: return "RefFlux";
        case FluxScale::Jansky:               return "Jansky";
    }
    return "Unknown";
}

/// Tracks physical transformation state explicitly to prevent double-correction
/// and allow idempotent differential DM/RM updates.
struct PhysicalState {
    PolState  pol_state         = PolState::Coherence;
    FluxScale flux_scale        = FluxScale::Uncalibrated;
    bool      dedispersed       = false;
    bool      faraday_corrected = false;
    bool      poln_calibrated   = false;
    bool      baseline_removed  = false;

    double dm                 = 0.0;  // Nominal dispersion measure (pc cm^-3)
    double rm                 = 0.0;  // Nominal rotation measure (rad m^-2)
    double applied_dm         = 0.0;  // DM currently applied to profile phases
    double applied_dm_ref_mhz = 0.0;  // Reference freq (MHz) of applied dedispersion
    double applied_rm         = 0.0;  // RM currently applied to polarization
    double applied_rm_ref_mhz = 0.0;  // Reference freq (MHz) of applied defaraday
};

} // namespace phasar
