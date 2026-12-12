#include <cmath>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "phasar/core/archive.hpp"
#include "phasar/core/error.hpp"
#include "phasar/pol/faraday.hpp"
#include "phasar/pol/stokes.hpp"

namespace {

constexpr double kTwoPi = 6.283185307179586476925286766559;

/// Fill an archive with a known Coherence pattern:
///   A = 3, B = 1, Re[A·B*] = 0.7, Im[A·B*] = 0.2  (constant over all bins)
void fill_coherence_pattern(phasar::Archive& arch) {
    for (std::size_t isub = 0; isub < arch.nsub(); ++isub) {
        for (std::size_t ichan = 0; ichan < arch.nchan(); ++ichan) {
            arch.weight(isub, ichan) = 1.0f;
            arch.freq_mhz(isub, ichan) = 1400.0;
            std::fill_n(arch.profile_ptr(isub, 0, ichan), arch.nbin(), 3.0f);
            std::fill_n(arch.profile_ptr(isub, 1, ichan), arch.nbin(), 1.0f);
            std::fill_n(arch.profile_ptr(isub, 2, ichan), arch.nbin(), 0.7f);
            std::fill_n(arch.profile_ptr(isub, 3, ichan), arch.nbin(), 0.2f);
        }
    }
}

} // namespace

TEST_CASE("Coherence <-> Stokes conversion matches PSRCHIVE coefficients",
          "[pol][stokes]") {
    phasar::Archive arch(1, 4, 2, 16);
    arch.state.pol_state = phasar::PolState::Coherence;
    fill_coherence_pattern(arch);

    // Coherence -> Stokes: I = A+B = 4, Q = A-B = 2, U = 2Re = 1.4, V = 2Im = 0.4
    phasar::pol::convert_state(arch, phasar::PolState::Stokes);
    REQUIRE(arch.profile_ptr(0, 0, 0)[0] == Catch::Approx(4.0f).margin(1e-6f));
    REQUIRE(arch.profile_ptr(0, 1, 0)[0] == Catch::Approx(2.0f).margin(1e-6f));
    REQUIRE(arch.profile_ptr(0, 2, 0)[0] == Catch::Approx(1.4f).margin(1e-6f));
    REQUIRE(arch.profile_ptr(0, 3, 0)[0] == Catch::Approx(0.4f).margin(1e-6f));

    // Stokes -> Coherence restores the original values exactly.
    phasar::pol::convert_state(arch, phasar::PolState::Coherence);
    REQUIRE(arch.profile_ptr(0, 0, 0)[0] == Catch::Approx(3.0f).margin(1e-6f));
    REQUIRE(arch.profile_ptr(0, 1, 0)[0] == Catch::Approx(1.0f).margin(1e-6f));
    REQUIRE(arch.profile_ptr(0, 2, 0)[0] == Catch::Approx(0.7f).margin(1e-6f));
    REQUIRE(arch.profile_ptr(0, 3, 0)[0] == Catch::Approx(0.2f).margin(1e-6f));

    // npol guard
    phasar::Archive two_pol(1, 2, 1, 8);
    two_pol.state.pol_state = phasar::PolState::Coherence;
    REQUIRE_THROWS_AS(phasar::pol::convert_state(two_pol, phasar::PolState::Stokes),
                      phasar::Error);
}

