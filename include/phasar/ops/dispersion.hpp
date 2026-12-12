#pragma once

#include <optional>

#include "phasar/core/archive.hpp"

namespace phasar::ops {

/// Standard astronomical dispersion constant: 1 / (2.41e-4) MHz^2 pc^-1 cm^3 s.
inline constexpr double kDispersionConstant = 1.0 / 2.41e-4;

/// Compute cold-plasma dispersion delay (seconds) at freq_mhz relative to ref_freq_mhz.
/// Returns positive delay for freq_mhz < ref_freq_mhz (lower frequency arrives later).
inline double dispersion_delay_sec(double dm, double freq_mhz, double ref_freq_mhz) noexcept {
    if (dm == 0.0 || freq_mhz <= 0.0 || ref_freq_mhz <= 0.0) {
        return 0.0;
    }
    const double inv_f2   = 1.0 / (freq_mhz * freq_mhz);
    const double inv_ref2 = 1.0 / (ref_freq_mhz * ref_freq_mhz);
    return kDispersionConstant * dm * (inv_f2 - inv_ref2);
}

struct DedisperseOptions {
    std::optional<double> dm;            // Defaults to arch.state.dm
    std::optional<double> ref_freq_mhz;  // Defaults to arch.meta.centre_freq_mhz
    bool                  record_history = true;
};

/// Idempotent differential dedispersion (tracks applied_dm and applied_dm_ref_mhz).
void dedisperse(Archive& arch, const DedisperseOptions& opt = {},
                const ExecutionContext& ctx = {});

} // namespace phasar::ops
