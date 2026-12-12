#include <cmath>
#include <random>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "phasar/core/archive.hpp"
#include "phasar/ops/scrunch.hpp"
#include "phasar/rfi/mask.hpp"
#include "phasar/rfi/median_iqr.hpp"
#include "phasar/rfi/sum_threshold.hpp"

namespace {

phasar::Archive make_noisy_archive(std::size_t nsub, std::size_t nchan, std::size_t nbin) {
    phasar::Archive arch(nsub, 1, nchan, nbin);
    arch.state.pol_state      = phasar::PolState::Intensity;
    arch.meta.centre_freq_mhz = 1400.0;
    arch.meta.bandwidth_mhz   = -320.0;

    std::mt19937                          rng(12345);
    std::normal_distribution<float>       noise(0.0f, 1.0f);

    for (std::size_t is = 0; is < nsub; ++is) {
        arch.durations_sec[is]   = 10.0;
        arch.folding_periods[is] = 0.5;
        for (std::size_t ic = 0; ic < nchan; ++ic) {
            arch.freq_mhz(is, ic) = 1550.0 - (320.0 / static_cast<double>(nchan)) * ic;
            arch.weight(is, ic)   = 1.0f;
            float* prof           = arch.profile_ptr(is, 0, ic);
            for (std::size_t ib = 0; ib < nbin; ++ib) {
                prof[ib] = noise(rng);
            }
        }
    }
    return arch;
}

} // namespace

TEST_CASE("TimeFrequencyMask handles manual ranges, negative BW freqs, and edge fraction",
          "[rfi][mask]") {
    phasar::Archive arch = make_noisy_archive(4, 32, 32);

    phasar::rfi::TimeFrequencyMask mask(4, 32);
    mask.flag_edge_fraction(0.1); // 3 channels on each edge: 0..2 and 29..31
    mask.flag_subint(1);
    mask.flag_freq_range(arch, 1400.0, 1425.0);

    REQUIRE(mask.is_flagged(0, 0));
    REQUIRE(mask.is_flagged(0, 31));
    REQUIRE(mask.is_flagged(1, 15));
    // Verify freq range caught descending channels cleanly
    bool caught_freq = false;
    for (std::size_t ic = 0; ic < 32; ++ic) {
        const double f = arch.freq_mhz(0, ic);
        if (f >= 1400.0 && f <= 1425.0) {
            REQUIRE(mask.is_flagged(0, ic));
            caught_freq = true;
        }
    }
    REQUIRE(caught_freq);

    const std::size_t newly = mask.apply(arch);
    REQUIRE(newly > 0);
    REQUIRE(arch.weight(0, 0) == 0.0f);
    REQUIRE(arch.weight(1, 15) == 0.0f);
}

TEST_CASE("Median and IQR detectors flag injected narrowband RFI and exclude it from fscrunch",
          "[rfi][median][iqr]") {
    phasar::Archive arch = make_noisy_archive(4, 64, 64);

    // Inject huge narrowband RFI into channels 17 and 42 across all subints
    for (std::size_t is = 0; is < 4; ++is) {
        for (std::size_t ic : {std::size_t{17}, std::size_t{42}}) {
            float* p = arch.profile_ptr(is, 0, ic);
            for (std::size_t ib = 0; ib < 64; ++ib) {
                p[ib] = (ib % 2 == 0) ? 500.0f : -500.0f;
            }
        }
    }

    SECTION("Median detector") {
        phasar::Archive a = arch;
        const auto      n = phasar::rfi::zap_median(a);
        REQUIRE(n >= 8);
        for (std::size_t is = 0; is < 4; ++is) {
            REQUIRE(a.weight(is, 17) == 0.0f);
            REQUIRE(a.weight(is, 42) == 0.0f);
        }
        // After fscrunch, contaminated 500.0 spikes must not pollute the average
        phasar::ops::fscrunch(a, 0);
        for (std::size_t ib = 0; ib < 64; ++ib) {
            REQUIRE(std::fabs(a.profile_ptr(0, 0, 0)[ib]) < 5.0f);
        }
    }

    SECTION("IQR detector") {
        phasar::Archive a = arch;
        const auto      n = phasar::rfi::zap_iqr(a);
        REQUIRE(n >= 8);
        for (std::size_t is = 0; is < 4; ++is) {
            REQUIRE(a.weight(is, 17) == 0.0f);
            REQUIRE(a.weight(is, 42) == 0.0f);
        }
    }
}

TEST_CASE("SumThreshold detects 2D impulsive broadband and narrowband RFI", "[rfi][sumthreshold]") {
    phasar::Archive arch = make_noisy_archive(16, 32, 64);

    // Inject impulsive broadband burst across 8 consecutive channels in subint 7
    for (std::size_t ic = 10; ic < 18; ++ic) {
        float* p = arch.profile_ptr(7, 0, ic);
        for (std::size_t ib = 0; ib < 64; ++ib) {
            p[ib] *= 12.0f;
        }
    }
    // Inject persistent narrowband RFI in channel 3 across 8 consecutive subints
    for (std::size_t is = 4; is < 12; ++is) {
        float* p = arch.profile_ptr(is, 0, 3);
        for (std::size_t ib = 0; ib < 64; ++ib) {
            p[ib] *= 10.0f;
        }
    }

    const std::size_t flagged = phasar::rfi::zap_sum_threshold(arch);
    REQUIRE(flagged >= 16);
    for (std::size_t ic = 10; ic < 18; ++ic) {
        REQUIRE(arch.weight(7, ic) == 0.0f);
    }
    for (std::size_t is = 4; is < 12; ++is) {
        REQUIRE(arch.weight(is, 3) == 0.0f);
    }
    // Clean cells remain unflagged
    REQUIRE(arch.weight(0, 0) > 0.0f);
}
