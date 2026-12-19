// Spectral power: total flux spectrum and bin-by-bin spectral slope
// (replaces PSRCHIVE psrsp).
//
// PSRCHIVE psrsp computes two diagnostic quantities from a calibrated,
// time/polarization-scrunched archive:
//
//   1. TOTAL FLUX SPECTRUM: for every frequency channel the integrated
//      (on-pulse minus off-pulse baseline) flux of the total-intensity
//      profile, reported with its formal noise error, against channel
//      central frequency. In PSRCHIVE this is produced by
//      ProfileStats::get_total().
//
//   2. BIN-BY-BIN SPECTRAL SLOPE: for each phase bin, a weighted linear
//      regression of the baseline-subtracted amplitude against frequency
//      is performed, with each channel's data weighted by the inverse of
//      its off-pulse baseline noise variance. The slope versus phase
//      reveals how the pulse spectrum evolves across the pulse profile.
//
// The archive is expected to have nsub = 1 and npol = 1 (the caller
// tscrunches, pscrunches and dedisperses first), but the functions
// naturally handle arbitrary sub-integration counts by weighted averaging.

#include "phasar/ops/spectral_power.hpp"

#include <cmath>
#include <vector>

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"
#include "phasar/ops/baseline.hpp"

namespace phasar::ops {

// ---------------------------------------------------------------------------
// total_flux_spectrum
// ---------------------------------------------------------------------------
//
// For every frequency channel the total on-pulse flux is the sum of the
// baseline-corrected profile amplitudes over all phase bins:
//
//   flux(chan) = Σ_{ibin} (amplitude(ibin) - baseline_mean(chan))
//
// The formal error is the quadrature sum over the bins of the off-pulse
// baseline noise, assuming white noise and a flat baseline:
//
//   flux_error(chan) = sqrt(nbin) * baseline_rms(chan)
//
// Sub-integrations are combined through a channel-weight-weighted average:
//
//   result = Σ_{isub} w(isub,chan) * result(isub,chan) / Σ w
//
// so that flagged (zero-weight) sub-integrations are automatically excluded.
// ---------------------------------------------------------------------------

std::vector<TotalFluxEstimate> total_flux_spectrum(const Archive& arch,
                                                   double duty_cycle) {
    arch.validate();
    if (!arch.has_data()) {
        PHASAR_THROW(InvalidState, "total_flux_spectrum requires a data archive");
    }

    const std::size_t nchan = arch.nchan();
    const std::size_t nbin  = arch.nbin();
    if (nchan == 0 || nbin == 0) {
        PHASAR_LOG_WARN("ops",
                        "total_flux_spectrum: archive has nchan={} nbin={} — "
                        "returning empty spectrum",
                        nchan, nbin);
        return {};
    }

    const std::size_t nsub = arch.nsub();
    PHASAR_LOG_DEBUG("ops",
                     "total_flux_spectrum: {} sub-ints × {} chans × {} bins, "
                     "duty_cycle={:.2f}",
                     nsub, nchan, nbin, duty_cycle);

    std::vector<TotalFluxEstimate> estimates(nchan);
    std::size_t total_valid_cells = 0;

    for (std::size_t ichan = 0; ichan < nchan; ++ichan) {
        // Weighted-average accumulators for this channel.
        double frequency_sum   = 0.0;
        double flux_sum        = 0.0;
        double flux_error_sq_sum = 0.0;
        double weight_total    = 0.0;
        std::size_t valid_subints = 0;

        for (std::size_t isub = 0; isub < nsub; ++isub) {
            const float weight = arch.weight(isub, ichan);
            if (weight <= 0.0f) {
                continue; // flagged / bad channel — skip this sub-integration
            }
            ++valid_subints;

            const float* profile = arch.profile_ptr(isub, 0, ichan);
            // Off-pulse baseline window located by the minimum-mean search
            // (the pulse is assumed to occupy at most (1 - duty_cycle) of
            // the rotational phase).
            const BaselineEstimate baseline =
                find_baseline(profile, nbin, duty_cycle);

            // Accumulate the pulse excess (amplitude above the baseline
            // mean) over the entire profile, including the signal region.
            double excess = 0.0;
            for (std::size_t ibin = 0; ibin < nbin; ++ibin) {
                excess += static_cast<double>(profile[ibin]) - baseline.mean;
            }

            // The error of the integral under a sequence of N independent
            // samples, each with RMS = baseline_rms, is sqrt(N) * rms.
            const double error =
                std::sqrt(static_cast<double>(nbin)) * baseline.rms;

            const double w = static_cast<double>(weight);
            frequency_sum   += w * arch.freq_mhz(isub, ichan);
            flux_sum        += w * excess;
            flux_error_sq_sum += w * w * error * error;
            weight_total    += w;
        }

        if (weight_total > 0.0) {
            TotalFluxEstimate& result = estimates[ichan];
            result.frequency_mhz = frequency_sum / weight_total;
            result.flux          = flux_sum / weight_total;
            result.flux_error    = std::sqrt(flux_error_sq_sum) / weight_total;
            ++total_valid_cells;

            PHASAR_LOG_DEBUG("ops",
                             "total_flux_spectrum ichan={}: freq={:.1f} MHz, "
                             "flux={:.4g}, err={:.4g} ({} sub-ints)",
                             ichan, result.frequency_mhz, result.flux,
                             result.flux_error, valid_subints);
        } else {
            // All sub-integrations flagged for this channel — leave the
            // estimate at the default-zero initial state.
            PHASAR_LOG_DEBUG("ops",
                             "total_flux_spectrum ichan={}: all sub-ints flagged "
                             "— no estimate",
                             ichan);
        }
    }

    PHASAR_LOG_INFO("ops",
                    "total_flux_spectrum: {} / {} channels with valid data",
                    total_valid_cells, nchan);
    return estimates;
}

// ---------------------------------------------------------------------------
// bin_flux_spectrum
// ---------------------------------------------------------------------------
//
// For each phase bin we want to know whether the spectral shape (amplitude
// as a function of frequency) changes across the pulse.  At every bin a
// weighted linear model  y = slope * f + intercept  is fitted, where
//
//   y(ichan) = amplitude(ibin, ichan) - baseline_mean(ichan)
//   w(ichan) = 1 / baseline_variance(ichan)
//
// is the baseline-corrected amplitude at that bin for frequency channel
// `ichan`.  Channels with zero weight, or with zero baseline variance
// (no off-pulse noise), are excluded from the fit.  When fewer than two
// channels remain the slope defaults to zero.
//
// Sub-integrations are averaged with the channel weight before the fit,
// so that flagged sub-integrations are automatically ignored.
// ---------------------------------------------------------------------------

std::vector<BinFluxSlope> bin_flux_spectrum(const Archive& arch,
                                            double duty_cycle) {
    arch.validate();
    if (!arch.has_data()) {
        PHASAR_THROW(InvalidState, "bin_flux_spectrum requires a data archive");
    }

    const std::size_t nchan = arch.nchan();
    const std::size_t nbin  = arch.nbin();
    if (nchan == 0 || nbin == 0) {
        PHASAR_LOG_WARN("ops",
                        "bin_flux_spectrum: archive has nchan={} nbin={} — "
                        "returning empty spectrum",
                        nchan, nbin);
        return {};
    }

    const std::size_t nsub = arch.nsub();
    PHASAR_LOG_DEBUG("ops",
                     "bin_flux_spectrum: {} sub-ints × {} chans × {} bins, "
                     "duty_cycle={:.2f}",
                     nsub, nchan, nbin, duty_cycle);

    // ---- 1. Per-channel baseline statistics (weighted average over all
    //        valid sub-integrations) ----------------------------------------
    std::vector<double> baseline_mean(nchan, 0.0);
    std::vector<double> baseline_rms(nchan, 0.0);
    std::vector<double> weight_per_chan(nchan, 0.0);

    for (std::size_t ichan = 0; ichan < nchan; ++ichan) {
        double mean_sum    = 0.0;
        double rms_sum     = 0.0;
        double weight_acc  = 0.0;

        for (std::size_t isub = 0; isub < nsub; ++isub) {
            const float weight = arch.weight(isub, ichan);
            if (weight <= 0.0f) {
                continue;
            }
            const float* profile = arch.profile_ptr(isub, 0, ichan);
            const BaselineEstimate baseline =
                find_baseline(profile, nbin, duty_cycle);

            const double w = static_cast<double>(weight);
            mean_sum   += w * baseline.mean;
            rms_sum    += w * baseline.rms;
            weight_acc += w;
        }

        if (weight_acc > 0.0) {
            baseline_mean[ichan]    = mean_sum / weight_acc;
            baseline_rms[ichan]     = rms_sum  / weight_acc;
            weight_per_chan[ichan]  = weight_acc;
        } else {
            // Channel has zero weight across all sub-integrations —
            // will be excluded from every fit below.
            baseline_mean[ichan] = 0.0;
            baseline_rms[ichan]  = 0.0;
        }
    }

    PHASAR_LOG_DEBUG("ops",
                     "bin_flux_spectrum: per-channel baseline mean [{:.2g} …] "
                     "rms [{:.2g} …] ({} chans)",
                     baseline_mean[0],
                     baseline_rms[0],
                     nchan);

    // ---- 2. Per-bin weighted linear regression ----------------------------
    std::vector<BinFluxSlope> slopes(nbin);
    std::size_t bins_with_fit = 0;

    for (std::size_t ibin = 0; ibin < nbin; ++ibin) {
        // Baseline-corrected amplitude y[ichan] at this bin, together with
        // the channel centre frequency and the fit weight.
        std::vector<double> freq(nchan, 0.0);
        std::vector<double> corrected_amplitude(nchan, 0.0);
        std::vector<double> weight(nchan, 0.0);

        for (std::size_t ichan = 0; ichan < nchan; ++ichan) {
            if (weight_per_chan[ichan] <= 0.0) {
                continue; // no valid sub-integration for this channel
            }

            // Weighted average over sub-integrations of the raw profile
            // amplitude at this bin.
            double amp_sum  = 0.0;
            double freq_sum = 0.0;
            for (std::size_t isub = 0; isub < nsub; ++isub) {
                const float w = arch.weight(isub, ichan);
                if (w <= 0.0f) {
                    continue;
                }
                amp_sum  += static_cast<double>(w) *
                            static_cast<double>(
                                arch.profile_ptr(isub, 0, ichan)[ibin]);
                freq_sum += static_cast<double>(w) *
                            arch.freq_mhz(isub, ichan);
            }
            freq[ichan] = freq_sum / weight_per_chan[ichan];
            // Subtract the channel baseline so that the fit models the
            // pulse excess, not the channel-dependent DC level.
            corrected_amplitude[ichan] =
                amp_sum / weight_per_chan[ichan] - baseline_mean[ichan];

            // Inverse-variance weight: channels with cleaner (lower-noise)
            // baselines get higher weight in the fit.
            const double variance =
                baseline_rms[ichan] * baseline_rms[ichan];
            weight[ichan] = (variance > 0.0) ? 1.0 / variance : 0.0;
        }

        // Accumulate the weighted sums needed for a closed-form linear
        // least-squares fit  y = slope * freq + intercept.
        double sum_w   = 0.0;
        double sum_wx  = 0.0;  // Σ w · x
        double sum_wy  = 0.0;  // Σ w · y
        double sum_wxx = 0.0;  // Σ w · x²
        double sum_wxy = 0.0;  // Σ w · x · y
        for (std::size_t ichan = 0; ichan < nchan; ++ichan) {
            const double w_i = weight[ichan];
            if (w_i <= 0.0) {
                continue;
            }
            const double x   = freq[ichan];
            const double y_i = corrected_amplitude[ichan];
            sum_w   += w_i;
            sum_wx  += w_i * x;
            sum_wy  += w_i * y_i;
            sum_wxx += w_i * x * x;
            sum_wxy += w_i * x * y_i;
        }

        BinFluxSlope& result = slopes[ibin];
        result.phase =
            (static_cast<double>(ibin) + 0.5) / static_cast<double>(nbin);

        const double denominator = sum_w * sum_wxx - sum_wx * sum_wx;
        if (!(denominator > 0.0 && sum_w >= 2.0)) {
            // Fewer than 2 channels with valid weight → degenerate
            // normal equations; leave slope at zero.
            continue;
        }

        const double slope = (sum_w * sum_wxy - sum_wx * sum_wy) / denominator;
        const double intercept =
            (sum_wxx * sum_wy - sum_wx * sum_wxy) / denominator;
        result.slope     = slope;
        result.intercept = intercept;

        // Formal slope error from the weighted least-squares covariance
        // matrix:  var(slope) = S_w / det · σ²_residual, where σ²_residual
        // is estimated from the weighted fit residuals and is never taken
        // smaller than 1 (the expected value when the provided variances
        // correctly describe the noise).
        double residual_var = 0.0;
        for (std::size_t ichan = 0; ichan < nchan; ++ichan) {
            if (weight[ichan] <= 0.0) {
                continue;
            }
            const double residual =
                corrected_amplitude[ichan] - slope * freq[ichan] - intercept;
            residual_var += weight[ichan] * residual * residual;
        }
        const double degrees_of_freedom = sum_w - 2.0;
        if (degrees_of_freedom > 0.0) {
            residual_var /= degrees_of_freedom;
        } else {
            residual_var = 1.0;
        }
        const double effective_var = std::max(residual_var, 1.0);
        const double slope_var     = sum_w / denominator * effective_var;
        result.slope_error =
            (slope_var > 0.0) ? std::sqrt(slope_var) : 0.0;

        ++bins_with_fit;
    }

    PHASAR_LOG_INFO("ops",
                    "bin_flux_spectrum: {} / {} phase bins with valid fit",
                    bins_with_fit, nbin);
    return slopes;
}

} // namespace phasar::ops