TEST_CASE("Circular-basis conversion follows the PSRCHIVE slot permutation",
          "[pol][stokes][circular]") {
    phasar::Archive arch(1, 4, 1, 8);
    arch.state.pol_state = phasar::PolState::Coherence;
    phasar::ReceiverInfo receiver;
    receiver.basis = phasar::ReceiverInfo::Basis::Circular;
    arch.meta.receiver = receiver;

    // Circular slots hold the RAW cross terms: L = 5, R = 2,
    // Re(L·R*) = 0.6, Im(L·R*) = -0.3 (the ->Stokes doubling supplies the 2).
    fill_coherence_pattern(arch);
    std::fill_n(arch.profile_ptr(0, 0, 0), 8, 5.0f);
    std::fill_n(arch.profile_ptr(0, 1, 0), 8, 2.0f);
    std::fill_n(arch.profile_ptr(0, 2, 0), 8, 0.6f);
    std::fill_n(arch.profile_ptr(0, 3, 0), 8, -0.3f);

    // PSRCHIVE circular mapping: I = L+R = 7, V = L-R = 3, Q = 2Re = 1.2, U = 2Im = -0.6
    phasar::pol::convert_state(arch, phasar::PolState::Stokes);
    REQUIRE(arch.profile_ptr(0, 0, 0)[0] == Catch::Approx(7.0f).margin(1e-6f));
    REQUIRE(arch.profile_ptr(0, 1, 0)[0] == Catch::Approx(1.2f).margin(1e-6f));
    REQUIRE(arch.profile_ptr(0, 2, 0)[0] == Catch::Approx(-0.6f).margin(1e-6f));
    REQUIRE(arch.profile_ptr(0, 3, 0)[0] == Catch::Approx(3.0f).margin(1e-6f));

    // Round trip restores [L, R, Re, Im].
    phasar::pol::convert_state(arch, phasar::PolState::Coherence);
    REQUIRE(arch.profile_ptr(0, 0, 0)[0] == Catch::Approx(5.0f).margin(1e-6f));
    REQUIRE(arch.profile_ptr(0, 1, 0)[0] == Catch::Approx(2.0f).margin(1e-6f));
    REQUIRE(arch.profile_ptr(0, 2, 0)[0] == Catch::Approx(0.6f).margin(1e-6f));
    REQUIRE(arch.profile_ptr(0, 3, 0)[0] == Catch::Approx(-0.3f).margin(1e-6f));
}

TEST_CASE("defaraday rotates position angle by RM·lambda^2 and round-trips", "[pol][faraday]") {
    constexpr std::size_t kNbin = 64;
    constexpr double kRm = 75.0;          // rad m^-2
    constexpr double kRef = 1300.0;       // MHz

    phasar::Archive arch(1, 4, 8, kNbin);
    arch.state.pol_state = phasar::PolState::Stokes;
    arch.meta.centre_freq_mhz = kRef;
    arch.meta.bandwidth_mhz = -160.0;

    for (std::size_t ichan = 0; ichan < 8; ++ichan) {
        const double freq = 1400.0 - 20.0 * static_cast<double>(ichan);
        arch.freq_mhz(0, ichan) = freq;
        arch.weight(0, ichan) = 1.0f;
        // Pure +Q across the band (PA = 0 at the reference before correction).
        std::fill_n(arch.profile_ptr(0, 1, ichan), kNbin, 2.0f);
        std::fill_n(arch.profile_ptr(0, 2, ichan), kNbin, 0.0f);
    }

    // Simulate the ISM: apply defaraday with the NEGATIVE RM. The operator
    // undoes a medium of +RM by rotating the position angle through
    // -RM·(lambda^2 - lambda_ref^2); running it with -RM therefore imprints
    // the +RM medium signature on the data.
    phasar::pol::DefaradayOptions inject;
    inject.rm          = -kRm;
    inject.ref_freq_mhz = kRef;
    inject.record_history = false;
    phasar::pol::defaraday(arch, inject);

    // Undo the injection: correcting for RM = 0 relative to the *injected*
    // state (applied_rm = -kRm) subtracts exactly the injected rotation,
    // restoring the intrinsic pure-Q profile.
    phasar::pol::DefaradayOptions undo;
    undo.rm          = 0.0;
    undo.ref_freq_mhz = kRef;
    undo.record_history = true;
    phasar::pol::defaraday(arch, undo);

    for (std::size_t ichan = 0; ichan < 8; ++ichan) {
        REQUIRE(arch.profile_ptr(0, 1, ichan)[0] == Catch::Approx(2.0f).margin(1e-5f));
        REQUIRE(arch.profile_ptr(0, 2, ichan)[0] == Catch::Approx(0.0f).margin(1e-5f));
    }
    REQUIRE(arch.state.faraday_corrected);
    REQUIRE(arch.state.applied_rm == Catch::Approx(0.0));

    // The reference-frequency channel must be untouched by a correction
    // anchored there; a channel far away must have been rotated.
    phasar::Archive arch2(1, 4, 8, kNbin);
    arch2.state.pol_state = phasar::PolState::Stokes;
    arch2.meta.centre_freq_mhz = kRef;
    for (std::size_t ichan = 0; ichan < 8; ++ichan) {
        arch2.freq_mhz(0, ichan) = 1400.0 - 20.0 * static_cast<double>(ichan);
        arch2.weight(0, ichan) = 1.0f;
        std::fill_n(arch2.profile_ptr(0, 1, ichan), kNbin, 2.0f);
        std::fill_n(arch2.profile_ptr(0, 2, ichan), kNbin, 0.0f);
    }
    phasar::pol::DefaradayOptions single;
    single.rm = kRm;
    single.ref_freq_mhz = kRef;
    single.record_history = false;
    phasar::pol::defaraday(arch2, single);

    // Measure the PA rotation of the lowest-frequency channel (largest
    // lambda^2). The correction rotates PA by -RM·(lambda^2 - lambda_ref^2);
    // the position angle itself is defined modulo pi, so compare via the
    // doubled angle modulo 2*pi.
    const double q = arch2.profile_ptr(0, 1, 7)[0];
    const double u = arch2.profile_ptr(0, 2, 7)[0];
    const double pa_rot = 0.5 * std::atan2(u, q);
    const double lambda2 = std::pow(299.792458 / arch2.freq_mhz(0, 7), 2);
    const double lambda_ref2 = std::pow(299.792458 / kRef, 2);
    const double expected_pa = -kRm * (lambda2 - lambda_ref2);  // radians
    REQUIRE(pa_rot == Catch::Approx(std::remainder(expected_pa, M_PI)).margin(1e-6));
}

