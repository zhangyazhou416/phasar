// Unit tests for the timing-model fit: recovery of injected parameter
// corrections on synthetic TOAs, sigma clipping, DM degeneracy detection,
// and tempo .par text updates.

#include "phasar/core/error.hpp"
#include "phasar/core/mjd.hpp"
#include "phasar/core/predictor.hpp"
#include "phasar/timing/chebyshev.hpp"
#include "phasar/timing/fit.hpp"
#include "phasar/timing/polyco.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <cmath>
#include <optional>
#include <vector>

namespace {

using phasar::MJD;
using phasar::Phase;
using phasar::PolycoPredictor;
using phasar::PolycoRow;
using phasar::timing::ToaEntry;

/// A single-row polyco with a pure spin frequency: phase = f0 * (t - ref).
/// TOA epochs are placed on exact multiples of the folding period so the
/// model fractional phase at every TOA is ~0 and the injected residuals are
/// the only structure in the data.
PolycoPredictor make_flat_predictor(double f0_hz) {
    PolycoRow row;
    row.ref_mjd = 60500.5;
    row.ref_phs = 0.0;
    row.ref_f0 = f0_hz;
    row.ncoef = 1;
    row.nspan = 600;
    row.coeff[0] = 0.0;
    return PolycoPredictor(std::vector<PolycoRow>{row});
}

/// Synthetic TOAs on exact period multiples (so the model fractional phase
/// at every TOA is ~0 and the injected residuals are the only structure),
/// with a known parameter error injected analytically:
///   t_obs = t_true - [offset + F0*dt/f + 0.5*F1*dt^2/f + D*DM*(f^-2 - fref^-2)]
/// plus Gaussian noise with the given sigma.
///
/// period_stride spaces the TOAs by that many periods: a large stride gives
/// a long span (better F0/F1 observability) while keeping each TOA exactly
/// on a pulse boundary. The DM reference frequency of the injection must
/// match the fit's (the inverse-variance weighted mean of the TOA
/// frequencies, i.e. 1500 MHz for the alternating 1300/1700 pairs below).
struct Injection {
    double offset_sec = 0.0;
    double delta_f0 = 0.0; // Hz
    double delta_f1 = 0.0; // Hz/s
    double delta_dm = 0.0; // pc/cm^3
    double dm_ref_mhz = 1500.0;
};

std::vector<ToaEntry> synthetic_toas(const PolycoPredictor& predictor, double f0_hz, int count,
                                     int period_stride, double noise_sigma_us, unsigned seed,
                                     const Injection& injection) {
    (void)predictor; // only the flat reference frequency matters here

    // Deterministic LCG noise: reproducible across platforms.
    auto next_uniform = [state = seed * 2654435761u + 1u]() mutable {
        state = state * 1664525u + 1013904223u;
        return static_cast<double>(state) / 4294967296.0;
    };
    auto next_gaussian = [&]() {
        // Box-Muller with uniforms in (0, 1].
        const double u1 = std::max(1e-12, next_uniform());
        const double u2 = next_uniform();
        return std::sqrt(-2.0 * std::log(u1)) * std::cos(6.283185307179586 * u2);
    };

    constexpr double kDmDelayConstant = 1.0 / 2.41e-4;
    const double ref_sec = 60500.5 * 86400.0;
    const double period = 1.0 / f0_hz;

    std::vector<ToaEntry> toas;
    toas.reserve(static_cast<std::size_t>(count));
    for (int k = 1; k <= count; ++k) {
        const double t_true_sec = ref_sec + k * period_stride * period;
        // Observe at two frequencies so the DM column is well defined.
        const double freq = (k % 2 == 0) ? 1300.0 : 1700.0;
        const double dt = t_true_sec - ref_sec;
        const double shift_sec =
            injection.offset_sec + injection.delta_f0 * dt / f0_hz +
            0.5 * injection.delta_f1 * dt * dt / f0_hz +
            kDmDelayConstant * injection.delta_dm *
                (1.0 / (freq * freq) - 1.0 / (injection.dm_ref_mhz * injection.dm_ref_mhz));
        // Noise-free TOAs carry the injected structure; add measurement noise.
        ToaEntry entry;
        entry.arrival = MJD::from_double_days(
            (t_true_sec - shift_sec + next_gaussian() * noise_sigma_us * 1e-6) / 86400.0);
        entry.error_us = noise_sigma_us;
        entry.freq_mhz = freq;
        entry.pulsar_name = "TEST";
        entry.telescope = "TST";
        entry.subint_index = static_cast<std::size_t>(k - 1);
        toas.push_back(std::move(entry));
    }
    return toas;
}

} // namespace

