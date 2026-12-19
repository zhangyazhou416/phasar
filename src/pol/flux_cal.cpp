// Flux density calibration: compute and apply per-channel scale factors
// to convert from arbitrary archive units to Jansky (replaces PSRCHIVE
// fluxcal + StandardFlux).

#include "phasar/pol/flux_cal.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"
#include "phasar/ops/baseline.hpp"

namespace phasar::pol {

FluxCalibrationResult calibrate_flux(const Archive& standard_obs,
                                     const FluxCalibrationOptions& opt) {
    standard_obs.validate();
    if (!standard_obs.has_data()) {
        PHASAR_THROW(InvalidState, "calibrate_flux requires a data archive");
    }

    const std::size_t nchan = standard_obs.nchan();
    const std::size_t nbin  = standard_obs.nbin();
    const std::size_t nsub  = standard_obs.nsub();

    if (nchan == 0 || nbin == 0) {
        PHASAR_THROW(InvalidState,
                     "calibrate_flux: archive has nchan={} nbin={}",
                     nchan, nbin);
    }

    PHASAR_LOG_INFO("pol",
                    "calibrate_flux: standard source S_ref={:.3f} Jy "
                    "@ {:.1f} MHz, α={:.2f}, {} channels × {} sub-ints",
                    opt.reference_flux_jy, opt.reference_freq_mhz,
                    opt.spectral_index, nchan, nsub);

    FluxCalibrationResult result;
    result.scale_factors_jy.resize(nchan, 0.0);
    double total_integrated_jy = 0.0;
    std::size_t valid_channels = 0;

    for (std::size_t ichan = 0; ichan < nchan; ++ichan) {
        // Weighted integrated excess over all sub-integrations.
        double excess_sum  = 0.0;
        double weight_sum  = 0.0;
        double freq_sum    = 0.0;

        for (std::size_t isub = 0; isub < nsub; ++isub) {
            const float weight = standard_obs.weight(isub, ichan);
            if (weight <= 0.0f) {
                continue;
            }
            const float* profile = standard_obs.profile_ptr(isub, 0, ichan);
            const ops::BaselineEstimate baseline =
                ops::find_baseline(profile, nbin, opt.baseline_duty_cycle);

            double excess = 0.0;
            for (std::size_t ibin = 0; ibin < nbin; ++ibin) {
                excess += static_cast<double>(profile[ibin]) - baseline.mean;
            }
            const double w = static_cast<double>(weight);
            excess_sum += w * excess;
            freq_sum   += w * standard_obs.freq_mhz(isub, ichan);
            weight_sum += w;
        }

        if (weight_sum <= 0.0 || excess_sum <= 0.0) {
            // No valid data or non-positive flux for this channel.
            PHASAR_LOG_DEBUG("pol",
                             "calibrate_flux ichan={}: zero weight or "
                             "non-positive excess — skipped",
                             ichan);
            continue;
        }

        const double channel_freq_mhz = freq_sum / weight_sum;
        const double channel_excess   = excess_sum / weight_sum;

        // Source flux density at this channel's frequency.
        const double freq_ratio = channel_freq_mhz / opt.reference_freq_mhz;
        const double source_flux_jy =
            opt.reference_flux_jy * std::pow(freq_ratio, opt.spectral_index);

        // Scale factor: Jy per (archive unit).
        const double scale = source_flux_jy / channel_excess;
        result.scale_factors_jy[ichan] = scale;
        total_integrated_jy += source_flux_jy;

        ++valid_channels;

        PHASAR_LOG_DEBUG("pol",
                         "calibrate_flux ichan={}: freq={:.1f} MHz, "
                         "excess={:.4g}, S_std={:.4g} Jy → scale={:.6g}",
                         ichan, channel_freq_mhz, channel_excess,
                         source_flux_jy, scale);
    }

    result.integrated_flux_jy = total_integrated_jy;

    PHASAR_LOG_INFO("pol",
                    "calibrate_flux: {} / {} channels calibrated, "
                    "integrated flux ≈ {:.3f} Jy",
                    valid_channels, nchan, total_integrated_jy);
    return result;
}

void apply_flux_scale(Archive& arch, const std::vector<double>& scale_jy,
                      bool record_history) {
    arch.validate();
    if (!arch.has_data()) {
        PHASAR_THROW(InvalidState, "apply_flux_scale requires a data archive");
    }

    const std::size_t nsub  = arch.nsub();
    const std::size_t npol  = arch.npol();
    const std::size_t nchan = arch.nchan();
    const std::size_t nbin  = arch.nbin();

    PHASAR_LOG_INFO("pol",
                    "apply_flux_scale: {} × {} × {} × {} profiles",
                    nsub, npol, nchan, nbin);

    std::size_t channels_scaled = 0;
    for (std::size_t isub = 0; isub < nsub; ++isub) {
        for (std::size_t ichan = 0; ichan < nchan; ++ichan) {
            if (arch.weight(isub, ichan) <= 0.0f) {
                continue;
            }
            if (ichan >= scale_jy.size() || !(scale_jy[ichan] > 0.0)) {
                continue;
            }
            const float scale = static_cast<float>(scale_jy[ichan]);
            for (std::size_t ipol = 0; ipol < npol; ++ipol) {
                float* profile = arch.profile_ptr(isub, ipol, ichan);
                for (std::size_t ibin = 0; ibin < nbin; ++ibin) {
                    profile[ibin] *= scale;
                }
            }
            ++channels_scaled;
        }
    }

    arch.state.flux_scale = FluxScale::Jansky;

    if (record_history) {
        std::ostringstream oss;
        oss << "{\"channels_calibrated\":" << channels_scaled << "}";
        arch.record_history("apply_flux_scale", oss.str());
    }

    PHASAR_LOG_INFO("pol",
                    "apply_flux_scale: scaled {} channels to Jansky",
                    channels_scaled);
}

} // namespace phasar::pol