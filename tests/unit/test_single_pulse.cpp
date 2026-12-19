// Unit tests for single-pulse measurements, giant-pulse detection,
// flux histograms and pulse-stack PCA (spa / psrpca equivalents).

#include <algorithm>
#include <cmath>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "phasar/core/archive.hpp"
#include "phasar/core/error.hpp"
#include "phasar/ops/single_pulse.hpp"

namespace {

constexpr std::size_t kNbin = 64;
constexpr double      kTwoPi = 6.283185307179586476925286766559;

/// Gaussian pulse amplitude A centred on phase 0.3 (sigma 2 bins).
double pulse_shape(std::size_t ibin) {
    const double centre_bin = 0.3 * static_cast<double>(kNbin);
    const double offset = static_cast<double>(ibin) - centre_bin;
    return 20.0 * std::exp(-0.5 * (offset / 2.0) * (offset / 2.0));
}

} // namespace

TEST_CASE("measure_single_pulses measures total, peak and phase-window fluxes",
          "[ops][single-pulse]") {
    constexpr std::size_t kNsub = 6;
    constexpr std::size_t kNchan = 2;
    phasar::Archive arch(kNsub, 1, kNchan, kNbin);
    arch.state.pol_state = phasar::PolState::Intensity;

    // Channel baselines 2 and 3 (mean 2.5 for equal weights); pulse amplitude
    // increases with the sub-integration index; sub-integration 4 has no
    // valid channel.
    for (std::size_t isub = 0; isub < kNsub; ++isub) {
        const double scale = static_cast<double>(isub + 1);
        for (std::size_t ichan = 0; ichan < kNchan; ++ichan) {
            arch.weight(isub, ichan) = (isub == 4) ? 0.0f : 1.0f;
            const double baseline = 2.0 + static_cast<double>(ichan);
            float* profile = arch.profile_ptr(isub, 0, ichan);
            for (std::size_t ibin = 0; ibin < kNbin; ++ibin) {
                profile[ibin] = static_cast<float>(baseline + scale * pulse_shape(ibin));
            }
        }
    }

    // Expected combined profile (equal channel weights): baseline 2.5 +
    // scale * pulse_shape.
    auto combined_expected_sum = [&](double scale) {
        double sum = 0.0;
        for (std::size_t ibin = 0; ibin < kNbin; ++ibin) {
            sum += scale * pulse_shape(ibin);
        }
        return sum;
    };

    // Total flux method.
    phasar::ops::SinglePulseOptions total;
    total.method = phasar::ops::PulseFluxMethod::Total;
    const auto total_pulses = phasar::ops::measure_single_pulses(arch, total);
    REQUIRE(total_pulses.size() == kNsub - 1); // subint 4 skipped
    REQUIRE(total_pulses[4].subint == 5);      // index skips the invalid subint
    for (std::size_t i = 0; i < total_pulses.size(); ++i) {
        const double scale = static_cast<double>(total_pulses[i].subint + 1);
        CHECK(total_pulses[i].flux ==
              Catch::Approx(combined_expected_sum(scale)).margin(1e-3));
        // The peak sits near phase 0.3.
        CHECK(std::fabs(total_pulses[i].phase - 0.3) < 0.05);
    }

    // Peak amplitude and phase.
    phasar::ops::SinglePulseOptions peak;
    peak.method = phasar::ops::PulseFluxMethod::Peak;
    const auto peak_pulses = phasar::ops::measure_single_pulses(arch, peak);
    REQUIRE(peak_pulses.size() == kNsub - 1);
    CHECK(peak_pulses[0].flux == Catch::Approx(pulse_shape(19)).margin(1e-3));
    CHECK(peak_pulses[0].phase ==
          Catch::Approx((static_cast<double>(19) + 0.5) / static_cast<double>(kNbin)));

    // Fixed-phase window: sum of the profile inside a 12-bin window around
    // phase 0.3.
    phasar::ops::SinglePulseOptions fixed;
    fixed.method = phasar::ops::PulseFluxMethod::FixedPhase;
    fixed.phase_centre = 0.3;
    fixed.window_turns = 12.0 / static_cast<double>(kNbin);
    double expected_window = 0.0;
    for (std::size_t ibin = 0; ibin < kNbin; ++ibin) {
        const double bin_phase =
            (static_cast<double>(ibin) + 0.5) / static_cast<double>(kNbin);
        double difference = bin_phase - fixed.phase_centre;
        difference -= std::round(difference);
        if (std::fabs(difference) <= 0.5 * fixed.window_turns) {
            expected_window += pulse_shape(ibin); // scale 1 for subint 0
        }
    }
    const auto fixed_pulses = phasar::ops::measure_single_pulses(arch, fixed);
    REQUIRE(fixed_pulses.size() == kNsub - 1);
    CHECK(fixed_pulses[0].flux == Catch::Approx(expected_window).margin(1e-3));
    CHECK(fixed_pulses[0].phase == Catch::Approx(0.3).margin(1e-12));

    // FixedPhase requires a positive window.
    phasar::ops::SinglePulseOptions bad = fixed;
    bad.window_turns = 0.0;
    CHECK_THROWS_AS(phasar::ops::measure_single_pulses(arch, bad), phasar::Error);

    // Unequal channel weights combine into a weighted mean.
    phasar::Archive weighted(1, 1, 2, kNbin);
    weighted.state.pol_state = phasar::PolState::Intensity;
    weighted.weight(0, 0) = 1.0f;
    weighted.weight(0, 1) = 3.0f;
    std::fill_n(weighted.profile_ptr(0, 0, 0), kNbin, 0.0f);
    std::fill_n(weighted.profile_ptr(0, 0, 1), kNbin, 4.0f);
    const auto weighted_pulses = phasar::ops::measure_single_pulses(weighted, total);
    REQUIRE(weighted_pulses.size() == 1);
    // Weighted mean = (1*0 + 3*4) / 4 = 3; baseline subtraction leaves zero.
    CHECK(std::fabs(weighted_pulses[0].flux) < 1e-5);
}

