// Unit tests for adaptive Fourier-domain (sinc), Gaussian and boxcar profile
// smoothing (psrsmooth / ops::smooth).

#include <algorithm>
#include <cmath>
#include <numeric>
#include <random>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "phasar/core/archive.hpp"
#include "phasar/core/error.hpp"
#include "phasar/ops/smooth.hpp"

namespace {

constexpr std::size_t kNbin = 256;
constexpr double      kTwoPi = 6.283185307179586476925286766559;

/// Smooth Gaussian pulse (peak 100 at bin 64) used as the noise-free signal.
std::vector<float> make_signal(std::size_t nbin = kNbin) {
    std::vector<float> out(nbin, 0.0f);
    for (std::size_t i = 0; i < nbin; ++i) {
        const double x = static_cast<double>(i) - 64.0;
        out[i] = static_cast<float>(100.0 * std::exp(-0.5 * (x / 5.0) * (x / 5.0)));
    }
    return out;
}

/// Deterministic pseudo-random Gaussian noise.
std::vector<float> make_noise(std::size_t nbin, double sigma, unsigned seed) {
    std::mt19937 rng(seed);
    std::normal_distribution<double> dist(0.0, sigma);
    std::vector<float> out(nbin);
    for (float& value : out) {
        value = static_cast<float>(dist(rng));
    }
    return out;
}

double rms_difference(const std::vector<float>& a, const std::vector<float>& b) {
    double sum = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i) {
        const double d = static_cast<double>(a[i]) - static_cast<double>(b[i]);
        sum += d * d;
    }
    return std::sqrt(sum / static_cast<double>(a.size()));
}

} // namespace

TEST_CASE("Adaptive sinc smoothing removes noise and preserves flux", "[ops][smooth]") {
    const std::vector<float> signal = make_signal();
    const std::vector<float> noise  = make_noise(kNbin, 8.0, 12345);
    std::vector<float> noisy(kNbin);
    for (std::size_t i = 0; i < kNbin; ++i) {
        noisy[i] = signal[i] + noise[i];
    }

    std::vector<float> smoothed = noisy;
    const std::size_t cutoff = phasar::ops::smooth_profile_sinc(smoothed.data(), kNbin, 2);

    CHECK(cutoff >= 2);
    CHECK(cutoff < kNbin / 2);

    const double rms_before = rms_difference(noisy, signal);
    const double rms_after  = rms_difference(smoothed, signal);
    CHECK(rms_after < 0.5 * rms_before);

    // The DC harmonic is unchanged, so the profile sum (flux) is preserved.
    const double sum_before = std::accumulate(noisy.begin(), noisy.end(), 0.0);
    const double sum_after  = std::accumulate(smoothed.begin(), smoothed.end(), 0.0);
    CHECK(sum_after == Catch::Approx(sum_before).margin(1e-2));

    // Applying the returned cutoff again with the explicit brick-wall filter
    // reproduces the adaptive result.
    std::vector<float> explicit_filtered = noisy;
    phasar::ops::apply_sinc_filter(explicit_filtered.data(), kNbin, cutoff);
    CHECK(rms_difference(explicit_filtered, smoothed) < 1e-3);
}

TEST_CASE("apply_sinc_filter keeps low harmonics and drops high ones", "[ops][smooth]") {
    // A profile built from harmonics 1..3 is untouched by a cutoff of 3.
    std::vector<float> bandlimited(kNbin);
    for (std::size_t i = 0; i < kNbin; ++i) {
        double value = 1.0;
        for (int k = 1; k <= 3; ++k) {
            value += std::cos(kTwoPi * k * static_cast<double>(i) / static_cast<double>(kNbin));
        }
        bandlimited[i] = static_cast<float>(value);
    }

    std::vector<float> keep3 = bandlimited;
    phasar::ops::apply_sinc_filter(keep3.data(), kNbin, 3);
    for (std::size_t i = 0; i < kNbin; ++i) {
        CHECK(keep3[i] == Catch::Approx(bandlimited[i]).margin(1e-3f));
    }

    // A cutoff of 2 removes the third harmonic.
    std::vector<float> keep2 = bandlimited;
    phasar::ops::apply_sinc_filter(keep2.data(), kNbin, 2);
    double max_change = 0.0;
    for (std::size_t i = 0; i < kNbin; ++i) {
        max_change = std::max(max_change,
                              std::fabs(static_cast<double>(keep2[i]) - bandlimited[i]));
    }
    CHECK(max_change > 0.5);
}

