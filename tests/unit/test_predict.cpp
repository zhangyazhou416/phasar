// Unit tests for the .par parser, the TDB-TT series, and the timing model /
// TEMPO1 polyco generation round trip.

#include "phasar/core/mjd.hpp"
#include "phasar/timing/chebyshev.hpp"
#include "phasar/timing/jpl_ephemeris.hpp"
#include "phasar/timing/par.hpp"
#include "phasar/timing/polyco.hpp"
#include "phasar/timing/predict.hpp"
#include "phasar/timing/tdb_series.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <string>

namespace {

using phasar::MJD;
using phasar::PolycoPredictor;
using phasar::PolycoRow;
using namespace phasar::timing;

const std::string kParText = "PSRJ           J1932+1059\n"
                             "RAJ            19:32:00.000000\n"
                             "DECJ           +10:59:00.00000\n"
                             "F0             8.829205000000\n"
                             "F1             -1.0e-15\n"
                             "PEPOCH         61052.662000\n"
                             "DM             3.18321\n"
                             "EPHEM          DE421\n"
                             "SITE           NANSHAN\n";

/// Wrap a phase difference to (-0.5, 0.5] turns.
double wrapped(double turns) {
    return turns - std::round(turns);
}

} // namespace

TEST_CASE("parse_par reads astrometry, spin and binary fields", "[timing][predict]") {
    const ParFile par = parse_par(kParText);
    CHECK(par.name == "J1932+1059");
    CHECK(par.ra_rad == Catch::Approx(19.5333333333 * 15.0 * M_PI / 180.0).margin(1e-9));
    CHECK(par.dec_rad == Catch::Approx((10.0 + 59.0 / 60.0) * M_PI / 180.0).margin(1e-12));
    CHECK(par.f0_hz == Catch::Approx(8.829205).margin(1e-12));
    CHECK(par.pepoch_mjd == Catch::Approx(61052.662).margin(1e-12));
    CHECK(par.dm == Catch::Approx(3.18321).margin(1e-9));
    CHECK(par.binary == ParFile::Binary::None);

    const std::string binary_par =
        "PSRJ J0000+0000\nRAJ 00:00:00\nDECJ 00:00:00\nF0 100\nPEPOCH 60000\n"
        "BINARY ELL1\nA1 10.0\nPB 20.0\nTASC 60001.5\nEPS1 1e-5\nEPS2 2e-5\n";
    const ParFile binary = parse_par(binary_par);
    CHECK(binary.binary == ParFile::Binary::ELL1);
    CHECK(binary.a1_lt_s == Catch::Approx(10.0));
    CHECK(binary.eps1 == Catch::Approx(1e-5).margin(1e-15));
}

TEST_CASE("tdb_minus_tt matches ERFA reference values", "[timing][predict]") {
    // Reference values from pyerfa (eraDtdb), geocentric (u = v = 0).
    struct Reference {
        double jd_tt;
        double seconds;
    };
    const Reference references[] = {
        {2451545.0, -9.930719894379447e-05},
        {2455000.0, 4.907730683625474e-04},
        {2460000.5, 1.2838740080682797e-03},
    };
    for (const Reference& reference : references) {
        CHECK(tdb_minus_tt_seconds(reference.jd_tt, 0.0, 0.0, 0.0, 0.0) ==
              Catch::Approx(reference.seconds).margin(1e-10));
    }
}

TEST_CASE("TimingModel frequency tracks F0 and delays are millisecond-scale", "[timing][predict]") {
    const ParFile par = parse_par(kParText);
    const auto ephemeris =
        JplEphemeris::from_file(std::string(PHASAR_EPHEMERIS_DIR) + "/de421.bsp");
    const TimingModel model(par, site_by_name("NANSHAN"), *ephemeris);

    const MJD epoch = MJD::from_double_days(61052.6620303471);
    // The observed (topocentric) frequency must be within the Doppler
    // amplitude (~1e-4 relative) of the barycentric F0.
    const double f_obs = model.observed_frequency_hz(epoch);
    CHECK(std::fabs(f_obs - par.f0_hz) / par.f0_hz < 2e-4);

    // The barycentric correction is the clock offset (leap + 32.184 s)
    // plus the Roemer delay, whose absolute value can approach the light
    // travel time across the Earth's orbit (~500 s).
    const double delay_sec =
        (model.barycentric_tdb_jd(epoch) - (epoch.to_double_days() + 2400000.5)) * 86400.0;
    CHECK(std::fabs(delay_sec) < 600.0);
    CHECK(std::fabs(delay_sec - 69.184) < 510.0);
}

