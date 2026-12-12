#include <cmath>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "phasar/core/archive.hpp"
#include "phasar/core/error.hpp"
#include "phasar/core/predictor.hpp"
#include "phasar/ops/fft.hpp"
#include "phasar/timing/chebyshev.hpp"
#include "phasar/timing/fourier_shift.hpp"
#include "phasar/timing/polyco.hpp"
#include "phasar/timing/predictor.hpp"
#include "phasar/timing/toa.hpp"

namespace {

constexpr double kTwoPi       = 6.283185307179586476925286766559;
constexpr double kCenterPhase = 0.5;

/// Independent reference evaluation of T_i(u) using the trigonometric
/// identity T_i(cos(theta)) = cos(i*theta), valid for |u| <= 1.
double reference_chebyshev(int i, double u) {
    return std::cos(i * std::acos(u));
}

} // namespace

TEST_CASE("PolycoPredictor evaluates phase and frequency per TEMPO1 convention",
          "[timing][polyco]") {
    // Build a single polyco row with analytically checkable coefficients:
    //   phase(tm) = ref_phs + tm * f0 * 60 + c0 + c1 * tm + c2 * tm^2
    phasar::PolycoRow row;
    row.ref_mjd = 60500.5;
    row.ref_phs = 0.25;
    row.ref_f0  = 1.4;         // Hz -> 84 turns per minute
    row.ncoef   = 3;
    row.nspan   = 600;         // 10-minute validity window
    row.coeff[0] = 0.1;
    row.coeff[1] = 1.0e-5;     // turns per minute
    row.coeff[2] = 2.0e-9;     // turns per minute^2

    const phasar::PolycoPredictor predictor(std::vector<phasar::PolycoRow>{row});

    // At the reference epoch: phase == ref_phs + c0 exactly (tm = 0).
    const phasar::MJD ref_epoch = phasar::MJD::from_double_days(row.ref_mjd);
    const phasar::Phase phase_at_ref = predictor.phase(ref_epoch, 1400.0);
    REQUIRE(phase_at_ref.diff_turns(phasar::Phase{0, 0.25 + 0.1}) ==
            Catch::Approx(0.0).margin(1e-12));
    REQUIRE(predictor.spin_freq_hz(ref_epoch, 1400.0) ==
            Catch::Approx(1.4 + 1.0e-5 / 60.0).margin(1e-15));

    // Five minutes later: check every term of the closed-form expression.
    // diff_turns returns the total shift including integer turns, so the
    // expected value is used directly (no fractional wrapping).
    const double     minutes    = 5.0;
    const phasar::MJD later      = ref_epoch.add_seconds(minutes * 60.0);
    const double expected_turns = 0.25 + 0.1 + minutes * 1.4 * 60.0 +
                                  1.0e-5 * minutes + 2.0e-9 * minutes * minutes;
    const phasar::Phase phase_later = predictor.phase(later, 1400.0);
    REQUIRE(phase_later.diff_turns(phasar::Phase{0, 0.0}) ==
            Catch::Approx(expected_turns).margin(1e-9));
    REQUIRE(predictor.spin_freq_hz(later, 1400.0) ==
            Catch::Approx(1.4 + (1.0e-5 + 2.0 * 2.0e-9 * minutes) / 60.0).margin(1e-15));

    // Folding period is simply the reciprocal of the spin frequency.
    REQUIRE(predictor.folding_period_sec(ref_epoch, 1400.0) ==
            Catch::Approx(1.0 / (1.4 + 1.0e-5 / 60.0)).margin(1e-12));

    // An epoch far outside every window still resolves to the nearest row.
    const phasar::MJD far_epoch = ref_epoch.add_seconds(86400.0);
    REQUIRE_NOTHROW(predictor.phase(far_epoch, 1400.0));
}

