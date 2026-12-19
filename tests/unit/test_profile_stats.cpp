// Unit tests for profile width/statistics measurements and the integrated
// archive profile (psrstat equivalents).

#include <cmath>
#include <random>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "phasar/core/archive.hpp"
#include "phasar/core/error.hpp"
#include "phasar/ops/profile_stats.hpp"

namespace {

constexpr std::size_t kNbin = 256;
constexpr double      kTwoPi = 6.283185307179586476925286766559;

/// baseline + Gaussian pulse amplitude 100, sigma 4 bins, centred on bin 80.
std::vector<float> make_pulse_profile(std::size_t nbin = kNbin, double baseline = 5.0) {
    std::vector<float> profile(nbin, 0.0f);
    for (std::size_t i = 0; i < nbin; ++i) {
        const double x = static_cast<double>(i) - 80.0;
        profile[i] = static_cast<float>(baseline + 100.0 * std::exp(-0.5 * (x / 4.0) * (x / 4.0)));
    }
    return profile;
}

} // namespace

TEST_CASE("measure_widths measures Gaussian widths and equivalent width",
          "[ops][psrstat]") {
    const std::vector<float> profile = make_pulse_profile();
    const auto widths = phasar::ops::measure_widths(profile.data(), kNbin, 0.15);

    const double sigma = 4.0;
    const double w50_expected = 2.0 * std::sqrt(2.0 * std::log(2.0)) * sigma / kNbin;
    const double w10_expected = 2.0 * std::sqrt(2.0 * std::log(10.0)) * sigma / kNbin;
    CHECK(widths.w50_phase == Catch::Approx(w50_expected).margin(5e-4));
    CHECK(widths.w10_phase == Catch::Approx(w10_expected).margin(5e-4));
    CHECK(widths.w10_phase > widths.w50_phase);

    // Equivalent width = excess integral / peak / nbin.
    double excess_integral = 0.0;
    for (float value : profile) {
        excess_integral += static_cast<double>(value) - 5.0;
    }
    CHECK(widths.excess_integral == Catch::Approx(excess_integral).margin(0.05));
    CHECK(widths.equivalent_width_phase ==
          Catch::Approx(excess_integral / 100.0 / kNbin).margin(5e-4));
    CHECK(widths.peak_excess == Catch::Approx(100.0).margin(1e-3));
    CHECK(widths.peak_phase ==
          Catch::Approx((80.0 + 0.5) / static_cast<double>(kNbin)).margin(1e-12));

    // A secondary peak below 10% of the main peak does not change the widths.
    std::vector<float> two_peaks = profile;
    for (std::size_t i = 0; i < kNbin; ++i) {
        const double x = static_cast<double>(i) - 150.0;
        two_peaks[i] += static_cast<float>(3.0 * std::exp(-0.5 * (x / 3.0) * (x / 3.0)));
    }
    const auto two_widths = phasar::ops::measure_widths(two_peaks.data(), kNbin, 0.15);
    CHECK(two_widths.w50_phase == Catch::Approx(widths.w50_phase).margin(2e-4));
    CHECK(two_widths.w10_phase == Catch::Approx(widths.w10_phase).margin(2e-4));
    CHECK(two_widths.peak_phase ==
          Catch::Approx(widths.peak_phase).margin(1e-12));

    // Changing the main peak amplitude (at the other location) is tracked.
    std::vector<float> moved = profile;
    std::rotate(moved.begin(), moved.begin() + 32, moved.end());
    const auto moved_widths = phasar::ops::measure_widths(moved.data(), kNbin, 0.15);
    CHECK(moved_widths.w50_phase == Catch::Approx(widths.w50_phase).margin(2e-4));
    CHECK(moved_widths.peak_phase ==
          Catch::Approx((48.0 + 0.5) / static_cast<double>(kNbin)).margin(1e-12));
}

TEST_CASE("measure_widths handles constant profiles without NaNs", "[ops][psrstat]") {
    std::vector<float> constant(kNbin, 7.0f);
    const auto widths = phasar::ops::measure_widths(constant.data(), kNbin, 0.15);
    CHECK(widths.peak_excess == Catch::Approx(0.0).margin(1e-12));
    CHECK(widths.w50_phase == Catch::Approx(0.0).margin(1e-12));
    CHECK(widths.w10_phase == Catch::Approx(0.0).margin(1e-12));
    CHECK(widths.equivalent_width_phase == Catch::Approx(0.0).margin(1e-12));
    CHECK(std::isfinite(widths.peak_phase));

    const auto summary = phasar::ops::summarize_profile(constant.data(), kNbin, 0.15);
    CHECK(summary.peak == Catch::Approx(7.0).margin(1e-6));
    CHECK(summary.mean == Catch::Approx(7.0).margin(1e-6));
    CHECK(summary.offpulse_rms == Catch::Approx(0.0).margin(1e-6));
    CHECK(summary.snr == Catch::Approx(0.0).margin(1e-12));
    CHECK(phasar::ops::measure_widths(nullptr, kNbin).w50_phase == 0.0);
}