TEST_CASE("find_giant_pulses normalises and thresholds fluxes", "[ops][single-pulse]") {
    std::vector<phasar::ops::SinglePulseMeasurement> pulses;
    const double fluxes[] = {1, 1, 1, 1, 1, 10, 1, 1, 1, 1};
    for (std::size_t i = 0; i < 10; ++i) {
        phasar::ops::SinglePulseMeasurement pulse;
        pulse.subint = i;
        pulse.flux = fluxes[i];
        pulses.push_back(pulse);
    }

    // Mean flux is (9 + 10) / 10 = 1.9; the 10-flux pulse normalises to
    // 5.26 > 5 and is a giant.
    const auto result = phasar::ops::find_giant_pulses(pulses, 5.0, 0.0, 0.0);
    CHECK(result.mean_flux == Catch::Approx(1.9).margin(1e-12));
    REQUIRE(result.giant_indices.size() == 1);
    CHECK(result.giant_indices[0] == 5);
    CHECK(result.normalised_flux[5] == Catch::Approx(10.0 / 1.9).margin(1e-12));
    CHECK(result.threshold > 1.0);
    CHECK(result.threshold < 5.0);

    // Explicit normalisation and offset: flux / 2 + 0.5.
    const auto custom = phasar::ops::find_giant_pulses(pulses, 5.0, 2.0, 0.5);
    CHECK(custom.normalised_flux[0] == Catch::Approx(1.0).margin(1e-12));
    CHECK(custom.normalised_flux[5] == Catch::Approx(5.5).margin(1e-12));
    REQUIRE(custom.giant_indices.size() == 1);
    CHECK(custom.giant_indices[0] == 5);

    // No pulses.
    const auto empty =
        phasar::ops::find_giant_pulses({}, 5.0, 0.0, 0.0);
    CHECK(empty.giant_indices.empty());
    CHECK(empty.normalised_flux.empty());
}

