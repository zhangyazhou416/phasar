// Unit tests for the .par parser, the TDB-TT series, and the timing model /
// TEMPO1 polyco generation round trip.

#include "phasar/core/archive.hpp"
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
#include <filesystem>
#include <fstream>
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
        const double model_phase = model.observed_phase_turns(epoch, 4660.0);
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
        worst = std::max(
            worst, std::fabs(wrapped(predicted_total - model.observed_phase_turns(epoch, 4660.0))));
    }
    // Same double-MJD resolution floor as the polyco round trip.
    CHECK(worst < 2e-5);

    // The explicit DISPERSION_CONSTANT makes the model frequency dependent:
    // evaluating the same predictor at another frequency in the band must
    // match the timing model there too (this checks the sign and magnitude
    // of the K/f^2 term).
    const std::string dispersion_text = text;
    CHECK(dispersion_text.find("DISPERSION_CONSTANT -") != std::string::npos);
    double worst_offset = 0.0;
    for (int sample = 0; sample <= 20; ++sample) {
        const MJD epoch = start.add_seconds(7200.0 * sample / 20.0);
        const auto predicted = predictor.phase(epoch, 4200.0);
        const double predicted_total = static_cast<double>(predicted.turns) + predicted.frac;
        worst_offset = std::max(
            worst_offset,
            std::fabs(wrapped(predicted_total - model.observed_phase_turns(epoch, 4200.0))));
    }
    CHECK(worst_offset < 2e-5);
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


TEST_CASE("parse_polyco_text round-trips the TEMPO1 text output", "[timing][predict]") {
    const ParFile par = parse_par(kParText);
    const auto ephemeris =
        JplEphemeris::from_file(std::string(PHASAR_EPHEMERIS_DIR) + "/de421.bsp");
    const TimingModel model(par, site_by_name("NANSHAN"), *ephemeris);
    const MJD start = MJD::from_double_days(61052.6620303471);
    const MJD end = start.add_seconds(3600.0);
    PolycoOptions options;
    options.ncoef = 10;
    options.nspan_minutes = 60;
    options.ref_freq_mhz = 4660.0;
    const auto rows = generate_polyco(model, start, end, options);
    const std::string text = format_polyco_text(rows);

    const auto parsed = parse_polyco_text(text);
    REQUIRE(parsed.size() == rows.size());
    CHECK(parsed[0].psr_name == "1932+1059"); // TEMPO1 strips the leading J
    CHECK(parsed[0].dm == Catch::Approx(par.dm));
    CHECK(parsed[0].ref_freq == Catch::Approx(4660.0));
    CHECK(parsed[0].ncoef == 10);
    CHECK(parsed[0].coeff[3] == Catch::Approx(rows[0].coeff[3]).margin(1e-15));

    const PolycoPredictor from_text(parsed);
    const PolycoPredictor from_rows(rows);
    for (int sample = 0; sample <= 10; ++sample) {
        const MJD epoch = start.add_seconds(3600.0 * sample / 10.0);
        const auto a = from_text.phase(epoch, 4660.0);
        const auto b = from_rows.phase(epoch, 4660.0);
        const double diff =
            (static_cast<double>(a.turns) + a.frac) - (static_cast<double>(b.turns) + b.frac);
        // The TEMPO1 header stores the reference phase with 6 decimals of a
        // turn (and F0 with 12 decimals of Hz), which is the format floor.
        CHECK(std::fabs(diff) < 2e-6);
    }

    // Dispersion correction when evaluating away from the reference
    // frequency (PSRCHIVE polynomial::dispersion convention).
    const MJD epoch = start.add_seconds(1800.0);
    const auto at_ref = parsed.empty() ? phasar::Phase{} : from_text.phase(epoch, 4660.0);
    const auto off_ref = from_text.phase(epoch, 4200.0);
    const double delay = par.dm / 2.41e-4 * (1.0 / (4200.0 * 4200.0) - 1.0 / (4660.0 * 4660.0));
    const double expected =
        -delay * from_text.spin_freq_hz(epoch, 4200.0);
    const double observed =
        (static_cast<double>(off_ref.turns) + off_ref.frac) -
        (static_cast<double>(at_ref.turns) + at_ref.frac);
    CHECK(std::fabs(wrapped(observed - expected)) < 1e-6);
}

