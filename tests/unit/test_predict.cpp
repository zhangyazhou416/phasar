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

TEST_CASE("ClockTable::from_files chains tables by summing their corrections",
          "[timing][predict]") {
    const auto path_a = std::filesystem::temp_directory_path() / "phasar_chain_a.clk";
    const auto path_b = std::filesystem::temp_directory_path() / "phasar_chain_b.clk";
    {
        std::ofstream out(path_a);
        out << "# observatory -> GPS\n"
               "60000.0 0.001\n"
               "60002.0 0.003\n";
    }
    {
        std::ofstream out(path_b);
        out << "# GPS -> UTC, with tempo2-style trailing columns\n"
               "60000.0 -0.0005 # comment\n"
               "60002.0 -0.0005 1e-6 extra\n";
    }
    const ClockTable chained = ClockTable::from_files({path_a, path_b});
    CHECK(chained.correction_seconds(60000.0) == Catch::Approx(0.0005));
    CHECK(chained.correction_seconds(60001.0) == Catch::Approx(0.0015));
    CHECK(chained.correction_seconds(60002.0) == Catch::Approx(0.0025));
    std::filesystem::remove(path_a);
    std::filesystem::remove(path_b);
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

TEST_CASE("parse_par reads DD binary, glitch and solar-wind parameters",
          "[timing][predict]") {
    const std::string dd_text =
        "PSRJ J0000+0000\nRAJ 00:00:00\nDECJ 00:00:00\nF0 10.0\nPEPOCH 55000.0\n"
        "BINARY DD\nA1 10.0\nPB 1.0\nECC 0.1\nOM 30.0\nT0 55000.0\n"
        "OMDOT 0.5\nPBDOT 1e-12\nGAMMA 0.002\nM2 0.2\nSINI 0.8\n"
        "A1DOT 1e-12\nEDOT -1e-15\nNE_SW 6.5\nSWM 0\n"
        "GLEP_2 55020.0\nGLF0_2 3e-7\n"
        "GLEP_1 55010.0\nGLPH_1 0.25\nGLF0_1 1e-6\nGLF1_1 1e-12\n"
        "GLF2_1 1e-20\nGLF0D_1 2e-7\nGLTD_1 100.0\n"
        "GLF0D2_1 3e-8\nGLTD2_1 10.0\nGLF0D3_1 4e-9\nGLTD3_1 1.0\n";
    const ParFile par = parse_par(dd_text);
    CHECK(par.binary == ParFile::Binary::DD);
    CHECK(par.omdot_deg_per_yr == Catch::Approx(0.5));
    CHECK(par.pbdot == Catch::Approx(1e-12));
    CHECK(par.gamma_s == Catch::Approx(0.002));
    CHECK(par.m2_solar == Catch::Approx(0.2));
    CHECK(par.sini == Catch::Approx(0.8));
    CHECK(par.a1dot == Catch::Approx(1e-12));
    CHECK(par.edot_per_s == Catch::Approx(-1e-15));
    CHECK(par.ne_sw_cm3 == Catch::Approx(6.5));
    REQUIRE(par.glitches.size() == 2);
    // Glitches are sorted by epoch regardless of par file order.
    CHECK(par.glitches[0].epoch_mjd == Catch::Approx(55010.0));
    CHECK(par.glitches[0].phase_turns == Catch::Approx(0.25));
    CHECK(par.glitches[0].f0_hz == Catch::Approx(1e-6));
    CHECK(par.glitches[0].f1_hz_per_s == Catch::Approx(1e-12));
    CHECK(par.glitches[0].f2_hz_per_s2 == Catch::Approx(1e-20));
    CHECK(par.glitches[0].f0d_hz == Catch::Approx(2e-7));
    CHECK(par.glitches[0].td_days == Catch::Approx(100.0));
    CHECK(par.glitches[0].f0d2_hz == Catch::Approx(3e-8));
    CHECK(par.glitches[0].td2_days == Catch::Approx(10.0));
    CHECK(par.glitches[0].f0d3_hz == Catch::Approx(4e-9));
    CHECK(par.glitches[0].td3_days == Catch::Approx(1.0));
    CHECK(par.glitches[1].epoch_mjd == Catch::Approx(55020.0));
    CHECK(par.glitches[1].f0_hz == Catch::Approx(3e-7));
}

namespace {

/// Arrival-time delay introduced by the binary model, measured in seconds
/// as the phase difference between a model with the binary and otherwise
/// identical isolated-pulsar model (F0 = 1e-4 Hz so a delay of tens of
/// seconds stays far from a phase wrap).
double binary_delay_seconds(const TimingModel& with_binary,
                            const TimingModel& isolated,
                            const MJD& epoch) {
    const double phase_binary = with_binary.observed_phase_turns(epoch);
    const double phase_isolated = isolated.observed_phase_turns(epoch);
    // The binary delay is subtracted from the arrival time, so the phase with
    // the binary is smaller by F0 * delay.
    return (phase_isolated - phase_binary) / 1.0e-4;
}

/// Time elapsed since the binary reference epoch as seen by the binary
/// model (the TDB arrival time after the Roemer/Shapiro step).
double days_since_binary_epoch(const TimingModel& isolated, const MJD& epoch,
                               double reference_mjd) {
    const auto split = isolated.barycentric_tdb_split(epoch);
    const double ref_day = std::floor(reference_mjd);
    const double ref_frac = reference_mjd - ref_day;
    return (static_cast<double>(split.first) - ref_day) + (split.second - ref_frac);
}

} // namespace

TEST_CASE("DD binary model matches the Damour-Deruelle delay equations",
          "[timing][predict]") {
    const auto ephemeris =
        JplEphemeris::from_file(std::string(PHASAR_EPHEMERIS_DIR) + "/de421.bsp");
    const ObservatorySite site = site_by_name("NANSHAN");
    const MJD epoch = MJD::from_double_days(55001.3);
    const std::string base =
        "PSRJ J0000+0000\nRAJ 19:32:00\nDECJ +10:59:00\nF0 1.0e-4\nPEPOCH 55000.0\n";

    // Isolated reference model with the same spin/astrometry.
    const TimingModel isolated(parse_par(base), site, *ephemeris);

    // Circular orbit with omega = 0: analytic DD delay is
    // x sinE [1 - an x cosE + (an x)^2 (cos^2 E - 0.5 sin^2 E)].
    const std::string circular_text =
        base + "BINARY DD\nA1 10.0\nPB 1.0\nECC 0.0\nOM 0.0\nT0 55000.5\n";
    const ParFile circular_par = parse_par(circular_text);
    const TimingModel circular(circular_par, site, *ephemeris);
    const double dt_days = days_since_binary_epoch(isolated, epoch, circular_par.t0_mjd);
    const double pb_seconds = circular_par.pb_days * 86400.0;
    const double an = 2.0 * M_PI / pb_seconds;
    const double e_angle = 2.0 * M_PI * dt_days / circular_par.pb_days;
    const double x = circular_par.a1_lt_s;
    const double sin_e = std::sin(e_angle);
    const double cos_e = std::cos(e_angle);
    const double expected_circular =
        x * sin_e *
        (1.0 - an * x * cos_e +
         an * an * x * x * (cos_e * cos_e - 0.5 * sin_e * sin_e));
    CHECK(binary_delay_seconds(circular, isolated, epoch) ==
          Catch::Approx(expected_circular).margin(1e-8));

    // GAMMA adds to the projected semi-major axis for omega = 0:
    // beta_gamma = x + gamma.
    const std::string gamma_text =
        base + "BINARY DD\nA1 10.0\nPB 1.0\nECC 0.0\nOM 0.0\nT0 55000.5\n"
               "GAMMA 0.003\n";
    const ParFile gamma_par = parse_par(gamma_text);
    const TimingModel gamma_model(gamma_par, site, *ephemeris);
    const double x_gamma = x + gamma_par.gamma_s;
    const double expected_gamma =
        x_gamma * sin_e *
        (1.0 - an * x_gamma * cos_e +
         an * an * x_gamma * x_gamma * (cos_e * cos_e - 0.5 * sin_e * sin_e));
    CHECK(binary_delay_seconds(gamma_model, isolated, epoch) ==
          Catch::Approx(expected_gamma).margin(1e-8));

    // M2/SINI only add the companion Shapiro term
    // ds = -2 (GM_sun / c^3) M2 ln(1 - SINI sinE) to the circular delay.
    const std::string shapiro_text =
        base + "BINARY DD\nA1 10.0\nPB 1.0\nECC 0.0\nOM 0.0\nT0 55000.5\n"
               "M2 0.2\nSINI 0.8\n";
    const ParFile shapiro_par = parse_par(shapiro_text);
    const TimingModel shapiro_model(shapiro_par, site, *ephemeris);
    const double shapiro_extra =
        binary_delay_seconds(shapiro_model, isolated, epoch) -
        binary_delay_seconds(circular, isolated, epoch);
    const double gm_sun_over_c3 = 4.925490947e-6;
    const double expected_ds =
        -2.0 * 0.2 * gm_sun_over_c3 * std::log(1.0 - 0.8 * sin_e);
    CHECK(shapiro_extra == Catch::Approx(expected_ds).margin(1e-8));

    // Every post-Keplerian secular parameter must leave a measurable
    // imprint on an eccentric DD orbit.
    const std::string eccentric_text =
        base + "BINARY DD\nA1 10.0\nPB 2.0\nECC 0.2\nOM 30.0\nT0 55000.0\n";
    const MJD eccentric_epoch = MJD::from_double_days(55000.8);
    const TimingModel eccentric(parse_par(eccentric_text), site, *ephemeris);
    const double baseline = binary_delay_seconds(eccentric, isolated, eccentric_epoch);
    auto check_perturbs = [&](const std::string& extra) {
        const TimingModel model(parse_par(eccentric_text + extra), site, *ephemeris);
        const double changed = binary_delay_seconds(model, isolated, eccentric_epoch);
        INFO("parameter line: " << extra);
        CHECK(std::fabs(changed - baseline) > 1e-7);
        CHECK(std::fabs(changed - baseline) < 1.0);
    };
    check_perturbs("GAMMA 0.002\n");
    check_perturbs("OMDOT 1.0\n");
    check_perturbs("PBDOT 1.0e-4\n");
    check_perturbs("A1DOT 1.0e-8\n");
    check_perturbs("EDOT 1.0e-9\n");
    check_perturbs("M2 0.2\nSINI 0.8\n");
}

TEST_CASE("ELL1 and ELL1H binary models match their Laplace/harmonic delays",
          "[timing][predict]") {
    const auto ephemeris =
        JplEphemeris::from_file(std::string(PHASAR_EPHEMERIS_DIR) + "/de421.bsp");
    const ObservatorySite site = site_by_name("NANSHAN");
    const std::string base =
        "PSRJ J0000+0000\nRAJ 19:32:00\nDECJ +10:59:00\nF0 1.0e-4\nPEPOCH 55000.0\n";
    const MJD epoch = MJD::from_double_days(55001.3);
    const TimingModel isolated(parse_par(base), site, *ephemeris);

    const std::string ell1_text =
        base + "BINARY ELL1\nA1 5.0\nPB 0.7\nTASC 55000.2\n"
               "EPS1 1.0e-3\nEPS2 2.0e-3\n";
    const ParFile ell1_par = parse_par(ell1_text);
    const TimingModel ell1(ell1_par, site, *ephemeris);
    const double dt_days = days_since_binary_epoch(isolated, epoch, ell1_par.tasc_mjd);
    const double pb_seconds = ell1_par.pb_days * 86400.0;
    const double an = 2.0 * M_PI / pb_seconds;
    const double phase = 2.0 * M_PI * std::fmod(dt_days, ell1_par.pb_days) / ell1_par.pb_days;
    const double x = ell1_par.a1_lt_s;
    const double e1 = ell1_par.eps1;
    const double e2 = ell1_par.eps2;
    const double dre =
        x * (std::sin(phase) -
             0.5 * (e1 * std::cos(2.0 * phase) - e2 * std::sin(2.0 * phase)));
    const double drep = x * std::cos(phase);
    const double drepp = -x * std::sin(phase);
    const double expected_ell1 =
        dre * (1.0 - an * drep + (an * drep) * (an * drep) +
               0.5 * an * an * dre * drepp);
    CHECK(binary_delay_seconds(ell1, isolated, epoch) ==
          Catch::Approx(expected_ell1).margin(1e-8));

    // ELL1 Shapiro delay (M2/SINI) is additive and does not alter the
    // Roemer term.
    const TimingModel ell1_shapiro(
        parse_par(ell1_text + "M2 0.2\nSINI 0.8\n"), site, *ephemeris);
    const double shapiro_extra =
        binary_delay_seconds(ell1_shapiro, isolated, epoch) -
        binary_delay_seconds(ell1, isolated, epoch);
    const double gm_sun_over_c3 = 4.925490947e-6;
    const double expected_shapiro =
        -2.0 * 0.2 * gm_sun_over_c3 * std::log(1.0 - 0.8 * std::sin(phase));
    CHECK(shapiro_extra == Catch::Approx(expected_shapiro).margin(1e-8));
}

TEST_CASE("ELL1H harmonic Shapiro modes match Freire & Wex formulas",
          "[timing][predict]") {
    const auto ephemeris =
        JplEphemeris::from_file(std::string(PHASAR_EPHEMERIS_DIR) + "/de421.bsp");
    const ObservatorySite site = site_by_name("NANSHAN");
    const std::string base =
        "PSRJ J0000+0000\nRAJ 19:32:00\nDECJ +10:59:00\nF0 1.0e-4\nPEPOCH 55000.0\n";
    const MJD epoch = MJD::from_double_days(55001.3);
    const TimingModel isolated(parse_par(base), site, *ephemeris);

    const std::string ell1_text =
        base + "BINARY ELL1\nA1 5.0\nPB 0.7\nTASC 55000.2\n"
               "EPS1 1.0e-3\nEPS2 2.0e-3\n";
    const ParFile ell1_par = parse_par(ell1_text);
    const TimingModel ell1(ell1_par, site, *ephemeris);
    const double dt_days = days_since_binary_epoch(isolated, epoch, 55000.2);
    const double phase =
        2.0 * M_PI * std::fmod(dt_days, 0.7) / 0.7;
    const double base_delay = binary_delay_seconds(ell1, isolated, epoch);

    auto harmonic_extra = [&](const std::string& binary_lines) {
        const ParFile par = parse_par(base + binary_lines);
        REQUIRE(par.binary == ParFile::Binary::ELL1H);
        const TimingModel model(par, site, *ephemeris);
        return binary_delay_seconds(model, isolated, epoch) - base_delay;
    };

    const std::string kepler =
        "BINARY ELL1H\nA1 5.0\nPB 0.7\nTASC 55000.2\n"
        "EPS1 1.0e-3\nEPS2 2.0e-3\n";
    const double h3 = 1.0e-6;
    const double h4 = 2.0e-7;

    // Mode 0: only H3.
    CHECK(harmonic_extra(kepler + "H3 1.0e-6\n") ==
          Catch::Approx(-(4.0 / 3.0) * h3 * std::sin(3.0 * phase)).margin(1e-9));

    // Mode 1: H3 + STIG.
    const double stig = 0.5;
    const double sigma = stig;
    const double brace = 1.0 + sigma * sigma - 2.0 * sigma * std::sin(phase);
    const double log_harmonic =
        std::log(brace) + 2.0 * sigma * std::sin(phase) -
        sigma * sigma * std::cos(2.0 * phase);
    const double expected_mode1 = -2.0 * (h3 / (sigma * sigma * sigma)) * log_harmonic;
    CHECK(harmonic_extra(kepler + "H3 1.0e-6\nSTIG 0.5\n") ==
          Catch::Approx(expected_mode1).margin(1e-9));

    // Mode 2: H3 + H4.
    const double expected_mode2 =
        -(4.0 / 3.0) * h3 * std::sin(3.0 * phase) + h4 * std::cos(4.0 * phase);
    CHECK(harmonic_extra(kepler + "H3 1.0e-6\nH4 2.0e-7\n") ==
          Catch::Approx(expected_mode2).margin(1e-9));

    // Mode 3: H3 + H4 + NHARM=6 adds the 5th and 6th harmonics.
    const double s = h4 / h3;
    const double series =
        s * std::sin(5.0 * phase) / 5.0 -
        (s * s / 6.0) * std::cos(6.0 * phase);
    const double expected_mode3 = expected_mode2 + 4.0 * h4 * series;
    CHECK(harmonic_extra(kepler + "H3 1.0e-6\nH4 2.0e-7\nNHARM 6\n") ==
          Catch::Approx(expected_mode3).margin(1e-9));
}

TEST_CASE("Glitch parameters add the tempo2 polynomial and exponential phase terms",
          "[timing][predict]") {
    const auto ephemeris =
        JplEphemeris::from_file(std::string(PHASAR_EPHEMERIS_DIR) + "/de421.bsp");
    const ObservatorySite site = site_by_name("NANSHAN");
    const std::string plain_text =
        "PSRJ J0000+0000\nRAJ 19:32:00\nDECJ +10:59:00\nF0 10.0\n"
        "PEPOCH 55000.0\nNE_SW 0.0\n";
    const std::string glitch_text =
        plain_text +
        "GLEP_1 55010.5\nGLPH_1 0.25\nGLF0_1 1.0e-5\nGLF1_1 2.0e-12\n"
        "GLF2_1 3.0e-20\nGLF0D_1 4.0e-6\nGLTD_1 100.0\n"
        "GLF0D2_1 5.0e-7\nGLTD2_1 10.0\nGLF0D3_1 6.0e-8\nGLTD3_1 1.0\n";
    const TimingModel plain(parse_par(plain_text), site, *ephemeris);
    const TimingModel glitched(parse_par(glitch_text), site, *ephemeris);

    // Before the glitch epoch the phase is unchanged.
    const MJD before = MJD::from_double_days(55009.0);
    CHECK(std::fabs(wrapped(glitched.observed_phase_turns(before) -
                            plain.observed_phase_turns(before))) < 1e-8);

    // After the glitch the added phase is the tempo2 expression evaluated
    // at the elapsed barycentric time since the glitch epoch.
    const MJD after = MJD::from_double_days(55020.0);
    const auto split = plain.barycentric_tdb_split(after);
    const double seconds_since_pepoch =
        (static_cast<double>(split.first) - 55000.0) * 86400.0 +
        split.second * 86400.0;
    const double dt = seconds_since_pepoch - (55010.5 - 55000.0) * 86400.0;
    double expected = 0.25 + 1.0e-5 * dt + 0.5 * 2.0e-12 * dt * dt +
                      (1.0 / 6.0) * 3.0e-20 * dt * dt * dt;
    auto decay_term = [&](double amplitude_hz, double tau_days) {
        const double tau_seconds = tau_days * 86400.0;
        return amplitude_hz * tau_seconds * (1.0 - std::exp(-dt / tau_seconds));
    };
    expected += decay_term(4.0e-6, 100.0) + decay_term(5.0e-7, 10.0) +
                decay_term(6.0e-8, 1.0);
    const double difference =
        glitched.observed_phase_turns(after) - plain.observed_phase_turns(after);
    CHECK(std::fabs(wrapped(difference - expected)) < 1e-7);
}

TEST_CASE("Spherical solar wind delay scales with NE_SW and 1/f^2",
          "[timing][predict]") {
    const auto ephemeris =
        JplEphemeris::from_file(std::string(PHASAR_EPHEMERIS_DIR) + "/de421.bsp");
    const ObservatorySite site = site_by_name("NANSHAN");
    const MJD epoch = MJD::from_double_days(55000.1);
    auto make_model = [&](double ne_sw) {
        char text[256];
        std::snprintf(text, sizeof(text),
                      "PSRJ J0000+0000\nRAJ 19:32:00\nDECJ +10:59:00\nF0 1.0\n"
                      "PEPOCH 55000.0\nDM 0.0\nNE_SW %.6f\n",
                      ne_sw);
        return TimingModel(parse_par(text), site, *ephemeris);
    };
    const TimingModel no_wind = make_model(0.0);
    const TimingModel half_wind = make_model(50.0);
    const TimingModel full_wind = make_model(100.0);

    auto phase_difference = [&](const TimingModel& a, double freq_mhz) {
        return wrapped(a.observed_phase_turns(epoch, freq_mhz) -
                       no_wind.observed_phase_turns(epoch, freq_mhz));
    };
    // The extra delay lowers the observed phase (pulse arrives later).
    const double diff_1400 = phase_difference(full_wind, 1400.0);
    const double diff_700 = phase_difference(full_wind, 700.0);
    const double half_1400 = phase_difference(half_wind, 1400.0);
    CHECK(diff_1400 < 0.0);
    CHECK(std::fabs(diff_1400) > 1e-8);
    CHECK(std::fabs(diff_1400) < 0.01);
    CHECK(diff_1400 == Catch::Approx(2.0 * half_1400).margin(1e-9));
    CHECK(diff_700 == Catch::Approx(4.0 * diff_1400).margin(1e-9));

    // At infinite frequency (freq_mhz = 0) the solar wind has no effect, and
    // include_solar_wind = false disables it at finite frequency too.
    CHECK(std::fabs(wrapped(full_wind.observed_phase_turns(epoch) -
                            no_wind.observed_phase_turns(epoch))) < 1e-12);
    TimingModelOptions disabled;
    disabled.include_solar_wind = false;
    const TimingModel wind_off(
        parse_par("PSRJ J0000+0000\nRAJ 19:32:00\nDECJ +10:59:00\nF0 1.0\n"
                  "PEPOCH 55000.0\nDM 0.0\nNE_SW 100.0\n"),
        site, *ephemeris, disabled);
    CHECK(std::fabs(wrapped(wind_off.observed_phase_turns(epoch, 1400.0) -
                            no_wind.observed_phase_turns(epoch, 1400.0))) < 1e-12);
}

namespace {

constexpr double kTauSun = 4.925490947e-6; // GM_sun / c^3, seconds
constexpr double kRad2Deg = 180.0 / M_PI;

/// GR mass quantities in geometric units (seconds): total mass m, pulsar
/// m1, companion m2, mean motion an (rad/s) and the Keplerian/relativistic
/// semi-major axes arr0/arr.
struct TestGrMasses {
    double m = 0.0, m1 = 0.0, m2 = 0.0;
    double an = 0.0;
    double arr0 = 0.0, arr = 0.0;
};

TestGrMasses test_gr_masses(double mtot_solar, double m2_solar, double pb_days) {
    TestGrMasses out;
    out.m = mtot_solar * kTauSun;
    out.m2 = m2_solar * kTauSun;
    out.m1 = out.m - out.m2;
    out.an = 2.0 * M_PI / (pb_days * 86400.0);
    out.arr0 = std::cbrt(out.m / (out.an * out.an));
    out.arr = out.arr0;
    for (int iteration = 0; iteration < 100; ++iteration) {
        const double next =
            out.arr0 * std::pow(1.0 + (out.m1 * out.m2 / (out.m * out.m) - 9.0) * 0.5 *
                                          out.m / out.arr,
                                2.0 / 3.0);
        if (std::fabs((next - out.arr) / next) < 1e-14) {
            out.arr = next;
            break;
        }
        out.arr = next;
    }
    return out;
}

/// GR orbital period derivative (dimensionless) from the masses.
double test_gr_pbdot(const TestGrMasses& g, double ecc) {
    const double one_minus_e2 = 1.0 - ecc * ecc;
    return -(96.0 * 2.0 * M_PI / 5.0) * std::pow(g.an, 5.0 / 3.0) *
           std::pow(one_minus_e2, -3.5) *
           (1.0 + (73.0 / 24.0) * ecc * ecc + (37.0 / 96.0) * std::pow(ecc, 4)) *
           g.m1 * g.m2 * std::pow(g.m, -1.0 / 3.0);
}

double test_gr_dr(const TestGrMasses& g) {
    return (3.0 * g.m1 * g.m1 + 6.0 * g.m1 * g.m2 + 2.0 * g.m2 * g.m2) / (g.arr * g.m);
}

double test_gr_dth(const TestGrMasses& g) {
    return (3.5 * g.m1 * g.m1 + 6.0 * g.m1 * g.m2 + 2.0 * g.m2 * g.m2) / (g.arr * g.m);
}

} // namespace

TEST_CASE("parse_par reads DDGR/T2/MSS, extra post-Keplerian keys and binary jumps",
          "[timing][predict]") {
    const std::string base =
        "PSRJ J0000+0000\nRAJ 00:00:00\nDECJ 00:00:00\nF0 10.0\nPEPOCH 55000.0\n"
        "A1 5.0\nPB 1.0\nECC 0.1\nOM 30.0\nT0 55000.0\n";
    const ParFile par = parse_par(
        base + "BINARY T2\nOMDOT 0.3\nPBDOT 1e-12\nXPBDOT 5e-13\nPB2DOT 1e-20\n"
               "EDOT -1e-15\nE2DOT 2e-20\nA1DOT 1e-12\nXDOT 1e-12\n"
               "A2DOT 3e-18\nX2DOT 3e-18\nMTOT 2.5\nM2 1.0\nGAMMA 0.001\nSINI 0.9\n"
               "AFAC 1.0\nA0 1e-7\nB0 -2e-7\nDR 1e-4\nDTHETA 2e-4\n"
               "SHAPMAX 1e-5\nORBPX 1.5\nOM2DOT 1e-18\nXOMDOT 0.1\n"
               "KOM 1.0\nKIN 2.0\n"
               "BPJEP_1 55010.0\nBPJPH_1 0.25\nBPJA1_1 1e-3\nBPJEC_1 1e-5\n"
               "BPJOM_1 0.5\nBPJPB_1 1e-6\n");
    CHECK(par.binary == ParFile::Binary::T2);
    CHECK(par.has_ecc);
    CHECK(par.has_t0);
    CHECK(par.xpbdot == Catch::Approx(5e-13));
    CHECK(par.pb2dot == Catch::Approx(1e-20));
    CHECK(par.x2dot == Catch::Approx(3e-18));
    CHECK(par.mtot_solar == Catch::Approx(2.5));
    CHECK(par.e2dot == Catch::Approx(2e-20));
    CHECK(par.om2dot == Catch::Approx(1e-18));
    CHECK(par.xomdot == Catch::Approx(0.1));
    CHECK(par.afac == Catch::Approx(1.0));
    CHECK(par.a0 == Catch::Approx(1e-7));
    CHECK(par.b0 == Catch::Approx(-2e-7));
    CHECK(par.dr == Catch::Approx(1e-4));
    CHECK(par.dth == Catch::Approx(2e-4));
    CHECK(par.shapmax == Catch::Approx(1e-5));
    CHECK(par.orbpx == Catch::Approx(1.5));
    CHECK(par.has_kom);
    CHECK(par.kom_deg == Catch::Approx(1.0));
    CHECK(par.has_kin);
    CHECK(par.kin_deg == Catch::Approx(2.0));
    REQUIRE(par.binary_jumps.size() == 1);
    CHECK(par.binary_jumps[0].epoch_mjd == Catch::Approx(55010.0));
    CHECK(par.binary_jumps[0].phase_turns == Catch::Approx(0.25));
    CHECK(par.binary_jumps[0].delta_a1 == Catch::Approx(1e-3));
    CHECK(par.binary_jumps[0].delta_ecc == Catch::Approx(1e-5));
    CHECK(par.binary_jumps[0].delta_om_deg == Catch::Approx(0.5));
    CHECK(par.binary_jumps[0].delta_pb_days == Catch::Approx(1e-6));

    CHECK(parse_par(base + "BINARY DDGR\nMTOT 1.4\nM2 0.2\n").binary ==
          ParFile::Binary::DDGR);
    CHECK(parse_par(base + "BINARY MSS\n").binary == ParFile::Binary::MSS);

    // T2 low-eccentricity branch (EPS1/EPS2 with TASC).
    const ParFile t2_ell1 = parse_par(
        "PSRJ J0000+0000\nRAJ 00:00:00\nDECJ 00:00:00\nF0 10.0\nPEPOCH 55000.0\n"
        "BINARY T2\nA1 5.0\nPB 1.0\nTASC 55000.0\nEPS1 1e-5\nEPS2 2e-5\n");
    CHECK(t2_ell1.binary == ParFile::Binary::T2);
    CHECK(t2_ell1.has_eps1);
    CHECK(t2_ell1.has_tasc);
    CHECK_FALSE(t2_ell1.has_ecc);

    // Missing essentials are rejected.
    CHECK_THROWS(parse_par(base + "BINARY DDGR\nM2 0.2\n"));   // no MTOT
    CHECK_THROWS(parse_par(base + "BINARY DDGR\nMTOT 1.4\nM2 1.4\n")); // M2 >= MTOT
    CHECK_THROWS(parse_par("PSRJ J0000+0000\nRAJ 00:00:00\nDECJ 00:00:00\n"
                           "F0 10.0\nPEPOCH 55000.0\nBINARY T2\nA1 5.0\nPB 1.0\n"
                           "T0 55000.0\nOM 30.0\n")); // neither ECC nor EPS1
}

TEST_CASE("DD and BT honour DR/DTHETA, XPBDOT and post-Keplerian terms",
          "[timing][predict]") {
    const auto ephemeris =
        JplEphemeris::from_file(std::string(PHASAR_EPHEMERIS_DIR) + "/de421.bsp");
    const ObservatorySite site = site_by_name("NANSHAN");
    const MJD epoch = MJD::from_double_days(55000.8);
    const std::string base =
        "PSRJ J0000+0000\nRAJ 19:32:00\nDECJ +10:59:00\nF0 1.0e-4\nPEPOCH 55000.0\n";
    const TimingModel isolated(parse_par(base), site, *ephemeris);

    // BT classical limit (circular orbit, no post-Keplerian terms) is
    // x sin(phi) (1 - an x cos(phi)).
    const std::string bt_text = base + "BINARY BT\nA1 10.0\nPB 1.0\nECC 0.0\nOM 0.0\nT0 55000.0\n";
    const TimingModel bt(parse_par(bt_text), site, *ephemeris);
    const double dt_days = days_since_binary_epoch(isolated, epoch, 55000.0);
    const double pb_seconds = 86400.0;
    const double an = 2.0 * M_PI / pb_seconds;
    const double phi = 2.0 * M_PI * std::fmod(dt_days, 1.0);
    const double expected_bt = 10.0 * std::sin(phi) * (1.0 - an * 10.0 * std::cos(phi));
    CHECK(binary_delay_seconds(bt, isolated, epoch) ==
          Catch::Approx(expected_bt).margin(1e-7));
    // Post-Keplerian BT terms perturb the delay.
    const double bt_base = binary_delay_seconds(bt, isolated, epoch);
    for (const char* line : {"GAMMA 0.002\n", "PBDOT 1e-4\n", "A1DOT 1e-8\n",
                             "OMDOT 1.0\n"}) {
        const TimingModel changed(parse_par(bt_text + line), site, *ephemeris);
        const double difference = binary_delay_seconds(changed, isolated, epoch) - bt_base;
        INFO("BT parameter line: " << line);
        CHECK(std::fabs(difference) > 1e-7);
        CHECK(std::fabs(difference) < 1.0);
    }

    // DD extra relativistic parameters: DR, DTHETA, XPBDOT.
    const std::string dd_text =
        base + "BINARY DD\nA1 10.0\nPB 2.0\nECC 0.2\nOM 30.0\nT0 55000.0\n";
    const TimingModel dd_base(parse_par(dd_text), site, *ephemeris);
    const double base_delay = binary_delay_seconds(dd_base, isolated, epoch);
    for (const char* line : {"DR 1.0e-3\n", "DTHETA 2.0e-3\n", "XPBDOT 1.0e-5\n"}) {
        const TimingModel changed(parse_par(dd_text + line), site, *ephemeris);
        const double difference = binary_delay_seconds(changed, isolated, epoch) - base_delay;
        INFO("DD parameter line: " << line);
        CHECK(std::fabs(difference) > 1e-8);
        CHECK(std::fabs(difference) < 1.0);
    }
}

TEST_CASE("DDGR equals DD with GR post-Keplerian parameters",
          "[timing][predict]") {
    const auto ephemeris =
        JplEphemeris::from_file(std::string(PHASAR_EPHEMERIS_DIR) + "/de421.bsp");
    const ObservatorySite site = site_by_name("NANSHAN");
    const std::string base =
        "PSRJ J0000+0000\nRAJ 19:32:00\nDECJ +10:59:00\nF0 1.0e-4\nPEPOCH 55000.0\n";
    const TimingModel isolated(parse_par(base), site, *ephemeris);

    const double mtot_solar = 2.6, m2_solar = 0.4, pb_days = 1.0, ecc = 0.2, a1 = 1.0;
    const TestGrMasses g = test_gr_masses(mtot_solar, m2_solar, pb_days);
    const double one_minus_e2 = 1.0 - ecc * ecc;
    // DDGR uses the Keplerian semi-major axis arr0 for xk and gamma.
    const double xk = 3.0 * g.m / (g.arr0 * one_minus_e2);
    const double gamma = ecc * g.m2 * (g.m1 + 2.0 * g.m2) / (g.an * g.arr0 * g.m);
    const double pbdot = test_gr_pbdot(g, ecc);
    const double dr = test_gr_dr(g);
    const double dth = test_gr_dth(g);
    const double si = a1 / (g.arr * g.m2 / g.m);
    REQUIRE(si > 0.0);
    REQUIRE(si < 1.0);

    char extra[512];
    std::snprintf(extra, sizeof(extra),
                  "OMDOT %.15g\nGAMMA %.15g\nPBDOT %.15g\nDR %.15g\nDTHETA %.15g\n"
                  "M2 %.15g\nSINI %.15g\n",
                  xk * g.an * kRad2Deg * 365.25 * 86400.0, gamma, pbdot, dr, dth,
                  m2_solar, si);
    const std::string dd_text =
        base + "BINARY DD\nA1 1.0\nPB 1.0\nECC 0.2\nOM 30.0\nT0 55000.0\n"
               "A1DOT 1.0e-12\nEDOT -1.0e-15\n" + extra;
    // PBDOT in a DDGR par is ignored: GR supplies the value.
    const std::string ddgr_text =
        base + "BINARY DDGR\nA1 1.0\nPB 1.0\nECC 0.2\nOM 30.0\nT0 55000.0\n"
               "A1DOT 1.0e-12\nEDOT -1.0e-15\nMTOT 2.6\nM2 0.4\nPBDOT 1.0e-3\n";
    const TimingModel dd(parse_par(dd_text), site, *ephemeris);
    const TimingModel ddgr(parse_par(ddgr_text), site, *ephemeris);

    for (int k = 0; k < 6; ++k) {
        const MJD epoch = MJD::from_double_days(55000.0 + 0.173 * k);
        CHECK(binary_delay_seconds(ddgr, isolated, epoch) ==
              Catch::Approx(binary_delay_seconds(dd, isolated, epoch)).margin(1e-8));
    }
}

TEST_CASE("MSS matches DD in the circular limit and honours its extra terms",
          "[timing][predict]") {
    const auto ephemeris =
        JplEphemeris::from_file(std::string(PHASAR_EPHEMERIS_DIR) + "/de421.bsp");
    const ObservatorySite site = site_by_name("NANSHAN");
    const MJD epoch = MJD::from_double_days(55001.3);
    const std::string base =
        "PSRJ J0000+0000\nRAJ 19:32:00\nDECJ +10:59:00\nF0 1.0e-4\nPEPOCH 55000.0\n";
    const TimingModel isolated(parse_par(base), site, *ephemeris);

    // Circular orbit: MSS's accumulated-anomaly derivatives reduce to the
    // linear DD time derivatives when OM2DOT/X2DOT/E2DOT and the extra
    // delays are zero.
    const std::string common =
        "A1 5.0\nPB 1.0\nECC 0.0\nOM 0.0\nT0 55000.0\n"
        "OMDOT 0.2\nA1DOT 1.0e-12\nGAMMA 0.002\nM2 0.2\nSINI 0.8\n"
        "DR 1.0e-4\nDTHETA 2.0e-4\n";
    const TimingModel dd(parse_par(base + "BINARY DD\n" + common), site, *ephemeris);
    const TimingModel mss(parse_par(base + "BINARY MSS\n" + common), site, *ephemeris);
    CHECK(binary_delay_seconds(mss, isolated, epoch) ==
          Catch::Approx(binary_delay_seconds(dd, isolated, epoch)).margin(1e-8));

    // Eccentric base for the extra MSS terms.
    const std::string mss_text =
        base + "BINARY MSS\nA1 5.0\nPB 1.0\nECC 0.2\nOM 30.0\nT0 55000.0\n"
               "SINI 0.8\nM2 0.2\n";
    const TimingModel mss_base(parse_par(mss_text), site, *ephemeris);
    const double base_delay = binary_delay_seconds(mss_base, isolated, epoch);
    struct Perturbation {
        const char* line;
    };
    const Perturbation perturbations[] = {
        {"E2DOT 1.0e5\n"}, {"X2DOT 1.0e7\n"}, {"OM2DOT 1.0e7\n"},
        {"A0 1.0e-3\n"}, {"B0 1.0e-3\n"}, {"SHAPMAX 1.0e-2\n"},
        {"ORBPX 1.0e8\n"},
    };
    for (const Perturbation& perturbation : perturbations) {
        const TimingModel changed(parse_par(mss_text + perturbation.line), site, *ephemeris);
        const double difference =
            binary_delay_seconds(changed, isolated, epoch) - base_delay;
        INFO("MSS parameter line: " << perturbation.line);
        CHECK(std::fabs(difference) > 1e-7);
        CHECK(std::fabs(difference) < 1.0);
    }
}

TEST_CASE("T2 reduces to DD/ELL1/ELL1H and implements GR and binary jumps",
          "[timing][predict]") {
    const auto ephemeris =
        JplEphemeris::from_file(std::string(PHASAR_EPHEMERIS_DIR) + "/de421.bsp");
    const ObservatorySite site = site_by_name("NANSHAN");
    const std::string base =
        "PSRJ J0000+0000\nRAJ 19:32:00\nDECJ +10:59:00\nF0 1.0e-4\nPEPOCH 55000.0\n";
    const TimingModel isolated(parse_par(base), site, *ephemeris);

    // 1) Eccentric branch with no post-Keplerian terms equals DD.
    const std::string dd_text =
        base + "BINARY DD\nA1 10.0\nPB 2.0\nECC 0.3\nOM 40.0\nT0 55000.0\n";
    const std::string t2_text =
        base + "BINARY T2\nA1 10.0\nPB 2.0\nECC 0.3\nOM 40.0\nT0 55000.0\n";
    const TimingModel dd(parse_par(dd_text), site, *ephemeris);
    const TimingModel t2(parse_par(t2_text), site, *ephemeris);
    for (int k = 0; k < 5; ++k) {
        const MJD epoch = MJD::from_double_days(55000.0 + 0.31 * k);
        CHECK(binary_delay_seconds(t2, isolated, epoch) ==
              Catch::Approx(binary_delay_seconds(dd, isolated, epoch)).margin(1e-8));
    }

    // 2) Low-eccentricity branch equals ELL1.
    const std::string ell1_common = "A1 5.0\nPB 0.7\nTASC 55000.2\nEPS1 1.0e-3\nEPS2 2.0e-3\n";
    const TimingModel ell1(parse_par(base + "BINARY ELL1\n" + ell1_common), site, *ephemeris);
    const TimingModel t2_ell1(parse_par(base + "BINARY T2\n" + ell1_common), site, *ephemeris);
    // 3) With harmonic Shapiro terms the T2 ELL1 branch equals ELL1H.
    const TimingModel ell1h_h3(
        parse_par(base + "BINARY ELL1H\n" + ell1_common + "H3 1.0e-6\n"), site, *ephemeris);
    const TimingModel t2_h3(
        parse_par(base + "BINARY T2\n" + ell1_common + "H3 1.0e-6\n"), site, *ephemeris);
    const TimingModel ell1h_stig(
        parse_par(base + "BINARY ELL1H\n" + ell1_common + "H3 1.0e-6\nSTIG 0.5\n"),
        site, *ephemeris);
    const TimingModel t2_stig(
        parse_par(base + "BINARY T2\n" + ell1_common + "H3 1.0e-6\nSTIG 0.5\n"),
        site, *ephemeris);
    const TimingModel ell1h_h4(
        parse_par(base + "BINARY ELL1H\n" + ell1_common +
                  "H3 1.0e-6\nH4 2.0e-7\nNHARM 6\n"),
        site, *ephemeris);
    const TimingModel t2_h4(
        parse_par(base + "BINARY T2\n" + ell1_common +
                  "H3 1.0e-6\nH4 2.0e-7\nNHARM 6\n"),
        site, *ephemeris);
    for (int k = 0; k < 5; ++k) {
        const MJD epoch = MJD::from_double_days(55000.0 + 0.31 * k);
        CHECK(binary_delay_seconds(t2_ell1, isolated, epoch) ==
              Catch::Approx(binary_delay_seconds(ell1, isolated, epoch)).margin(1e-8));
        CHECK(binary_delay_seconds(t2_h3, isolated, epoch) ==
              Catch::Approx(binary_delay_seconds(ell1h_h3, isolated, epoch)).margin(1e-8));
        CHECK(binary_delay_seconds(t2_stig, isolated, epoch) ==
              Catch::Approx(binary_delay_seconds(ell1h_stig, isolated, epoch)).margin(1e-8));
        CHECK(binary_delay_seconds(t2_h4, isolated, epoch) ==
              Catch::Approx(binary_delay_seconds(ell1h_h4, isolated, epoch)).margin(1e-8));
    }

    // 4) A0/B0 aberration delay: circular orbit with omega = 0 gives
    // da = A0 sin(ae) + B0 cos(ae) with ae the accumulated true anomaly.
    const MJD epoch = MJD::from_double_days(55001.3);
    const std::string t2_circ =
        base + "BINARY T2\nA1 10.0\nPB 1.0\nECC 0.0\nOM 0.0\nT0 55000.0\n";
    const TimingModel circ_base(parse_par(t2_circ), site, *ephemeris);
    const TimingModel circ_ab(
        parse_par(t2_circ + "A0 1.0e-3\nB0 2.0e-3\n"), site, *ephemeris);
    const double dt_days = days_since_binary_epoch(isolated, epoch, 55000.0);
    const double ae = 2.0 * M_PI * dt_days / 1.0;
    const double expected_da = 1.0e-3 * std::sin(ae) + 2.0e-3 * std::cos(ae);
    const double observed_da = binary_delay_seconds(circ_ab, isolated, epoch) -
                               binary_delay_seconds(circ_base, isolated, epoch);
    CHECK(observed_da == Catch::Approx(expected_da).margin(1e-8));

    // 5) MTOT/M2: T2 calcGR equals DD with the GR parameters (xk and gamma
    // use the corrected arr in T2).
    const double mtot_solar = 2.6, m2_solar = 0.4, ecc = 0.2, a1 = 1.0;
    const TestGrMasses g = test_gr_masses(mtot_solar, m2_solar, 1.0);
    const double one_minus_e2 = 1.0 - ecc * ecc;
    const double xk_t2 = 3.0 * g.m / (g.arr * one_minus_e2);
    const double gamma_t2 = ecc * g.m2 * (g.m1 + 2.0 * g.m2) / (g.an * g.arr * g.m);
    const double pbdot = test_gr_pbdot(g, ecc);
    const double dr = test_gr_dr(g);
    const double dth = test_gr_dth(g);
    const double si = a1 / (g.arr * g.m2 / g.m);
    char extra[512];
    std::snprintf(extra, sizeof(extra),
                  "OMDOT %.15g\nGAMMA %.15g\nPBDOT %.15g\nDR %.15g\nDTHETA %.15g\n"
                  "M2 %.15g\nSINI %.15g\n",
                  xk_t2 * g.an * kRad2Deg * 365.25 * 86400.0, gamma_t2, pbdot, dr, dth,
                  m2_solar, si);
    const TimingModel dd_gr(
        parse_par(base + "BINARY DD\nA1 1.0\nPB 1.0\nECC 0.2\nOM 30.0\nT0 55000.0\n" + extra),
        site, *ephemeris);
    const TimingModel t2_gr(
        parse_par(base + "BINARY T2\nA1 1.0\nPB 1.0\nECC 0.2\nOM 30.0\nT0 55000.0\n"
                          "MTOT 2.6\nM2 0.4\n"),
        site, *ephemeris);
    for (int k = 0; k < 5; ++k) {
        const MJD e = MJD::from_double_days(55000.0 + 0.27 * k);
        CHECK(binary_delay_seconds(t2_gr, isolated, e) ==
              Catch::Approx(binary_delay_seconds(dd_gr, isolated, e)).margin(1e-8));
    }

    // 6) Binary phase jumps: BPJPH adds a delay of BPJPH/F0 (negative phase
    // shift) once the jump epoch has passed.
    const std::string jump_text =
        t2_text + "BPJEP_1 55010.0\nBPJPH_1 0.25\n";
    const TimingModel jump(parse_par(jump_text), site, *ephemeris);
    const MJD before = MJD::from_double_days(55005.0);
    const MJD after = MJD::from_double_days(55015.0);
    CHECK(std::fabs(wrapped(jump.observed_phase_turns(before) -
                            t2.observed_phase_turns(before))) < 1e-9);
    CHECK(wrapped(jump.observed_phase_turns(after) - t2.observed_phase_turns(after)) ==
          Catch::Approx(-0.25).margin(1e-5));

    // BPJA1 modifies the projected orbit after the jump epoch only.
    const TimingModel jump_a1(parse_par(t2_text + "BPJEP_1 55010.0\nBPJA1_1 0.5\n"),
                              site, *ephemeris);
    CHECK(std::fabs(wrapped(jump_a1.observed_phase_turns(before) -
                            t2.observed_phase_turns(before))) < 1e-9);
    const double a1_shift =
        binary_delay_seconds(jump_a1, isolated, after) -
        binary_delay_seconds(t2, isolated, after);
    CHECK(std::fabs(a1_shift) > 1e-3);
    CHECK(std::fabs(a1_shift) < 1.0);
}
