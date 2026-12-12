#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "phasar/core/archive.hpp"
#include "phasar/core/mjd.hpp"
#include "phasar/timing/fourier_shift.hpp"

namespace phasar::timing {

/// One pulse time-of-arrival measurement.
struct ToaEntry {
    std::string pulsar_name;      // PSRNAME-style source label written to the .tim file
    MJD         arrival;          // Topocentric arrival time (epoch + shift * period)
    double      error_us     = 0.0;  // Formal 1-sigma TOA uncertainty (microseconds)
    double      freq_mhz     = 0.0;  // Observing frequency written to the .tim file (MHz)
    std::string telescope;        // Observatory label written to the .tim file
    std::size_t subint_index = 0; // Source subintegration in the input archive

    // Diagnostics kept for inspection / filtering (not written to FORMAT 1).
    double phase_shift_turns = 0.0;
    double scale             = 1.0;
    double reduced_chisq     = 0.0;
};

struct ToaOptions {
    /// Highest Fourier harmonic used in the fit (0 = all harmonics, nbin/2).
    std::size_t max_harmonic = 0;

    /// Off-pulse fraction used for baseline noise (error bar) estimation.
    double baseline_duty_cycle = 0.15;

    /// Add BackendInfo::delay (PSRFITS BE_DELAY) to every arrival time, the
    /// same correction PSRCHIVE applies when a backend extension is present.
    bool apply_backend_delay = true;
};

/// Reduce an archive to a single total-intensity template profile:
/// pscrunch (4 pol -> I) followed by fscrunch (all channels -> 1).
/// Returns the profile amplitudes; length equals arch.nbin().
std::vector<float> make_template_profile(const Archive& arch);

/// Compute one TOA per (non-zero-weight) subintegration of `observation`,
/// fitting each total-intensity subint profile against `template_profile`.
///
/// The observation is pscrunched and frequency-scrunched to a single channel
/// first, so nbin must match template_profile.size(). The arrival time of a
/// subint is
///
///   t_arrival = epoch(subint) + shift_turns * folding_period(subint)
///
/// matching the PSRCHIVE ArrivalTime convention where the archive epoch is
/// the rise time of bin 0. Zero-weight subintegrations are skipped.
std::vector<ToaEntry> compute_toas(const Archive& observation,
                                   const float* template_profile, std::size_t template_nbin,
                                   const ToaOptions& options = {},
                                   const ExecutionContext& ctx = {});

/// Format TOA entries as a tempo2-style .tim document.
///   "FORMAT 1" followed by: <name> <MJD> <error_us> <freq_mhz> <site>
/// When format is "tempo2", emits tempo2's native column order instead:
///   <name> <freq_mhz> <MJD> <error_us> [flags] <site>
std::string format_tim(const std::vector<ToaEntry>& toas,
                       std::string_view format = "tempo2");

} // namespace phasar::timing