TEST_CASE("parse_polyco_text reads tempo2's POLYCO TEMPO1 emulation layout",
          "[timing][predict]") {
    const std::string emulation =
        "TEMPO2: POLYCO TEMPO1 emulation\n"
        "1932+1059 \n"
        "16-Jan-19\n"
        "183000.00  \n"
        "58499.77083333330000058936\n"
        "3.18321\n"
        "0.0163377 \n"
        "-9.018\n"
        "-177897.266037582179621\n"
        "8.82920500000000000023\n"
        "NANSHAN\n"
        "60   \n"
        "3   \n"
        "4660.000  \n"
        "0.000000 0.00000\n"
        "1.0e-3\n"
        "2.0e-6\n"
        "3.0e-9\n";
    const auto rows = parse_polyco_text(emulation);
    REQUIRE(rows.size() == 1);
    CHECK(rows[0].psr_name == "1932+1059");
    CHECK(rows[0].ref_mjd == Catch::Approx(58499.7708333333).margin(1e-12));
    CHECK(rows[0].dm == Catch::Approx(3.18321));
    CHECK(rows[0].doppler == Catch::Approx(0.0163377));
    CHECK(rows[0].nspan == 60);
    CHECK(rows[0].ncoef == 3);
    CHECK(rows[0].ref_freq == Catch::Approx(4660.0));
    CHECK(rows[0].coeff[0] == Catch::Approx(1e-3));
    CHECK(rows[0].coeff[2] == Catch::Approx(3e-9));
}

TEST_CASE("site_for_archive prefers ANT_X/Y/Z over the built-in table",
          "[timing][predict]") {
    phasar::Archive archive(1, 1, 1, 1);
    archive.meta.telescope = "NANSHAN";
    ObservatorySite builtin = site_for_archive(archive);
    CHECK(builtin.valid());
    CHECK(builtin.name == "NS");
    CHECK(builtin.x_km == Catch::Approx(228.310702));

    archive.meta.antenna_xyz_km = std::array<double, 3>{1000.0, 2000.0, 3000.0};
    ObservatorySite from_antenna = site_for_archive(archive);
    CHECK(from_antenna.x_km == Catch::Approx(1000.0));
    CHECK(from_antenna.y_km == Catch::Approx(2000.0));
    CHECK(from_antenna.z_km == Catch::Approx(3000.0));
    CHECK(from_antenna.name == "NS");

    phasar::Archive unknown(1, 1, 1, 1);
    unknown.meta.telescope = "SOMETHING_NEW";
    CHECK_FALSE(site_for_archive(unknown).valid());
    unknown.meta.antenna_xyz_km = std::array<double, 3>{1.0, 2.0, 3.0};
    CHECK(site_for_archive(unknown).valid());
}

TEST_CASE("ClockTable reads, interpolates and clamps two-column tables",
          "[timing][predict]") {
    const auto path = std::filesystem::temp_directory_path() / "phasar_test_clock.txt";
    {
        std::ofstream out(path);
        out << "# MJD correction\n60000 0.0\n60001 1e-3\n60002 3e-3\n";
    }
    const ClockTable table = ClockTable::from_file(path);
    CHECK(table.correction_seconds(59999.0) == Catch::Approx(0.0));
    CHECK(table.correction_seconds(60000.5) == Catch::Approx(0.5e-3));
    CHECK(table.correction_seconds(60001.5) == Catch::Approx(2e-3));
    CHECK(table.correction_seconds(60010.0) == Catch::Approx(3e-3));
    std::filesystem::remove(path);

    // Applying the clock table shifts the epoch by the tabulated amount:
    // at 8.829205 Hz a 1 ms clock error is ~8.8e-3 turns.
    const auto second_path = std::filesystem::temp_directory_path() / "phasar_test_clock2.txt";
    {
        std::ofstream out(second_path);
        out << "0 0.001\n";
    }
    const ClockTable constant_table = ClockTable::from_file(second_path);
    const ParFile par = parse_par(kParText);
    const auto ephemeris =
        JplEphemeris::from_file(std::string(PHASAR_EPHEMERIS_DIR) + "/de421.bsp");
    const MJD epoch = MJD::from_double_days(61052.6620303471);
    const TimingModel base(par, site_by_name("NANSHAN"), *ephemeris);
    TimingModelOptions options;
    options.clock = &constant_table;
    const TimingModel shifted(par, site_by_name("NANSHAN"), *ephemeris, options);
    const double difference =
        wrapped(shifted.observed_phase_turns(epoch) - base.observed_phase_turns(epoch));
    CHECK(std::fabs(difference) > 1e-4);
    CHECK(std::fabs(difference) < 0.05);
    std::filesystem::remove(second_path);
}

TEST_CASE("DUT1 shifts the site rotation and hence the arrival phase",
          "[timing][predict]") {
    const ParFile par = parse_par(kParText);
    const auto ephemeris =
        JplEphemeris::from_file(std::string(PHASAR_EPHEMERIS_DIR) + "/de421.bsp");
    const MJD epoch = MJD::from_double_days(61052.6620303471);
    const TimingModel base(par, site_by_name("NANSHAN"), *ephemeris);
    TimingModelOptions options;
    options.dut1_seconds = 0.5;
    const TimingModel shifted(par, site_by_name("NANSHAN"), *ephemeris, options);

    const double difference =
        wrapped(shifted.observed_phase_turns(epoch) - base.observed_phase_turns(epoch));
    // A 0.5 s UT1 offset rotates the site by ~7.5 arcsec; the induced
    // Roemer change is sub-kilometre (a few turns x 1e-6).
    CHECK(std::fabs(difference) > 1e-7);
    CHECK(std::fabs(difference) < 1e-3);
}

