// Unit tests for instrumental reception estimation (pac equivalent) and
// flux calibration (fluxcal equivalent).

#include <cmath>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "phasar/core/archive.hpp"
#include "phasar/core/error.hpp"
#include "phasar/pol/flux_cal.hpp"
#include "phasar/pol/reception.hpp"
#include "phasar/pol/stokes.hpp"

namespace {

constexpr std::size_t kNbin = 64;

/// Build cal-on / cal-off archives with a known noise-diode signal
/// injected into receptor A (I_c = Q_c = diode_power, U_c = V_c = 0).
/// The archives are constant over phase (baseline 10, diode adds 20 to
/// I and Q), so the on-minus-off mean equals the injected levels.
void make_cal_pair(phasar::Archive& on, phasar::Archive& off,
                   double diode_power) {
    on  = phasar::Archive(1, 4, 2, kNbin);
    off = phasar::Archive(1, 4, 2, kNbin);
    on.state.pol_state  = phasar::PolState::Stokes;
    off.state.pol_state = phasar::PolState::Stokes;
    for (std::size_t ichan = 0; ichan < 2; ++ichan) {
        on.freq_mhz(0, ichan)  = 1400.0 + 10.0 * ichan;
        off.freq_mhz(0, ichan) = 1400.0 + 10.0 * ichan;
        on.weight(0, ichan)    = 1.0f;
        off.weight(0, ichan)   = 1.0f;
        // CAL-ON: baseline 10 + diode in A (I = Q = diode, U = V = 0)
        std::fill_n(on.profile_ptr(0, 0, ichan),  kNbin, 10.0f + static_cast<float>(diode_power));
        std::fill_n(on.profile_ptr(0, 1, ichan),  kNbin, 10.0f + static_cast<float>(diode_power));
        std::fill_n(on.profile_ptr(0, 2, ichan),  kNbin, 10.0f);
        std::fill_n(on.profile_ptr(0, 3, ichan),  kNbin, 0.0f);
        // CAL-OFF: baseline only
        for (std::size_t p = 0; p < 4; ++p) {
            std::fill_n(off.profile_ptr(0, p, ichan), kNbin, 10.0f);
        }
    }
}

} // namespace

TEST_CASE("estimate_reception recovers the identity model for a pure diode",
          "[pol][reception]") {
    phasar::Archive on, off;
    make_cal_pair(on, off, 20.0);
    const auto params =
        phasar::pol::estimate_reception(on, off);
    REQUIRE(params.size() == 2);
    for (const auto& p : params) {
        CHECK(p.differential_phase == Catch::Approx(0.0).margin(1e-6));
        CHECK(p.leakage_ab == Catch::Approx(0.0).margin(1e-3));
        CHECK(p.leakage_ba == Catch::Approx(0.0).margin(1e-3));
    }
}

TEST_CASE("estimate_reception recovers injected phase error",
          "[pol][reception]") {
    // For a noise-diode in receptor A only, the leakage to B cannot be
    // determined from the Stokes ratios (Q_diff / I_diff ≡ 1 when
    // l_ba = 0).  The differential phase **is** measurable: it appears
    // as a non-zero U_diff / I_diff.
    phasar::Archive on, off;
    make_cal_pair(on, off, 20.0);

    const double injected_phase = 0.15; // rad

    // Apply a forward Mueller with phase only, and also distort the
    // OFF archive identically so that the on-minus-off Stokes
    // difference properly isolates the diode response.
    auto apply_m = [&](phasar::Archive& arch) {
        for (std::size_t ichan = 0; ichan < 2; ++ichan) {
            std::vector<float> i_prof(arch.profile_ptr(0, 0, ichan),
                                      arch.profile_ptr(0, 0, ichan) + kNbin);
            std::vector<float> q_prof(arch.profile_ptr(0, 1, ichan),
                                      arch.profile_ptr(0, 1, ichan) + kNbin);
            std::vector<float> u_prof(arch.profile_ptr(0, 2, ichan),
                                      arch.profile_ptr(0, 2, ichan) + kNbin);
            for (std::size_t ibin = 0; ibin < kNbin; ++ibin) {
                const double I = i_prof[ibin];
                const double Q = q_prof[ibin];
                const double U = u_prof[ibin];
                i_prof[ibin] = static_cast<float>(I);
                q_prof[ibin] = static_cast<float>(Q - injected_phase * U);
                u_prof[ibin] = static_cast<float>(injected_phase * Q + U);
            }
            std::copy(i_prof.begin(), i_prof.end(), arch.profile_ptr(0, 0, ichan));
            std::copy(q_prof.begin(), q_prof.end(), arch.profile_ptr(0, 1, ichan));
            std::copy(u_prof.begin(), u_prof.end(), arch.profile_ptr(0, 2, ichan));
        }
    };
    apply_m(on);
    apply_m(off);

    const auto params = phasar::pol::estimate_reception(on, off);
    REQUIRE(params.size() == 2);
    // Phase is recovered; leakages default to zero when unconstrained.
    CHECK(params[0].differential_phase == Catch::Approx(injected_phase).margin(1e-2));
    CHECK(params[0].leakage_ab == Catch::Approx(0.0).margin(1e-2));
    CHECK(params[0].leakage_ba == Catch::Approx(0.0).margin(1e-2));
}

