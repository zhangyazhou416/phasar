// Search for the optimal frequency offset by re-dedispersing the archive at
// trial channel-frequency grids and measuring the integrated profile S/N
// (replaces PSRCHIVE psrdnu).
//
// The method is based on the fact that a small systematic error in the
// channel centre frequencies translates into an imprecise dispersion-delay
// correction across the band, broadening the folded pulse profile and
// reducing its integrated signal-to-noise ratio.  By sweeping a trial
// frequency shift, re-dedispersing and measuring the resulting S/N, one
// can locate the frequency offset that gives the sharpest pulse —
// equivalent to a fine search over the dispersion measure or a correction
// to the receiver frequency calibration.
//
// The sweep covers one full channel bandwidth (±0.5 chan_bw) with `ntrial`
// steps, so the trial step size is  chan_bw / ntrial  MHz.  For each trial
// a copy of the archive is created, its channel centre frequencies are
// shifted, and it is re-dedispersed (with the new frequency grid) and then
// frequency-scrunched to a single total-intensity profile.  The integrated
// S/N of that profile is recorded against the new centre frequency.
//
// The input archive should be time- and polarization-scrunched first (the
// function does not do this automatically).

#include "phasar/ops/frequency_offset.hpp"

#include <cmath>
#include <vector>

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"
#include "phasar/ops/baseline.hpp"
#include "phasar/ops/dispersion.hpp"
#include "phasar/ops/scrunch.hpp"

namespace phasar::ops {

std::vector<FrequencyOffsetTrial> search_frequency_offset(
    const Archive& arch, const FrequencyOffsetOptions& opt) {
    arch.validate();
    if (!arch.has_data()) {
        PHASAR_THROW(InvalidState,
                     "search_frequency_offset requires a data archive");
    }

    const std::size_t nsub  = arch.nsub();
    const std::size_t nchan = arch.nchan();
    const std::size_t nbin  = arch.nbin();
    if (nsub == 0 || nchan < 2 || nbin == 0) {
        PHASAR_LOG_WARN("ops",
                        "search_frequency_offset: archive must have nsub>0, "
                        "nchan>=2, nbin>0 (got {}, {}, {})",
                        nsub, nchan, nbin);
        return {};
    }
    if (opt.ntrial < 4) {
        PHASAR_THROW(InvalidArgument,
                     "search_frequency_offset: ntrial must be >= 4 (got {})",
                     opt.ntrial);
    }

    // Work from a clean reference: time- and polarisation-scrunched to a
    // single total-intensity profile, with the original frequencies still
    // in place (the sweep will create trial copies from this reference).
    // The reference itself is not used after this, and the caller's archive
    // is never touched.
    Archive reference = arch;

    // Channel bandwidth (may be negative for descending frequency arrays).
    // psrdnu computes it from archive-level bandwidth / nchan.
    const double channel_bandwidth =
        reference.meta.bandwidth_mhz / static_cast<double>(nchan);
    const double centre_frequency = reference.meta.centre_freq_mhz;
    const double trial_step = channel_bandwidth / static_cast<double>(opt.ntrial);

    PHASAR_LOG_INFO("ops",
                    "search_frequency_offset: centre={:.2f} MHz, "
                    "bw={:.2f} MHz, chan_bw={:.4f} MHz, {} trials → step={:.4f} MHz",
                    centre_frequency, reference.meta.bandwidth_mhz,
                    channel_bandwidth, opt.ntrial, trial_step);

    const int half_trials = opt.ntrial / 2;
    std::vector<FrequencyOffsetTrial> results;
    results.reserve(static_cast<std::size_t>(opt.ntrial));

    // For each trial we clone the reference, shift the frequency grid,
    // re-dedisperse (from scratch since the frequencies have changed),
    // frequency-scrunch to a single total-intensity channel, and measure
    // the integrated S/N via the on/off-pulse method.
    for (int i = -half_trials; i < half_trials; ++i) {
        const double new_centre = centre_frequency + i * trial_step;

        // First channel centre frequency when the whole grid is
        // centred at `new_centre`:  new_centre - 0.5 × total_span,
        // where total_span = |bandwidth| - |channel_bandwidth|
        // (the distance from channel 0 to channel nchan-1 centres).
        const double first_channel_centre =
            new_centre - 0.5 * (reference.meta.bandwidth_mhz - channel_bandwidth);

        // Trial archive: deep copy of the reference.
        Archive trial = reference;

        // Push the frequency grid by the trial offset and re-centre.
        for (std::size_t ichan = 0; ichan < nchan; ++ichan) {
            const double shifted_freq =
                first_channel_centre + ichan * channel_bandwidth;
            trial.freq_mhz(0, ichan) = shifted_freq;
        }
        trial.meta.centre_freq_mhz = new_centre;

        // Force a fresh dedispersion with the new frequency grid.
        trial.state.dedispersed = false;
        trial.state.applied_dm   = 0.0;
        ops::dedisperse(trial);

        // Collapse all channels into one total-intensity profile.
        ops::fscrunch(trial);

        // Integrated signal-to-noise of the resulting single profile.
        const ProfileStats stats = compute_profile_stats(
            trial.profile_ptr(0, 0, 0), nbin, opt.baseline_duty_cycle);
        const double snr = stats.snr;

        results.push_back({new_centre, snr});

        PHASAR_LOG_DEBUG("ops",
                         "frequency_offset trial {}: freq={:.4f} MHz, S/N={:.4g}",
                         i, new_centre, snr);
    }

    // Locate the trial with the maximum S/N and report it.
    double best_snr = 0.0;
    double best_frequency = centre_frequency;
    for (const FrequencyOffsetTrial& trial : results) {
        if (trial.snr > best_snr) {
            best_snr = trial.snr;
            best_frequency = trial.frequency_mhz;
        }
    }
    PHASAR_LOG_INFO("ops",
                    "frequency_offset: best S/N={:.4g} at freq={:.4f} MHz "
                    "(offset={:.4f} MHz)",
                    best_snr, best_frequency,
                    best_frequency - centre_frequency);

    return results;
}

} // namespace phasar::ops