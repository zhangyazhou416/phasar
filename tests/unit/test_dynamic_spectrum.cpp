// Unit tests for profile shift estimation and dynamic spectra
// (psrflux equivalents).

#include <algorithm>
#include <cmath>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "phasar/core/archive.hpp"
#include "phasar/core/error.hpp"
#include "phasar/ops/baseline.hpp"
#include "phasar/ops/dynamic_spectrum.hpp"
#include "phasar/ops/rotate.hpp"

namespace {

/// Smooth Gaussian standard profile: baseline 10 + pulse amplitude 100,
/// sigma 4 bins, centred on bin 40 (for nbin = 256).
std::vector<float> make_standard(std::size_t nbin, double centre = 40.0) {
    std::vector<float> profile(nbin);
    for (std::size_t i = 0; i < nbin; ++i) {
        const double x = static_cast<double>(i) - centre;
        profile[i] = static_cast<float>(10.0 + 100.0 * std::exp(-0.5 * (x / 4.0) * (x / 4.0)));
    }
    return profile;
}

} // namespace

TEST_CASE("estimate_profile_shift_turns recovers circular shifts",
          "[ops][psrflux]") {
    constexpr std::size_t kNbin = 256;
    const std::vector<float> standard = make_standard(kNbin);

    const double shift_bins[] = {0.0, 5.0, -3.0, 0.4, -1.7, 20.0, -40.0};
    for (double shift : shift_bins) {
        std::vector<float> shifted = standard;
        // Positive shift moves the pulse right (later), i.e. rotate by -shift.
        phasar::ops::rotate_profile(shifted.data(), kNbin, -shift / kNbin);
        const double estimate = phasar::ops::estimate_profile_shift_turns(
            shifted.data(), standard.data(), kNbin);
        const double expected = shift / kNbin;
        const double residual = std::remainder(estimate - expected, 1.0);
        INFO("shift_bins=" << shift);
        CHECK(std::fabs(residual) < 0.05 / kNbin);
    }

    // Too few bins is rejected.
    std::vector<float> tiny(2, 1.0f);
    CHECK_THROWS_AS(phasar::ops::estimate_profile_shift_turns(tiny.data(), tiny.data(), 2),
                    phasar::Error);
}

