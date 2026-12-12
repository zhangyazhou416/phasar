#pragma once

#include <optional>
#include <vector>

#include "phasar/core/archive.hpp"

namespace phasar::pol {

struct DefaradayOptions {
    /// Rotation measure to correct for (rad m^-2). The correction removes the
    /// Faraday phase RM·(lambda^2(f) - lambda^2(ref_freq)) from every channel.
    std::optional<double> rm;

    /// Reference frequency (MHz) of the correction; defaults to the archive's
    /// nominal centre frequency so that the band-centre PA is preserved.
    std::optional<double> ref_freq_mhz;

    bool record_history = true;
};

/// Apply the differential Faraday rotation correction to a Stokes archive.
///
/// The cold-plasma position angle accumulated between the reference frequency
/// and channel f is
///
///   delta_chi(f) = RM * (lambda^2(f) - lambda^2(ref))    [radians]
///   lambda[m]    = c / f,  c = 299.792458 MHz·m
///
/// Defaraday rotates each channel back onto the reference frequency:
///
///   Q'(f) =  Q(f)·cos(2·delta_chi) + U(f)·sin(2·delta_chi)
///   U'(f) = -Q(f)·sin(2·delta_chi) + U(f)·cos(2·delta_chi)
///
/// Requires a 4-pol Stokes archive with data. The correction is *differential*
/// and idempotent-safe through state tracking: applied_rm / applied_rm_ref_mhz
/// are updated so that repeated calls compose exactly, mirroring
/// ops::dedisperse.
void defaraday(Archive& arch, const DefaradayOptions& opt = {},
               const ExecutionContext& ctx = {});

struct RmSynthesisOptions {
    double rm_min  = -2000.0;  // Search range [rm_min, rm_max] (rad m^-2)
    double rm_max  = 2000.0;
    double rm_step = 1.0;      // Trial RM grid step (rad m^-2)

    /// Off-pulse fraction used to locate the baseline window of each channel.
    double baseline_duty_cycle = 0.15;

    /// Subtract the per-channel off-pulse mean of Q and U before the
    /// phase-integrated synthesis. Essential for uncalibrated data whose
    /// Stokes baselines carry a large DC offset; disable only for data that
    /// is already baseline-free (e.g. flat synthetic test patterns).
    bool subtract_baseline = true;
};

struct RmSynthesisResult {
    double best_rm        = 0.0;  // RM grid point maximizing |L| (rad m^-2)
    double peak_amplitude = 0.0;  // |sum(w·(Q+iU)·e^{-2i·RM·lambda^2})| / sum(w)
    std::size_t channels_used = 0;
    std::vector<double> rm_grid;     // Trial RM values (rad m^-2)
    std::vector<double> amplitude;   // |L(RM)| normalized by total weight
};

/// Faraday Rotation Measure synthesis on a 4-pol Stokes archive.
///
/// For each non-zero-weight channel the phase-integrated complex polariza-
/// tion p(f) = Q(f) + i·U(f) (sum over phase bins) is rotated by the trial
/// value and coherently summed:
///
///   S(RM) = sum_k w_k · p(f_k) · exp(+2i·RM·lambda^2_k) / sum_k w_k
///
/// (the +2i exponent undoes the Faraday phase RM·lambda^2 accumulated by the
/// interstellar medium, matching the defaraday rotation sense above). The
/// reported best_rm maximizes |S|; with clean data this equals the injected
/// ionospheric/ISM RM.
RmSynthesisResult rm_synthesis(const Archive& arch,
                               const RmSynthesisOptions& opt = {},
                               const ExecutionContext& ctx = {});

} // namespace phasar::pol
