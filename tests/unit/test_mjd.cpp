#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "phasar/core/mjd.hpp"

using phasar::MJD;

TEST_CASE("MJD normalization handles positive, negative, and boundary rollovers", "[core][mjd]") {
    SECTION("Positive overflow across seconds and days") {
        MJD t(60000, 86401, 2.75);
        REQUIRE(t.int_day == 60001);
        REQUIRE(t.int_sec == 3);
        REQUIRE(t.frac_sec == Catch::Approx(0.75).margin(1e-15));
    }

    SECTION("Negative fractional and integer seconds borrow cleanly") {
        MJD t(60000, 0, -0.25);
        REQUIRE(t.int_day == 59999);
        REQUIRE(t.int_sec == 86399);
        REQUIRE(t.frac_sec == Catch::Approx(0.75).margin(1e-15));
    }

    SECTION("Tiny negative frac_sec does not produce frac_sec == 1.0") {
        MJD t(60000, 10, -1e-17);
        REQUIRE(t.int_day == 60000);
        REQUIRE(t.int_sec == 10);
        REQUIRE(t.frac_sec >= 0.0);
        REQUIRE(t.frac_sec < 1.0);
    }
}

TEST_CASE("MJD preserves sub-picosecond differences across large spans", "[core][mjd]") {
    MJD t0(60123, 43200, 0.123456789012);
    MJD t1 = t0.add_seconds(1e-12);

    REQUIRE(t1.diff_seconds(t0) == Catch::Approx(1e-12).margin(1e-15));
    REQUIRE(t0 < t1);

    MJD t2 = t0.add_seconds(100000.0000005);
    REQUIRE(t2.int_day == 60124);
    REQUIRE(t2.diff_seconds(t0) == Catch::Approx(100000.0000005).margin(1e-11));

    MJD t_back = t2.add_seconds(-100000.0000005);
    REQUIRE(t_back.diff_seconds(t0) == Catch::Approx(0.0).margin(1e-11));
}

TEST_CASE("MJD string formatting and double conversion", "[core][mjd]") {
    MJD half(60000, 43200, 0.0);
    REQUIRE(half.to_double_days() == Catch::Approx(60000.5).margin(1e-12));
    REQUIRE(half.to_string(4) == "60000.5000");

    MJD near_midnight(60000, 86399, 0.999999);
    REQUIRE(near_midnight.to_string(2) == "60001.00");

    MJD roundtrip = MJD::from_double_days(60000.25);
    REQUIRE(roundtrip.int_day == 60000);
    REQUIRE(roundtrip.int_sec == 21600);
    REQUIRE(roundtrip.frac_sec == Catch::Approx(0.0).margin(1e-12));
}