TEST_CASE("Chebyshev2DPredictor matches the trigonometric reference evaluation",
          "[timing][chebyshev]") {
    // One segment, small coefficient counts chosen so every basis polynomial
    // can be cross-checked against T_i(u) = cos(i * acos(u)).
    phasar::ChebyshevSegment segment;
    segment.pulsar_name        = "J0437-4715";
    segment.site_name          = "TEST";
    segment.mjd_start          = 60500.0;
    segment.mjd_end            = 60500.1;
    segment.freq_start_mhz     = 1000.0;
    segment.freq_end_mhz       = 1500.0;
    segment.dispersion_constant = -155000.0;  // turns * MHz^2
    segment.ncoeff_time        = 4;
    segment.ncoeff_freq        = 2;
    segment.coeffs = {
        // coeffs[ifreq * ncoeff_time + itime]
        7.0, -0.3, 0.02, 0.004,     // ifreq = 0 row
        -1.2, 0.05, -0.008, 0.001,  // ifreq = 1 row
    };

    const phasar::Chebyshev2DPredictor predictor(std::vector<phasar::ChebyshevSegment>{segment});

    const double mjd_mid     = 0.5 * (segment.mjd_start + segment.mjd_end);
    const double freq_mid    = 0.5 * (segment.freq_start_mhz + segment.freq_end_mhz);
    const double u_time_mid  = 0.0;  // Segment centre maps to u = 0.
    const double u_freq_mid  = 0.0;

    // Independent surface evaluation via cos(i*acos(u)) at the segment centre.
    double expected_surface = 0.0;
    for (std::size_t ifreq = 0; ifreq < segment.ncoeff_freq; ++ifreq) {
        for (std::size_t itime = 0; itime < segment.ncoeff_time; ++itime) {
            expected_surface +=
                segment.coeffs[ifreq * segment.ncoeff_time + itime] *
                reference_chebyshev(static_cast<int>(itime), u_time_mid) *
                reference_chebyshev(static_cast<int>(ifreq), u_freq_mid);
        }
    }
    const double expected_dispersion = segment.dispersion_constant / (freq_mid * freq_mid);

    const phasar::MJD mid_epoch = phasar::MJD::from_double_days(mjd_mid);
    const phasar::Phase phase_mid = predictor.phase(mid_epoch, freq_mid);
    REQUIRE(phase_mid.diff_turns(phasar::Phase{0, 0.0}) ==
            Catch::Approx(expected_surface + expected_dispersion).margin(1e-10));

    // Analytic spin frequency must agree with a finite difference of phase.
    // (Finite difference over +/-1 second, well inside the 2.4-hour window.)
    const double dt_seconds = 1.0;
    const phasar::Phase phase_before = predictor.phase(mid_epoch.add_seconds(-dt_seconds), freq_mid);
    const phasar::Phase phase_after  = predictor.phase(mid_epoch.add_seconds(+dt_seconds), freq_mid);
    const double numeric_freq_hz = phase_after.diff_turns(phase_before) / (2.0 * dt_seconds);
    const double analytic_freq_hz = predictor.spin_freq_hz(mid_epoch, freq_mid);
    REQUIRE(analytic_freq_hz == Catch::Approx(numeric_freq_hz).margin(1e-8 * std::fabs(analytic_freq_hz)));

    // Text round-trip: parse a ChebyModelSet block in the exact tempo2 layout.
    const std::string t2predict_text =
        "ChebyModelSet 1 segments\n"
        "ChebyModel BEGIN\n"
        "PSRNAME J0437-4715\n"
        "SITENAME TEST\n"
        "TIME_RANGE 60500.0 60500.1\n"
        "FREQ_RANGE 1000.0 1500.0\n"
        "DISPERSION_CONSTANT -155000\n"
        "NCOEFF_TIME 4\n"
        "NCOEFF_FREQ 2\n"
        "COEFFS 7.0 -1.2\n"
        "COEFFS -0.3 0.05\n"
        "COEFFS 0.02 -0.008\n"
        "COEFFS 0.004 0.001\n"
        "ChebyModel END\n";
    const phasar::Chebyshev2DPredictor parsed =
        phasar::Chebyshev2DPredictor::from_text(t2predict_text);
    REQUIRE(parsed.segments().size() == 1);
    REQUIRE(parsed.segments()[0].coeffs == segment.coeffs);
    REQUIRE(parsed.phase(mid_epoch, freq_mid).diff_turns(phase_mid) ==
            Catch::Approx(0.0).margin(1e-14));
}

