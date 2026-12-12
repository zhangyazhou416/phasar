#include <cmath>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "phasar/core/archive.hpp"
#include "phasar/ops/baseline.hpp"
#include "phasar/ops/combine.hpp"
#include "phasar/ops/dispersion.hpp"
#include "phasar/ops/fft.hpp"
#include "phasar/ops/pipeline.hpp"
#include "phasar/ops/rotate.hpp"
#include "phasar/ops/scrunch.hpp"

namespace {

constexpr double kTwoPi = 6.283185307179586476925286766559;

// Band-limited periodic Gaussian-like pulse (smooth in Fourier domain for exact sub-bin shift)
std::vector<float> make_bandlimited_pulse(std::size_t nbin, double center_phase) {
    std::vector<float> prof(nbin, 0.0f);
    for (std::size_t i = 0; i < nbin; ++i) {
        const double ph = static_cast<double>(i) / static_cast<double>(nbin);
        double       v  = 1.0;
        for (int k = 1; k <= 8; ++k) {
            const double amp = std::exp(-0.08 * k * k);
            v += 2.0 * amp * std::cos(kTwoPi * k * (ph - center_phase));
        }
        prof[i] = static_cast<float>(v);
    }
    return prof;
}

} // namespace

TEST_CASE("FftWorkspace round-trip and Fourier phase rotation sign convention", "[ops][fft]") {
    constexpr std::size_t kNbin = 128;
    phasar::ops::FftWorkspace ws(kNbin);

    // Positive phase_turns shifts peak LEFT (from phase 0.50 -> phase 0.375)
    auto prof     = make_bandlimited_pulse(kNbin, 0.50);
    auto expected = make_bandlimited_pulse(kNbin, 0.375);

    ws.rotate_phase(prof.data(), 0.125);
    for (std::size_t i = 0; i < kNbin; ++i) {
        REQUIRE(prof[i] == Catch::Approx(expected[i]).margin(1e-5f));
    }

    // Sub-bin rotation + inverse rotation restores original profile
    auto orig = make_bandlimited_pulse(kNbin, 0.42);
    auto tmp  = orig;
    ws.rotate_phase(tmp.data(), 0.0371);
    ws.rotate_phase(tmp.data(), -0.0371);
    for (std::size_t i = 0; i < kNbin; ++i) {
        REQUIRE(tmp[i] == Catch::Approx(orig[i]).margin(1e-5f));
    }
}

TEST_CASE("Differential dedispersion aligns dispersed channels and is idempotent", "[ops][dm]") {
    constexpr std::size_t kNbin  = 256;
    constexpr std::size_t kNchan = 16;
    constexpr double      kDm    = 25.0;
    constexpr double      kRef   = 1400.0;
    constexpr double      kPfold = 0.25;

    phasar::Archive arch(2, 1, kNchan, kNbin);
    arch.meta.centre_freq_mhz = kRef;
    arch.meta.bandwidth_mhz   = -320.0;
    arch.state.dm             = kDm;
    arch.state.pol_state      = phasar::PolState::Intensity;

    const auto aligned_ref = make_bandlimited_pulse(kNbin, 0.50);

    for (std::size_t isub = 0; isub < 2; ++isub) {
        arch.durations_sec[isub]   = 10.0;
        arch.folding_periods[isub] = kPfold;
        for (std::size_t ichan = 0; ichan < kNchan; ++ichan) {
            const double freq        = 1550.0 - 20.0 * static_cast<double>(ichan);
            arch.freq_mhz(isub, ichan) = freq;
            arch.weight(isub, ichan)   = (ichan == 5) ? 0.0f : 1.0f;

            // Dispersed signal arrives LATER by +delay at lower freq -> peak at 0.50 + delay/P
            const double dt = phasar::ops::dispersion_delay_sec(kDm, freq, kRef);
            const auto   dispersed = make_bandlimited_pulse(kNbin, 0.50 + dt / kPfold);
            std::copy(dispersed.begin(), dispersed.end(), arch.profile_ptr(isub, 0, ichan));
        }
    }

    phasar::ops::dedisperse(arch);
    REQUIRE(arch.state.dedispersed);
    REQUIRE(arch.state.applied_dm == Catch::Approx(kDm));

    // All non-zero-weight channels should now match aligned_ref
    for (std::size_t ichan = 0; ichan < kNchan; ++ichan) {
        if (ichan == 5) continue;
        const float* p = arch.profile_ptr(0, 0, ichan);
        for (std::size_t i = 0; i < kNbin; ++i) {
            REQUIRE(p[i] == Catch::Approx(aligned_ref[i]).margin(2e-5f));
        }
    }

    // Calling dedisperse a second time with same DM is an exact no-op
    phasar::ops::dedisperse(arch);
    for (std::size_t i = 0; i < kNbin; ++i) {
        REQUIRE(arch.profile_ptr(0, 0, 0)[i] == Catch::Approx(aligned_ref[i]).margin(2e-5f));
    }

    // Re-dedispersing to DM=0 reverts cleanly back to original dispersed state
    phasar::ops::DedisperseOptions revert;
    revert.dm = 0.0;
    phasar::ops::dedisperse(arch, revert);
    const double dt0 = phasar::ops::dispersion_delay_sec(kDm, arch.freq_mhz(0, 0), kRef);
    const auto   orig0 = make_bandlimited_pulse(kNbin, 0.50 + dt0 / kPfold);
    for (std::size_t i = 0; i < kNbin; ++i) {
        REQUIRE(arch.profile_ptr(0, 0, 0)[i] == Catch::Approx(orig0[i]).margin(2e-5f));
    }
}

