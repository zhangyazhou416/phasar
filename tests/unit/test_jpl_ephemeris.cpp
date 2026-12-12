// Regression tests for the SPK planetary-ephemeris reader, using reference
// positions from JPL's official testpo.421 file. The reader must reproduce
// them to well under a kilometre; these values were also cross-checked
// against the de421.bsp segment layout (classic and NIO2SPK variants).

#include <cmath>

#include <catch2/catch_test_macros.hpp>

#include "phasar/core/error.hpp"
#include "phasar/timing/jpl_ephemeris.hpp"

namespace {

using phasar::timing::JplBody;
using phasar::timing::JplEphemeris;

constexpr double kAuKm = JplEphemeris::au_km();

/// One reference row from testpo.421: barycentric position (AU) of `body`
/// relative to `center`, at TDB Julian date `jd`.
struct Reference {
    double   jd;
    JplBody  body;
    JplBody  center;
    int      component;  // 0 = x, 1 = y, 2 = z
    double   value_au;
};

const Reference kReferences[] = {
    // Sun relative to the solar-system barycentre.
    {2415870.5, JplBody::Sun, JplBody::Ssb, 2, 0.002412798295323036},
    // Earth-Moon barycentre and Earth relative to the SSB.
    {2424302.5, JplBody::Embary, JplBody::Ssb, 0, -0.3286284829669803},
    {2423451.5, JplBody::Earth, JplBody::Ssb, 2, 0.2915415234936903},
    // Moon relative to the SSB and to the Earth.
    {2420041.5, JplBody::Moon, JplBody::Ssb, 2, 0.05857749276351673},
    {2448896.5, JplBody::Moon, JplBody::Earth, 0, -0.0009589723826745093},
    // Outer planet and the EMB relative to the Earth.
    {2433951.5, JplBody::Saturn, JplBody::Ssb, 2, -0.1144647219808554},
    {2422506.5, JplBody::Embary, JplBody::Earth, 2, -1.094574834199536e-05},
};

} // namespace

TEST_CASE("SPK DE421 reproduces JPL testpo reference positions",
          "[timing][jpl]") {
    const auto ephemeris = JplEphemeris::from_file(
        std::string(PHASAR_EPHEMERIS_DIR) + "/de421.bsp");

    // Coverage is 1899-2053; every reference date is inside it.
    CHECK(ephemeris->covers(2451545.0));  // J2000
    CHECK_FALSE(ephemeris->covers(2300000.0));

    for (const Reference& reference : kReferences) {
        const auto body_position =
            ephemeris->position_of(reference.body, reference.jd);
        const auto center_position =
            reference.center == JplBody::Ssb
                ? std::array<double, 3>{0.0, 0.0, 0.0}
                : ephemeris->position_of(reference.center, reference.jd);
        const double component_km =
            body_position[static_cast<std::size_t>(reference.component)] -
            center_position[static_cast<std::size_t>(reference.component)];
        const double expected_km =
            reference.value_au * kAuKm;
        INFO("body " << static_cast<int>(reference.body) << " jd "
                     << reference.jd << " component " << reference.component);
        // 0.2 km is far above the ~1e-9 AU agreement we observed and still
        // far below what timing work needs (1 us ~ 0.3 km of light travel).
        CHECK(std::fabs(component_km - expected_km) < 0.2);
    }
}

TEST_CASE("SPK ephemeris velocities are consistent with finite differences",
          "[timing][jpl]") {
    const auto ephemeris = JplEphemeris::from_file(
        std::string(PHASAR_EPHEMERIS_DIR) + "/de421.bsp");
    const double jd = 2451545.0;
    const double delta_days = 1.0e-3;

    const auto state = ephemeris->state_of(JplBody::Earth, jd);
    const auto before = ephemeris->position_of(JplBody::Earth, jd - delta_days);
    const auto after  = ephemeris->position_of(JplBody::Earth, jd + delta_days);
    for (int k = 0; k < 3; ++k) {
        const double numeric =
            (after[static_cast<std::size_t>(k)] -
             before[static_cast<std::size_t>(k)]) /
            (2.0 * delta_days);
        // km/day; the analytic derivative must agree to a small fraction
        // of the ~2.6e6 km/day orbital speed.
        CHECK(std::fabs(numeric -
                        state.velocity_km_per_day[static_cast<std::size_t>(k)]) <
              1.0);
    }
}

TEST_CASE("SPK rejects dates outside its coverage", "[timing][jpl]") {
    const auto ephemeris = JplEphemeris::from_file(
        std::string(PHASAR_EPHEMERIS_DIR) + "/de421.bsp");
    REQUIRE_THROWS_AS(ephemeris->position_of(JplBody::Earth, 2300000.0),
                      phasar::Error);
}
