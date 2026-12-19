// Unit tests for archive/profile difference statistics (psrdiff equivalent).

#include <cmath>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "phasar/core/archive.hpp"
#include "phasar/core/error.hpp"
#include "phasar/ops/archive_diff.hpp"
#include "phasar/ops/baseline.hpp"

namespace {

constexpr std::size_t kNsub = 2;
constexpr std::size_t kNpol = 2;
constexpr std::size_t kNchan = 3;
constexpr std::size_t kNbin = 128;

/// Archive filled with baseline + Gaussian pulse; pol 0 and pol 1 have
/// different pulse amplitudes.
phasar::Archive make_archive() {
    phasar::Archive arch(kNsub, kNpol, kNchan, kNbin);
    arch.state.pol_state = phasar::PolState::Stokes;
    for (std::size_t isub = 0; isub < kNsub; ++isub) {
        for (std::size_t ichan = 0; ichan < kNchan; ++ichan) {
            arch.weight(isub, ichan) = (isub == 0 && ichan == 1) ? 0.0f : 1.0f;
            arch.freq_mhz(isub, ichan) = 1400.0 - 10.0 * ichan;
            for (std::size_t ipol = 0; ipol < kNpol; ++ipol) {
                const double amplitude = (ipol == 0) ? 50.0 : 20.0;
                float* profile = arch.profile_ptr(isub, ipol, ichan);
                for (std::size_t ibin = 0; ibin < kNbin; ++ibin) {
                    const double x = static_cast<double>(ibin) - 40.0;
                    profile[ibin] = static_cast<float>(
                        5.0 + amplitude * std::exp(-0.5 * (x / 4.0) * (x / 4.0)));
                }
            }
        }
    }
    return arch;
}

} // namespace

TEST_CASE("compare_archives reports zero difference for identical archives",
          "[ops][psrdiff]") {
    const phasar::Archive arch = make_archive();
    for (bool weighted : {false, true}) {
        phasar::ops::DifferenceOptions options;
        options.weight_by_noise = weighted;
        const auto difference = phasar::ops::compare_archives(arch, arch, options);
        CHECK(difference.nsub == kNsub);
        CHECK(difference.npol == kNpol);
        CHECK(difference.nchan == kNchan);
        CHECK(difference.nbin == kNbin);
        // 2 sub * 3 chan - 1 zero-weight cell = 5 channel cells * 2 pols.
        CHECK(difference.total.profiles_compared == 10);
        CHECK(difference.total.reduced_chisq == Catch::Approx(0.0).margin(1e-12));
        CHECK(difference.total.rms_difference == Catch::Approx(0.0).margin(1e-12));
        CHECK(difference.total.max_abs_difference == Catch::Approx(0.0).margin(1e-12));
        REQUIRE(difference.per_pol.size() == kNpol);
        REQUIRE(difference.per_chan.size() == kNchan);
        CHECK(difference.per_pol[0].profiles_compared == 5);
        CHECK(difference.per_chan[1].profiles_compared == 2); // subint 0 zapped
    }
}

TEST_CASE("compare_archives measures injected profile offsets", "[ops][psrdiff]") {
    const phasar::Archive reference = make_archive();
    phasar::Archive data = make_archive();
    // Add a constant offset: +0.5 to pol 0, +1.0 to pol 1, in every
    // non-zero-weight cell.
    for (std::size_t isub = 0; isub < kNsub; ++isub) {
        for (std::size_t ichan = 0; ichan < kNchan; ++ichan) {
            if (data.weight(isub, ichan) <= 0.0f) {
                continue;
            }
            for (std::size_t ipol = 0; ipol < kNpol; ++ipol) {
                const float delta = (ipol == 0) ? 0.5f : 1.0f;
                float* profile = data.profile_ptr(isub, ipol, ichan);
                for (std::size_t ibin = 0; ibin < kNbin; ++ibin) {
                    profile[ibin] += delta;
                }
            }
        }
    }

    // Unweighted: per-profile chi2 = delta^2.
    phasar::ops::DifferenceOptions unweighted;
    unweighted.weight_by_noise = false;
    const auto diff = phasar::ops::compare_archives(data, reference, unweighted);
    CHECK(diff.per_pol[0].reduced_chisq == Catch::Approx(0.25).margin(1e-10));
    CHECK(diff.per_pol[1].reduced_chisq == Catch::Approx(1.0).margin(1e-10));
    CHECK(diff.total.reduced_chisq == Catch::Approx(0.625).margin(1e-10));
    // RMS over all bins: sqrt(mean(delta^2)) = sqrt((0.25+1)/2) = sqrt(0.625).
    CHECK(diff.total.rms_difference == Catch::Approx(std::sqrt(0.625)).margin(1e-6));
    CHECK(diff.total.max_abs_difference == Catch::Approx(1.0).margin(1e-6));
    CHECK(diff.per_chan[2].reduced_chisq == Catch::Approx(0.625).margin(1e-10));
}