TEST_CASE("dynamic_spectrum recovers injected scale, offset and shift",
          "[ops][psrflux]") {
    constexpr std::size_t kNsub = 3;
    constexpr std::size_t kNchan = 4;
    constexpr std::size_t kNbin = 128;
    phasar::Archive arch(kNsub, 1, kNchan, kNbin);
    arch.state.pol_state = phasar::PolState::Intensity;
    arch.state.flux_scale = phasar::FluxScale::Jansky;

    const std::vector<float> standard = make_standard(kNbin, 50.0);
    const double baseline_mean =
        phasar::ops::find_baseline(standard.data(), kNbin, 0.15).mean;
    double standard_sum = 0.0;
    for (float value : standard) standard_sum += value;
    const double standard_flux =
        standard_sum / static_cast<double>(kNbin) - baseline_mean;

    for (std::size_t isub = 0; isub < kNsub; ++isub) {
        arch.epochs[isub] = phasar::MJD::from_double_days(60000.0 + 0.01 * isub);
        arch.durations_sec[isub] = 30.0;
    }
    for (std::size_t ichan = 0; ichan < kNchan; ++ichan) {
        arch.freq_mhz(0, ichan) = 1400.0 - 10.0 * ichan;
    }

    std::vector<double> scales(kNsub * kNchan, 0.0);
    std::vector<double> offsets(kNsub * kNchan, 0.0);
    std::vector<double> shifts(kNsub * kNchan, 0.0);
    for (std::size_t isub = 0; isub < kNsub; ++isub) {
        for (std::size_t ichan = 0; ichan < kNchan; ++ichan) {
            const std::size_t index = isub * kNchan + ichan;
            arch.weight(isub, ichan) = (isub == 1 && ichan == 2) ? 0.0f : 1.0f;
            const double scale = 0.5 + 0.25 * isub + 0.125 * ichan;
            const double offset = -4.0 + 2.0 * isub - 0.5 * ichan;
            const double shift = -0.02 + 0.01 * ichan + 0.005 * isub;
            scales[index] = scale;
            offsets[index] = offset;
            shifts[index] = shift;

            std::vector<float> model = standard;
            phasar::ops::rotate_profile(model.data(), kNbin, -shift);
            float* profile = arch.profile_ptr(isub, 0, ichan);
            for (std::size_t i = 0; i < kNbin; ++i) {
                profile[i] = static_cast<float>(scale * model[i] + offset);
            }
        }
    }

    phasar::ops::DynamicSpectrumOptions options;
    options.fit_shift = true;
    const auto spectrum = phasar::ops::dynamic_spectrum(arch, standard, options);
    CHECK(spectrum.nsub == kNsub);
    CHECK(spectrum.nchan == kNchan);
    CHECK(spectrum.nbin == kNbin);
    // Subint midpoints relative to the first subint (0.01 day = 14.4 min).
    CHECK(spectrum.time_minutes[0] == Catch::Approx(0.25).margin(1e-6));
    CHECK(spectrum.time_minutes[1] == Catch::Approx(14.65).margin(1e-6));
    CHECK(spectrum.time_minutes[2] == Catch::Approx(29.05).margin(1e-6));
    for (std::size_t ichan = 0; ichan < kNchan; ++ichan) {
        CHECK(spectrum.frequency_mhz[ichan] ==
              Catch::Approx(1400.0 - 10.0 * ichan));
    }

    for (std::size_t isub = 0; isub < kNsub; ++isub) {
        for (std::size_t ichan = 0; ichan < kNchan; ++ichan) {
            const std::size_t index = isub * kNchan + ichan;
            const auto& cell = spectrum.at(isub, ichan);
            if (isub == 1 && ichan == 2) {
                CHECK_FALSE(cell.valid);
                CHECK(cell.flux == 0.0);
                continue;
            }
            INFO("cell (" << isub << ", " << ichan << ")");
            CHECK(cell.valid);
            CHECK(cell.scale == Catch::Approx(scales[index]).margin(5e-4));
            CHECK(cell.offset == Catch::Approx(offsets[index]).margin(5e-3));
            CHECK(std::fabs(std::remainder(cell.shift_turns - shifts[index], 1.0)) <
                  5e-4);
            CHECK(cell.flux ==
                  Catch::Approx(scales[index] * standard_flux).margin(1e-3));
            CHECK(cell.flux_error >= 0.0);
            CHECK(cell.flux_error < 0.1);
            CHECK(cell.residual_rms < 1e-2);
        }
    }

    // Without shift fitting, aligned profiles still give the correct flux.
    phasar::Archive aligned(2, 1, 1, kNbin);
    aligned.state.pol_state = phasar::PolState::Intensity;
    aligned.weight(0, 0) = 1.0f;
    aligned.weight(1, 0) = 1.0f;
    aligned.freq_mhz(0, 0) = 1400.0;
    for (std::size_t i = 0; i < kNbin; ++i) {
        aligned.profile_ptr(0, 0, 0)[i] = static_cast<float>(2.0 * standard[i] - 3.0);
        aligned.profile_ptr(1, 0, 0)[i] = static_cast<float>(0.25 * standard[i] + 7.0);
    }
    phasar::ops::DynamicSpectrumOptions no_shift;
    no_shift.fit_shift = false;
    const auto aligned_spectrum =
        phasar::ops::dynamic_spectrum(aligned, standard, no_shift);
    CHECK(aligned_spectrum.at(0, 0).scale == Catch::Approx(2.0).margin(1e-5));
    CHECK(aligned_spectrum.at(0, 0).offset == Catch::Approx(-3.0).margin(1e-5));
    CHECK(aligned_spectrum.at(0, 0).flux ==
          Catch::Approx(2.0 * standard_flux).margin(1e-4));
    CHECK(aligned_spectrum.at(0, 0).shift_turns == Catch::Approx(0.0));
    CHECK(aligned_spectrum.at(1, 0).scale == Catch::Approx(0.25).margin(1e-5));
    CHECK(aligned_spectrum.at(1, 0).flux ==
          Catch::Approx(0.25 * standard_flux).margin(1e-4));
}

TEST_CASE("self-standard dynamic spectrum and error handling", "[ops][psrflux]") {
    constexpr std::size_t kNbin = 256;
    const std::vector<float> standard = make_standard(kNbin);

    phasar::Archive arch(1, 1, 1, kNbin);
    arch.state.pol_state = phasar::PolState::Intensity;
    arch.weight(0, 0) = 1.0f;
    std::copy(standard.begin(), standard.end(), arch.profile_ptr(0, 0, 0));
    const double baseline_mean =
        phasar::ops::find_baseline(standard.data(), kNbin, 0.15).mean;
    double standard_sum = 0.0;
    for (float value : standard) standard_sum += value;
    const double standard_flux =
        standard_sum / static_cast<double>(kNbin) - baseline_mean;

    const auto self = phasar::ops::dynamic_spectrum(arch);
    REQUIRE(self.at(0, 0).valid);
    CHECK(self.at(0, 0).scale == Catch::Approx(1.0).margin(1e-5));
    CHECK(self.at(0, 0).flux == Catch::Approx(standard_flux).margin(1e-4));
    CHECK(self.at(0, 0).shift_turns == Catch::Approx(0.0).margin(1e-5));

    // Wrong standard length.
    const std::vector<float> short_standard(10, 1.0f);
    CHECK_THROWS_AS(phasar::ops::dynamic_spectrum(arch, short_standard),
                    phasar::Error);

    // Constant standard has no usable normal equations.
    const std::vector<float> constant(kNbin, 5.0f);
    phasar::ops::DynamicSpectrumOptions options;
    options.fit_shift = false;
    CHECK_THROWS_AS(phasar::ops::dynamic_spectrum(arch, constant, options),
                    phasar::Error);
}