TEST_CASE("TEMPO1 polyco round-trips through PolycoPredictor", "[timing][predict]") {
    const ParFile par = parse_par(kParText);
    const auto ephemeris =
        JplEphemeris::from_file(std::string(PHASAR_EPHEMERIS_DIR) + "/de421.bsp");
    const TimingModel model(par, site_by_name("NANSHAN"), *ephemeris);

    const MJD start = MJD::from_double_days(61052.6620303471);
    const MJD end = start.add_seconds(7200.0); // two hours

    PolycoOptions options;
    options.ncoef = 15;
    options.nspan_minutes = 60;
    options.ref_freq_mhz = 4660.0;
    const auto rows = generate_polyco(model, start, end, options);
    REQUIRE(rows.size() == 2);
    for (const PolycoRow& row : rows) {
        CHECK(row.ncoef == 15);
        CHECK(row.nspan == 60);
        CHECK(row.ref_f0 > 0.0);
    }

    const PolycoPredictor predictor(rows);
    double worst = 0.0;
    for (int sample = 0; sample <= 40; ++sample) {
        const MJD epoch = start.add_seconds(7200.0 * sample / 40.0);
        CHECK(predictor.covers(epoch, 4660.0));
        const double model_phase = model.observed_phase_turns(epoch);
        const auto predicted = predictor.phase(epoch, 4660.0);
        const double predicted_total = static_cast<double>(predicted.turns) + predicted.frac;
        worst = std::max(worst, std::fabs(wrapped(predicted_total - model_phase)));
    }
    // Degree-14 over two hours is a near-exact fit; the residual floor is
    // set by the predictor API's double-MJD representation (at MJD 61052
    // one double ULP is ~0.63 us, i.e. ~5.6e-6 turns at 8.8 Hz).
    CHECK(worst < 2e-5);
}

TEST_CASE("ChebyModelSet output round-trips through Chebyshev2DPredictor", "[timing][predict]") {
    const ParFile par = parse_par(kParText);
    const auto ephemeris =
        JplEphemeris::from_file(std::string(PHASAR_EPHEMERIS_DIR) + "/de421.bsp");
    const TimingModel model(par, site_by_name("NANSHAN"), *ephemeris);

    const MJD start = MJD::from_double_days(61052.6620303471);
    const MJD end = start.add_seconds(7200.0);

    PolycoOptions options;
    options.ncoef = 10;
    options.nspan_minutes = 60;
    options.ref_freq_mhz = 4660.0;
    const std::string text = generate_cheby_text(model, start, end, options, 4596.0, 4724.0);
    CHECK(text.find("ChebyModelSet") != std::string::npos);
    CHECK(text.find("NCOEFF_FREQ 1") != std::string::npos);

    const phasar::Chebyshev2DPredictor predictor = phasar::Chebyshev2DPredictor::from_text(text);
    double worst = 0.0;
    for (int sample = 0; sample <= 40; ++sample) {
        const MJD epoch = start.add_seconds(7200.0 * sample / 40.0);
        const auto predicted = predictor.phase(epoch, 4660.0);
        const double predicted_total = static_cast<double>(predicted.turns) + predicted.frac;
        worst = std::max(worst,
                         std::fabs(wrapped(predicted_total - model.observed_phase_turns(epoch))));
    }
    // Same double-MJD resolution floor as the polyco round trip.
    CHECK(worst < 2e-5);
}

TEST_CASE("Polyco text output has the TEMPO1 header shape", "[timing][predict]") {
    PolycoRow row;
    row.nsite = "NS";
    row.date_pro = "phasar";
    row.nspan = 120;
    row.ncoef = 3;
    row.ref_freq = 4660.0;
    row.ref_mjd = 61052.66;
    row.ref_phs = 0.25;
    row.ref_f0 = 8.829205;
    row.coeff[0] = 1.0e-3;
    row.coeff[1] = 2.0e-6;
    row.coeff[2] = 3.0e-9;

    const std::string text = format_polyco_text({row});
    CHECK(text.find("NS") != std::string::npos);
    CHECK(text.find("8.829205") != std::string::npos);
    CHECK(text.find("0.25") != std::string::npos);
}