TEST_CASE("correct_reception undoes an injected Mueller distortion",
          "[pol][reception]") {
    // Build a Stokes archive, apply a known distortion, correct it,
    // verify the original profiles are restored.
    constexpr double kLeak = 0.06;
    constexpr double kPhi  = 0.25;
    phasar::Archive arch(1, 4, 1, kNbin);
    arch.state.pol_state = phasar::PolState::Stokes;
    arch.weight(0, 0) = 1.0f;
    arch.freq_mhz(0, 0) = 1400.0;

    // Original profiles: Gaussian pulses in I and Q, flat U and V.
    std::vector<float> orig_i(kNbin), orig_q(kNbin);
    for (std::size_t i = 0; i < kNbin; ++i) {
        const double x = static_cast<double>(i) - 32.0;
        orig_i[i] = static_cast<float>(5.0 + 60.0 * std::exp(-0.5*(x/4.0)*(x/4.0)));
        orig_q[i] = static_cast<float>(5.0 + 15.0 * std::exp(-0.5*(x/4.0)*(x/4.0)));
    }
    std::copy(orig_i.begin(), orig_i.end(), arch.profile_ptr(0, 0, 0));
    std::copy(orig_q.begin(), orig_q.end(), arch.profile_ptr(0, 1, 0));
    std::fill_n(arch.profile_ptr(0, 2, 0), kNbin, 5.0f);
    std::fill_n(arch.profile_ptr(0, 3, 0), kNbin, 0.0f);

    // Apply forward Mueller distortion in place.
    const double l_sum  = kLeak;
    const double l_diff = kLeak;
    const double phi    = kPhi;
    for (std::size_t i = 0; i < kNbin; ++i) {
        const double I = arch.profile_ptr(0, 0, 0)[i];
        const double Q = arch.profile_ptr(0, 1, 0)[i];
        const double U = arch.profile_ptr(0, 2, 0)[i];
        arch.profile_ptr(0, 0, 0)[i] = static_cast<float>(     1.0 * I +  l_sum * Q);
        arch.profile_ptr(0, 1, 0)[i] = static_cast<float>(l_diff * I +    1.0 * Q - phi * U);
        arch.profile_ptr(0, 2, 0)[i] = static_cast<float>(                           phi * Q + 1.0 * U);
    }

    // Build the correction parameters.
    phasar::pol::ReceptionParameters params;
    params.leakage_ab = kLeak;
    params.differential_phase = kPhi;

    phasar::pol::correct_reception(arch, {params});

    // Verify restoration.
    for (std::size_t i = 0; i < kNbin; ++i) {
        CHECK(arch.profile_ptr(0, 0, 0)[i] == Catch::Approx(orig_i[i]).margin(1e-3f));
        CHECK(arch.profile_ptr(0, 1, 0)[i] == Catch::Approx(orig_q[i]).margin(1e-3f));
        // U should be restored to baseline ~5.
        CHECK(arch.profile_ptr(0, 2, 0)[i] == Catch::Approx(5.0f).margin(1e-3f));
    }
    CHECK(arch.state.poln_calibrated);
}

TEST_CASE("flux calibration measures and applies scale factors", "[pol][flux]") {
    constexpr double kRefFlux = 15.0; // Jy
    phasar::Archive standard(1, 1, 2, kNbin);
    standard.state.pol_state = phasar::PolState::Intensity;
    standard.freq_mhz(0, 0) = 1400.0;
    standard.freq_mhz(0, 1) = 1420.0;
    standard.weight(0, 0)   = 1.0f;
    standard.weight(0, 1)   = 1.0f;

    // Pulse-only profile: baseline = 0, Gaussian amplitude.
    // Integrated excess = sum of Gaussian = ampl * sqrt(2π) * sigma.
    const double pulse_excess_ch0 = 200.0; // integrated excess
    const double pulse_excess_ch1 = 150.0;
    for (std::size_t i = 0; i < kNbin; ++i) {
        const double x = static_cast<double>(i) - 32.0;
        const double gauss_ch0 = std::exp(-0.5 * (x / 4.0) * (x / 4.0));
        const double gauss_ch1 = std::exp(-0.5 * (x / 3.0) * (x / 3.0));
        // Scale so the sum equals the desired excess.
        const double sum0_ideal = std::sqrt(2.0 * M_PI) * 4.0; // ~10.0265
        const double sum1_ideal = std::sqrt(2.0 * M_PI) * 3.0; // ~7.5199
        standard.profile_ptr(0, 0, 0)[i] = static_cast<float>(
            (pulse_excess_ch0 / sum0_ideal) * gauss_ch0);
        standard.profile_ptr(0, 0, 1)[i] = static_cast<float>(
            (pulse_excess_ch1 / sum1_ideal) * gauss_ch1);
    }

    phasar::pol::FluxCalibrationOptions opt;
    opt.reference_flux_jy = kRefFlux;
    opt.reference_freq_mhz = 1410.0;
    opt.spectral_index = -0.7;
    const auto result = phasar::pol::calibrate_flux(standard, opt);
    REQUIRE(result.scale_factors_jy.size() == 2);

    const double expected_flux_ch0 =
        kRefFlux * std::pow(1400.0 / 1410.0, -0.7);
    const double expected_flux_ch1 =
        kRefFlux * std::pow(1420.0 / 1410.0, -0.7);
    CHECK(result.scale_factors_jy[0] ==
          Catch::Approx(expected_flux_ch0 / pulse_excess_ch0).margin(1e-4));
    CHECK(result.scale_factors_jy[1] ==
          Catch::Approx(expected_flux_ch1 / pulse_excess_ch1).margin(1e-4));

    // Apply the scale and verify the archive is in Jansky.
    phasar::pol::apply_flux_scale(standard, result.scale_factors_jy);
    CHECK(standard.state.flux_scale == phasar::FluxScale::Jansky);
    // Profile must be scaled.
    CHECK(standard.profile_ptr(0, 0, 0)[0] > 0.0f);
}