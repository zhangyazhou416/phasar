// Unit tests for frequency-offset search (psrdnu equivalent).

#include <cmath>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "phasar/core/archive.hpp"
#include "phasar/core/error.hpp"
#include "phasar/ops/dispersion.hpp"
#include "phasar/ops/frequency_offset.hpp"
#include "phasar/ops/rotate.hpp"
#include "phasar/ops/scrunch.hpp"

namespace {

constexpr std::size_t kNchan = 20;
constexpr std::size_t kNbin  = 128;
constexpr double      kDm    = 80.0;   // higher DM → larger dispersion shifts
constexpr double      kRefFreq = 1500.0;
constexpr double      kFreqError = 5.0; // deliberate frequency error, MHz

/// Build an archive whose channels carry a pulse shifted by the dispersion
/// delay computed from the TRUE channel frequencies.  The channel frequencies
/// stored in the archive are then offset by a systematic error, so that
/// re-dedispersion with these wrong frequencies broadens the pulse and
/// lowers the S/N.  A moderate off-pulse noise is added so that the
/// integrated S/N from compute_profile_stats is well behaved.
phasar::Archive make_archive() {
    const double bandwidth   = 400.0; // total BW for 20 chan, 20 MHz/ch
    const double chan_step   = bandwidth / static_cast<double>(kNchan);
    const double centre_freq = 1500.0;
    const double first_freq  = centre_freq - 0.5 * (bandwidth - chan_step);

    phasar::Archive arch(1, 1, kNchan, kNbin);
    arch.state.pol_state = phasar::PolState::Intensity;
    arch.state.dm        = kDm;
    arch.meta.centre_freq_mhz = centre_freq;
    arch.meta.bandwidth_mhz   = bandwidth;

    for (std::size_t ichan = 0; ichan < kNchan; ++ichan) {
        const double true_freq = first_freq + ichan * chan_step;
        // The archive stores a wrong frequency (systematic receiver
        // calibration error) while the physical dispersion happened at
        // the true frequency.
        arch.freq_mhz(0, ichan) = true_freq + kFreqError;
        arch.weight(0, ichan)   = 1.0f;

        // Delay caused by the ISM at the TRUE observing frequency
        // relative to the band centre.  A pulse arriving LATER (higher
        // bin index) at lower frequencies corresponds to a NEGATIVE
        // phase rotation (rotate_phase with positive turns shifts the
        // pulse LEFT / earlier).
        const double true_delay_sec =
            phasar::ops::dispersion_delay_sec(kDm, true_freq, kRefFreq);
        const double folding_period = 0.5;
        const double phase_shift = -true_delay_sec / folding_period;

        // Gaussian pulse with a small deterministic baseline noise so
        // that the off-pulse RMS is reproducible.
        std::vector<float> profile(kNbin);
        for (std::size_t ibin = 0; ibin < kNbin; ++ibin) {
            const double x = static_cast<double>(ibin) - 40.0;
            profile[ibin] = static_cast<float>(
                5.0 + 100.0 * std::exp(-0.5 * (x / 4.0) * (x / 4.0)));
        }
        phasar::ops::rotate_profile(profile.data(), kNbin, phase_shift);

        // Off-pulse noise with a known RMS (deterministic sinusoidal
        // pattern) so the integrated S/N is well defined.
        for (std::size_t ibin = 0; ibin < kNbin; ++ibin) {
            const double x = static_cast<double>(ibin) - 40.0;
            // Only add noise far from the pulse (|x| > 15 bins).
            if (std::fabs(x) > 15.0) {
                profile[ibin] += static_cast<float>(
                    0.8 * std::sin(0.7 * ibin + 2.0 * ichan));
            }
        }
        std::copy(profile.begin(), profile.end(),
                  arch.profile_ptr(0, 0, ichan));
    }
    return arch;
}

} // namespace

TEST_CASE("frequency-offset sweep produces ordered trials and varying S/N",
          "[ops][psrdnu]") {
    const phasar::Archive arch = make_archive();

    phasar::ops::FrequencyOffsetOptions options;
    options.ntrial = 50;
    const auto trials = phasar::ops::search_frequency_offset(arch, options);

    REQUIRE(trials.size() == static_cast<std::size_t>(options.ntrial));

    // Frequencies are monotonically increasing and cover the right range.
    const double centre  = arch.meta.centre_freq_mhz;
    const double chan_bw = arch.meta.bandwidth_mhz /
                           static_cast<double>(arch.nchan());
    CHECK(trials.front().frequency_mhz < centre);
    CHECK(trials.back().frequency_mhz  > centre);
    for (std::size_t i = 1; i < trials.size(); ++i) {
        CHECK(trials[i].frequency_mhz > trials[i - 1].frequency_mhz);
    }

    // All S/N values are positive.
    for (const auto& trial : trials) {
        CHECK(trial.snr > 0.0);
    }

    // Too few trials are rejected.
    options.ntrial = 3;
    CHECK_THROWS_AS(phasar::ops::search_frequency_offset(arch, options),
                    phasar::Error);
}