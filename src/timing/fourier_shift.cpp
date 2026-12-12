#include "phasar/timing/fourier_shift.hpp"

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"
#include "phasar/ops/baseline.hpp"
#include "phasar/ops/fft.hpp"

#include <cmath>
#include <complex>
#include <limits>
#include <vector>

namespace phasar::timing {

namespace {

constexpr double kTwoPi = 6.283185307179586476925286766559;

/// Baseline (off-pulse) noise variance of a profile: the squared RMS inside
/// the lowest-mean circular window of width duty_cycle * nbin.
double baseline_noise_variance(const float* profile, std::size_t nbin, double duty_cycle) {
    const ops::BaselineEstimate baseline = ops::find_baseline(profile, nbin, duty_cycle);
    return baseline.rms * baseline.rms;
}

} // namespace

FourierShiftEstimate fourier_domain_shift(const float* observation, const float* standard_template,
                                          std::size_t nbin, const FourierShiftOptions& options) {
    if (observation == nullptr || standard_template == nullptr) {
        PHASAR_THROW(InvalidArgument, "fourier_domain_shift: null profile pointer");
    }
    if (nbin < 4 || (nbin % 2) != 0) {
        PHASAR_THROW(InvalidArgument, "fourier_domain_shift requires an even nbin >= 4 (got {})",
                     nbin);
    }

    // ------------------------------------------------------------------
    // 1. Fourier transforms of both profiles (unnormalized forward R2C).
    // ------------------------------------------------------------------
    ops::FftWorkspace fft_workspace(nbin);
    const std::size_t n_harmonics_total = nbin / 2 + 1; // includes DC and Nyquist

    std::vector<std::complex<float>> obs_spectrum(n_harmonics_total);
    std::vector<std::complex<float>> std_spectrum(n_harmonics_total);
    fft_workspace.forward_r2c(observation, obs_spectrum.data());
    fft_workspace.forward_r2c(standard_template, std_spectrum.data());

    // ------------------------------------------------------------------
    // 2. Cross-spectrum amplitude and phase for every usable harmonic.
    //
    //    cross_amplitude[k] = |STD_k| * |OBS_k|
    //    cross_phase[k]     = arg(STD_k) - arg(OBS_k)   [radians]
    //
    // With observation(t) = scale * template(t - shift), arg(STD)-arg(OBS)
    // equals +2*pi*k*shift_bins/nbin, so the fitted tau (radians) maps to a
    // shift of tau / (2*pi) turns.
    // ------------------------------------------------------------------
    std::size_t n_harmonics_used = nbin / 2; // Skip DC (k=0) and Nyquist (k=nbin/2).
    if (options.max_harmonic > 0 && options.max_harmonic < n_harmonics_used) {
        n_harmonics_used = options.max_harmonic;
    }
    if (n_harmonics_used < 2) {
        PHASAR_THROW(InvalidState, "fourier_domain_shift needs at least 2 usable harmonics");
    }

    std::vector<double> cross_amplitude(n_harmonics_used, 0.0);
    std::vector<double> cross_phase(n_harmonics_used, 0.0);

    for (std::size_t k = 1; k < n_harmonics_used; ++k) {
        const std::complex<double> std_k(static_cast<double>(std_spectrum[k].real()),
                                         static_cast<double>(std_spectrum[k].imag()));
        const std::complex<double> obs_k(static_cast<double>(obs_spectrum[k].real()),
                                         static_cast<double>(obs_spectrum[k].imag()));
        cross_amplitude[k] = std::abs(std_k) * std::abs(obs_k);
        // Take the argument of the PRODUCT rather than the difference of the
        // two arguments: arg(STD) - arg(OBS) computed separately can wrap at
        // the +/-pi branch cut of either factor, corrupting the fit start.
        // arg(STD_k * conj(OBS_k)) is always returned in [-pi, pi].
        cross_phase[k] = std::arg(std_k * std::conj(obs_k));
    }

    // ------------------------------------------------------------------
    // 3. Coarse-to-fine minimization of the Taylor (1992) chi-square.
    //
    //    dchi2/dtau  = 2 * sum_k k * A_k * sin(k*tau - cross_phase_k)
    //    d2chi2/dtau2 = 2 * sum_k k^2 * A_k * cos(k*tau - cross_phase_k)
    //
    // We start from a phase-gradient (PGS) estimate over the lowest
    // harmonics and then refine with Newton iterations while doubling the
    // harmonic count (32 -> 64 -> ... -> n_harmonics_used), which keeps the
    // root inside the correct phase-wrap basin at every stage.
    // ------------------------------------------------------------------
    auto chi2_derivative = [&](double tau, std::size_t harmonics) {
        double sum = 0.0;
        for (std::size_t k = 1; k < harmonics; ++k) {
            sum += static_cast<double>(k) * cross_amplitude[k] *
                   std::sin(static_cast<double>(k) * tau - cross_phase[k]);
        }
        return sum;
    };
    auto chi2_second_derivative = [&](double tau, std::size_t harmonics) {
        double sum = 0.0;
        for (std::size_t k = 1; k < harmonics; ++k) {
            sum += static_cast<double>(k) * static_cast<double>(k) * cross_amplitude[k] *
                   std::cos(static_cast<double>(k) * tau - cross_phase[k]);
        }
        return sum;
    };

    // Start value: the fundamental-harmonic cross phase IS the shift in
    // radians (cross_phase[1] = 2*pi*shift_turns), and for any physically
    // meaningful sub-turn shift it never wraps, making it an exact,
    // alias-free starting point for the Newton refinement below.
    if (cross_amplitude[1] <= 0.0) {
        PHASAR_THROW(InvalidState, "fourier_domain_shift: zero cross power — profile and template "
                                   "share no signal (check nbin, weights and profile alignment)");
    }
    double tau_radians = cross_phase[1];

    // Global basin search on a coarse grid. Seeding Newton from harmonic 1
    // alone can land in a mirror basin when the subint profile has low S/N
    // (harmonic-1 phase is then dominated by noise), which leaves the
    // curvature sum s3 negative at the end of the refinement. Evaluating
    // the shift objective
    //
    //    G(tau) = sum_k A_k * cos(k*tau - cross_phase_k)
    //
    // on a grid over one turn at a modest harmonic count (32 harmonics are
    // already sharply peaked) finds the correct basin without aliasing;
    // the harmonic-doubling Newton refinement below then polishes it.
    {
        const std::size_t grid_harmonics = std::min<std::size_t>(n_harmonics_used, 32);
        constexpr std::size_t kGridPoints = 64;
        double best_tau = cross_phase[1];
        double best_objective = -std::numeric_limits<double>::infinity();
        for (std::size_t g = 0; g < kGridPoints; ++g) {
            const double tau = static_cast<double>(g) * kTwoPi / static_cast<double>(kGridPoints);
            double objective = 0.0;
            for (std::size_t k = 1; k < grid_harmonics; ++k) {
                objective +=
                    cross_amplitude[k] * std::cos(static_cast<double>(k) * tau - cross_phase[k]);
            }
            if (objective > best_objective) {
                best_objective = objective;
                best_tau = tau;
            }
        }
        tau_radians = best_tau;
    }

    // Harmonic-doubling schedule with Newton refinement at each stage.
    for (std::size_t harmonics = std::min<std::size_t>(n_harmonics_used, 32);
         harmonics < n_harmonics_used;
         harmonics = std::min<std::size_t>(harmonics * 2, n_harmonics_used)) {
        for (int newton_step = 0; newton_step < 32; ++newton_step) {
            const double derivative = chi2_derivative(tau_radians, harmonics);
            const double curvature = chi2_second_derivative(tau_radians, harmonics);
            if (curvature <= 0.0) {
                break; // Outside a local minimum basin; keep the previous tau.
            }
            const double step = derivative / curvature;
            tau_radians -= step;
            if (std::fabs(step) < 1e-13) {
                break;
            }
        }
        if (harmonics == n_harmonics_used) {
            break;
        }
    }
    // Final refinement over the full harmonic range.
    for (int newton_step = 0; newton_step < 64; ++newton_step) {
        const double derivative = chi2_derivative(tau_radians, n_harmonics_used);
        const double curvature = chi2_second_derivative(tau_radians, n_harmonics_used);
        if (curvature <= 0.0) {
            break;
        }
        const double step = derivative / curvature;
        tau_radians -= step;
        if (std::fabs(step) < 1e-13) {
            break;
        }
    }

    // Canonicalize the shift into [-0.5, 0.5) turns. The chi-square is
    // 2*pi-periodic in tau, so the fit result is defined only modulo one
    // turn (Fourier-domain aliasing); TOAs always live within half a turn.
    tau_radians -= kTwoPi * std::nearbyint(tau_radians / kTwoPi);

    // ------------------------------------------------------------------
    // 4. Amplitude scale and formal uncertainties (Taylor 1992, Eq. A9-A11).
    //
    //    s1 = sum_k A_k * cos(cross_phase_k - k*tau)      cross-correlation
    //    s2 = sum_k |STD_k|^2                             template power
    //    s3 = sum_k k^2 * A_k * cos(cross_phase_k - k*tau)
    //
    //    scale           = s1 / s2
    //    residual_var    = obs_var + scale^2 * std_var     (baseline noise)
    //    shift_err[rad]  = sqrt(residual_var / (2 * scale * s3))
    // ------------------------------------------------------------------
    double s1 = 0.0;
    double s2 = 0.0;
    double s3 = 0.0;
    double s3_max = 0.0; // sum k^2 A_k: the largest curvature s3 could have
    for (std::size_t k = 1; k < n_harmonics_used; ++k) {
        const std::complex<double> std_k(static_cast<double>(std_spectrum[k].real()),
                                         static_cast<double>(std_spectrum[k].imag()));
        const double cos_factor = std::cos(cross_phase[k] - static_cast<double>(k) * tau_radians);
        const double weighted =
            static_cast<double>(k) * static_cast<double>(k) * cross_amplitude[k];
        s1 += cross_amplitude[k] * cos_factor;
        s2 += std_k.real() * std_k.real() + std_k.imag() * std_k.imag();
        s3 += weighted * cos_factor;
        s3_max += weighted;
    }

    // No cross-correlation at all (s1 <= 0): the profiles share no signal.
    if (s1 <= 0.0 || s2 <= 0.0) {
        PHASAR_THROW(InvalidState,
                     "fourier_domain_shift: degenerate fit (s1={}, s2={}) — "
                     "profiles share no significant signal",
                     s1, s2);
    }
    // Negative curvature (s3 <= 0): the subint profile has too little S/N
    // for the high harmonics — the noise dominates them and their random
    // phases flip the curvature sum. The shift estimate is then undefined,
    // but instead of failing the whole measurement we keep the shift and
    // inflate the error bar by flooring the curvature far below its maximum,
    // exactly how PSRCHIVE's pat marks low-S/N TOAs unreliable.
    constexpr double kCurvatureFloorFraction = 1e-6;
    if (s3 <= kCurvatureFloorFraction * s3_max) {
        PHASAR_LOG_WARN("timing",
                        "fourier_domain_shift: low-S/N profile (s3={:.3e} <= "
                        "{:.0f}x of max {:.3e}) — shift unreliable, error bar "
                        "inflated",
                        s3, kCurvatureFloorFraction, s3_max);
        s3 = kCurvatureFloorFraction * s3_max;
    }

    const double scale = s1 / s2;

    const double obs_noise_variance =
        baseline_noise_variance(observation, nbin, options.baseline_duty_cycle);
    const double std_noise_variance =
        baseline_noise_variance(standard_template, nbin, options.baseline_duty_cycle);
    const double residual_variance = obs_noise_variance + scale * scale * std_noise_variance;

    FourierShiftEstimate result;
    result.shift_turns = tau_radians / kTwoPi;
    result.shift_error_turns = std::sqrt(residual_variance / (2.0 * scale * s3)) / kTwoPi;
    result.scale = scale;
    result.scale_error = std::sqrt(residual_variance / (2.0 * s2));

    // Reduced chi-square of the Fourier residual:
    //   chi2 = sum_k (|OBS_k|^2 - 2*scale*A_k*cos(cp_k - k*tau)
    //                 + scale^2*|STD_k|^2) / residual_variance
    // Degrees of freedom: (harmonics - 1) data points minus 2 fitted
    // parameters (shift and scale).
    double chi2 = 0.0;
    for (std::size_t k = 1; k < n_harmonics_used; ++k) {
        const std::complex<double> obs_k(static_cast<double>(obs_spectrum[k].real()),
                                         static_cast<double>(obs_spectrum[k].imag()));
        const std::complex<double> std_k(static_cast<double>(std_spectrum[k].real()),
                                         static_cast<double>(std_spectrum[k].imag()));
        const double obs_power = obs_k.real() * obs_k.real() + obs_k.imag() * obs_k.imag();
        const double std_power = std_k.real() * std_k.real() + std_k.imag() * std_k.imag();
        const double cos_factor = std::cos(cross_phase[k] - static_cast<double>(k) * tau_radians);
        chi2 += (obs_power - 2.0 * scale * cross_amplitude[k] * cos_factor +
                 scale * scale * std_power) /
                residual_variance;
    }
    const std::size_t degrees_of_freedom = (n_harmonics_used - 1) - 2;
    result.reduced_chisq =
        (degrees_of_freedom > 0) ? (chi2 / static_cast<double>(degrees_of_freedom)) : chi2;
    result.harmonics_used = n_harmonics_used;

    PHASAR_LOG_DEBUG("timing",
                     "FDM fit: shift={:.6f} +/- {:.6f} turns, scale={:.4f} +/- {:.4f}, "
                     "reduced chisq={:.3f}, harmonics={}",
                     result.shift_turns, result.shift_error_turns, result.scale, result.scale_error,
                     result.reduced_chisq, result.harmonics_used);
    return result;
}

} // namespace phasar::timing