TEST_CASE("Solar Shapiro delay is largest for a pulsar behind the Sun",
          "[timing][predict]") {
    const auto ephemeris =
        JplEphemeris::from_file(std::string(PHASAR_EPHEMERIS_DIR) + "/de421.bsp");
    const double jd = 2451545.0;
    const auto earth = ephemeris->position_of(JplBody::Earth, jd);
    const auto sun = ephemeris->position_of(JplBody::Sun, jd);
    std::array<double, 3> to_sun{sun[0] - earth[0], sun[1] - earth[1], sun[2] - earth[2]};
    const double length =
        std::sqrt(to_sun[0] * to_sun[0] + to_sun[1] * to_sun[1] + to_sun[2] * to_sun[2]);
    to_sun[0] /= length;
    to_sun[1] /= length;
    to_sun[2] /= length;
    const double ra = std::atan2(to_sun[1], to_sun[0]);
    const double dec = std::asin(to_sun[2]);
    const double mjd = jd - 2400000.5;
    char par_text[512];
    std::snprintf(par_text, sizeof(par_text),
                  "PSRJ J0000+0000\nRAJ %.10f\nDECJ %.10f\nF0 100.0\nPEPOCH %.1f\n",
                  ra * 180.0 / M_PI, dec * 180.0 / M_PI, mjd);
    const ParFile par = parse_par(par_text);
    const MJD epoch = MJD::from_double_days(mjd);

    const TimingModel with_shapiro(par, site_by_name("NANSHAN"), *ephemeris);
    TimingModelOptions no_shapiro;
    no_shapiro.include_shapiro = false;
    const TimingModel without(par, site_by_name("NANSHAN"), *ephemeris, no_shapiro);

    const double difference =
        wrapped(with_shapiro.observed_phase_turns(epoch) - without.observed_phase_turns(epoch));
    // Near superior conjunction the Shapiro delay approaches its maximum
    // (~120 us), i.e. ~0.012 turns at 100 Hz.
    CHECK(std::fabs(difference) > 0.002);
    CHECK(std::fabs(difference) < 0.05);
}

TEST_CASE("Proper motion and parallax enter the timing model", "[timing][predict]") {
    const auto ephemeris =
        JplEphemeris::from_file(std::string(PHASAR_EPHEMERIS_DIR) + "/de421.bsp");
    const MJD epoch = MJD::from_double_days(54999.5);

    const std::string pm_text = "PSRJ J0000+0000\nRAJ 19:32:00\nDECJ +10:59:00\n"
                                "F0 100.0\nPEPOCH 51544.5\nPOSEPOCH 51544.5\n"
                                "PMRA 1000.0\nPMDEC 0.0\n";
    const ParFile pm_par = parse_par(pm_text);
    const TimingModel with_pm(pm_par, site_by_name("NANSHAN"), *ephemeris);
    TimingModelOptions no_pm;
    no_pm.apply_proper_motion = false;
    const TimingModel without_pm(pm_par, site_by_name("NANSHAN"), *ephemeris, no_pm);
    const double pm_difference =
        wrapped(with_pm.observed_phase_turns(epoch) - without_pm.observed_phase_turns(epoch));
    // 1000 mas/yr over ~9.5 yr is ~9.5 arcsec of direction change, which
    // moves the Roemer delay by tens of milliseconds (hundreds of turns at
    // 100 Hz; check the wrapped difference is substantial).
    CHECK(std::fabs(pm_difference) > 1e-3);
    CHECK(pm_difference == Catch::Approx(0.0).margin(0.5));

    const std::string px_text = "PSRJ J0000+0000\nRAJ 19:32:00\nDECJ +10:59:00\n"
                                "F0 100.0\nPEPOCH 51544.5\nPX 100.0\n";
    const ParFile px_par = parse_par(px_text);
    const TimingModel with_px(px_par, site_by_name("NANSHAN"), *ephemeris);
    TimingModelOptions no_px;
    no_px.apply_parallax = false;
    const TimingModel without_px(px_par, site_by_name("NANSHAN"), *ephemeris, no_px);
    double max_px_difference = 0.0;
    for (int k = 0; k < 4; ++k) {
        const MJD e = MJD::from_double_days(51544.5 + 91.0 * k);
        const double d = std::fabs(
            wrapped(with_px.observed_phase_turns(e) - without_px.observed_phase_turns(e)));
        max_px_difference = std::max(max_px_difference, d);
    }
    // 100 mas parallax gives up to ~0.12 ms of timing parallax: ~0.012 turns
    // at 100 Hz.
    CHECK(max_px_difference > 1e-4);
    CHECK(max_px_difference < 0.05);
}
