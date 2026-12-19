// Unit test for MTM full-Stokes template matching.

#include <cmath>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "phasar/ops/rotate.hpp"
#include "phasar/timing/mtm.hpp"

namespace {

constexpr std::size_t kNbin = 256;

// Smooth Gaussian pulse for Stokes I, Q, U; V = 0.
void make_profiles(std::vector<float>& I, std::vector<float>& Q,
                   std::vector<float>& U, std::vector<float>& V,
                   double centre, double amp_i, double amp_q, double amp_u) {
    I.resize(kNbin); Q.resize(kNbin); U.resize(kNbin); V.assign(kNbin, 0.0f);
    for (std::size_t i = 0; i < kNbin; ++i) {
        const double x = static_cast<double>(i) - centre;
        const double g = std::exp(-0.5 * (x / 4.0) * (x / 4.0));
        I[i] = static_cast<float>(5.0 + amp_i * g);
        Q[i] = static_cast<float>(5.0 + amp_q * g);
        U[i] = static_cast<float>(5.0 + amp_u * g);
    }
}

} // namespace

TEST_CASE("mtm_fit recovers injected shift, scale and differential phase",
          "[timing][mtm]") {
    std::vector<float> tI, tQ, tU, tV;
    make_profiles(tI, tQ, tU, tV, 80.0, 100.0, 30.0, -20.0);

    // Scale and phase to inject.
    const double true_shift = 0.03; // turns
    const double scale_i = 1.2;
    const double scale_l = 0.8;
    const double diff_phase_deg = 15.0;
    const double diff_phase_rad = diff_phase_deg * M_PI / 180.0;

    // Apply: rotate template by shift, scale I, rotate and scale Q/U.
    auto shifted = tI;
    phasar::ops::rotate_profile(shifted.data(), kNbin, true_shift);
    for (std::size_t i = 0; i < kNbin; ++i) shifted[i] *= static_cast<float>(scale_i);

    auto obsQ = tQ, obsU = tU;
    phasar::ops::rotate_profile(obsQ.data(), kNbin, true_shift);
    phasar::ops::rotate_profile(obsU.data(), kNbin, true_shift);
    // Apply complex scale: (Q',U') = s_L * rot(φ) * (Q,U)
    const double c = std::cos(diff_phase_rad), s = std::sin(diff_phase_rad);
    for (std::size_t i = 0; i < kNbin; ++i) {
        const double q0 = obsQ[i] - 5.0, u0 = obsU[i] - 5.0;
        const double q1 = scale_l * (c * q0 - s * u0);
        const double u1 = scale_l * (s * q0 + c * u0);
        obsQ[i] = static_cast<float>(5.0 + q1);
        obsU[i] = static_cast<float>(5.0 + u1);
    }

    phasar::timing::MtmOptions opt;
    opt.max_harmonic = 64;
    const auto res = phasar::timing::mtm_fit(
        shifted.data(), obsQ.data(), obsU.data(), tV.data(),
        tI.data(), tQ.data(), tU.data(), tV.data(), kNbin, opt);

    CHECK(res.shift_turns == Catch::Approx(true_shift).margin(5e-4));
    CHECK(res.scale_i == Catch::Approx(scale_i).margin(1e-2));
    CHECK(res.scale_l == Catch::Approx(scale_l).margin(1e-2));
    CHECK(std::remainder(res.diff_phase_deg - diff_phase_deg, 360.0) ==
          Catch::Approx(0.0).margin(1.0));
    CHECK(res.shift_error_turns > 0.0);
    CHECK(res.reduced_chisq >= 0.0);
}