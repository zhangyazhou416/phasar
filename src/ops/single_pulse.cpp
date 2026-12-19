// Single-pulse measurements, giant-pulse detection and PCA of a pulse stack
// (replaces the core of PSRCHIVE spa and psrpca).

#include "phasar/ops/single_pulse.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <vector>

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"
#include "phasar/ops/baseline.hpp"

namespace phasar::ops {

namespace {

/// Combine the non-zero-weight channels of one sub-integration into a single
/// polarization-0 profile (weighted mean). Returns false when the
/// sub-integration has no valid channels.
bool combine_subint_profile(const Archive& arch, std::size_t isub,
                            std::vector<float>& out) {
    const std::size_t nbin = arch.nbin();
    out.assign(nbin, 0.0f);
    double weight_sum = 0.0;
    for (std::size_t ichan = 0; ichan < arch.nchan(); ++ichan) {
        const float w = arch.weight(isub, ichan);
        if (w <= 0.0f) {
            continue;
        }
        const float* profile = arch.profile_ptr(isub, 0, ichan);
        for (std::size_t ibin = 0; ibin < nbin; ++ibin) {
            out[ibin] += static_cast<float>(static_cast<double>(w) *
                                            static_cast<double>(profile[ibin]));
        }
        weight_sum += static_cast<double>(w);
    }
    if (!(weight_sum > 0.0)) {
        return false;
    }
    for (float& value : out) {
        value = static_cast<float>(static_cast<double>(value) / weight_sum);
    }
    return true;
}

double wrap_phase(double phase) {
    phase -= std::floor(phase);
    return phase;
}

/// Circular distance in turns between bin `ibin` (centre convention
/// (ibin + 0.5) / nbin) and `phase`.
double bin_phase_distance(std::size_t ibin, std::size_t nbin, double phase) {
    const double bin_phase = (static_cast<double>(ibin) + 0.5) / static_cast<double>(nbin);
    double difference = bin_phase - phase;
    difference -= std::round(difference);
    return std::fabs(difference);
}

/// Cyclic Jacobi diagonalization of a symmetric k x k row-major matrix.
/// Eigenvalues are written to `w` and the eigenvectors (as columns) to `v`.
void jacobi_eigen(const std::vector<double>& matrix, std::size_t k,
                  std::vector<double>& w, std::vector<double>& v) {
    std::vector<double> a = matrix;
    v.assign(k * k, 0.0);
    for (std::size_t i = 0; i < k; ++i) {
        v[i * k + i] = 1.0;
    }
    for (int sweep = 0; sweep < 60; ++sweep) {
        double off_diagonal = 0.0;
        for (std::size_t p = 0; p < k; ++p) {
            for (std::size_t q = p + 1; q < k; ++q) {
                off_diagonal += a[p * k + q] * a[p * k + q];
            }
        }
        if (off_diagonal < 1e-28) {
            break;
        }
        for (std::size_t p = 0; p < k; ++p) {
            for (std::size_t q = p + 1; q < k; ++q) {
                const double apq = a[p * k + q];
                if (std::fabs(apq) < 1e-300) {
                    continue;
                }
                const double theta = (a[q * k + q] - a[p * k + p]) / (2.0 * apq);
                const double sign = theta >= 0.0 ? 1.0 : -1.0;
                const double t = sign / (std::fabs(theta) + std::sqrt(theta * theta + 1.0));
                const double c = 1.0 / std::sqrt(t * t + 1.0);
                const double s = t * c;
                for (std::size_t i = 0; i < k; ++i) {
                    const double aip = a[i * k + p];
                    const double aiq = a[i * k + q];
                    a[i * k + p] = c * aip - s * aiq;
                    a[i * k + q] = s * aip + c * aiq;
                }
                for (std::size_t i = 0; i < k; ++i) {
                    const double api = a[p * k + i];
                    const double aqi = a[q * k + i];
                    a[p * k + i] = c * api - s * aqi;
                    a[q * k + i] = s * api + c * aqi;
                }
                for (std::size_t i = 0; i < k; ++i) {
                    const double vip = v[i * k + p];
                    const double viq = v[i * k + q];
                    v[i * k + p] = c * vip - s * viq;
                    v[i * k + q] = s * vip + c * viq;
                }
            }
        }
    }
    w.resize(k);
    for (std::size_t i = 0; i < k; ++i) {
        w[i] = a[i * k + i];
    }
}

/// Orthonormalise the k columns (length m, column-major) with modified
/// Gram-Schmidt; rank-deficient columns are replaced by coordinate axes.
void orthonormalise_columns(std::vector<double>& basis, std::size_t m,
                            std::size_t k, std::size_t& fallback_index) {
    for (std::size_t col = 0; col < k; ++col) {
        double* column = basis.data() + col * m;
        for (int pass = 0; pass < 2; ++pass) {
            for (std::size_t previous = 0; previous < col; ++previous) {
                const double* other = basis.data() + previous * m;
                double projection = 0.0;
                for (std::size_t row = 0; row < m; ++row) {
                    projection += column[row] * other[row];
                }
                for (std::size_t row = 0; row < m; ++row) {
                    column[row] -= projection * other[row];
                }
            }
        }
        double norm = 0.0;
        for (std::size_t row = 0; row < m; ++row) {
            norm += column[row] * column[row];
        }
        norm = std::sqrt(norm);
        if (norm < 1e-12) {
            // Dependent column: substitute the next coordinate axis and
            // orthogonalise it against the existing columns.
            for (int attempt = 0; attempt < static_cast<int>(m) + 1; ++attempt) {
                const std::size_t axis = fallback_index % m;
                ++fallback_index;
                std::fill(column, column + m, 0.0);
                column[axis] = 1.0;
                for (int pass = 0; pass < 2; ++pass) {
                    for (std::size_t previous = 0; previous < col; ++previous) {
                        const double* other = basis.data() + previous * m;
                        double projection = 0.0;
                        for (std::size_t row = 0; row < m; ++row) {
                            projection += column[row] * other[row];
                        }
                        for (std::size_t row = 0; row < m; ++row) {
                            column[row] -= projection * other[row];
                        }
                    }
                }
                norm = 0.0;
                for (std::size_t row = 0; row < m; ++row) {
                    norm += column[row] * column[row];
                }
                norm = std::sqrt(norm);
                if (norm >= 1e-12) {
                    break;
                }
            }
        }
        const double inverse_norm = norm > 0.0 ? 1.0 / norm : 0.0;
        for (std::size_t row = 0; row < m; ++row) {
            column[row] *= inverse_norm;
        }
    }
}

} // namespace

std::vector<SinglePulseMeasurement> measure_single_pulses(
    const Archive& arch, const SinglePulseOptions& opt) {
    arch.validate();
    if (!arch.has_data()) {
        PHASAR_THROW(InvalidState, "measure_single_pulses requires a data archive");
    }
    if (opt.method == PulseFluxMethod::FixedPhase && !(opt.window_turns > 0.0)) {
        PHASAR_THROW(InvalidArgument,
                     "measure_single_pulses: FixedPhase needs a positive window_turns");
    }
    if (opt.window_turns < 0.0) {
        PHASAR_THROW(InvalidArgument,
                     "measure_single_pulses: window_turns must be >= 0 (got {})",
                     opt.window_turns);
    }

    const std::size_t nsub = arch.nsub();
    const std::size_t nbin = arch.nbin();
    std::vector<SinglePulseMeasurement> pulses;
    if (nsub == 0 || nbin == 0) {
        return pulses;
    }
    std::vector<float> combined;
    std::vector<double> corrected(nbin);
    for (std::size_t isub = 0; isub < nsub; ++isub) {
        if (!combine_subint_profile(arch, isub, combined)) {
            continue;
        }
        const BaselineEstimate baseline =
            find_baseline(combined.data(), nbin, opt.baseline_duty_cycle);
        for (std::size_t ibin = 0; ibin < nbin; ++ibin) {
            corrected[ibin] = static_cast<double>(combined[ibin]) - baseline.mean;
        }

        SinglePulseMeasurement measurement;
        measurement.subint = isub;
        measurement.noise = baseline.rms;

        auto inside_window = [&](std::size_t ibin) {
            if (opt.window_turns >= 1.0) {
                return true;
            }
            if (opt.window_turns <= 0.0) {
                return true;
            }
            return bin_phase_distance(ibin, nbin, opt.phase_centre) <=
                   0.5 * opt.window_turns;
        };

        auto peak_phase = [&](std::size_t peak_bin) {
            return (static_cast<double>(peak_bin) + 0.5) / static_cast<double>(nbin);
        };

        if (opt.method == PulseFluxMethod::FixedPhase) {
            double sum = 0.0;
            for (std::size_t ibin = 0; ibin < nbin; ++ibin) {
                if (inside_window(ibin)) {
                    sum += corrected[ibin];
                }
            }
            measurement.flux = sum;
            measurement.phase = wrap_phase(opt.phase_centre);
        } else {
            // Locate the peak (whole profile, or the window for Peak method).
            const bool windowed =
                opt.method == PulseFluxMethod::Peak && opt.window_turns > 0.0;
            std::size_t best_bin = 0;
            bool have_best = false;
            for (std::size_t ibin = 0; ibin < nbin; ++ibin) {
                if (windowed && !inside_window(ibin)) {
                    continue;
                }
                if (!have_best || corrected[ibin] > corrected[best_bin]) {
                    best_bin = ibin;
                    have_best = true;
                }
            }
            if (opt.method == PulseFluxMethod::Total) {
                measurement.flux =
                    std::accumulate(corrected.begin(), corrected.end(), 0.0);
            } else {
                measurement.flux = corrected[best_bin];
            }
            measurement.phase = peak_phase(best_bin);
        }
        pulses.push_back(measurement);
    }
    return pulses;
}

GiantPulseResult find_giant_pulses(const std::vector<SinglePulseMeasurement>& pulses,
                                   double factor, double normalisation,
                                   double offset) {
    GiantPulseResult result;
    if (pulses.empty()) {
        return result;
    }
    const std::size_t count = pulses.size();
    double flux_sum = 0.0;
    for (const SinglePulseMeasurement& pulse : pulses) {
        flux_sum += pulse.flux;
    }
    result.mean_flux = flux_sum / static_cast<double>(count);
    const double scale = normalisation > 0.0 ? normalisation : result.mean_flux;

    result.normalised_flux.resize(count);
    double mean_normalised = 0.0;
    for (std::size_t i = 0; i < count; ++i) {
        const double normalised =
            (scale != 0.0 ? pulses[i].flux / scale : 0.0) + offset;
        result.normalised_flux[i] = normalised;
        mean_normalised += normalised;
    }
    mean_normalised /= static_cast<double>(count);

    double variance_sum = 0.0;
    for (std::size_t i = 0; i < count; ++i) {
        const double value = result.normalised_flux[i];
        if (value > factor) {
            result.giant_indices.push_back(i);
        }
        const double deviation = value - mean_normalised;
        variance_sum += deviation * deviation;
    }
    result.threshold =
        std::sqrt(variance_sum / static_cast<double>(count)) + mean_normalised;
    return result;
}

std::vector<HistogramBin> pulse_flux_histogram(const std::vector<double>& values,
                                               std::size_t nbin,
                                               double min_value, double max_value,
                                               bool log_scale) {
    std::vector<HistogramBin> bins;
    if (nbin == 0 || values.empty()) {
        return bins;
    }
    std::vector<double> data;
    data.reserve(values.size());
    for (double value : values) {
        if (!std::isfinite(value)) {
            continue;
        }
        if (log_scale) {
            if (value > 0.0) {
                data.push_back(std::log(value));
            }
        } else {
            data.push_back(value);
        }
    }
    if (data.empty()) {
        return bins;
    }

    double low = min_value;
    double high = max_value;
    if (log_scale || low >= high) {
        const auto range = std::minmax_element(data.begin(), data.end());
        low = *range.first;
        high = *range.second;
    }
    if (high <= low) {
        low = 0.9 * low;
        high = 1.1 * high;
    }
    if (high <= low) {
        low -= 0.5;
        high += 0.5;
    }

    const double width = (high - low) / static_cast<double>(nbin);
    std::vector<std::size_t> counts(nbin, 0);
    for (double value : data) {
        if (value < low || value > high) {
            continue;
        }
        std::size_t index = static_cast<std::size_t>((value - low) / width);
        if (index >= nbin) {
            index = nbin - 1;
        }
        ++counts[index];
    }
    const double total = static_cast<double>(data.size());
    for (std::size_t i = 0; i < nbin; ++i) {
        if (counts[i] == 0) {
            continue;
        }
        HistogramBin bin;
        bin.centre = low + (static_cast<double>(i) + 0.5) * width;
        bin.probability = static_cast<double>(counts[i]) / total;
        bin.error = std::sqrt(static_cast<double>(counts[i])) / total;
        bins.push_back(bin);
    }
    return bins;
}

PrincipalComponents profile_pca(const Archive& arch, const PcaOptions& opt) {
    arch.validate();
    if (!arch.has_data()) {
        PHASAR_THROW(InvalidState, "profile_pca requires a data archive");
    }
    if (!(opt.tolerance > 0.0)) {
        PHASAR_THROW(InvalidArgument, "profile_pca: tolerance must be > 0");
    }
    const std::size_t nsub = arch.nsub();
    const std::size_t nbin = arch.nbin();
    if (nsub == 0 || nbin == 0) {
        PHASAR_THROW(InvalidState, "profile_pca requires nsub and nbin > 0");
    }

    // Pulse stack: one row per sub-integration with a valid channel.
    std::vector<std::vector<double>> stack;
    std::vector<float> combined;
    for (std::size_t isub = 0; isub < nsub; ++isub) {
        if (!combine_subint_profile(arch, isub, combined)) {
            continue;
        }
        stack.emplace_back(combined.begin(), combined.end());
    }
    const std::size_t n = stack.size();
    const std::size_t m = nbin;
    if (n == 0) {
        PHASAR_THROW(InvalidState, "profile_pca: no sub-integration has valid data");
    }

    PrincipalComponents result;
    result.mean_profile.assign(m, 0.0);
    for (const auto& row : stack) {
        for (std::size_t j = 0; j < m; ++j) {
            result.mean_profile[j] += row[j];
        }
    }
    for (double& value : result.mean_profile) {
        value /= static_cast<double>(n);
    }

    // Centre the stack (in place) and compute the total variance.
    double total_square = 0.0;
    for (auto& row : stack) {
        for (std::size_t j = 0; j < m; ++j) {
            const double centred =
                row[j] - (opt.subtract_mean ? result.mean_profile[j] : 0.0);
            row[j] = centred;
            total_square += centred * centred;
        }
    }
    result.total_variance = total_square / static_cast<double>(n);

    const std::size_t k = std::min({opt.components, n, m});
    if (k == 0) {
        return result;
    }

    // Subspace iteration for the top-k eigenvectors of X^T X. Columns of
    // `basis` are stored column-major (basis[col * m + row]).
    std::vector<double> basis(m * k, 0.0);
    for (std::size_t col = 0; col < k; ++col) {
        for (std::size_t row = 0; row < m; ++row) {
            basis[col * m + row] = stack[col][row];
        }
    }
    std::size_t fallback_index = 0;
    orthonormalise_columns(basis, m, k, fallback_index);

    std::vector<double> eigenvalues(k, 0.0);
    std::vector<double> z(n * k, 0.0);
    std::vector<double> y(m * k, 0.0);

    for (std::size_t iteration = 0; iteration < opt.max_iterations; ++iteration) {
        // Z = X * B  (n x k)
        for (std::size_t i = 0; i < n; ++i) {
            for (std::size_t col = 0; col < k; ++col) {
                double sum = 0.0;
                for (std::size_t j = 0; j < m; ++j) {
                    sum += stack[i][j] * basis[col * m + j];
                }
                z[col * n + i] = sum;
            }
        }
        // Y = X^T * Z  (m x k)
        for (std::size_t col = 0; col < k; ++col) {
            for (std::size_t j = 0; j < m; ++j) {
                double sum = 0.0;
                for (std::size_t i = 0; i < n; ++i) {
                    sum += stack[i][j] * z[col * n + i];
                }
                y[col * m + j] = sum;
            }
        }
        orthonormalise_columns(y, m, k, fallback_index);

        // Rayleigh-Ritz: T = (X Y)^T (X Y) (k x k), then diagonalise it.
        std::vector<double> z_new(n * k, 0.0);
        for (std::size_t i = 0; i < n; ++i) {
            for (std::size_t col = 0; col < k; ++col) {
                double sum = 0.0;
                for (std::size_t j = 0; j < m; ++j) {
                    sum += stack[i][j] * y[col * m + j];
                }
                z_new[col * n + i] = sum;
            }
        }
        std::vector<double> rayleigh(k * k, 0.0);
        for (std::size_t a = 0; a < k; ++a) {
            for (std::size_t b = 0; b <= a; ++b) {
                double sum = 0.0;
                for (std::size_t i = 0; i < n; ++i) {
                    sum += z_new[a * n + i] * z_new[b * n + i];
                }
                rayleigh[a * k + b] = sum;
                rayleigh[b * k + a] = sum;
            }
        }
        std::vector<double> small_values;
        std::vector<double> small_vectors;
        jacobi_eigen(rayleigh, k, small_values, small_vectors);

        // Rotate the basis: B_new_col_a = sum_b Y_col_b * V[b][a].
        std::vector<double> rotated(m * k, 0.0);
        for (std::size_t a = 0; a < k; ++a) {
            for (std::size_t row = 0; row < m; ++row) {
                double sum = 0.0;
                for (std::size_t b = 0; b < k; ++b) {
                    sum += y[b * m + row] * small_vectors[b * k + a];
                }
                rotated[a * m + row] = sum;
            }
        }
        basis.swap(rotated);

        // Sort the new eigenvalues descending and track convergence.
        std::vector<std::size_t> order(k);
        std::iota(order.begin(), order.end(), 0);
        std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
            return small_values[a] > small_values[b];
        });
        std::vector<double> sorted(k);
        for (std::size_t a = 0; a < k; ++a) {
            sorted[a] = small_values[order[a]];
        }
        double scale = 0.0;
        for (double value : sorted) {
            scale = std::max(scale, std::fabs(value));
        }
        double max_change = 0.0;
        for (std::size_t a = 0; a < k; ++a) {
            max_change = std::max(max_change, std::fabs(sorted[a] - eigenvalues[a]));
        }
        eigenvalues = sorted;
        if (iteration > 0 && max_change <= opt.tolerance * std::max(1.0, scale)) {
            break;
        }
    }

    // Final descending order of eigenvalues and matching basis columns.
    std::vector<std::size_t> order(k);
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        return eigenvalues[a] > eigenvalues[b];
    });
    result.eigenvalues.resize(k);
    result.eigenprofiles.resize(k);
    for (std::size_t a = 0; a < k; ++a) {
        const std::size_t source = order[a];
        result.eigenvalues[a] = std::max(0.0, eigenvalues[source]) / static_cast<double>(n);
        result.eigenprofiles[a].assign(basis.begin() + source * m,
                                       basis.begin() + (source + 1) * m);
    }

    // Coefficients: projection of each (centred) pulse onto the eigenprofiles.
    result.coefficients.assign(n, std::vector<double>(k, 0.0));
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t a = 0; a < k; ++a) {
            double sum = 0.0;
            for (std::size_t j = 0; j < m; ++j) {
                sum += stack[i][j] * result.eigenprofiles[a][j];
            }
            result.coefficients[i][a] = sum;
        }
    }

    PHASAR_LOG_DEBUG("ops", "profile_pca: {} pulses x {} bins, {} components, "
                            "variance={:.3g}",
                     n, m, k, result.total_variance);
    return result;
}

} // namespace phasar::ops