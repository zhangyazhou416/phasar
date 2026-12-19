#pragma once

#include <cstddef>
#include <vector>

#include "phasar/core/archive.hpp"

namespace phasar::ops {

// ---------------------------------------------------------------------------
// Single-pulse measurements and giant-pulse detection (PSRCHIVE spa)
// ---------------------------------------------------------------------------

/// How the intensity of a single pulse is measured from its
/// sub-integration profile.
enum class PulseFluxMethod {
    Total,      ///< Sum of every phase bin after baseline subtraction
    Peak,       ///< Maximum bin (optionally inside a phase window)
    FixedPhase, ///< Sum over a phase window centred on a chosen phase
};

struct SinglePulseOptions {
    PulseFluxMethod method = PulseFluxMethod::Total;

    /// Fraction of phase used to locate/measure the off-pulse baseline.
    double baseline_duty_cycle = 0.15;

    /// Phase centre [0, 1) for Peak windows and FixedPhase measurements.
    double phase_centre = 0.0;

    /// Window width in turns (0 = whole profile for Peak). Required > 0 for
    /// FixedPhase.
    double window_turns = 0.0;
};

struct SinglePulseMeasurement {
    std::size_t subint = 0; ///< sub-integration index in the archive
    double flux = 0.0;      ///< measured flux/intensity (baseline removed)
    double phase = 0.0;     ///< pulse phase (turns, bin centre convention)
    double noise = 0.0;     ///< off-pulse RMS of the sub-integration profile
};

/// Measure every sub-integration as one pulse (each sub-integration is
/// assumed to be folded over a single pulse period). All non-zero-weight
/// channels are combined into one weighted-mean profile using polarization
/// 0 as total intensity; the off-pulse baseline is subtracted before the
/// flux is measured. Sub-integrations with no valid channels are skipped.
std::vector<SinglePulseMeasurement> measure_single_pulses(
    const Archive& arch, const SinglePulseOptions& opt = {});

struct GiantPulseResult {
    /// Flux of every pulse normalised by `normalisation` (or the mean flux
    /// when normalisation <= 0) and shifted by `offset`.
    std::vector<double> normalised_flux;
    /// Indices into the input pulse vector of the detected giant pulses.
    std::vector<std::size_t> giant_indices;
    /// Detection threshold: mean + RMS of the normalised fluxes.
    double threshold = 0.0;
    /// Mean raw flux of all pulses.
    double mean_flux = 0.0;
};

/// Giant-pulse detection following PSRCHIVE spa: raw fluxes are divided by
/// `normalisation` (or the sample mean when <= 0) and shifted by `offset`
/// (e.g. a noise baseline); pulses with normalised flux > `factor` are
/// flagged. The detection threshold reported is the mean plus the RMS of the
/// normalised fluxes.
GiantPulseResult find_giant_pulses(const std::vector<SinglePulseMeasurement>& pulses,
                                   double factor = 5.0,
                                   double normalisation = 0.0,
                                   double offset = 0.0);

struct HistogramBin {
    double centre = 0.0;      ///< bin centre (log flux when log_scale)
    double probability = 0.0; ///< count / number of values
    double error = 0.0;       ///< sqrt(count) / number of values
};

/// Probability histogram of pulse fluxes. When `min_value >= max_value` the
/// range is taken from the data (and widened by +/-10% when all values are
/// equal). With `log_scale`, only positive values are used and their natural
/// logarithms are histogrammed. Empty bins are omitted.
std::vector<HistogramBin> pulse_flux_histogram(const std::vector<double>& values,
                                               std::size_t nbin,
                                               double min_value = 0.0,
                                               double max_value = 0.0,
                                               bool log_scale = false);

// ---------------------------------------------------------------------------
// Principal component analysis of a pulse stack (PSRCHIVE psrpca)
// ---------------------------------------------------------------------------

struct PcaOptions {
    /// Number of eigenprofiles/components to compute (clamped to the stack
    /// dimensions).
    std::size_t components = 5;

    /// Subspace iteration limit.
    std::size_t max_iterations = 200;

    /// Relative convergence tolerance on the eigenvalues.
    double tolerance = 1e-9;

    /// Centre the pulses about the mean profile before the decomposition.
    bool subtract_mean = true;
};

struct PrincipalComponents {
    /// Mean profile (phase bins).
    std::vector<double> mean_profile;
    /// Eigenprofiles, `components` vectors of length nbin with unit norm,
    /// ordered by decreasing eigenvalue.
    std::vector<std::vector<double>> eigenprofiles;
    /// Variance (mean-square amplitude) along each eigenprofile, descending.
    /// The sum over all possible components equals `total_variance`.
    std::vector<double> eigenvalues;
    /// Projection of every centred pulse onto each eigenprofile:
    /// coefficients[isub][k] = pulse(isub) . eigenprofiles[k].
    std::vector<std::vector<double>> coefficients;
    /// Total variance (mean-square of all centred pulse amplitudes).
    double total_variance = 0.0;
};

/// Principal component analysis of a pulse stack: rows are the
/// sub-integrations (each combined over channels as in
/// measure_single_pulses) and columns are the phase bins of polarization 0.
/// The eigenprofiles span the dominant modes of pulse-shape variability.
PrincipalComponents profile_pca(const Archive& arch, const PcaOptions& opt = {});

} // namespace phasar::ops