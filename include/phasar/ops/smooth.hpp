#pragma once

#include <cstddef>

#include "phasar/core/archive.hpp"

namespace phasar::ops {

/// Profile denoising methods (replaces the sinc/wavelet smoothing of
/// PSRCHIVE's psrsmooth).
enum class SmoothMethod {
    Sinc,     ///< Adaptive Fourier-domain brick-wall filter (BIC cutoff)
    Gaussian, ///< Circular Gaussian kernel in the phase domain
    Boxcar,   ///< Circular moving average
};

struct SmoothOptions {
    SmoothMethod method = SmoothMethod::Sinc;

    /// Gaussian kernel standard deviation, phase bins.
    double gaussian_sigma_bins = 1.0;

    /// Boxcar window width, phase bins.
    std::size_t boxcar_width_bins = 3;

    /// Fraction of the highest harmonics used to estimate the noise power of
    /// the adaptive sinc filter (PSRCHIVE noise_band = 0.3).
    double noise_band = 0.3;

    /// Minimum number of harmonics kept by the adaptive sinc filter (>= 2).
    std::size_t min_harmonics = 2;

    /// Normalize each smoothed profile so that the sum of squares of its
    /// amplitudes about the DC level equals 1 (PSRCHIVE psrsmooth -n).
    bool normalize = false;

    bool record_history = true;
};

/// Adaptive Fourier-domain smoothing of one profile, in place, following
/// the brick-wall minimum-mean-square-error filter of PSRCHIVE's
/// AdaptiveSmooth (Sinc_MSE):
///   1. compute the power spectrum |F_k|^2 for harmonics k = 0..N/2;
///   2. estimate the noise power sigma^2 per harmonic from the highest
///      `noise_band` fraction of the spectrum (which holds no pulse signal);
///   3. choose the brick-wall cutoff k that minimizes the expected
///      mean-square error between the true and noisy profiles,
///        MSE(k) = sum_{j=1..k} sigma^2 + sum_{j=k+1..L} (|F_j|^2 - sigma^2),
///      where L = N/2 is the number of non-DC harmonics. The optimal prefix
///      is the one maximizing sum_{j=1..k} (|F_j|^2 - 2 sigma^2);
///   4. keep harmonics 0..cutoff (including DC) and zero the rest.
/// This criterion is insensitive to the overall amplitude scale of the data.
/// At least `min_harmonics` harmonics are always kept.
/// Returns the chosen cutoff harmonic number.
std::size_t smooth_profile_sinc(float* profile, std::size_t nbin,
                                std::size_t min_harmonics = 2,
                                double noise_band = 0.3);

/// Apply a brick-wall Fourier filter keeping harmonics 0..max_harmonic
/// (used to apply the filter chosen on polarization 0 to the other
/// polarizations).
void apply_sinc_filter(float* profile, std::size_t nbin, std::size_t max_harmonic);

/// Circular Gaussian smoothing: harmonic k is multiplied by
/// exp(-0.5 * (2*pi*k*sigma / N)^2), with sigma in phase bins.
void smooth_profile_gaussian(float* profile, std::size_t nbin, double sigma_bins);

/// Circular moving average over `width_bins` phase bins (width >= 1,
/// clamped to nbin); preserves the profile sum.
void smooth_profile_boxcar(float* profile, std::size_t nbin, std::size_t width_bins);

/// Denoise every (subint, channel) profile of an archive.
///
/// For the sinc method the adaptive cutoff is computed once from polarization
/// 0 and the same brick-wall filter is applied to the remaining
/// polarizations, so that the polarization properties are preserved (as in
/// PSRCHIVE psrsmooth). For 4-pol archives, convert to Stokes first.
void smooth_archive(Archive& arch, const SmoothOptions& opt = {},
                    const ExecutionContext& ctx = {});

} // namespace phasar::ops