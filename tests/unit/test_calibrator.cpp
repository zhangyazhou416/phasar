#include <cmath>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "phasar/core/archive.hpp"
#include "phasar/core/error.hpp"
#include "phasar/pol/calibrator.hpp"

namespace {

constexpr std::size_t kNbin = 64;

/// Build a CAL-on/off pair whose on-minus-off Stokes is (I, Q, U, V) with
/// the single-axis signature Q = g·I·cos(phi), U = g·I·sin(phi), V = 0.
/// The profiles are constant over phase (baseline subtraction then leaves
/// the full injected level).
void make_cal_pair(phasar::Archive& on, phasar::Archive& off,
                   double diode_i, double g, double phi) {
    on  = phasar::Archive(1, 4, 1, kNbin);
    off = phasar::Archive(1, 4, 1, kNbin);
    on.state.pol_state  = phasar::PolState::Stokes;
    off.state.pol_state = phasar::PolState::Stokes;
    on.freq_mhz(0, 0)   = 1400.0;
    off.freq_mhz(0, 0)  = 1400.0;

    // Off: zero everywhere (baseline 0). On: baseline 0 + injected (I,Q,U,V).
    // Constant profiles make find_baseline pick any window; the means equal
    // the injected levels, so on-minus-off = injected exactly.
    const double q = g * diode_i * std::cos(phi);
    const double u = g * diode_i * std::sin(phi);
    std::fill_n(on.profile_ptr(0, 0, 0),  kNbin, static_cast<float>(diode_i));
    std::fill_n(on.profile_ptr(0, 1, 0),  kNbin, static_cast<float>(q));
    std::fill_n(on.profile_ptr(0, 2, 0),  kNbin, static_cast<float>(u));
    std::fill_n(on.profile_ptr(0, 3, 0),  kNbin, 0.0f);
    for (std::size_t p = 0; p < 4; ++p) {
        std::fill_n(off.profile_ptr(0, p, 0), kNbin, 0.0f);
    }
    on.weight(0, 0)  = 1.0f;
    off.weight(0, 0) = 1.0f;
}

} // namespace

TEST_CASE("Single-axis calibration recovers injected gain and phase", "[pol][cal]") {
    constexpr double kDiodeI = 20.0;
    constexpr double kGain   = 0.08;
    constexpr double kPhase  = 1.1;  // radians

    phasar::Archive on, off;
    make_cal_pair(on, off, kDiodeI, kGain, kPhase);

    const auto solution =
        phasar::pol::estimate_single_axis(on, off, phasar::pol::SingleAxisOptions{});
    REQUIRE(solution.size() == 1);
    REQUIRE(solution[0].diode_power == Catch::Approx(kDiodeI).margin(1e-9));
    REQUIRE(solution[0].differential_gain == Catch::Approx(kGain).margin(1e-9));
    REQUIRE(solution[0].differential_phase ==
            Catch::Approx(std::remainder(kPhase, 2.0 * M_PI)).margin(1e-9));
}

TEST_CASE("Single-axis correction undoes a distorted observation", "[pol][cal]") {
    constexpr double kGain  = 0.15;
    constexpr double kPhase = -0.7;

    // Distorted pulsar observation: apply the EXACT inverse of the correction
    // operator (rotate by +phi in the Q-U plane, scale by g) to an intrinsic
    // pure-Q pulse, so the correction must restore it bit-for-bit.
    phasar::Archive obs(1, 4, 1, kNbin);
    obs.state.pol_state = phasar::PolState::Stokes;
    obs.freq_mhz(0, 0) = 1400.0;
    obs.weight(0, 0)   = 1.0f;
    for (std::size_t i = 0; i < kNbin; ++i) {
        const double pulse = 10.0 * std::exp(-0.5 * std::pow((i - 32.0) / 4.0, 2.0));
        const double q_int = 4.0 * pulse;   // intrinsic pure Q (PA = 0)
        const double u_int = 0.0;
        const double c = std::cos(kPhase);
        const double s = std::sin(kPhase);
        obs.profile_ptr(0, 0, 0)[i] = static_cast<float>(10.0 + pulse);
        obs.profile_ptr(0, 1, 0)[i] =
            static_cast<float>((q_int * c - u_int * s) * kGain);
        obs.profile_ptr(0, 2, 0)[i] =
            static_cast<float>((q_int * s + u_int * c) * kGain);
        obs.profile_ptr(0, 3, 0)[i] = 0.0f;
    }

    // CAL pair with matching response.
    phasar::Archive cal_on, cal_off;
    make_cal_pair(cal_on, cal_off, 20.0, kGain, kPhase);
    const auto correction =
        phasar::pol::estimate_single_axis(cal_on, cal_off, phasar::pol::SingleAxisOptions{});

    phasar::pol::apply_single_axis(obs, correction);

    // After correction the PA must be restored to zero (U ~ 0) and Q/I ratio
    // to the intrinsic linear polarization of the pulse.
    const std::size_t peak = 32;
    const double q_corr = obs.profile_ptr(0, 1, 0)[peak];
    const double u_corr = obs.profile_ptr(0, 2, 0)[peak];
    const double i_corr = obs.profile_ptr(0, 0, 0)[peak];
    REQUIRE(u_corr == Catch::Approx(0.0).margin(1e-4));
    REQUIRE(q_corr / i_corr == Catch::Approx(0.4).margin(1e-3));  // 4/10 intrinsic
    REQUIRE(obs.state.poln_calibrated);

    // Shape mismatch guard
    phasar::Archive other(1, 4, 2, kNbin);
    other.state.pol_state = phasar::PolState::Stokes;
    REQUIRE_THROWS_AS(phasar::pol::estimate_single_axis(
                          obs, other, phasar::pol::SingleAxisOptions{}),
                      phasar::Error);
}