TEST_CASE("Gaussian smoothing convolves with a periodic Gaussian kernel", "[ops][smooth]") {
    std::vector<float> impulse(kNbin, 0.0f);
    impulse[0] = 1.0f;
    const double sigma = 5.0;
    phasar::ops::smooth_profile_gaussian(impulse.data(), kNbin, sigma);

    const double sum = std::accumulate(impulse.begin(), impulse.end(), 0.0);
    CHECK(sum == Catch::Approx(1.0).margin(1e-4));

    // Peak amplitude of a normalized Gaussian.
    CHECK(impulse[0] ==
          Catch::Approx(1.0 / (std::sqrt(kTwoPi) * sigma)).margin(1e-3));

    // Second moment around the impulse gives sigma^2.
    double variance = 0.0;
    for (std::size_t i = 0; i < kNbin; ++i) {
        const double offset =
            (i <= kNbin / 2) ? static_cast<double>(i)
                             : static_cast<double>(i) - static_cast<double>(kNbin);
        variance += offset * offset * static_cast<double>(impulse[i]);
    }
    CHECK(variance == Catch::Approx(sigma * sigma).margin(0.5));

    // sigma = 0 is a no-op; negative sigma is rejected.
    std::vector<float> original = make_signal();
    std::vector<float> unchanged = original;
    phasar::ops::smooth_profile_gaussian(unchanged.data(), kNbin, 0.0);
    for (std::size_t i = 0; i < kNbin; ++i) {
        CHECK(unchanged[i] == original[i]);
    }
    CHECK_THROWS(phasar::ops::smooth_profile_gaussian(unchanged.data(), kNbin, -1.0));
}

TEST_CASE("Boxcar smoothing computes the circular moving average", "[ops][smooth]") {
    std::vector<float> impulse(kNbin, 0.0f);
    impulse[0] = 1.0f;
    phasar::ops::smooth_profile_boxcar(impulse.data(), kNbin, 5);

    const std::size_t expected_bins[] = {kNbin - 2, kNbin - 1, 0, 1, 2};
    for (std::size_t i = 0; i < kNbin; ++i) {
        const bool in_window =
            std::find(std::begin(expected_bins), std::end(expected_bins), i) !=
            std::end(expected_bins);
        CHECK(impulse[i] == Catch::Approx(in_window ? 0.2f : 0.0f).margin(1e-6f));
    }
    const double sum = std::accumulate(impulse.begin(), impulse.end(), 0.0);
    CHECK(sum == Catch::Approx(1.0).margin(1e-5));

    // Width 1 is a no-op.
    std::vector<float> original = make_signal();
    std::vector<float> unchanged = original;
    phasar::ops::smooth_profile_boxcar(unchanged.data(), kNbin, 1);
    for (std::size_t i = 0; i < kNbin; ++i) {
        CHECK(unchanged[i] == original[i]);
    }
}

TEST_CASE("smooth_archive applies a shared filter to all polarizations", "[ops][smooth]") {
    constexpr std::size_t kNsub = 2;
    constexpr std::size_t kNpol = 2;
    constexpr std::size_t kNchan = 3;
    phasar::Archive arch(kNsub, kNpol, kNchan, kNbin);
    arch.state.pol_state = phasar::PolState::Stokes;

    const std::vector<float> signal = make_signal();
    for (std::size_t isub = 0; isub < kNsub; ++isub) {
        for (std::size_t ichan = 0; ichan < kNchan; ++ichan) {
            arch.weight(isub, ichan) = (isub == 1 && ichan == 1) ? 0.0f : 1.0f;
            const std::vector<float> noise =
                make_noise(kNbin, 8.0, static_cast<unsigned>(100 + isub * 10 + ichan));
            float* pol0 = arch.profile_ptr(isub, 0, ichan);
            float* pol1 = arch.profile_ptr(isub, 1, ichan);
            for (std::size_t i = 0; i < kNbin; ++i) {
                pol0[i] = signal[i] + noise[i];
                // Keep pol 1 an exact copy (half scale) of pol 0 so that the
                // shared filter can be verified directly.
                pol1[i] = 0.5f * pol0[i];
            }
        }
    }
    const std::vector<float> zero_weight_before(arch.profile_ptr(1, 0, 1),
                                                arch.profile_ptr(1, 0, 1) + kNbin);
    const std::size_t history_before = arch.history.size();

    phasar::ops::SmoothOptions options;
    options.method = phasar::ops::SmoothMethod::Sinc;
    phasar::ops::smooth_archive(arch, options);

    CHECK(arch.history.size() == history_before + 1);
    CHECK(arch.history.back().command == "smooth");

    // Zero-weight channel is untouched.
    for (std::size_t i = 0; i < kNbin; ++i) {
        CHECK(arch.profile_ptr(1, 0, 1)[i] == zero_weight_before[i]);
    }

    // Same brick-wall filter on both polarizations preserves the 0.5 ratio.
    for (std::size_t isub = 0; isub < kNsub; ++isub) {
        for (std::size_t ichan = 0; ichan < kNchan; ++ichan) {
            if (arch.weight(isub, ichan) <= 0.0f) {
                continue;
            }
            const float* pol0 = arch.profile_ptr(isub, 0, ichan);
            const float* pol1 = arch.profile_ptr(isub, 1, ichan);
            for (std::size_t i = 0; i < kNbin; ++i) {
                CHECK(pol1[i] == Catch::Approx(0.5f * pol0[i]).margin(1e-3f));
            }
        }
    }

    // Noise is strongly reduced on the non-zero-weight cell.
    const std::vector<float> smoothed(arch.profile_ptr(0, 0, 0),
                                      arch.profile_ptr(0, 0, 0) + kNbin);
    CHECK(rms_difference(smoothed, signal) < 5.0);
}

