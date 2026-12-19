// Unit tests for total-flux spectrum and bin-by-bin spectral slope
// (psrsp equivalent).

#include <cmath>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "phasar/core/archive.hpp"
#include "phasar/ops/spectral_power.hpp"

namespace {

constexpr std::size_t kNsub  = 2;
constexpr std::size_t kNchan = 4;
constexpr std::size_t kNbin  = 64;

/// Build an archive with a Gaussian pulse whose amplitude varies across
/// sub-integrations and channels, plus a channel-dependent baseline and a
/// small deterministic noise for baseline variance.
phasar::Archive make_archive() {
    phasar::Archive arch(kNsub, 1, kNchan, kNbin);
    arch.state.pol_state = phasar::PolState::Intensity;
    for (std::size_t isub = 0; isub < kNsub; ++isub) {
        for (std::size_t ichan = 0; ichan < kNchan; ++ichan) {
            arch.weight(isub, ichan) = 1.0f;
            arch.freq_mhz(isub, ichan) = 1400.0 - 100.0 * ichan;
            const double baseline = 5.0 + 0.5 * ichan;
            // Pulse amplitude varies strongly across channels so that the
            // spectral slope is clearly measurable.
            const double amplitude = 10.0 + 2.0 * isub + 20.0 * ichan;
            float* profile = arch.profile_ptr(isub, 0, ichan);
            for (std::size_t ibin = 0; ibin < kNbin; ++ibin) {
                const double x = static_cast<double>(ibin) - 30.0;
                const double pulse =
                    amplitude * std::exp(-0.5 * (x / 3.0) * (x / 3.0));
                // Small deterministic noise to give the off-pulse window a
                // measurable RMS without drowning the signal slope.
                const double noise =
                    0.03 * std::sin(0.7 * static_cast<double>(ibin) +
                                    2.0 * static_cast<double>(ichan));
                profile[ibin] =
                    static_cast<float>(baseline + pulse + noise);
            }
        }
    }
    return arch;
}

/// Expected per-channel flux: average over subints of the pulse excess sum
/// (profile - baseline mean). The noise pattern cancels out on average.
double expected_flux(std::size_t ichan, std::size_t isub_start,
                     std::size_t isub_count) {
    // The pulse amplitude for a single subint: 10 + 2*isub + 20*ichan.
    // Compute the sum of the Gaussian shape: Σ exp(-0.5*(i-30)²/9) over i.
    double shape_sum = 0.0;
    for (std::size_t ibin = 0; ibin < kNbin; ++ibin) {
        const double x = static_cast<double>(ibin) - 30.0;
        shape_sum += std::exp(-0.5 * (x / 3.0) * (x / 3.0));
    }
    double total_flux = 0.0;
    for (std::size_t isub = isub_start; isub < isub_start + isub_count; ++isub) {
        const double amplitude = 10.0 + 2.0 * isub + 20.0 * ichan;
        total_flux += amplitude * shape_sum;
    }
    return total_flux / static_cast<double>(isub_count);
}

} // namespace

TEST_CASE("total_flux_spectrum measures per-channel total flux",
          "[ops][psrsp]") {
    const phasar::Archive arch = make_archive();
    const auto fluxes = phasar::ops::total_flux_spectrum(arch, 0.15);
    REQUIRE(fluxes.size() == kNchan);

    for (std::size_t ichan = 0; ichan < kNchan; ++ichan) {
        INFO("ichan=" << ichan);
        CHECK(fluxes[ichan].frequency_mhz ==
              Catch::Approx(1400.0 - 100.0 * ichan).margin(1e-6));
        // Flux is the weighted average over both subints.
        const double expected_flux_value =
            expected_flux(ichan, 0, kNsub);
        CHECK(fluxes[ichan].flux ==
              Catch::Approx(expected_flux_value).margin(1.0));
        // Flux error: sqrt(nbin) * (weighted-average baseline RMS).
        // The noise pattern gives a small but positive RMS.
        CHECK(fluxes[ichan].flux_error > 0.0);
        CHECK(fluxes[ichan].flux_error < 10.0);
    }

    // Unequal sub-integration weights are correctly averaged.
    phasar::Archive weighted = make_archive();
    weighted.weight(0, 0) = 2.0f;
    weighted.weight(1, 0) = 1.0f;
    const auto weighted_fluxes =
        phasar::ops::total_flux_spectrum(weighted, 0.15);
    const double expected_weighted = (2.0 * expected_flux(0, 0, 1) +
                                      1.0 * expected_flux(0, 1, 1)) /
                                     3.0;
    CHECK(weighted_fluxes[0].flux ==
          Catch::Approx(expected_weighted).margin(1.0));
}

TEST_CASE("bin_flux_spectrum measures spectral slope per phase bin",
          "[ops][psrsp]") {
    const phasar::Archive arch = make_archive();
    const auto slopes = phasar::ops::bin_flux_spectrum(arch, 0.15);
    REQUIRE(slopes.size() == kNbin);

    for (std::size_t ibin = 0; ibin < kNbin; ++ibin) {
        INFO("ibin=" << ibin);
        const auto& bin = slopes[ibin];
        CHECK(bin.phase ==
              Catch::Approx((static_cast<double>(ibin) + 0.5) / kNbin)
                  .margin(1e-12));
        // The Gaussian pulse lies roughly in bins 21..39.
        const bool in_pulse = (ibin >= 27 && ibin <= 33);
        if (in_pulse) {
            // Pulse amplitude increases with channel index while frequency
            // decreases (1400 - 100·ichan), so the fitted slope is negative.
            CHECK(bin.slope < -0.05);
            CHECK(std::isfinite(bin.slope));
            CHECK(bin.slope_error > 0.0);
            CHECK(bin.slope_error < 1.0);
        } else {
            // Off-pulse: the baseline has been subtracted, so the corrected
            // amplitude is close to zero → slope near zero.
            CHECK(std::fabs(bin.slope) < 0.15);
        }
    }

    // When no channel has a measurable noise variance the fit weights
    // are zero and all slopes default to zero.
    phasar::Archive clean(1, 1, 1, kNbin);
    clean.state.pol_state = phasar::PolState::Intensity;
    clean.weight(0, 0) = 1.0f;
    clean.freq_mhz(0, 0) = 1400.0f;
    for (std::size_t i = 0; i < kNbin; ++i) {
        clean.profile_ptr(0, 0, 0)[i] = 5.0f + static_cast<float>(i % 3);
    }
    const auto no_noise = phasar::ops::bin_flux_spectrum(clean, 0.15);
    REQUIRE(no_noise.size() == kNbin);
    for (const auto& bin : no_noise) {
        CHECK(bin.slope == Catch::Approx(0.0).margin(1e-12));
        CHECK(bin.slope_error == Catch::Approx(0.0).margin(1e-12));
    }
}