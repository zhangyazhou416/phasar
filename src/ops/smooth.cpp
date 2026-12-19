// Profile denoising: adaptive Fourier-domain (sinc) smoothing, Gaussian and
// boxcar kernels (replaces PSRCHIVE psrsmooth).

#include "phasar/ops/smooth.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <sstream>
#include <vector>

#ifdef _OPENMP
#include <omp.h>
#endif

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"
#include "phasar/ops/fft.hpp"

namespace phasar::ops {

namespace {

constexpr double kTwoPi = 6.283185307179586476925286766559;

/// Choose the brick-wall cutoff harmonic by minimizing the expected
/// mean-square error between the true and noisy profiles
/// (PSRCHIVE AdaptiveSmooth Sinc_MSE):
///   MSE(k) = sum_{j=1..k} sigma^2 + sum_{j=k+1..L} (pspec_j - sigma^2)
/// where sigma^2 is the noise power per harmonic estimated from the highest
/// `noise_band` fraction of the spectrum and L = nh - 1 is the number of
/// non-DC harmonics. Keeping one more harmonic changes the MSE by
/// (2 sigma^2 - pspec_k), so the optimal prefix maximizes
/// sum_{j=1..k} (pspec_j - 2 sigma^2). `spec` holds the nh = nbin/2 + 1
/// non-negative-frequency Fourier coefficients.
std::size_t choose_sinc_cutoff(const std::complex<float>* spec, std::size_t nh,
                               double noise_band, std::size_t min_harmonics) {
    const std::size_t non_dc = nh - 1;
    const double band = std::clamp(noise_band, 0.01, 0.99);
    std::size_t noise_start =
        static_cast<std::size_t>((1.0 - band) * static_cast<double>(nh));
    noise_start = std::min(std::max<std::size_t>(noise_start, 1), non_dc);
    double noise_power = 0.0;
    for (std::size_t k = noise_start; k < nh; ++k) {
        noise_power += static_cast<double>(std::norm(spec[k]));
    }
    noise_power /= static_cast<double>(nh - noise_start);
    const double threshold = 2.0 * noise_power;

    double score = 0.0;
    double best_score = 0.0;
    std::size_t best_cutoff = 1;
    for (std::size_t k = 1; k < nh; ++k) {
        score += static_cast<double>(std::norm(spec[k])) - threshold;
        if (k == 1 || score > best_score) {
            best_score = score;
            best_cutoff = k;
        }
    }
    const std::size_t min_keep =
        std::min(std::max<std::size_t>(min_harmonics, 1), non_dc);
    return std::max(best_cutoff, min_keep);
}

/// Zero every harmonic above `cutoff` (brick-wall low-pass filter).
void apply_cutoff(std::complex<float>* spec, std::size_t nh, std::size_t cutoff) {
    for (std::size_t k = cutoff + 1; k < nh; ++k) {
        spec[k] = std::complex<float>(0.0f, 0.0f);
    }
}

/// PSRCHIVE psrsmooth -n normalization: scale factor that makes the sum of
/// squares of the amplitudes about the DC level equal to one.
double profile_normalization(const float* profile, std::size_t nbin) {
    double sum = 0.0;
    for (std::size_t i = 0; i < nbin; ++i) {
        sum += static_cast<double>(profile[i]);
    }
    const double dc = sum / static_cast<double>(nbin);
    double sumsq = 0.0;
    for (std::size_t i = 0; i < nbin; ++i) {
        const double d = static_cast<double>(profile[i]) - dc;
        sumsq += d * d;
    }
    return (sumsq > 0.0) ? 1.0 / std::sqrt(sumsq) : 1.0;
}

} // namespace

std::size_t smooth_profile_sinc(float* profile, std::size_t nbin,
                                std::size_t min_harmonics, double noise_band) {
    if (profile == nullptr || nbin < 4) {
        return 0;
    }
    if (!std::isfinite(noise_band) || noise_band <= 0.0 || noise_band >= 1.0) {
        PHASAR_THROW(InvalidArgument,
                     "smooth_profile_sinc: noise_band must be in (0, 1) (got {})",
                     noise_band);
    }
    const std::size_t nh = nbin / 2 + 1;
    FftWorkspace ws(nbin);
    std::vector<std::complex<float>> spec(nh);
    ws.forward_r2c(profile, spec.data());
    const std::size_t cutoff =
        choose_sinc_cutoff(spec.data(), nh, noise_band, min_harmonics);
    apply_cutoff(spec.data(), nh, cutoff);
    ws.inverse_c2r(spec.data(), profile);
    return cutoff;
}

void apply_sinc_filter(float* profile, std::size_t nbin, std::size_t max_harmonic) {
    if (profile == nullptr || nbin < 4) {
        return;
    }
    const std::size_t nh = nbin / 2 + 1;
    FftWorkspace ws(nbin);
    std::vector<std::complex<float>> spec(nh);
    ws.forward_r2c(profile, spec.data());
    apply_cutoff(spec.data(), nh, std::min(max_harmonic, nh - 1));
    ws.inverse_c2r(spec.data(), profile);
}

void smooth_profile_gaussian(float* profile, std::size_t nbin, double sigma_bins) {
    if (profile == nullptr || nbin < 4) {
        return;
    }
    if (!std::isfinite(sigma_bins) || sigma_bins < 0.0) {
        PHASAR_THROW(InvalidArgument,
                     "smooth_profile_gaussian: sigma must be finite and >= 0 (got {})",
                     sigma_bins);
    }
    if (sigma_bins == 0.0) {
        return;
    }
    const std::size_t nh = nbin / 2 + 1;
    FftWorkspace ws(nbin);
    std::vector<std::complex<float>> spec(nh);
    ws.forward_r2c(profile, spec.data());
    // Convolution with a wrapped Gaussian kernel: multiply harmonic k by
    // exp(-0.5 * (2*pi*k*sigma / N)^2).
    const double factor = kTwoPi * sigma_bins / static_cast<double>(nbin);
    for (std::size_t k = 0; k < nh; ++k) {
        const double kk = static_cast<double>(k) * factor;
        const float gain = static_cast<float>(std::exp(-0.5 * kk * kk));
        spec[k] *= gain;
    }
    ws.inverse_c2r(spec.data(), profile);
}

void smooth_profile_boxcar(float* profile, std::size_t nbin, std::size_t width_bins) {
    if (profile == nullptr || nbin == 0 || width_bins <= 1) {
        return;
    }
    const std::size_t width = std::min(width_bins, nbin);
    const std::vector<float> original(profile, profile + nbin);
    const std::size_t half = width / 2;
    for (std::size_t i = 0; i < nbin; ++i) {
        double sum = 0.0;
        // Circular window centred on bin i.
        for (std::size_t j = 0; j < width; ++j) {
            const std::size_t index = (i + nbin + j - half) % nbin;
            sum += static_cast<double>(original[index]);
        }
        profile[i] = static_cast<float>(sum / static_cast<double>(width));
    }
}

void smooth_archive(Archive& arch, const SmoothOptions& opt, const ExecutionContext& ctx) {
    arch.validate();
    if (!arch.has_data()) {
        PHASAR_THROW(InvalidState, "Cannot smooth header-only Archive");
    }
    if (opt.method == SmoothMethod::Gaussian &&
        (!std::isfinite(opt.gaussian_sigma_bins) || opt.gaussian_sigma_bins < 0.0)) {
        PHASAR_THROW(InvalidArgument,
                     "smooth_archive: gaussian sigma must be finite and >= 0 (got {})",
                     opt.gaussian_sigma_bins);
    }
    if (opt.method == SmoothMethod::Boxcar && opt.boxcar_width_bins == 0) {
        PHASAR_THROW(InvalidArgument, "smooth_archive: boxcar width must be >= 1");
    }
    if (opt.method == SmoothMethod::Sinc &&
        (!std::isfinite(opt.noise_band) || opt.noise_band <= 0.0 || opt.noise_band >= 1.0)) {
        PHASAR_THROW(InvalidArgument,
                     "smooth_archive: noise_band must be in (0, 1) (got {})",
                     opt.noise_band);
    }

    log::detail::ScopedTimer timer("ops", "smooth_archive");
    timer.dismiss();

    const std::size_t nsub  = arch.nsub();
    const std::size_t npol  = arch.npol();
    const std::size_t nchan = arch.nchan();
    const std::size_t nbin  = arch.nbin();
    if (nsub == 0 || npol == 0 || nchan == 0 || nbin < 4) {
        return;
    }

    const std::size_t nh    = nbin / 2 + 1;
    const std::size_t cells = nsub * nchan;
    const int   threads     = (ctx.num_threads > 0) ? ctx.num_threads : 0;
    const char* method_name = opt.method == SmoothMethod::Sinc       ? "sinc"
                              : opt.method == SmoothMethod::Gaussian ? "gaussian"
                                                                     : "boxcar";

    auto process_cell = [&](std::size_t cell, FftWorkspace& ws,
                            std::vector<std::complex<float>>& spec) {
        const std::size_t isub  = cell / nchan;
        const std::size_t ichan = cell % nchan;
        if (arch.weight(isub, ichan) <= 0.0f) {
            return;
        }
        float* pol0 = arch.profile_ptr(isub, 0, ichan);
        if (opt.method == SmoothMethod::Sinc) {
            // Choose the filter on polarization 0, then apply the same
            // brick-wall cutoff to every other polarization.
            ws.forward_r2c(pol0, spec.data());
            const std::size_t cutoff =
                choose_sinc_cutoff(spec.data(), nh, opt.noise_band, opt.min_harmonics);
            apply_cutoff(spec.data(), nh, cutoff);
            ws.inverse_c2r(spec.data(), pol0);
            for (std::size_t ipol = 1; ipol < npol; ++ipol) {
                float* profile = arch.profile_ptr(isub, ipol, ichan);
                ws.forward_r2c(profile, spec.data());
                apply_cutoff(spec.data(), nh, cutoff);
                ws.inverse_c2r(spec.data(), profile);
            }
        } else if (opt.method == SmoothMethod::Gaussian) {
            const double factor = kTwoPi * opt.gaussian_sigma_bins / static_cast<double>(nbin);
            for (std::size_t ipol = 0; ipol < npol; ++ipol) {
                float* profile = arch.profile_ptr(isub, ipol, ichan);
                if (opt.gaussian_sigma_bins == 0.0) {
                    break;
                }
                ws.forward_r2c(profile, spec.data());
                for (std::size_t k = 0; k < nh; ++k) {
                    const double kk = static_cast<double>(k) * factor;
                    spec[k] *= static_cast<float>(std::exp(-0.5 * kk * kk));
                }
                ws.inverse_c2r(spec.data(), profile);
            }
        } else {
            for (std::size_t ipol = 0; ipol < npol; ++ipol) {
                smooth_profile_boxcar(arch.profile_ptr(isub, ipol, ichan), nbin,
                                      opt.boxcar_width_bins);
            }
        }
        if (opt.normalize) {
            const double norm = profile_normalization(pol0, nbin);
            for (std::size_t ipol = 0; ipol < npol; ++ipol) {
                float* profile = arch.profile_ptr(isub, ipol, ichan);
                for (std::size_t i = 0; i < nbin; ++i) {
                    profile[i] = static_cast<float>(static_cast<double>(profile[i]) * norm);
                }
            }
        }
    };

#ifdef _OPENMP
#pragma omp parallel if(cells >= 16) num_threads(threads > 0 ? threads : omp_get_max_threads())
    {
        FftWorkspace ws(nbin);
        std::vector<std::complex<float>> spec(nh);
#pragma omp for schedule(static)
        for (std::size_t cell = 0; cell < cells; ++cell) {
            process_cell(cell, ws, spec);
        }
    }
#else
    (void)threads;
    FftWorkspace ws(nbin);
    std::vector<std::complex<float>> spec(nh);
    for (std::size_t cell = 0; cell < cells; ++cell) {
        process_cell(cell, ws, spec);
    }
#endif

    if (opt.record_history) {
        std::ostringstream oss;
        oss << "{\"method\":\"" << method_name << "\"";
        if (opt.method == SmoothMethod::Sinc) {
            oss << ",\"min_harmonics\":" << opt.min_harmonics
                << ",\"noise_band\":" << opt.noise_band;
        } else if (opt.method == SmoothMethod::Gaussian) {
            oss << ",\"sigma_bins\":" << opt.gaussian_sigma_bins;
        } else {
            oss << ",\"width_bins\":" << opt.boxcar_width_bins;
        }
        oss << ",\"normalize\":" << (opt.normalize ? "true" : "false") << "}";
        arch.record_history("smooth", oss.str());
    }

    PHASAR_LOG_INFO("ops", "smooth_archive: method={} normalize={} backend={} ({:.2f} ms)",
                    method_name, opt.normalize, fft_backend_name(), timer.elapsed_ms());
}

} // namespace phasar::ops