TEST_CASE("Timing fit recovers injected F0 and offset corrections", "[timing][fit]") {
    const double f0 = 100.0; // Hz -> 10 ms period
    const PolycoPredictor predictor = make_flat_predictor(f0);

    // TOAs every 100 periods give a 60 s span: the injected F0 error then
    // drifts the TOAs by tens of microseconds, far above the 1 us noise.
    Injection injection;
    injection.offset_sec = 20e-6;
    injection.delta_f0 = 1.0e-4;

    const std::vector<ToaEntry> toas = synthetic_toas(predictor, f0, 60, 100, 1.0, 42u, injection);

    phasar::timing::TimingFitOptions options;
    options.fit_f1 = false;
    options.fit_dm = false;
    const phasar::timing::TimingFitResult fit =
        phasar::timing::fit_timing(toas, predictor, options);

    REQUIRE(fit.converged);
    REQUIRE(fit.n_used == fit.n_toas);
    // The F0 coefficient is invariant under the fit's reference-epoch
    // choice, but the columns re-partition the constant: the fit reference
    // is the weighted-mean TOA epoch (30.5 s after the polyco reference),
    // so dOffset = offset + dF0 * mean_dt / f0.
    const double mean_dt_sec = 0.5 * (1 + toas.size()) * 100.0 / f0; // stride 100 periods
    const double expected_offset = injection.offset_sec + injection.delta_f0 * mean_dt_sec / f0;
    CHECK(fit.delta_offset_sec == Catch::Approx(expected_offset).margin(1e-7));
    CHECK(fit.delta_f0_hz == Catch::Approx(injection.delta_f0).margin(1e-5));
    CHECK(fit.delta_f1_hz == 0.0);
    CHECK(fit.delta_dm == 0.0);
    // The fit must absorb the structure: post-fit residuals at the noise
    // level, reduced chi^2 near 1.
    CHECK(fit.postfit_rms_us < 2.0);
    CHECK(fit.reduced_chisq < 2.5);
}

TEST_CASE("Timing fit recovers an injected F1 correction", "[timing][fit]") {
    const double f0 = 100.0;
    const PolycoPredictor predictor = make_flat_predictor(f0);

    // 120 s span, 0.5 us noise: sigma(F1) ~ 3e-9 Hz/s, so a 1e-6 Hz/s
    // injection is recovered with ~5 digits.
    Injection injection;
    injection.delta_f1 = 1.0e-6;

    const std::vector<ToaEntry> toas = synthetic_toas(predictor, f0, 120, 100, 0.5, 7u, injection);

    phasar::timing::TimingFitOptions options;
    options.fit_f1 = true;
    options.fit_dm = false;
    const phasar::timing::TimingFitResult fit =
        phasar::timing::fit_timing(toas, predictor, options);

    CHECK(fit.converged);
    CHECK(fit.delta_f1_hz == Catch::Approx(injection.delta_f1).margin(1e-8));
    // The t^2 coefficient is invariant, but the F0 column absorbs the
    // linear part of the drift relative to the fit's reference epoch: the
    // fit reference is the weighted-mean TOA epoch, 60.5 s after the
    // polyco reference, so dF0 = dF1 * 60.5 s.
    const double expected_df0 = injection.delta_f1 * (0.5 * (1 + toas.size()) * 100.0 / f0);
    CHECK(fit.delta_f0_hz == Catch::Approx(expected_df0).margin(1e-6));
}