TEST_CASE("load_predictor selects POLYCO over T2PREDICT and reports absence", "[timing][factory]") {
    phasar::Archive arch(1, 1, 1, 8);
    REQUIRE_THROWS_AS(phasar::load_predictor(arch), phasar::Error);

    auto& polyco_ext = arch.extensions.emplace<phasar::PolycoExtension>();
    phasar::PolycoRow row;
    row.ref_f0 = 1.4;
    row.ncoef  = 1;
    row.coeff[0] = 0.0;
    polyco_ext.rows.push_back(row);
    REQUIRE_NOTHROW(phasar::load_predictor(arch));

    arch.extensions.erase<phasar::PolycoExtension>();
    arch.meta.predictor_raw =
        "ChebyModelSet 1 segments\n"
        "ChebyModel BEGIN\n"
        "TIME_RANGE 60500.0 60501.0\n"
        "FREQ_RANGE 1000.0 1500.0\n"
        "NCOEFF_TIME 1\n"
        "NCOEFF_FREQ 1\n"
        "COEFFS 0.5\n"
        "ChebyModel END\n";
    REQUIRE_NOTHROW(phasar::load_predictor(arch));
}

TEST_CASE("Fourier-domain shift recovers known sub-bin phase offsets", "[timing][fdm]") {
    constexpr std::size_t kNbin = 256;
    constexpr double kCenterPhase = 0.5;

    // Smooth band-limited template (Fourier-domain clean, no ringing).
    std::vector<float> template_profile(kNbin, 0.0f);
    for (std::size_t i = 0; i < kNbin; ++i) {
        const double phase = static_cast<double>(i) / static_cast<double>(kNbin);
        double value = 1.0;
        for (int k = 1; k <= 16; ++k) {
            value += 2.0 * std::exp(-0.02 * k * k) *
                     std::cos(kTwoPi * k * (phase - kCenterPhase));
        }
        template_profile[i] = static_cast<float>(value);
    }

    phasar::timing::FourierShiftOptions options;

    // Case 1: observation = template (zero shift) -> shift ~ 0.
    {
        const auto fit = phasar::timing::fourier_domain_shift(
            template_profile.data(), template_profile.data(), kNbin, options);
        REQUIRE(fit.shift_turns == Catch::Approx(0.0).margin(1e-10));
        REQUIRE(fit.scale == Catch::Approx(1.0).margin(1e-10));
        REQUIRE(fit.reduced_chisq < 1e-6);
    }

    // Case 2: observation arrives 3.7 bins later than the template.
    // A later arrival means the template is shifted right (positive turns).
    {
        std::vector<float> observed = template_profile;
        phasar::ops::FftWorkspace workspace(kNbin);
        workspace.rotate_phase(observed.data(), -3.7 / static_cast<double>(kNbin));

        const auto fit = phasar::timing::fourier_domain_shift(
            observed.data(), template_profile.data(), kNbin, options);
        REQUIRE(fit.shift_turns == Catch::Approx(3.7 / static_cast<double>(kNbin)).margin(1e-6));
        REQUIRE(fit.scale == Catch::Approx(1.0).margin(1e-6));
        REQUIRE(fit.shift_error_turns > 0.0);
    }

    // Case 3: scaled observation still recovers the same shift.
    {
        std::vector<float> observed(kNbin);
        for (std::size_t i = 0; i < kNbin; ++i) {
            observed[i] = 2.5f * template_profile[i];
        }
        phasar::ops::FftWorkspace workspace(kNbin);
        workspace.rotate_phase(observed.data(), +2.1 / static_cast<double>(kNbin));

        const auto fit = phasar::timing::fourier_domain_shift(
            observed.data(), template_profile.data(), kNbin, options);
        REQUIRE(fit.shift_turns == Catch::Approx(-2.1 / static_cast<double>(kNbin)).margin(1e-6));
        REQUIRE(fit.scale == Catch::Approx(2.5).margin(1e-6));
    }
}

