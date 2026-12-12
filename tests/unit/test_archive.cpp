#include <cstdint>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "phasar/core/archive.hpp"
#include "phasar/core/error.hpp"

using phasar::Archive;
using phasar::Error;
using phasar::ErrorCode;

TEST_CASE("Archive 4D layout matches [nsub, npol, nchan, nbin]", "[core][archive]") {
    Archive arch(3, 4, 8, 16);
    REQUIRE(arch.nsub() == 3);
    REQUIRE(arch.npol() == 4);
    REQUIRE(arch.nchan() == 8);
    REQUIRE(arch.nbin() == 16);
    REQUIRE(arch.total_samples() == 3 * 4 * 8 * 16);
    REQUIRE(reinterpret_cast<std::uintptr_t>(arch.raw_data()) % 64 == 0);
    REQUIRE_NOTHROW(arch.validate());

    auto view = arch.data_view();
    for (std::size_t isub = 0; isub < arch.nsub(); ++isub) {
        for (std::size_t ipol = 0; ipol < arch.npol(); ++ipol) {
            for (std::size_t ichan = 0; ichan < arch.nchan(); ++ichan) {
                float* prof = arch.profile_ptr(isub, ipol, ichan);
                for (std::size_t ibin = 0; ibin < arch.nbin(); ++ibin) {
                    const float val = static_cast<float>(
                        (((isub * 4 + ipol) * 8 + ichan) * 16) + ibin);
                    prof[ibin] = val;
                    REQUIRE(view(isub, ipol, ichan, ibin) == val);
                }
            }
        }
    }
}

TEST_CASE("Archive weighted centre frequency skips zero-weight channels", "[core][archive]") {
    Archive arch(1, 1, 4, 8);
    arch.meta.centre_freq_mhz = 1400.0;
    arch.freq_mhz(0, 0) = 1500.0; arch.weight(0, 0) = 0.0f;  // zapped
    arch.freq_mhz(0, 1) = 1400.0; arch.weight(0, 1) = 1.0f;
    arch.freq_mhz(0, 2) = 1300.0; arch.weight(0, 2) = 3.0f;
    arch.freq_mhz(0, 3) = 1200.0; arch.weight(0, 3) = 0.0f;  // zapped

    REQUIRE(arch.weighted_centre_freq_mhz() == Catch::Approx(1325.0).margin(1e-12));

    // All zapped -> fallback to meta.centre_freq_mhz
    arch.weight(0, 1) = 0.0f;
    arch.weight(0, 2) = 0.0f;
    REQUIRE(arch.weighted_centre_freq_mhz() == Catch::Approx(1400.0).margin(1e-12));
}

TEST_CASE("Archive validation catches mismatched metadata arrays", "[core][archive]") {
    Archive arch(2, 1, 4, 8);
    arch.weights.pop_back();
    REQUIRE_THROWS_AS(arch.validate(), Error);
}

TEST_CASE("Archive history recording stamps UTC entries", "[core][archive]") {
    Archive arch(1, 1, 2, 4);
    arch.record_history("dedisperse", R"({"dm":26.76})");
    REQUIRE(arch.history.size() == 1);
    REQUIRE(arch.history[0].command == "dedisperse");
    REQUIRE(arch.history[0].timestamp_utc.size() == 20);
    REQUIRE(arch.history[0].timestamp_utc.back() == 'Z');
}