TEST_CASE("smooth_archive normalization and Gaussian/boxcar methods", "[ops][smooth]") {
    // Normalization: sum of squares about the DC level equals one.
    {
        phasar::Archive arch(1, 2, 1, kNbin);
        arch.state.pol_state = phasar::PolState::Stokes;
        arch.weight(0, 0) = 1.0f;
        const std::vector<float> signal = make_signal();
        const std::vector<float> noise  = make_noise(kNbin, 8.0, 7);
        for (std::size_t i = 0; i < kNbin; ++i) {
            arch.profile_ptr(0, 0, 0)[i] = signal[i] + noise[i];
            arch.profile_ptr(0, 1, 0)[i] = 0.25f * (signal[i] + noise[i]);
        }
        phasar::ops::SmoothOptions options;
        options.normalize = true;
        phasar::ops::smooth_archive(arch, options);

        const float* pol0 = arch.profile_ptr(0, 0, 0);
        const float* pol1 = arch.profile_ptr(0, 1, 0);
        double sum = 0.0;
        for (std::size_t i = 0; i < kNbin; ++i) sum += pol0[i];
        const double dc = sum / static_cast<double>(kNbin);
        double sumsq = 0.0;
        for (std::size_t i = 0; i < kNbin; ++i) {
            const double d = static_cast<double>(pol0[i]) - dc;
            sumsq += d * d;
        }
        CHECK(sumsq == Catch::Approx(1.0).margin(1e-3));
        // Both polarizations are scaled by the same factor.
        for (std::size_t i = 0; i < kNbin; ++i) {
            CHECK(pol1[i] == Catch::Approx(0.25f * pol0[i]).margin(1e-4f));
        }
    }

    // Gaussian archive smoothing matches applying the kernel profile by profile.
    {
        phasar::Archive arch(1, 1, 1, kNbin);
        arch.state.pol_state = phasar::PolState::Intensity;
        arch.weight(0, 0) = 1.0f;
        const std::vector<float> signal = make_signal();
        const std::vector<float> noise  = make_noise(kNbin, 8.0, 11);
        std::vector<float> expected(kNbin);
        std::vector<float> noisy(kNbin);
        for (std::size_t i = 0; i < kNbin; ++i) {
            const float value = signal[i] + noise[i];
            noisy[i] = value;
            arch.profile_ptr(0, 0, 0)[i] = value;
            expected[i] = value;
        }
        phasar::ops::smooth_profile_gaussian(expected.data(), kNbin, 1.5);

        phasar::ops::SmoothOptions options;
        options.method = phasar::ops::SmoothMethod::Gaussian;
        options.gaussian_sigma_bins = 1.5;
        phasar::ops::smooth_archive(arch, options);

        const float* smoothed = arch.profile_ptr(0, 0, 0);
        for (std::size_t i = 0; i < kNbin; ++i) {
            CHECK(smoothed[i] == Catch::Approx(expected[i]).margin(1e-3f));
        }
        CHECK(rms_difference(expected, signal) < rms_difference(noisy, signal));
    }

    // Boxcar archive smoothing matches the per-profile moving average.
    {
        phasar::Archive arch(1, 1, 1, kNbin);
        arch.state.pol_state = phasar::PolState::Intensity;
        arch.weight(0, 0) = 1.0f;
        const std::vector<float> signal = make_signal();
        std::vector<float> expected = signal;
        float* profile = arch.profile_ptr(0, 0, 0);
        std::copy(signal.begin(), signal.end(), profile);
        phasar::ops::smooth_profile_boxcar(expected.data(), kNbin, 7);

        phasar::ops::SmoothOptions options;
        options.method = phasar::ops::SmoothMethod::Boxcar;
        options.boxcar_width_bins = 7;
        phasar::ops::smooth_archive(arch, options);
        for (std::size_t i = 0; i < kNbin; ++i) {
            CHECK(profile[i] == Catch::Approx(expected[i]).margin(1e-5f));
        }
    }

    // Invalid inputs are rejected.
    {
        phasar::Archive arch(1, 1, 1, kNbin);
        arch.weight(0, 0) = 1.0f;
        phasar::ops::SmoothOptions bad;
        bad.method = phasar::ops::SmoothMethod::Boxcar;
        bad.boxcar_width_bins = 0;
        CHECK_THROWS_AS(phasar::ops::smooth_archive(arch, bad), phasar::Error);
        bad = phasar::ops::SmoothOptions{};
        bad.method = phasar::ops::SmoothMethod::Sinc;
        bad.noise_band = 1.5;
        CHECK_THROWS_AS(phasar::ops::smooth_archive(arch, bad), phasar::Error);
        bad = phasar::ops::SmoothOptions{};
        bad.method = phasar::ops::SmoothMethod::Gaussian;
        bad.gaussian_sigma_bins = -2.0;
        CHECK_THROWS_AS(phasar::ops::smooth_archive(arch, bad), phasar::Error);
    }
}