TEST_CASE("rm_synthesis recovers an injected rotation measure", "[pol][rmsynth]") {
    constexpr std::size_t kNbin = 128;
    constexpr std::size_t kChan = 32;
    constexpr double kRm = +123.0;
    constexpr double kRef = 1400.0;

    phasar::Archive arch(1, 4, kChan, kNbin);
    arch.state.pol_state = phasar::PolState::Stokes;
    arch.meta.centre_freq_mhz = kRef;
    arch.meta.bandwidth_mhz = -320.0;

    for (std::size_t ichan = 0; ichan < kChan; ++ichan) {
        const double freq = 1560.0 - 10.0 * static_cast<double>(ichan);
        arch.freq_mhz(0, ichan) = freq;
        arch.weight(0, ichan) = 1.0f;

        // Inject the Faraday PA rotation chi(f) = RM·lambda^2(f) directly:
        // pure Q at PA zero becomes (Q, U) = (L·cos(2chi), L·sin(2chi)).
        const double lambda2 = std::pow(299.792458 / freq, 2);
        const double chi = kRm * lambda2;
        std::fill_n(arch.profile_ptr(0, 0, ichan), kNbin, 10.0f);
        for (std::size_t i = 0; i < kNbin; ++i) {
            arch.profile_ptr(0, 1, ichan)[i] = static_cast<float>(6.0 * std::cos(2.0 * chi));
            arch.profile_ptr(0, 2, ichan)[i] = static_cast<float>(6.0 * std::sin(2.0 * chi));
        }
        std::fill_n(arch.profile_ptr(0, 3, ichan), kNbin, 0.0f);
    }

    phasar::pol::RmSynthesisOptions synth;
    synth.rm_min = -500.0;
    synth.rm_max = 500.0;
    synth.rm_step = 0.5;
    // The flat synthetic pattern carries no baseline structure; disabling the
    // baseline subtraction keeps the whole profile as signal.
    synth.subtract_baseline = false;
    const auto result = phasar::pol::rm_synthesis(arch, synth);

    // The synthesis exponent exp(-2i·RM·lambda^2) must undo the injected
    // +RM·lambda^2 phase — the peak must land on the injected RM.
    REQUIRE(result.best_rm == Catch::Approx(kRm).margin(0.51));
    REQUIRE(result.peak_amplitude > 0.9);
}
