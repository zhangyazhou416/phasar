#pragma once

#include "phasar/core/predictor.hpp"
#include "phasar/timing/toa.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace phasar::timing {

/// Which timing-model parameters the fit adjusts, in tempo's conventions:
///   - offset: constant TOA offset at the fit reference epoch (absorbs the
///     arbitrary phase reference of the profile template), seconds;
///   - F0:     spin frequency correction, Hz;
///   - F1:     spin-frequency derivative correction, Hz/s;
///   - DM:     dispersion-measure correction, pc/cm^3.
struct TimingFitOptions {
    bool fit_offset = true;
    bool fit_f0 = true;
    bool fit_f1 = false;
    bool fit_dm = false;

    /// Reject TOAs whose post-fit residual exceeds sigma_clip times the RMS
    /// of the used residuals, then re-solve. 0 disables clipping.
    double sigma_clip = 4.0;

    /// Maximum solve/clip passes (the model is linear, so passes only serve
    /// the iterative outlier rejection).
    int max_iterations = 5;
};

/// Outcome of one timing-model fit. Every delta is the correction to ADD to
/// the model parameter (delta_f0_hz is the correction to F0 in Hz, and so
/// on); parameters that were not fitted are reported as exactly zero.
struct TimingFitResult {
    /// Weighted mean of the used TOA epochs; (t - ref_epoch) defines the F0
    /// and F1 columns of the design matrix.
    double ref_epoch_mjd = 0.0;

    /// Weighted mean observing frequency; the reference of the DM column.
    double ref_freq_mhz = 0.0;

    double delta_offset_sec = 0.0;
    double sigma_offset_sec = 0.0;
    double delta_f0_hz = 0.0;
    double sigma_f0_hz = 0.0;
    double delta_f1_hz = 0.0; // Hz/s
    double sigma_f1_hz = 0.0;
    double delta_dm = 0.0; // pc/cm^3
    double sigma_dm = 0.0;

    /// Residual RMS over the used TOAs, before and after the fit (us).
    double prefit_rms_us = 0.0;
    double postfit_rms_us = 0.0;

    /// chi^2 of the post-fit residuals divided by (n_used - n_fitted).
    double reduced_chisq = 0.0;

    int n_toas = 0;     // TOAs handed to the fit
    int n_used = 0;     // TOAs surviving sigma clipping
    int n_rejected = 0; // n_toas - n_used
    bool converged = false;

    /// Per-TOA post-fit residual (us, observed minus model) and acceptance
    /// flag; both are indexed like the input `toas` vector.
    std::vector<double> residuals_us;
    std::vector<char> accepted;
};

/// Fit timing-model corrections (offset / F0 / F1 / DM) to a set of measured
/// TOAs using weighted Gauss-Newton least squares.
///
/// The residual of TOA i is the fractional part of the predicted pulse phase
/// at the arrival time, wrapped to (-0.5, 0.5] turns and converted to
/// seconds. Because this model is exactly linear in the fitted corrections,
/// each Gauss-Newton pass is a single weighted linear solve; the iteration
/// loop exists only for the sigma-clipping pass.
///
/// The fit requires at least one TOA and refuses combinations that would be
/// singular (e.g. fitting DM from TOAs that all share one observing
/// frequency: the DM column would be a constant, degenerate with the offset
/// column). Throws phasar::Error(InvalidArgument / InvalidState) in those
/// cases.
TimingFitResult fit_timing(const std::vector<ToaEntry>& toas, const PhasePredictor& predictor,
                           const TimingFitOptions& options = {});

/// One timing-model correction to apply to a tempo-style .par text.
struct ParUpdates {
    std::optional<double> f0_hz; // F0
    std::optional<double> f1;    // F1 (Hz/s)
    std::optional<double> dm;    // DM (pc/cm^3)
};

/// Update the F0 / F1 / DM lines of a tempo-style .par document.
///
/// Matching is by the first whitespace-delimited token, case-insensitive.
/// When a matched line carries trailing tokens (tempo's fit flag / error
/// columns) they are preserved. Values are written with %.15Lg precision.
/// A parameter without a matching line is appended at the end. Unknown
/// lines pass through untouched.
std::string apply_par_updates(std::string_view par_text, const ParUpdates& updates);

} // namespace phasar::timing