TEST_CASE("pulse_flux_histogram bins probabilities and supports log scale",
          "[ops][single-pulse]") {
    const std::vector<double> values = {1, 1, 1, 1, 2, 2, 3, 4};
    const auto bins = phasar::ops::pulse_flux_histogram(values, 3);
    REQUIRE(bins.size() == 3);
    // Range 1..4, width 1: [1,2) has 4, [2,3) has 2, [3,4] has 2.
    CHECK(bins[0].centre == Catch::Approx(1.5));
    CHECK(bins[1].centre == Catch::Approx(2.5));
    CHECK(bins[2].centre == Catch::Approx(3.5));
    CHECK(bins[0].probability == Catch::Approx(0.5));
    CHECK(bins[1].probability == Catch::Approx(0.25));
    CHECK(bins[2].probability == Catch::Approx(0.25));
    CHECK(bins[0].error == Catch::Approx(std::sqrt(4.0) / 8.0));
    CHECK(bins[2].error == Catch::Approx(std::sqrt(2.0) / 8.0));

    // Log scale histogram of the positive values.
    const auto log_bins = phasar::ops::pulse_flux_histogram(values, 4, 0.0, 0.0, true);
    CHECK(!log_bins.empty());
    double total_probability = 0.0;
    for (const auto& bin : log_bins) {
        total_probability += bin.probability;
        CHECK(bin.centre >= std::log(1.0) - 1e-9);
        CHECK(bin.centre <= std::log(4.0) + 1e-9);
    }
    CHECK(total_probability == Catch::Approx(1.0).margin(1e-12));

    // Identical values widen the range instead of dividing by zero.
    const auto constant =
        phasar::ops::pulse_flux_histogram({2, 2, 2, 2}, 4);
    REQUIRE(!constant.empty());
    double sum = 0.0;
    for (const auto& bin : constant) {
        sum += bin.probability;
    }
    CHECK(sum == Catch::Approx(1.0).margin(1e-12));

    CHECK(phasar::ops::pulse_flux_histogram({}, 10).empty());
    CHECK(phasar::ops::pulse_flux_histogram({-1, -2}, 4, 0.0, 0.0, true).empty());
}