TEST_CASE("Scrunch operators respect zero weights, coherence sum, and bin reduction", "[ops][scrunch]") {
    phasar::Archive arch(4, 4, 4, 64);
    arch.state.pol_state    = phasar::PolState::Coherence;
    arch.meta.centre_freq_mhz = 1400.0;
    arch.meta.bandwidth_mhz   = 400.0;

    for (std::size_t is = 0; is < 4; ++is) {
        arch.durations_sec[is]   = 10.0;
        arch.epochs[is]          = phasar::MJD(60000, static_cast<int32_t>(is * 10), 0.0);
        arch.folding_periods[is] = 0.1;
        for (std::size_t ic = 0; ic < 4; ++ic) {
            arch.freq_mhz(is, ic) = 1250.0 + 100.0 * static_cast<double>(ic);
            arch.weight(is, ic)   = (ic == 0) ? 0.0f : 2.0f; // chan 0 zapped!
            for (std::size_t ip = 0; ip < 4; ++ip) {
                float val = (ic == 0) ? 99999.0f : (ip == 0 ? 3.0f : (ip == 1 ? 7.0f : 1.0f));
                std::fill_n(arch.profile_ptr(is, ip, ic), 64, val);
            }
        }
    }

    phasar::ops::pscrunch(arch);
    REQUIRE(arch.npol() == 1);
    REQUIRE(arch.state.pol_state == phasar::PolState::Intensity);
    REQUIRE(arch.profile_ptr(0, 0, 1)[0] == Catch::Approx(10.0f)); // AA(3) + BB(7)

    phasar::ops::fscrunch(arch, 0);
    REQUIRE(arch.nchan() == 1);
    REQUIRE(arch.weight(0, 0) == Catch::Approx(6.0f)); // 3 active chans * weight 2
    REQUIRE(arch.freq_mhz(0, 0) == Catch::Approx(1450.0)); // mean of 1350, 1450, 1550
    REQUIRE(arch.profile_ptr(0, 0, 0)[0] == Catch::Approx(10.0f)); // chan 0 (99999) ignored!

    phasar::ops::tscrunch(arch, 2);
    REQUIRE(arch.nsub() == 2);
    REQUIRE(arch.durations_sec[0] == Catch::Approx(20.0));
    REQUIRE(arch.weight(0, 0) == Catch::Approx(12.0f));

    phasar::ops::bscrunch(arch, 4);
    REQUIRE(arch.nbin() == 16);
    REQUIRE(arch.profile_ptr(0, 0, 0)[0] == Catch::Approx(10.0f));
}

TEST_CASE("Baseline estimation, removal, merge/split, and JSON pipeline", "[ops][pipeline]") {
    phasar::Archive arch(4, 1, 4, 64);
    arch.meta.centre_freq_mhz = 1400.0;
    arch.meta.bandwidth_mhz   = 40.0;
    arch.state.pol_state      = phasar::PolState::Intensity;

    for (std::size_t is = 0; is < 4; ++is) {
        arch.durations_sec[is]   = 5.0;
        arch.epochs[is]          = phasar::MJD(60100, static_cast<int32_t>(is * 5), 0.0);
        arch.folding_periods[is] = 0.5;
        for (std::size_t ic = 0; ic < 4; ++ic) {
            arch.freq_mhz(is, ic) = 1385.0 + 10.0 * static_cast<double>(ic);
            float* p = arch.profile_ptr(is, 0, ic);
            for (std::size_t i = 0; i < 64; ++i) {
                const double ph = static_cast<double>(i) / 64.0;
                p[i] = 100.0f + static_cast<float>(20.0 * std::exp(-0.5 * std::pow((ph - 0.5) / 0.04, 2.0)));
            }
        }
    }

    // Split + merge round-trip (time & freq)
    auto tchunks = phasar::ops::split_time(arch, 2);
    REQUIRE(tchunks.size() == 2);
    auto tmerged = phasar::ops::merge_time({&tchunks[1], &tchunks[0]}, true);
    REQUIRE(tmerged.nsub() == 4);
    REQUIRE(tmerged.epochs[0] < tmerged.epochs[3]);

    auto fchunks = phasar::ops::split_freq(arch, 2);
    REQUIRE(fchunks.size() == 2);
    auto fmerged = phasar::ops::merge_freq({&fchunks[0], &fchunks[1]});
    REQUIRE(fmerged.nchan() == 4);
    REQUIRE(fmerged.freq_mhz(0, 3) == Catch::Approx(1415.0));

    // Pipeline JSON execution
    phasar::ops::run_pipeline_json(arch, R"({
        "steps": [
            {"op": "remove_baseline", "duty_cycle": 0.2},
            {"op": "fscrunch", "factor": 0},
            {"op": "tscrunch", "factor": 0},
            {"op": "bscrunch", "factor": 2}
        ]
    })");
    REQUIRE(arch.nsub() == 1);
    REQUIRE(arch.nchan() == 1);
    REQUIRE(arch.nbin() == 32);
    REQUIRE(arch.state.baseline_removed);
    // Off-pulse bin near 0 should now be ~0.0 (baseline 100 removed)
    REQUIRE(arch.profile_ptr(0, 0, 0)[0] == Catch::Approx(0.0f).margin(1e-3f));
}