TEST_CASE("Timing fit recovers an injected DM correction from dual-frequency TOAs",
          "[timing][fit]") {
    const double f0 = 100.0;
    const PolycoPredictor predictor = make_flat_predictor(f0);

    // sigma(DM) ~ 2e-4 pc/cm^3 for this configuration, so a 0.1 injection
    // is recovered to ~3 digits. The fit's DM reference frequency is the
    // weighted mean of the TOA frequencies (1500 MHz here).
    Injection injection;
    injection.delta_dm = 0.1;
    injection.dm_ref_mhz = 1500.0;

    const std::vector<ToaEntry> toas = synthetic_toas(predictor, f0, 80, 1, 0.5, 99u, injection);

    phasar::timing::TimingFitOptions options;
    options.fit_dm = true;
    const phasar::timing::TimingFitResult fit =
        phasar::timing::fit_timing(toas, predictor, options);

    CHECK(fit.converged);
    CHECK(fit.delta_dm == Catch::Approx(injection.delta_dm).margin(1e-3));
}

TEST_CASE("Timing fit rejects DM fits from single-frequency TOAs", "[timing][fit]") {
    const double f0 = 100.0;
    const PolycoPredictor predictor = make_flat_predictor(f0);

    // All TOAs at one frequency: the DM column degenerates with the offset.
    std::vector<ToaEntry> toas = synthetic_toas(predictor, f0, 20, 1, 1.0, 1u, {});
    for (ToaEntry& toa : toas) {
        toa.freq_mhz = 1400.0;
    }

    phasar::timing::TimingFitOptions options;
    options.fit_dm = true;
    REQUIRE_THROWS_AS(phasar::timing::fit_timing(toas, predictor, options), phasar::Error);
}

TEST_CASE("Timing fit sigma-clips outlier TOAs", "[timing][fit]") {
    const double f0 = 100.0;
    const PolycoPredictor predictor = make_flat_predictor(f0);

    Injection injection;
    injection.offset_sec = 10e-6;
    std::vector<ToaEntry> toas = synthetic_toas(predictor, f0, 50, 100, 1.0, 3u, injection);

    // Corrupt one TOA with a 1 ms shift: far beyond any reasonable sigma
    // threshold.
    toas[10].arrival = MJD::from_double_days(toas[10].arrival.to_double_days() - 1e-3 / 86400.0);

    phasar::timing::TimingFitOptions options;
    options.sigma_clip = 4.0;
    const phasar::timing::TimingFitResult fit =
        phasar::timing::fit_timing(toas, predictor, options);

    REQUIRE(fit.n_rejected >= 1);
    REQUIRE(fit.accepted[10] == 0);
    // The remaining TOAs still recover the injection.
    CHECK(fit.delta_offset_sec == Catch::Approx(injection.offset_sec).margin(1e-6));
    CHECK(fit.postfit_rms_us < 2.0);
}

TEST_CASE("apply_par_updates rewrites F0/F1/DM lines in place", "[timing][fit]") {
    const std::string par_text = "PSRJ J0437-4715\n"
                                 "F0 123.456789012345678 1\n"
                                 "PEPOCH 60500.5\n"
                                 "F1 -1.23e-15\n"
                                 "DM 2.645\n";

    phasar::timing::ParUpdates updates;
    updates.f0_hz = 123.456789012345679;
    updates.f1 = -1.5e-15;
    updates.dm = 2.7;
    const std::string updated = phasar::timing::apply_par_updates(par_text, updates);

    // Changed values present (values are written with %.15Lg, i.e. 15
    // significant digits)...
    CHECK(updated.find("F0 123.456789012346") != std::string::npos);
    CHECK(updated.find("F1 -1.5e-15") != std::string::npos);
    CHECK(updated.find("DM 2.7") != std::string::npos);
    // ...the tempo fit-flag column of F0 survived...
    CHECK(updated.find(" 1\n") != std::string::npos);
    // ...and unrelated lines are untouched.
    CHECK(updated.find("PSRJ J0437-4715") != std::string::npos);
    CHECK(updated.find("PEPOCH 60500.5") != std::string::npos);
}

