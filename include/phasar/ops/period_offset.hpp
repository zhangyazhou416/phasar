#pragma once

#include <cstddef>
#include <vector>

#include "phasar/core/archive.hpp"

namespace phasar::ops {

/// Options for the folding-period offset sweep (PSRCHIVE pdmp period
/// search).  A small error in the folding period causes a progressive
/// phase drift of the pulse across sub-integrations: the accumulated
/// phase error at sub-integration i is
///
///   δφ_i = −(t_i − t_0) · ΔP / P²        (turns)
///
/// where ΔP = P_trial − P_ref (seconds).  Correcting the period by the
/// offset that maximises the integrated S/N is equivalent to finding the
/// true barycentric period of the pulsar.
struct PeriodOffsetOptions {
    /// Half-range of the search in microseconds (default 10 µs ≈
    /// ±10 µs around the reference period).
    double range_us = 10.0;
    /// Trial step size in microseconds (default 0.1 µs).
    double step_us = 0.1;
    /// Off-pulse fraction for integrated S/N estimation.
    double baseline_duty_cycle = 0.15;
};

struct PeriodOffsetTrial {
    double period_offset_us = 0.0; ///< ΔP in microseconds
    double snr = 0.0;              ///< integrated S/N after re-integrating
};

/// Sweep the folding-period offset over ±range_us in steps of step_us,
/// correct the sub-integration phases for each trial and measure the
/// integrated S/N of the resulting profile.  The input archive is not
/// modified.  Returns the list of (ΔP, S/N) ordered by increasing offset.
std::vector<PeriodOffsetTrial> search_period_offset(
    const Archive& arch, const PeriodOffsetOptions& opt = {});

} // namespace phasar::ops