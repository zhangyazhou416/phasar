#pragma once

#include <cstddef>

namespace phasar::timing {

/// Result of a Taylor (1992) Fourier-domain template fit between an
/// observed profile and a standard (template) profile of equal length.
struct FourierShiftEstimate {
    /// Best-fit phase shift in turns. Positive values mean the observation
    /// arrives LATER than the template (the template must be shifted right
    /// by shift * nbin bins to match the observation).
    double shift_turns      = 0.0;

    /// Formal 1-sigma uncertainty of shift_turns, derived from the baseline
    /// noise variances of both profiles (Taylor 1992, Eq. A11-style result).
    double shift_error_turns = 0.0;

    /// Best-fit amplitude ratio: observation(t) ~= scale * template(t - shift).
    double scale            = 1.0;
    double scale_error      = 0.0;

    /// Reduced chi-square of the Fourier-domain residual after the fit.
    double reduced_chisq    = 0.0;

    /// Number of Fourier harmonics actually used in the final refinement.
    std::size_t harmonics_used = 0;
};

struct FourierShiftOptions {
    /// Highest Fourier harmonic used in the fit (0 = all harmonics, nbin/2).
    /// Restricting harmonics trades precision for robustness against profile
    /// evolution (template mismatch at high harmonics).
    std::size_t max_harmonic = 0;

    /// Fraction of the profile treated as off-pulse when estimating the
    /// baseline noise variance of each profile (for formal error bars).
    double baseline_duty_cycle = 0.15;
};

/// Fit the relative shift between two same-length profiles in the Fourier
/// domain following the classic "template matching" method of
/// Taylor (1992, Phil. Trans. R. Soc. A 341, 117), Appendix.
///
/// Model:  observation(t) = scale * template(t - shift) + noise(t).
///
/// With the discrete Fourier transforms OBS_k and STD_k (k = 0 .. nbin/2),
/// the cross-spectrum of harmonic k carries the shift in its phase:
///
///   cross_phase(k) = arg(STD_k) - arg(OBS_k)      [radians]
///                  = 2*pi*k*shift_bins/nbin       (offset ignored, equal nbin)
///
/// and the chi-square of the residual has the cross term
///
///   chi^2(tau) = const - 2 * scale * sum_k A_k * cos(cross_phase_k - k*tau)
///
/// with A_k = |STD_k| * |OBS_k|. Its stationary point is found by a
/// phase-gradient (PGS) start value followed by Newton iterations, applied
/// first to the lowest harmonics and then over progressively doubled harmonic
/// ranges up to the full band — the classic coarse-to-fine schedule that
/// keeps the solution inside the correct phase-wrap basin.
///
/// Throws phasar::Error when either profile has no usable signal (zero
/// cross-power, non-positive scale or curvature).
FourierShiftEstimate fourier_domain_shift(const float* observation,
                                          const float* standard_template,
                                          std::size_t nbin,
                                          const FourierShiftOptions& options = {});

} // namespace phasar::timing
