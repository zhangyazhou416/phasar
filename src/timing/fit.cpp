// Weighted least-squares fitting of timing-model corrections (offset, F0,
// F1, DM) to measured TOAs, plus tempo .par text editing.

#include "phasar/timing/fit.hpp"

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>

namespace phasar::timing {

namespace {

/// Wraps a fractional turn into the symmetric interval (-0.5, 0.5].
/// The raw fractional phase of the model at a measured TOA lives in [0, 1);
/// folding it symmetrically lets residuals sit near zero (the constant part
/// is then absorbed by the offset column) instead of pinned at the [0, 1)
/// wrap boundary.
double wrap_half_turn(double frac_turns) {
    double wrapped = frac_turns;
    while (wrapped > 0.5) {
        wrapped -= 1.0;
    }
    while (wrapped <= -0.5) {
        wrapped += 1.0;
    }
    return wrapped;
}

/// Dispersion constant: DM of 1 pc/cm^3 delays a 1 MHz signal by this many
/// s (same constant as ops::dispersion_delay_sec).
constexpr double kDmDelayConstant = 1.0 / 2.41e-4;

/// Fixed-size dense linear solve by Gaussian elimination with partial
/// pivoting. The design matrix has at most 4 columns (offset / F0 / F1 /
/// DM), so a small direct solver is enough. `a` holds the square system in
/// row-major layout, `b` the right-hand side, `x` receives the solution.
/// Returns false when the system is singular.
bool solve_dense(std::vector<double>& a, std::vector<double>& b, std::vector<double>& x, int n) {
    for (int col = 0; col < n; ++col) {
        // Pick the pivot row with the largest absolute value in this column.
        int pivot = col;
        for (int row = col + 1; row < n; ++row) {
            if (std::fabs(a[row * n + col]) > std::fabs(a[pivot * n + col])) {
                pivot = row;
            }
        }
        if (!(std::fabs(a[pivot * n + col]) > 0.0)) {
            return false; // Singular (degenerate design columns).
        }
        if (pivot != col) {
            for (int k = 0; k < n; ++k) {
                std::swap(a[pivot * n + k], a[col * n + k]);
            }
            std::swap(b[pivot], b[col]);
        }
        const double inv_pivot = 1.0 / a[col * n + col];
        for (int row = col + 1; row < n; ++row) {
            const double factor = a[row * n + col] * inv_pivot;
            if (factor == 0.0) {
                continue;
            }
            for (int k = col; k < n; ++k) {
                a[row * n + k] -= factor * a[col * n + k];
            }
            b[row] -= factor * b[col];
        }
    }
    // Back substitution.
    for (int row = n - 1; row >= 0; --row) {
        double sum = b[row];
        for (int k = row + 1; k < n; ++k) {
            sum -= a[row * n + k] * x[k];
        }
        x[row] = sum / a[row * n + row];
    }
    return true;
}

/// Index of each fitted parameter inside the square system; -1 when the
/// parameter is not being fitted. Column layout: 0 = offset, 1 = F0,
/// 2 = F1, 3 = DM.
void parameter_slots(const TimingFitOptions& options, int slot[4]) {
    int column = 0;
    slot[0] = options.fit_offset ? column++ : -1;
    slot[1] = options.fit_f0 ? column++ : -1;
    slot[2] = options.fit_f1 ? column++ : -1;
    slot[3] = options.fit_dm ? column++ : -1;
}

/// One solve of the weighted normal equations over the accepted TOAs.
/// Because the model is linear in the corrections, this single pass is the
/// exact Gauss-Newton step. Fills the corrections, the formal variances
/// (diagonal of (A^T W A)^-1), and the pre-fit residual of every accepted
/// TOA in the input order.
struct DesignSolve {
    bool ok = false;
    double delta[4] = {0.0, 0.0, 0.0, 0.0};
    double variance[4] = {0.0, 0.0, 0.0, 0.0};
    std::vector<double> residual_sec;
};

DesignSolve solve_pass(const std::vector<ToaEntry>& toas, const PhasePredictor& predictor,
                       double ref_epoch_sec, double ref_freq_mhz, const TimingFitOptions& options,
                       const std::vector<char>& accepted) {
    int slot[4];
    parameter_slots(options, slot);
    const int n_columns = (options.fit_offset ? 1 : 0) + (options.fit_f0 ? 1 : 0) +
                          (options.fit_f1 ? 1 : 0) + (options.fit_dm ? 1 : 0);

    std::vector<double> normal(static_cast<std::size_t>(n_columns) * n_columns, 0.0);
    std::vector<double> rhs(n_columns, 0.0);

    DesignSolve result;
    result.residual_sec.reserve(toas.size());

    // Accumulate the weighted normal equations sum W * a_r * a_c and the
    // right-hand side -sum W * a_r * r over the accepted TOAs.
    for (std::size_t i = 0; i < toas.size(); ++i) {
        if (!accepted[i]) {
            continue;
        }
        const ToaEntry& toa = toas[i];

        const double spin = predictor.spin_freq_hz(toa.arrival, toa.freq_mhz);
        const Phase predicted = predictor.phase(toa.arrival, toa.freq_mhz);
        const double residual_sec = wrap_half_turn(predicted.frac) / spin;

        const double dt = toa.arrival.to_double_days() * 86400.0 - ref_epoch_sec;
        double row[4] = {0.0, 0.0, 0.0, 0.0};
        if (slot[0] >= 0) {
            // Constant TOA offset at the reference epoch.
            row[slot[0]] = 1.0;
        }
        if (slot[1] >= 0) {
            // A spin-frequency error accumulates phase linearly in time.
            row[slot[1]] = dt / spin;
        }
        if (slot[2] >= 0) {
            // dF/dt = F1 integrates to 0.5 * F1 * dt^2 turns of phase.
            row[slot[2]] = 0.5 * dt * dt / spin;
        }
        if (slot[3] >= 0) {
            // Cold-plasma delay of a DM error relative to the fit reference
            // frequency.
            const double inv_f2 = 1.0 / (toa.freq_mhz * toa.freq_mhz);
            const double inv_ref2 = ref_freq_mhz > 0.0 ? 1.0 / (ref_freq_mhz * ref_freq_mhz) : 0.0;
            row[slot[3]] = kDmDelayConstant * (inv_f2 - inv_ref2);
        }

        // W = 1 / sigma^2 with sigma in seconds.
        const double sigma_sec = toa.error_us * 1e-6;
        const double w = 1.0 / (sigma_sec * sigma_sec);

        for (int r = 0; r < n_columns; ++r) {
            for (int c = 0; c < n_columns; ++c) {
                normal[static_cast<std::size_t>(r) * n_columns + c] += w * row[r] * row[c];
            }
            rhs[r] -= w * row[r] * residual_sec;
        }
        result.residual_sec.push_back(residual_sec);
    }

    // Keep a pristine copy of the normal matrix: the first solve eliminates
    // `normal` in place, and the covariance solves below need the original.
    const std::vector<double> normal_original = normal;

    std::vector<double> solution(n_columns, 0.0);
    result.ok = solve_dense(normal, rhs, solution, n_columns);
    if (!result.ok) {
        return result;
    }

    // Covariance = (A^T W A)^-1; only its diagonal (formal variances) is
    // needed. Solve once per fitted parameter for the corresponding unit
    // vector of the inverse. solve_dense mutates its inputs, so each solve
    // gets a fresh copy of the untouched normal matrix.
    for (int param = 0; param < 4; ++param) {
        const int s = slot[param];
        if (s < 0) {
            continue;
        }
        result.delta[param] = solution[s];
        std::vector<double> factored = normal_original;
        std::vector<double> rhs_unit(n_columns, 0.0);
        std::vector<double> unit_solution(n_columns, 0.0);
        rhs_unit[s] = 1.0;
        if (solve_dense(factored, rhs_unit, unit_solution, n_columns)) {
            result.variance[param] = unit_solution[s];
        }
    }
    return result;
}

/// Formats a par value the way tempo writes them (long precision).
std::string format_par_value(double value) {
    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), "%.15Lg", static_cast<long double>(value));
    return buffer;
}

} // namespace

