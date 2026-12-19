#pragma once

#include <cstddef>

namespace phasar::timing {

/// Full-Stokes Matrix Template Matching (MTM) TOA measurement.
///
/// Jointly fits the observed and template Stokes (I, Q, U, V) profiles
/// for a common phase shift τ and independent I and linear-polarisation
/// scale factors, exploiting the full polarisation information to
/// improve TOA precision over scalar (intensity-only) template matching.
///
///   I_obs(k) = s_I · I_tmpl(k) · exp(i·k·τ)
///   P_obs(k) = s_L · P_tmpl(k) · exp(i·k·τ)    (P = Q + i·U)
///
/// Chi-square is minimised over τ via the classic coarse-to-fine
/// schedule (fundamental harmonic start → Newton refinement over
/// progressively doubled harmonic counts).  All work is done in the
/// Fourier domain with pre-computed per-harmonic cross-products, so
/// each Newton step costs O(harmonics) complex ops — typically tens of
/// microseconds for a 1024-bin profile.

struct MtmOptions {
    std::size_t max_harmonic = 0;       // 0 = all (nbin/2)
    double      baseline_duty_cycle = 0.15;
};

struct MtmResult {
    double shift_turns        = 0.0;    // phase shift (pos = later)
    double shift_error_turns  = 0.0;    // 1-sigma formal error
    double scale_i            = 1.0;    // I amplitude ratio (real)
    double scale_i_error      = 0.0;
    double scale_q            = 0.0;    // Q→I coupling (from diff. gain)
    double scale_q_error      = 0.0;
    double scale_l            = 1.0;    // |s_P| — linear-pol amplitude
    double scale_l_error      = 0.0;
    double diff_phase_deg     = 0.0;    // arg(s_P) in degrees
    double reduced_chisq      = 0.0;
    std::size_t harmonics_used = 0;
};

MtmResult mtm_fit(const float* obs_I, const float* obs_Q,
                  const float* obs_U, const float* obs_V,
                  const float* tmpl_I, const float* tmpl_Q,
                  const float* tmpl_U, const float* tmpl_V,
                  std::size_t nbin, const MtmOptions& opt = {});

} // namespace phasar::timing