TEST_CASE("compare_archives weights by off-pulse noise variance", "[ops][psrdiff]") {
    constexpr std::size_t kN = 64;
    phasar::Archive reference(1, 1, 1, kN);
    phasar::Archive data(1, 1, 1, kN);
    reference.state.pol_state = phasar::PolState::Intensity;
    data.state.pol_state = phasar::PolState::Intensity;
    reference.weight(0, 0) = 1.0f;
    data.weight(0, 0) = 1.0f;
    reference.freq_mhz(0, 0) = 1400.0;
    data.freq_mhz(0, 0) = 1400.0;

    // Baseline noise patterns with different variances plus a pulse.
    for (std::size_t i = 0; i < kN; ++i) {
        const double x = static_cast<double>(i) - 20.0;
        const double pulse = 40.0 * std::exp(-0.5 * (x / 3.0) * (x / 3.0));
        const double noise_a = ((i % 2 == 0) ? 1.0 : -1.0) * (1.0 + 0.5 * std::sin(0.7 * i));
        const double noise_b = ((i % 3 == 0) ? 2.0 : -0.5) * (1.0 + 0.25 * std::cos(1.1 * i));
        reference.profile_ptr(0, 0, 0)[i] = static_cast<float>(10.0 + pulse + noise_a);
        data.profile_ptr(0, 0, 0)[i] = static_cast<float>(10.5 + pulse + noise_b);
    }

    const double var_ref =
        phasar::ops::find_baseline(reference.profile_ptr(0, 0, 0), kN, 0.15).rms;
    const double var_data =
        phasar::ops::find_baseline(data.profile_ptr(0, 0, 0), kN, 0.15).rms;
    double diff_sq = 0.0;
    for (std::size_t i = 0; i < kN; ++i) {
        const double d = static_cast<double>(data.profile_ptr(0, 0, 0)[i]) -
                         static_cast<double>(reference.profile_ptr(0, 0, 0)[i]);
        diff_sq += d * d;
    }
    const double expected_chi2 = diff_sq / (static_cast<double>(kN) *
                                            (var_data * var_data + var_ref * var_ref));

    phasar::ops::DifferenceOptions weighted;
    weighted.weight_by_noise = true;
    const auto diff = phasar::ops::compare_archives(data, reference, weighted);
    CHECK(diff.total.profiles_compared == 1);
    CHECK(diff.total.reduced_chisq == Catch::Approx(expected_chi2).margin(1e-6));
    CHECK(diff.total.rms_difference ==
          Catch::Approx(std::sqrt(diff_sq / kN)).margin(1e-6));

    // Zero-weight cells are skipped entirely.
    data.weight(0, 0) = 0.0f;
    const auto skipped = phasar::ops::compare_archives(data, reference, weighted);
    CHECK(skipped.total.profiles_compared == 0);
    CHECK(skipped.total.reduced_chisq == Catch::Approx(0.0));
    CHECK(skipped.total.rms_difference == Catch::Approx(0.0));
    CHECK(skipped.total.max_abs_difference == Catch::Approx(0.0));
}

TEST_CASE("compare_archives rejects mismatched shapes", "[ops][psrdiff]") {
    phasar::Archive a(1, 1, 1, 64);
    phasar::Archive b(1, 1, 2, 64);
    a.weight(0, 0) = 1.0f;
    b.weight(0, 0) = 1.0f;
    b.weight(0, 1) = 1.0f;
    CHECK_THROWS_AS(phasar::ops::compare_archives(a, b), phasar::Error);
}