TimingFitResult fit_timing(const std::vector<ToaEntry>& toas, const PhasePredictor& predictor,
                           const TimingFitOptions& options) {
    if (toas.empty()) {
        PHASAR_THROW(InvalidArgument, "fit_timing requires at least one TOA");
    }
    if (options.fit_dm) {
        bool single_frequency = true;
        for (const ToaEntry& toa : toas) {
            if (std::fabs(toa.freq_mhz - toas.front().freq_mhz) > 1e-9) {
                single_frequency = false;
                break;
            }
        }
        if (single_frequency) {
            PHASAR_THROW(InvalidState,
                         "fitting DM needs TOAs at (at least) two different "
                         "observing frequencies; all {} TOAs share {:.3f} MHz",
                         toas.size(), toas.front().freq_mhz);
        }
    }

    // Refuse to fit TOAs that the predictor does not cover: outside its
    // validity window the polynomial model extrapolates and the "residuals"
    // diverge to garbage (a ChebyModelSet often spans only part of a long
    // observation), so the fit would silently fit noise structure.
    int outside = 0;
    for (const ToaEntry& toa : toas) {
        if (!predictor.covers(toa.arrival, toa.freq_mhz)) {
            ++outside;
        }
    }
    if (outside > 0) {
        PHASAR_THROW(InvalidState,
                     "{} of {} TOAs lie outside the phase predictor's validity "
                     "window; regenerate the ephemeris (polyco / ChebyModelSet) "
                     "to span the whole observation before fitting",
                     outside, toas.size());
    }

    TimingFitResult result;
    result.n_toas = static_cast<int>(toas.size());
    result.residuals_us.assign(toas.size(), 0.0);
    result.accepted.assign(toas.size(), 1);

    // Reference epoch of the fit: the inverse-variance weighted mean of the
    // TOA epochs; the F0 / F1 design columns are expressed relative to it.
    double weight_sum = 0.0;
    double epoch_sum = 0.0;
    double freq_sum = 0.0;
    for (const ToaEntry& toa : toas) {
        const double w = 1.0 / (toa.error_us * toa.error_us);
        weight_sum += w;
        epoch_sum += w * toa.arrival.to_double_days();
        freq_sum += w * toa.freq_mhz;
    }
    result.ref_epoch_mjd = epoch_sum / weight_sum;
    result.ref_freq_mhz = freq_sum / weight_sum;
    const double ref_epoch_sec = result.ref_epoch_mjd * 86400.0;

    // Post-fit residual of every accepted TOA under the given corrections.
    auto accumulate_residuals = [&](const double delta[4]) {
        double sum_sq = 0.0;
        int n_used = 0;
        for (std::size_t i = 0; i < toas.size(); ++i) {
            if (!result.accepted[i]) {
                continue;
            }
            const ToaEntry& toa = toas[i];
            const double spin = predictor.spin_freq_hz(toa.arrival, toa.freq_mhz);
            const Phase predicted = predictor.phase(toa.arrival, toa.freq_mhz);
            double r_sec = wrap_half_turn(predicted.frac) / spin;
            if (options.fit_offset) {
                r_sec += delta[0];
            }
            if (options.fit_f0 || options.fit_f1) {
                const double dt = toa.arrival.to_double_days() * 86400.0 - ref_epoch_sec;
                if (options.fit_f0) {
                    r_sec += delta[1] * dt / spin;
                }
                if (options.fit_f1) {
                    r_sec += delta[2] * 0.5 * dt * dt / spin;
                }
            }
            if (options.fit_dm) {
                const double inv_f2 = 1.0 / (toa.freq_mhz * toa.freq_mhz);
                const double inv_ref2 = result.ref_freq_mhz > 0.0
                                            ? 1.0 / (result.ref_freq_mhz * result.ref_freq_mhz)
                                            : 0.0;
                r_sec += delta[3] * kDmDelayConstant * (inv_f2 - inv_ref2);
            }
            result.residuals_us[i] = r_sec * 1e6;
            sum_sq += r_sec * r_sec;
            ++n_used;
        }
        return std::pair(n_used, sum_sq);
    };

    // Pre-fit RMS over all TOAs (no corrections applied), for the report.
    {
        double sum_sq = 0.0;
        for (const ToaEntry& toa : toas) {
            const double spin = predictor.spin_freq_hz(toa.arrival, toa.freq_mhz);
            const Phase predicted = predictor.phase(toa.arrival, toa.freq_mhz);
            const double r_sec = wrap_half_turn(predicted.frac) / spin;
            sum_sq += r_sec * r_sec;
        }
        result.prefit_rms_us = 1e6 * std::sqrt(sum_sq / static_cast<double>(toas.size()));
    }

    const int n_fitted = (options.fit_offset ? 1 : 0) + (options.fit_f0 ? 1 : 0) +
                         (options.fit_f1 ? 1 : 0) + (options.fit_dm ? 1 : 0);

    // Solve / clip loop. The model is linear, so every solve is exact; the
    // loop only re-solves after rejecting outliers.
    DesignSolve last_solve;
    const int max_passes = std::max(1, options.max_iterations);
    for (int pass = 0; pass < max_passes; ++pass) {
        last_solve = solve_pass(toas, predictor, ref_epoch_sec, result.ref_freq_mhz, options,
                                result.accepted);
        if (!last_solve.ok) {
            PHASAR_THROW(InvalidState, "timing fit normal equations are singular; the TOA "
                                       "set cannot constrain the requested parameters");
        }

        const auto [n_used, sum_sq] = accumulate_residuals(last_solve.delta);
        result.n_used = n_used;
        result.n_rejected = result.n_toas - n_used;
        result.postfit_rms_us =
            n_used > 0 ? 1e6 * std::sqrt(sum_sq / static_cast<double>(n_used)) : 0.0;

        // chi^2 of the post-fit residuals against the input error bars.
        double chi2 = 0.0;
        for (std::size_t i = 0; i < toas.size(); ++i) {
            if (!result.accepted[i]) {
                continue;
            }
            const double z = result.residuals_us[i] / toas[i].error_us;
            chi2 += z * z;
        }
        const int dof = std::max(1, n_used - n_fitted);
        result.reduced_chisq = chi2 / static_cast<double>(dof);

        // Sigma clipping: reject every offender above the threshold and
        // re-solve; a pass without rejections ends the loop.
        bool rejected_any = false;
        if (options.sigma_clip > 0.0 && result.postfit_rms_us > 0.0) {
            const double cutoff = options.sigma_clip * result.postfit_rms_us;
            for (std::size_t i = 0; i < toas.size(); ++i) {
                if (result.accepted[i] && std::fabs(result.residuals_us[i]) > cutoff) {
                    result.accepted[i] = 0;
                    rejected_any = true;
                    PHASAR_LOG_DEBUG("timing",
                                     "fit_timing: rejected TOA {} (residual "
                                     "{:.2f} us > {:.1f} sigma)",
                                     i, result.residuals_us[i], options.sigma_clip);
                }
            }
        }
        if (!rejected_any || pass + 1 == max_passes) {
            break;
        }
    }
    result.converged = true; // Linear model: every completed pass converged.

    result.delta_offset_sec = last_solve.delta[0];
    result.delta_f0_hz = last_solve.delta[1];
    result.delta_f1_hz = last_solve.delta[2];
    result.delta_dm = last_solve.delta[3];

    // Formal uncertainties from the covariance diagonal, scaled by
    // sqrt(reduced chi^2) when the residuals exceed the input error bars
    // (tempo scales reported parameter errors the same way).
    const double error_scale = result.reduced_chisq > 1.0 ? std::sqrt(result.reduced_chisq) : 1.0;
    result.sigma_offset_sec = std::sqrt(std::max(0.0, last_solve.variance[0])) * error_scale;
    result.sigma_f0_hz = std::sqrt(std::max(0.0, last_solve.variance[1])) * error_scale;
    result.sigma_f1_hz = std::sqrt(std::max(0.0, last_solve.variance[2])) * error_scale;
    result.sigma_dm = std::sqrt(std::max(0.0, last_solve.variance[3])) * error_scale;

    PHASAR_LOG_INFO("timing",
                    "fit_timing: {} TOAs ({} used, {} rejected), prefit rms {:.3f} us -> "
                    "postfit {:.3f} us, reduced chi2 {:.3f}, dF0 = {:+.6e} +/- {:.2e} Hz",
                    result.n_toas, result.n_used, result.n_rejected, result.prefit_rms_us,
                    result.postfit_rms_us, result.reduced_chisq, result.delta_f0_hz,
                    result.sigma_f0_hz);
    if (options.fit_f1) {
        PHASAR_LOG_INFO("timing", "fit_timing: dF1 = {:+.6e} +/- {:.2e} Hz/s", result.delta_f1_hz,
                        result.sigma_f1_hz);
    }
    if (options.fit_dm) {
        PHASAR_LOG_INFO("timing", "fit_timing: dDM = {:+.6e} +/- {:.2e} pc/cm^3", result.delta_dm,
                        result.sigma_dm);
    }

    return result;
}

