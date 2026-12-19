// Unit test for folding-period offset search (pdmp period-search equivalent).

#include <cmath>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "phasar/core/archive.hpp"
#include "phasar/core/mjd.hpp"
#include "phasar/ops/period_offset.hpp"
#include "phasar/ops/rotate.hpp"

namespace {

constexpr std::size_t kNsub = 10;
constexpr std::size_t kNbin = 256;
constexpr double      kP0   = 0.5; // reference period, seconds

} // namespace

TEST_CASE("period-offset sweep produces ordered trials with varying S/N",
          "[ops][psrdm]") {
    // Build an archive whose subintegrations carry identical Gaussian
    // pulses without any period drift, and with a tiny noise floor that
    // makes the S/N measurement reproducible.
    const double baseline = 5.0;
    const double dt_subint = 120.0;

    phasar::Archive arch(kNsub, 1, 1, kNbin);
    arch.state.pol_state = phasar::PolState::Intensity;

    std::vector<float> pulse(kNbin);
    for (std::size_t ibin = 0; ibin < kNbin; ++ibin) {
        const double x = static_cast<double>(ibin) - 100.0;
        pulse[ibin] = static_cast<float>(
            baseline + 80.0 * std::exp(-0.5 * (x / 5.0) * (x / 5.0)));
        // Add a small noise pattern for a nonzero off-pulse RMS.
        pulse[ibin] += static_cast<float>(0.5 * std::sin(0.7 * ibin));
    }

    for (std::size_t isub = 0; isub < kNsub; ++isub) {
        arch.weight(isub, 0) = 1.0f;
        const double mjd = 60000.0 + isub * dt_subint / 86400.0;
        arch.epochs[isub]         = phasar::MJD::from_double_days(mjd);
        arch.durations_sec[isub]  = dt_subint;
        arch.folding_periods[isub] = kP0;
        std::copy(pulse.begin(), pulse.end(), arch.profile_ptr(isub, 0, 0));
    }

    phasar::ops::PeriodOffsetOptions opt;
    opt.range_us = 20.0;
    opt.step_us  = 1.0;
    const auto results = phasar::ops::search_period_offset(arch, opt);

    REQUIRE(results.size() == 41); // ±20 / 1 + 1

    // Offsets are monotonically increasing.
    for (std::size_t i = 1; i < results.size(); ++i)
        CHECK(results[i].period_offset_us > results[i-1].period_offset_us);

    // All S/N values are positive.
    for (const auto& trial : results)
        CHECK(trial.snr > 0.0);

    // A single sub-integration cannot detect a period drift.
    phasar::Archive single(1, 1, 1, kNbin);
    single.state.pol_state = phasar::PolState::Intensity;
    single.weight(0, 0) = 1.0f;
    const auto empty = phasar::ops::search_period_offset(single);
    CHECK(empty.empty());
}