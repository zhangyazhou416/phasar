#pragma once

#include <cstddef>
#include <vector>

#include "phasar/core/archive.hpp"

namespace phasar::ops {

/// Options for the frequency-offset sweep (PSRCHIVE psrdnu): shifts the
/// channel frequency grid by small steps over the range of one channel
/// bandwidth and re-dedisperses the archive at each trial, measuring the
/// integrated profile S/N to find the frequency offset that gives the
/// sharpest pulse.
struct FrequencyOffsetOptions {
    /// Number of trial steps (default 100, covering ±0.5 channel bandwidth).
    int ntrial = 100;

    /// Off-pulse fraction used for integrated S/N estimation.
    double baseline_duty_cycle = 0.15;
};

/// One trial of the frequency-offset sweep.
struct FrequencyOffsetTrial {
    double frequency_mhz = 0.0; ///< new centre frequency (MHz)
    double snr = 0.0;           ///< integrated S/N after re-dedispersion
};

/// Search for the frequency offset that maximises the integrated
/// signal-to-noise ratio of the total-intensity, time-scrunched,
/// polarization-scrunched archive.
///
/// At every trial the frequency grid of the archive is shifted by the
/// trial offset and the archive is re-dedispersed with the new channel
/// frequencies (and then fully frequency-scrunched).  The sweep covers
/// ±0.5 channel-bandwidth with `ntrial` steps, so the trial step is
/// channel_bandwidth / ntrial MHz.
///
/// The input archive is not modified: each trial operates on an internal
/// copy.  The caller should time-scrunch and polarisation-scrunch the
/// archive first for a meaningful S/N measurement.
std::vector<FrequencyOffsetTrial> search_frequency_offset(
    const Archive& arch, const FrequencyOffsetOptions& opt = {});

} // namespace phasar::ops