std::string apply_par_updates(std::string_view par_text, const ParUpdates& updates) {
    auto equals_key = [](std::string_view token, const char* name) {
        if (token.size() != std::strlen(name)) {
            return false;
        }
        for (std::size_t i = 0; i < token.size(); ++i) {
            if (std::toupper(static_cast<unsigned char>(token[i])) !=
                std::toupper(static_cast<unsigned char>(name[i]))) {
                return false;
            }
        }
        return true;
    };

    std::string updated;
    updated.reserve(par_text.size() + 64);
    bool have_f0 = false;
    bool have_f1 = false;
    bool have_dm = false;

    // Line-oriented rewrite: keep every line verbatim except the matched
    // parameter lines, whose value token is replaced in place.
    std::size_t pos = 0;
    while (pos < par_text.size()) {
        const std::size_t eol = par_text.find('\n', pos);
        const std::size_t line_end =
            (eol == std::string_view::npos) ? par_text.size() : eol + 1; // include '\n'
        std::string_view line = par_text.substr(pos, line_end - pos);
        pos = line_end;

        // Split the first two whitespace-separated tokens.
        const auto is_space = [](char ch) {
            return std::isspace(static_cast<unsigned char>(ch)) != 0;
        };
        std::size_t i = 0;
        while (i < line.size() && is_space(line[i]))
            ++i;
        const std::size_t key_begin = i;
        while (i < line.size() && !is_space(line[i]))
            ++i;
        const std::string_view key = line.substr(key_begin, i - key_begin);
        if (key.empty()) {
            updated.append(line);
            continue;
        }
        while (i < line.size() && is_space(line[i]))
            ++i;
        const std::size_t value_begin = i;
        while (i < line.size() && !is_space(line[i]) && line[i] != '\r' && line[i] != '\n') {
            ++i;
        }
        const std::string_view value = line.substr(value_begin, i - value_begin);
        if (value.empty()) {
            updated.append(line);
            continue;
        }

        std::string replacement;
        if (equals_key(key, "F0") && updates.f0_hz) {
            replacement = format_par_value(*updates.f0_hz);
            have_f0 = true;
        } else if (equals_key(key, "F1") && updates.f1) {
            replacement = format_par_value(*updates.f1);
            have_f1 = true;
        } else if (equals_key(key, "DM") && updates.dm) {
            replacement = format_par_value(*updates.dm);
            have_dm = true;
        }
        if (replacement.empty()) {
            updated.append(line);
        } else {
            // Preserve indentation, the parameter name, and any trailing
            // tokens (tempo's fit flag / error columns).
            updated.append(line.substr(0, value_begin));
            updated.append(replacement);
            updated.append(line.substr(value_begin + value.size()));
        }
    }

    // Append parameters that had no line to begin with.
    auto append_line = [&](const char* key, const std::string& value) {
        if (!updated.empty() && updated.back() != '\n') {
            updated += '\n';
        }
        updated += key;
        updated += ' ';
        updated += value;
        updated += '\n';
    };
    if (updates.f0_hz && !have_f0)
        append_line("F0", format_par_value(*updates.f0_hz));
    if (updates.f1 && !have_f1)
        append_line("F1", format_par_value(*updates.f1));
    if (updates.dm && !have_dm)
        append_line("DM", format_par_value(*updates.dm));

    return updated;
}

} // namespace phasar::timing