TEST_CASE("profile_pca recovers injected orthogonal eigenmodes", "[ops][single-pulse]") {
    constexpr std::size_t kNsub = 10;
    phasar::Archive arch(kNsub, 1, 1, kNbin);
    arch.state.pol_state = phasar::PolState::Intensity;
    for (std::size_t isub = 0; isub < kNsub; ++isub) {
        arch.weight(isub, 0) = 1.0f;
    }

    // Mean profile and two orthogonal unit-norm modes.
    std::vector<double> mean(kNbin);
    std::vector<double> mode1(kNbin);
    std::vector<double> mode2(kNbin);
    const double norm1 = std::sqrt(static_cast<double>(kNbin) / 2.0);
    for (std::size_t ibin = 0; ibin < kNbin; ++ibin) {
        const double x = static_cast<double>(ibin) - 30.0;
        mean[ibin] = 50.0 * std::exp(-0.5 * (x / 4.0) * (x / 4.0));
        const double phase = static_cast<double>(ibin) / static_cast<double>(kNbin);
        mode1[ibin] = std::cos(kTwoPi * phase) / norm1;
        mode2[ibin] = std::sin(kTwoPi * 2.0 * phase) / norm1;
    }
    // Zero-mean and uncorrelated coefficients (a_i = 4.5 - i, b_i is quadratic
// with mean zero and zero covariance with a) so that the eigenprofiles are
// exactly mode1 and mode2 with variances mean(a^2) and mean(b^2).
    const double a_coefficients[kNsub] = {4.5, 3.5, 2.5, 1.5, 0.5,
                                          -0.5, -1.5, -2.5, -3.5, -4.5};
    const double b_coefficients[kNsub] = {2.4, 0.8, -0.4, -1.2, -1.6,
                                          -1.6, -1.2, -0.4, 0.8, 2.4};

    double expected_var1 = 0.0;
    double expected_var2 = 0.0;
    for (std::size_t isub = 0; isub < kNsub; ++isub) {
        expected_var1 += a_coefficients[isub] * a_coefficients[isub];
        expected_var2 += b_coefficients[isub] * b_coefficients[isub];
        float* profile = arch.profile_ptr(isub, 0, 0);
        for (std::size_t ibin = 0; ibin < kNbin; ++ibin) {
            profile[ibin] = static_cast<float>(mean[ibin] +
                                               a_coefficients[isub] * mode1[ibin] +
                                               b_coefficients[isub] * mode2[ibin]);
        }
    }
    expected_var1 /= static_cast<double>(kNsub);
    expected_var2 /= static_cast<double>(kNsub);

    phasar::ops::PcaOptions options;
    options.components = 2;
    options.max_iterations = 500;
    options.tolerance = 1e-12;
    const auto pca = phasar::ops::profile_pca(arch, options);

    REQUIRE(pca.eigenvalues.size() == 2);
    REQUIRE(pca.eigenprofiles.size() == 2);
    CHECK(pca.eigenvalues[0] == Catch::Approx(expected_var1).margin(1e-5));
    CHECK(pca.eigenvalues[1] == Catch::Approx(expected_var2).margin(1e-5));
    CHECK(pca.total_variance ==
          Catch::Approx(expected_var1 + expected_var2).margin(1e-5));

    // Eigenprofiles are unit norm and mutually orthogonal.
    for (std::size_t c = 0; c < 2; ++c) {
        double norm = 0.0;
        for (double value : pca.eigenprofiles[c]) {
            norm += value * value;
        }
        CHECK(std::sqrt(norm) == Catch::Approx(1.0).margin(1e-9));
    }
    double dot = 0.0;
    for (std::size_t ibin = 0; ibin < kNbin; ++ibin) {
        dot += pca.eigenprofiles[0][ibin] * pca.eigenprofiles[1][ibin];
    }
    CHECK(dot == Catch::Approx(0.0).margin(1e-8));

    // The dominant eigenprofile is the injected first mode (up to sign).
    double overlap1 = 0.0;
    for (std::size_t ibin = 0; ibin < kNbin; ++ibin) {
        overlap1 += pca.eigenprofiles[0][ibin] * mode1[ibin];
    }
    CHECK(std::fabs(overlap1) == Catch::Approx(1.0).margin(1e-6));

    // Mean profile and exact reconstruction from the two components.
    for (std::size_t ibin = 0; ibin < kNbin; ++ibin) {
        CHECK(pca.mean_profile[ibin] == Catch::Approx(mean[ibin]).margin(1e-4));
    }
    REQUIRE(pca.coefficients.size() == kNsub);
    for (std::size_t isub = 0; isub < kNsub; ++isub) {
        for (std::size_t ibin = 0; ibin < kNbin; ++ibin) {
            double reconstructed = pca.mean_profile[ibin];
            for (std::size_t c = 0; c < 2; ++c) {
                reconstructed +=
                    pca.coefficients[isub][c] * pca.eigenprofiles[c][ibin];
            }
            const double original = static_cast<double>(arch.profile_ptr(isub, 0, 0)[ibin]);
            CHECK(reconstructed == Catch::Approx(original).margin(1e-3));
        }
    }

    // More components than the stack dimension are clamped; a constant
    // stack has zero variance and stays finite.
    phasar::Archive constant(kNsub, 1, 1, kNbin);
    constant.state.pol_state = phasar::PolState::Intensity;
    for (std::size_t isub = 0; isub < kNsub; ++isub) {
        constant.weight(isub, 0) = 1.0f;
        for (std::size_t ibin = 0; ibin < kNbin; ++ibin) {
            constant.profile_ptr(isub, 0, 0)[ibin] = static_cast<float>(mean[ibin]);
        }
    }
    phasar::ops::PcaOptions zero_options;
    zero_options.components = 50; // clamped to min(nsub, nbin) = 10
    const auto zero_pca = phasar::ops::profile_pca(constant, zero_options);
    CHECK(zero_pca.eigenprofiles.size() == kNsub);
    CHECK(zero_pca.total_variance == Catch::Approx(0.0).margin(1e-6));
    for (double eigenvalue : zero_pca.eigenvalues) {
        CHECK(eigenvalue == Catch::Approx(0.0).margin(1e-9));
    }
    for (const auto& eigenprofile : zero_pca.eigenprofiles) {
        for (double value : eigenprofile) {
            CHECK(std::isfinite(value));
        }
    }

    phasar::ops::PcaOptions bad_options;
    bad_options.tolerance = 0.0;
    CHECK_THROWS_AS(phasar::ops::profile_pca(arch, bad_options), phasar::Error);
}