TEST_CASE("summarize_profile reports noise-based S/N", "[ops][psrstat]") {
    const std::vector<float> profile = make_pulse_profile();
    std::mt19937 rng(42);
    std::normal_distribution<double> noise(0.0, 1.0);
    std::vector<float> noisy(kNbin);
    std::vector<float> noise_values(kNbin);
    for (std::size_t i = 0; i < kNbin; ++i) {
        noise_values[i] = static_cast<float>(noise(rng));
        noisy[i] = profile[i] + noise_values[i];
    }
    const auto summary = phasar::ops::summarize_profile(noisy.data(), kNbin, 0.15);
    CHECK(summary.snr > 10.0);
    CHECK(std::isfinite(summary.snr));
    CHECK(summary.offpulse_rms > 0.5);
    CHECK(summary.offpulse_rms < 1.5);
    CHECK(summary.peak > 100.0);
    CHECK(summary.excess_integral > 900.0);
    CHECK(summary.widths.w50_phase ==
          Catch::Approx(2.0 * std::sqrt(2.0 * std::log(2.0)) * 4.0 / kNbin).margin(2e-3));

    // Doubling the pulse amplitude (same noise) roughly doubles the S/N.
    std::vector<float> brighter(kNbin);
    for (std::size_t i = 0; i < kNbin; ++i) {
        brighter[i] = 5.0f + 2.0f * (profile[i] - 5.0f) + noise_values[i];
    }
    const auto bright_summary =
        phasar::ops::summarize_profile(brighter.data(), kNbin, 0.15);
    CHECK(bright_summary.snr > 1.8 * summary.snr);
    CHECK(bright_summary.snr < 2.2 * summary.snr);
}

TEST_CASE("summarize_archive integrates weighted profiles across channels",
          "[ops][psrstat]") {
    constexpr std::size_t kNsub = 2;
    constexpr std::size_t kNpol = 2;
    constexpr std::size_t kNchan = 3;
    constexpr std::size_t kN = 128;
    phasar::Archive arch(kNsub, kNpol, kNchan, kN);
    arch.state.pol_state = phasar::PolState::Stokes;
    arch.meta.source_name = "J0000+0000";

    std::vector<float> expected_integrated(kN, 0.0f);
    std::size_t used = 0;
    for (std::size_t isub = 0; isub < kNsub; ++isub) {
        for (std::size_t ichan = 0; ichan < kNchan; ++ichan) {
            const float weight = (isub == 1 && ichan == 1) ? 0.0f
                                 : ((isub == 0 && ichan == 2) ? 2.0f : 1.0f);
            arch.weight(isub, ichan) = weight;
            const double amplitude = 20.0 + 5.0 * static_cast<double>(isub) +
                                     2.0 * static_cast<double>(ichan);
            for (std::size_t ibin = 0; ibin < kN; ++ibin) {
                const double x = static_cast<double>(ibin) - 40.0;
                const float value =
                    static_cast<float>(3.0 + amplitude * std::exp(-0.5 * (x / 3.0) * (x / 3.0)));
                arch.profile_ptr(isub, 0, ichan)[ibin] = value;
                if (weight > 0.0f) {
                    expected_integrated[ibin] += weight * value;
                }
            }
            if (weight > 0.0f) {
                ++used;
            }
            // Other polarizations hold unrelated data.
            for (std::size_t ibin = 0; ibin < kN; ++ibin) {
                arch.profile_ptr(isub, 1, ichan)[ibin] = 999.0f;
            }
        }
    }

    const std::vector<float> integrated = phasar::ops::integrated_profile(arch);
    for (std::size_t ibin = 0; ibin < kN; ++ibin) {
        CHECK(integrated[ibin] == Catch::Approx(expected_integrated[ibin]).margin(1e-3f));
    }

    const auto summary = phasar::ops::summarize_archive(arch, 0.15);
    CHECK(summary.nsub == kNsub);
    CHECK(summary.npol == kNpol);
    CHECK(summary.nchan == kNchan);
    CHECK(summary.nbin == kN);
    CHECK(summary.profiles_used == used);

    const auto expected =
        phasar::ops::summarize_profile(expected_integrated.data(), kN, 0.15);
    CHECK(summary.integrated.peak == Catch::Approx(expected.peak).margin(1e-4));
    CHECK(summary.integrated.peak_phase ==
          Catch::Approx(expected.peak_phase).margin(1e-9));
    CHECK(summary.integrated.mean == Catch::Approx(expected.mean).margin(1e-4));
    CHECK(summary.integrated.rms == Catch::Approx(expected.rms).margin(1e-4));
    CHECK(summary.integrated.offpulse_mean ==
          Catch::Approx(expected.offpulse_mean).margin(1e-4));
    CHECK(summary.integrated.offpulse_rms ==
          Catch::Approx(expected.offpulse_rms).margin(1e-4));
    CHECK(summary.integrated.snr == Catch::Approx(expected.snr).margin(1e-4));
    CHECK(summary.integrated.excess_integral ==
          Catch::Approx(expected.excess_integral).margin(1e-3));
    CHECK(summary.integrated.widths.w50_phase ==
          Catch::Approx(expected.widths.w50_phase).margin(1e-5));
    CHECK(summary.integrated.widths.w10_phase ==
          Catch::Approx(expected.widths.w10_phase).margin(1e-5));
    CHECK(summary.integrated.widths.equivalent_width_phase ==
          Catch::Approx(expected.widths.equivalent_width_phase).margin(1e-5));
}