TEST_CASE("compute_toas and format_tim follow the PSRCHIVE epoch convention",
          "[timing][toa]") {
    constexpr std::size_t kNbin = 128;
    constexpr double kPeriod = 0.7;   // seconds
    constexpr double kShiftBins = 5.3;

    // Band-limited pulse generator centred at kCenterPhase.
    auto make_pulse = [&](phasar::Archive& arch) {
        for (std::size_t isub = 0; isub < arch.nsub(); ++isub) {
            for (std::size_t i = 0; i < kNbin; ++i) {
                const double phase = static_cast<double>(i) / static_cast<double>(kNbin);
                double value = 1.0;
                for (int k = 1; k <= 10; ++k) {
                    value += 2.0 * std::exp(-0.05 * k * k) *
                             std::cos(kTwoPi * k * (phase - kCenterPhase));
                }
                arch.profile_ptr(isub, 0, 0)[i] = static_cast<float>(value);
            }
        }
    };

    // Template source archive: identical pulses, zero shift.
    phasar::Archive template_source(3, 1, 1, kNbin);
    template_source.meta.source_name = "J0437-4715";
    template_source.meta.telescope   = "TEST";
    template_source.state.pol_state  = phasar::PolState::Intensity;
    make_pulse(template_source);

    // Observation archive: same pulses, each delayed (shifted right) by
    // kShiftBins bins via a negative-phase Fourier rotation.
    phasar::Archive obs(3, 1, 1, kNbin);
    obs.meta.source_name = "J0437-4715";
    obs.meta.telescope   = "TEST";
    obs.meta.start_epoch = phasar::MJD(60500, 0, 0.0);
    obs.state.pol_state  = phasar::PolState::Intensity;
    for (std::size_t isub = 0; isub < 3; ++isub) {
        obs.durations_sec[isub]   = 10.0;
        obs.epochs[isub]          = obs.meta.start_epoch.add_seconds(10.0 * isub);
        obs.folding_periods[isub] = kPeriod;
        obs.weight(isub, 0)       = 1.0f;
    }
    make_pulse(obs);
    {
        phasar::ops::FftWorkspace workspace(kNbin);
        for (std::size_t isub = 0; isub < 3; ++isub) {
            workspace.rotate_phase(obs.profile_ptr(isub, 0, 0),
                                   -kShiftBins / static_cast<double>(kNbin));
        }
    }

    const std::vector<float> template_profile =
        phasar::timing::make_template_profile(template_source);

    phasar::timing::ToaOptions options;
    const std::vector<phasar::timing::ToaEntry> toas =
        phasar::timing::compute_toas(obs, template_profile.data(), kNbin, options);

    REQUIRE(toas.size() == 3);
    for (std::size_t isub = 0; isub < 3; ++isub) {
        // TOA = epoch + shift * period (PSRCHIVE ArrivalTime convention).
        const double expected_shift_sec = (kShiftBins / static_cast<double>(kNbin)) * kPeriod;
        const double expected_toa = obs.epochs[isub].to_double_days() +
                                    expected_shift_sec / 86400.0;
        REQUIRE(toas[isub].arrival.to_double_days() ==
                Catch::Approx(expected_toa).margin(1e-11));
        REQUIRE(toas[isub].error_us > 0.0);
        REQUIRE(toas[isub].subint_index == isub);
    }

    // The measured delay of subint 0 must equal kShiftBins bins of kPeriod:
    // 5.3 / 128 * 0.7 s = 28.984 us.
    REQUIRE(toas[0].arrival.diff_seconds(obs.epochs[0]) ==
            Catch::Approx((kShiftBins / static_cast<double>(kNbin)) * kPeriod).margin(1e-9));

    // FORMAT 1 writer emits the TEMPO1 five-column layout with a header.
    const std::string tim_format1 = phasar::timing::format_tim(toas, "format1");
    REQUIRE(tim_format1.rfind("FORMAT 1\n", 0) == 0);
    REQUIRE(tim_format1.find("J0437-4715") != std::string::npos);

    // Tempo2 native writer puts frequency before the MJD.
    const std::string tim_tempo2 = phasar::timing::format_tim(toas, "tempo2");
    REQUIRE(tim_tempo2.find("TEST") != std::string::npos);
    REQUIRE_THROWS_AS(phasar::timing::format_tim(toas, "bogus"), phasar::Error);
}