TEST_CASE("apply_par_updates appends parameters missing from the file", "[timing][fit]") {
    const std::string par_text = "PSRJ J0437-4715\n";

    phasar::timing::ParUpdates updates;
    updates.dm = 3.0;
    const std::string updated = phasar::timing::apply_par_updates(par_text, updates);

    CHECK(updated.find("PSRJ J0437-4715") != std::string::npos);
    CHECK(updated.find("DM 3") != std::string::npos);
}

TEST_CASE("PhasePredictor::covers reports validity windows", "[timing][fit]") {
    // Polyco: single row with a 600-minute (10 h) validity window centred
    // on the reference epoch (+/- 300 minutes = +/- 0.2083 days).
    PolycoRow row;
    row.ref_mjd = 60500.5;
    row.ref_phs = 0.0;
    row.ref_f0 = 100.0;
    row.ncoef = 1;
    row.nspan = 600;
    row.coeff[0] = 0.0;
    const PolycoPredictor polyco(std::vector<PolycoRow>{row});

    CHECK(polyco.covers(MJD::from_double_days(60500.5), 1400.0));
    CHECK(polyco.covers(MJD::from_double_days(60500.6), 1400.0));
    CHECK(polyco.covers(MJD::from_double_days(60500.4), 1400.0));
    CHECK_FALSE(polyco.covers(MJD::from_double_days(60500.2), 1400.0));
    CHECK_FALSE(polyco.covers(MJD::from_double_days(60501.5), 1400.0));

    // Chebyshev: one segment spanning 1 hour and 1000-2000 MHz.
    const std::string text = "ChebyModelSet 1 segments\n"
                             "ChebyModel BEGIN\n"
                             "PSRNAME TEST\n"
                             "SITENAME TST\n"
                             "TIME_RANGE 60000.0 60000.0416666666666667\n"
                             "FREQ_RANGE 1000.0 2000.0\n"
                             "DISPERSION_CONSTANT 0.0\n"
                             "NCOEFF_TIME 2\n"
                             "NCOEFF_FREQ 1\n"
                             "COEFFS 1.0\n"
                             "COEFFS 0.001\n"
                             "ChebyModel END\n";
    const phasar::Chebyshev2DPredictor cheby = phasar::Chebyshev2DPredictor::from_text(text);

    CHECK(cheby.covers(MJD::from_double_days(60000.0), 1500.0));
    CHECK(cheby.covers(MJD::from_double_days(60000.02), 1200.0));
    CHECK_FALSE(cheby.covers(MJD::from_double_days(60000.05), 1500.0)); // time out
    CHECK_FALSE(cheby.covers(MJD::from_double_days(60000.02), 2500.0)); // freq out
    CHECK_FALSE(cheby.covers(MJD::from_double_days(59999.9), 1500.0));
}

TEST_CASE("fit_timing rejects TOAs outside the predictor window", "[timing][fit]") {
    const double f0 = 100.0;
    const PolycoPredictor predictor = make_flat_predictor(f0); // 10 h window

    Injection injection;
    injection.delta_f0 = 1.0e-4;
    std::vector<ToaEntry> toas = synthetic_toas(predictor, f0, 10, 100, 1.0, 5u, injection);
    // Push the last TOA beyond the polyco window (+10 h).
    toas.back().arrival = MJD::from_double_days(toas.back().arrival.to_double_days() + 10.0 / 24.0);

    phasar::timing::TimingFitOptions options;
    REQUIRE_THROWS_AS(phasar::timing::fit_timing(toas, predictor, options), phasar::Error);
    REQUIRE_THROWS_WITH(phasar::timing::fit_timing(toas, predictor, options),
                        Catch::Matchers::ContainsSubstring("validity window"));
}
