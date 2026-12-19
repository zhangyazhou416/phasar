// Dynamic spectra: fit every (subint, channel) profile against a standard
// profile to obtain flux(t, f) (replaces PSRCHIVE psrflux).

#include "phasar/ops/dynamic_spectrum.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <vector>

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"
#include "phasar/ops/baseline.hpp"
#include "phasar/ops/fft.hpp"
#include "phasar/ops/profile_stats.hpp"

namespace phasar::ops {

namespace {

struct LinearFit {
    double scale = 0.0;
    double offset = 0.0;
    double residual_rms = 0.0;
    double scale_variance = 0.0;
};

/// Least-squares fit data(bin) = scale * model(bin) + offset. Returns false
/// when `model` has no variation (singular normal equations).
bool fit_scale_offset(const float* data, const float* model, std::size_t nbin,
                      LinearFit& fit) {
    double sum_data = 0.0, sum_model = 0.0, sum_data_data = 0.0;
    double sum_model_model = 0.0, sum_data_model = 0.0;
    for (std::size_t i = 0; i < nbin; ++i) {
        const double d = data[i];
        const double m = model[i];
        sum_data += d;
        sum_model += m;
        sum_data_data += d * d;
        sum_model_model += m * m;
        sum_data_model += d * m;
    }
    const double n = static_cast<double>(nbin);
    const double denominator = n * sum_model_model - sum_model * sum_model;
    if (!(denominator > 0.0)) {
        return false;
    }
    fit.scale = (n * sum_data_model - sum_data * sum_model) / denominator;
    fit.offset = (sum_model_model * sum_data - sum_model * sum_data_model) / denominator;
    double sum_squared_error = 0.0;
    for (std::size_t i = 0; i < nbin; ++i) {
        const double diff = static_cast<double>(data[i]) - fit.scale * model[i] - fit.offset;
        sum_squared_error += diff * diff;
    }
    const double degrees_of_freedom = n > 2.0 ? n - 2.0 : 1.0;
    const double sigma_squared = sum_squared_error / degrees_of_freedom;
    fit.residual_rms = std::sqrt(sigma_squared);
    fit.scale_variance = n * sigma_squared / denominator;
    return true;
}

} // namespace

double estimate_profile_shift_turns(const float* profile, const float* standard,
                                    std::size_t nbin) {
    if (profile == nullptr || standard == nullptr) {
        PHASAR_THROW(InvalidArgument, "estimate_profile_shift_turns: null profile");
    }
    if (nbin < 4) {
        PHASAR_THROW(InvalidArgument,
                     "estimate_profile_shift_turns requires nbin >= 4 (got {})", nbin);
    }
    const std::size_t nh = nbin / 2 + 1;
    FftWorkspace workspace(nbin);
    std::vector<std::complex<float>> profile_spectrum(nh);
    std::vector<std::complex<float>> reversed_spectrum(nh);
    std::vector<float> reversed_standard(nbin);
    for (std::size_t j = 0; j < nbin; ++j) {
        reversed_standard[j] = standard[(nbin - j) % nbin];
    }
    workspace.forward_r2c(profile, profile_spectrum.data());
    workspace.forward_r2c(reversed_standard.data(), reversed_spectrum.data());
    for (std::size_t k = 0; k < nh; ++k) {
        profile_spectrum[k] *= reversed_spectrum[k];
    }
    std::vector<float> correlation(nbin);
    workspace.inverse_c2r(profile_spectrum.data(), correlation.data());

    // C[m] = sum_b profile[b] * standard[b - m]: maximum at the lag by which
    // the standard must be shifted right (increased bin index) to match the
    // profile.
    std::size_t best = 0;
    for (std::size_t m = 1; m < nbin; ++m) {
        if (correlation[m] > correlation[best]) {
            best = m;
        }
    }
    const double left = correlation[(best + nbin - 1) % nbin];
    const double centre = correlation[best];
    const double right = correlation[(best + 1) % nbin];
    double delta = 0.0;
    const double curvature = left - 2.0 * centre + right;
    if (curvature < 0.0) {
        delta = 0.5 * (left - right) / curvature;
        delta = std::clamp(delta, -0.5, 0.5);
    }
    double lag_bins = static_cast<double>(best) + delta;
    // Wrap into (-nbin/2, nbin/2].
    if (lag_bins > 0.5 * static_cast<double>(nbin)) {
        lag_bins -= static_cast<double>(nbin);
    }
    return lag_bins / static_cast<double>(nbin);
}

DynamicSpectrumResult dynamic_spectrum(const Archive& arch,
                                       const std::vector<float>& standard_profile,
                                       const DynamicSpectrumOptions& opt) {
    arch.validate();
    if (!arch.has_data()) {
        PHASAR_THROW(InvalidState, "dynamic_spectrum requires a data archive");
    }
    const std::size_t nsub = arch.nsub();
    const std::size_t nchan = arch.nchan();
    const std::size_t nbin = arch.nbin();
    if (nbin == 0) {
        PHASAR_THROW(InvalidState, "dynamic_spectrum requires nbin > 0");
    }
    if (standard_profile.size() != nbin) {
        PHASAR_THROW(InvalidArgument,
                     "dynamic_spectrum: standard profile has {} bins, archive has {}",
                     standard_profile.size(), nbin);
    }
    if (opt.fit_shift && nbin < 4) {
        PHASAR_THROW(InvalidArgument,
                     "dynamic_spectrum: shift fitting requires nbin >= 4 (got {})", nbin);
    }

    // Flux normalisation: standard mean amplitude above the off-pulse
    // baseline (PSRCHIVE StandardFlux::stdfac).
    const BaselineEstimate standard_baseline =
        find_baseline(standard_profile.data(), nbin, opt.baseline_duty_cycle);
    double standard_sum = 0.0;
    for (float value : standard_profile) {
        standard_sum += value;
    }
    const double standard_flux =
        standard_sum / static_cast<double>(nbin) - standard_baseline.mean;

    DynamicSpectrumResult result;
    result.nsub = nsub;
    result.nchan = nchan;
    result.nbin = nbin;
    result.time_minutes.resize(nsub, 0.0);
    result.frequency_mhz.resize(nchan, 0.0);
    result.cells.resize(nsub * nchan);
    if (nsub == 0 || nchan == 0) {
        return result;
    }
    for (std::size_t isub = 0; isub < nsub; ++isub) {
        const MJD midpoint =
            arch.epochs[isub].add_seconds(0.5 * arch.durations_sec[isub]);
        result.time_minutes[isub] =
            midpoint.diff_seconds(arch.epochs[0]) / 60.0;
    }
    for (std::size_t ichan = 0; ichan < nchan; ++ichan) {
        result.frequency_mhz[ichan] = arch.freq_mhz(0, ichan);
    }

    FftWorkspace workspace(nbin);
    std::vector<float> shifted_standard(standard_profile.begin(), standard_profile.end());
    for (std::size_t isub = 0; isub < nsub; ++isub) {
        for (std::size_t ichan = 0; ichan < nchan; ++ichan) {
            DynamicSpectrumCell& cell = result.cells[isub * nchan + ichan];
            if (arch.weight(isub, ichan) <= 0.0f) {
                continue;
            }
            const float* data = arch.profile_ptr(isub, 0, ichan);
            const float* model = standard_profile.data();
            double shift_turns = 0.0;
            if (opt.fit_shift) {
                shift_turns = estimate_profile_shift_turns(data, standard_profile.data(), nbin);
                // Shift the standard right by the fitted lag so that it
                // matches the data (rotate_phase positive = shifts left).
                std::copy(standard_profile.begin(), standard_profile.end(),
                          shifted_standard.begin());
                workspace.rotate_phase(shifted_standard.data(), -shift_turns);
                model = shifted_standard.data();
            }
            LinearFit fit;
            if (!fit_scale_offset(data, model, nbin, fit)) {
                PHASAR_THROW(InvalidState,
                             "dynamic_spectrum: standard profile is constant "
                             "(cannot fit scale); remove the baseline first");
            }
            cell.valid = true;
            cell.scale = fit.scale;
            cell.offset = fit.offset;
            cell.shift_turns = shift_turns;
            cell.residual_rms = fit.residual_rms;
            cell.flux = fit.scale * standard_flux;
            cell.flux_error =
                std::fabs(standard_flux) * std::sqrt(std::max(0.0, fit.scale_variance));
        }
    }

    PHASAR_LOG_DEBUG("ops",
                     "dynamic_spectrum: {}x{} cells, standard_flux={:.4g}, fit_shift={}",
                     nsub, nchan, standard_flux, opt.fit_shift);
    return result;
}

DynamicSpectrumResult dynamic_spectrum(const Archive& arch,
                                       const DynamicSpectrumOptions& opt) {
    const std::vector<float> standard = integrated_profile(arch);
    return dynamic_spectrum(arch, standard, opt);
}

} // namespace phasar::ops