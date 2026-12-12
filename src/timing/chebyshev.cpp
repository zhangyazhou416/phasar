#include "phasar/timing/chebyshev.hpp"

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <sstream>
#include <string>
#include <vector>

namespace phasar {

namespace {

/// Evaluate the Chebyshev basis T_i(u) for i = 0 .. count-1 using the forward
/// recurrence T_0 = 1, T_1 = u, T_{k+1} = 2*u*T_k - T_{k-1}.
void eval_chebyshev_basis(double u, std::size_t count, std::vector<double>& basis) {
    basis.assign(count, 0.0);
    if (count == 0) {
        return;
    }
    basis[0] = 1.0;
    if (count == 1) {
        return;
    }
    basis[1] = u;
    for (std::size_t k = 2; k < count; ++k) {
        basis[k] = 2.0 * u * basis[k - 1] - basis[k - 2];
    }
}

/// Evaluate the Chebyshev basis *derivatives* dT_i/du for i = 0 .. count-1,
/// given the basis values themselves, via the recurrence
///   T'_0 = 0,  T'_1 = 1,  T'_{k+1} = 2*u*T'_k + 2*T_k - T'_{k-1}.
void eval_chebyshev_basis_derivative(double u, const std::vector<double>& basis,
                                     std::vector<double>& basis_deriv) {
    const std::size_t count = basis.size();
    basis_deriv.assign(count, 0.0);
    if (count == 0) {
        return;
    }
    basis_deriv[0] = 0.0;
    if (count == 1) {
        return;
    }
    basis_deriv[1] = 1.0;
    for (std::size_t k = 2; k < count; ++k) {
        basis_deriv[k] = 2.0 * u * basis_deriv[k - 1] + 2.0 * basis[k - 1] - basis_deriv[k - 2];
    }
}

/// Lower-cased copy of a whitespace-trimmed token, for keyword matching.
std::string keyword_of(const std::string& line) {
    std::istringstream stream(line);
    std::string token;
    stream >> token;
    std::string lowered;
    lowered.reserve(token.size());
    for (char c : token) {
        lowered.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    return lowered;
}

/// Parse one long double from a string (tolerates the 34-digit tempo2 output).
double parse_number(const std::string& text, const std::string& context) {
    try {
        return std::stod(text);
    } catch (const std::exception&) {
        PHASAR_THROW(InvalidArgument, "ChebyModelSet: cannot parse number '{}' in {}", text,
                     context);
    }
}

std::vector<std::string> split_whitespace(const std::string& text) {
    std::istringstream stream(text);
    std::vector<std::string> tokens;
    std::string token;
    while (stream >> token) {
        tokens.push_back(token);
    }
    return tokens;
}

} // namespace

Chebyshev2DPredictor::Chebyshev2DPredictor(std::vector<ChebyshevSegment> segments)
    : segments_(std::move(segments)) {
    if (segments_.empty()) {
        PHASAR_THROW(InvalidArgument,
                     "Chebyshev2DPredictor requires at least one ChebyModel segment");
    }
    for (const ChebyshevSegment& segment : segments_) {
        if (segment.ncoeff_time == 0 || segment.ncoeff_freq == 0) {
            PHASAR_THROW(InvalidArgument,
                         "ChebyModelSet segment has zero NCOEFF_TIME or NCOEFF_FREQ");
        }
        if (segment.mjd_end <= segment.mjd_start) {
            PHASAR_THROW(InvalidArgument,
                         "ChebyModelSet segment has empty (or reversed) TIME_RANGE");
        }
        const std::size_t expected = segment.ncoeff_time * segment.ncoeff_freq;
        if (segment.coeffs.size() != expected) {
            PHASAR_THROW(InvalidArgument,
                         "ChebyModelSet segment expects {} coefficients but found {}", expected,
                         segment.coeffs.size());
        }
    }
}

Chebyshev2DPredictor Chebyshev2DPredictor::from_text(std::string_view t2predict_text) {
    std::istringstream stream{std::string(t2predict_text)};

    std::vector<ChebyshevSegment> segments;
    bool inside_model = false;
    ChebyshevSegment current;
    // Coefficients may wrap across physical lines (tempo2 breaks a row after
    // every 3 values when NCOEFF_FREQ >= 4), so accumulate number tokens into
    // current_row_values until a full row of NCOEFF_FREQ values is collected.
    std::vector<double> current_row_values;
    bool reading_coeffs = false;
    std::size_t completed_rows = 0; // COEFFS rows stored so far == itime index

    // Store one completed coefficient row into the segment matrix laid out as
    // coeffs[ifreq * ncoeff_time + itime] (the tempo2 cheby2d layout). Each
    // physical "COEFFS" group corresponds to one time index itime and holds
    // NCOEFF_FREQ values, one per frequency index.
    auto store_row_when_complete = [&]() {
        if (current.ncoeff_freq == 0 || current_row_values.size() < current.ncoeff_freq) {
            return; // Still waiting for continuation line(s).
        }
        if (current.coeffs.empty()) {
            current.coeffs.assign(current.ncoeff_time * current.ncoeff_freq, 0.0);
        }
        if (completed_rows >= current.ncoeff_time) {
            PHASAR_THROW(InvalidArgument, "ChebyModelSet: more COEFFS rows than NCOEFF_TIME");
        }
        const std::size_t itime = completed_rows;
        for (std::size_t ifreq = 0; ifreq < current.ncoeff_freq; ++ifreq) {
            current.coeffs[ifreq * current.ncoeff_time + itime] = current_row_values[ifreq];
        }
        ++completed_rows;
        current_row_values.clear();
        reading_coeffs = false;
    };

    std::string line;
    while (std::getline(stream, line)) {
        const std::string keyword = keyword_of(line);
        if (keyword.empty()) {
            continue;
        }

        const std::vector<std::string> tokens = split_whitespace(line);

        if (keyword == "chebymodelset") {
            continue; // Header "ChebyModelSet <N> segments" — the count is implicit.
        }
        if (keyword == "chebymodel" && tokens.size() >= 2) {
            std::string action_lowered;
            for (char c : tokens[1]) {
                action_lowered.push_back(
                    static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
            }
            if (action_lowered == "begin") {
                inside_model = true;
                current = ChebyshevSegment{};
                current_row_values.clear();
                reading_coeffs = false;
                completed_rows = 0;
            } else if (action_lowered == "end") {
                if (!inside_model) {
                    PHASAR_THROW(InvalidArgument,
                                 "ChebyModelSet: 'ChebyModel END' without a matching BEGIN");
                }
                segments.push_back(std::move(current));
                current = ChebyshevSegment{};
                inside_model = false;
                reading_coeffs = false;
                completed_rows = 0;
            }
            continue;
        }
        if (!inside_model) {
            continue; // Anything outside a model block is ignored.
        }

        // Continuation of a wrapped COEFFS row: while collecting coefficients,
        // any line whose first token is not a recognized keyword carries more
        // plain numbers for the current time index.
        if (reading_coeffs && keyword != "coeffs") {
            for (const std::string& token : tokens) {
                current_row_values.push_back(parse_number(token, "COEFFS continuation line"));
            }
            store_row_when_complete();
            continue;
        }

        if (keyword == "psrname" && tokens.size() >= 2) {
            current.pulsar_name = tokens[1];
        } else if (keyword == "sitename" && tokens.size() >= 2) {
            current.site_name = tokens[1];
        } else if (keyword == "time_range" && tokens.size() >= 3) {
            current.mjd_start = parse_number(tokens[1], "TIME_RANGE");
            current.mjd_end = parse_number(tokens[2], "TIME_RANGE");
        } else if (keyword == "freq_range" && tokens.size() >= 3) {
            current.freq_start_mhz = parse_number(tokens[1], "FREQ_RANGE");
            current.freq_end_mhz = parse_number(tokens[2], "FREQ_RANGE");
        } else if (keyword == "dispersion_constant" && tokens.size() >= 2) {
            current.dispersion_constant = parse_number(tokens[1], "DISPERSION_CONSTANT");
        } else if (keyword == "ncoeff_time" && tokens.size() >= 2) {
            current.ncoeff_time = static_cast<std::size_t>(std::stoul(tokens[1]));
        } else if (keyword == "ncoeff_freq" && tokens.size() >= 2) {
            current.ncoeff_freq = static_cast<std::size_t>(std::stoul(tokens[1]));
        } else if (keyword == "coeffs") {
            if (current.ncoeff_time == 0 || current.ncoeff_freq == 0) {
                PHASAR_THROW(InvalidArgument,
                             "ChebyModelSet: COEFFS encountered before NCOEFF_TIME/NCOEFF_FREQ");
            }
            current_row_values.clear();
            for (std::size_t t = 1; t < tokens.size(); ++t) {
                current_row_values.push_back(parse_number(tokens[t], "COEFFS line"));
            }
            reading_coeffs = true;
            store_row_when_complete();
        }
    }

    if (inside_model) {
        PHASAR_THROW(InvalidArgument, "ChebyModelSet: text ended inside a ChebyModel block");
    }

    return Chebyshev2DPredictor(std::move(segments));
}

bool Chebyshev2DPredictor::covers(const MJD& epoch, double freq_mhz) const {
    const double mjd_day = epoch.to_double_days();
    for (const ChebyshevSegment& segment : segments_) {
        if (mjd_day >= segment.mjd_start && mjd_day < segment.mjd_end) {
            return freq_mhz >= segment.freq_start_mhz && freq_mhz <= segment.freq_end_mhz;
        }
    }
    return false;
}

const ChebyshevSegment& Chebyshev2DPredictor::select_segment(double mjd_day) const {
    const ChebyshevSegment* containing = nullptr;
    const ChebyshevSegment* nearest = nullptr;
    double nearest_dist = 0.0;

    for (const ChebyshevSegment& segment : segments_) {
        if (mjd_day >= segment.mjd_start && mjd_day < segment.mjd_end) {
            containing = &segment;
            break;
        }
        const double centre = 0.5 * (segment.mjd_start + segment.mjd_end);
        const double distance = std::fabs(mjd_day - centre);
        if (nearest == nullptr || distance < nearest_dist) {
            nearest = &segment;
            nearest_dist = distance;
        }
    }

    if (containing != nullptr) {
        return *containing;
    }
    PHASAR_LOG_DEBUG("timing",
                     "Epoch MJD {:.6f} lies outside every ChebyModel segment; using nearest "
                     "segment [{:.6f}, {:.6f})",
                     mjd_day, nearest->mjd_start, nearest->mjd_end);
    return *nearest;
}

Phase Chebyshev2DPredictor::phase(const MJD& epoch, double freq_mhz) const {
    const ChebyshevSegment& segment = select_segment(epoch.to_double_days());
    if (freq_mhz <= 0.0) {
        PHASAR_THROW(InvalidArgument,
                     "Chebyshev2DPredictor requires a positive observing frequency");
    }

    // Map (mjd, freq_mhz) into the segment's normalized [-1, 1] coordinates.
    const double u_time = -1.0 + 2.0 * (epoch.to_double_days() - segment.mjd_start) /
                                     (segment.mjd_end - segment.mjd_start);
    const double u_freq = -1.0 + 2.0 * (freq_mhz - segment.freq_start_mhz) /
                                     (segment.freq_end_mhz - segment.freq_start_mhz);

    // Chebyshev bases along both axes.
    std::vector<double> time_basis;
    std::vector<double> freq_basis;
    eval_chebyshev_basis(u_time, segment.ncoeff_time, time_basis);
    eval_chebyshev_basis(u_freq, segment.ncoeff_freq, freq_basis);

    // 2D surface: sum over (itime, ifreq) of coeffs[ifreq * nt + itime] * T_itime * T_ifreq.
    double surface_turns = 0.0;
    for (std::size_t ifreq = 0; ifreq < segment.ncoeff_freq; ++ifreq) {
        const double freq_factor = freq_basis[ifreq];
        const double* row = &segment.coeffs[ifreq * segment.ncoeff_time];
        double row_sum = 0.0;
        for (std::size_t itime = 0; itime < segment.ncoeff_time; ++itime) {
            row_sum += row[itime] * time_basis[itime];
        }
        surface_turns += freq_factor * row_sum;
    }

    // Explicit cold-plasma dispersion term (turns), time independent.
    const double dispersion_turns = segment.dispersion_constant / (freq_mhz * freq_mhz);

    const double total_turns = surface_turns + dispersion_turns;
    Phase result;
    result.turns = static_cast<int64_t>(std::floor(total_turns));
    result.frac = total_turns - static_cast<double>(result.turns);
    return result;
}

double Chebyshev2DPredictor::spin_freq_hz(const MJD& epoch, double freq_mhz) const {
    const ChebyshevSegment& segment = select_segment(epoch.to_double_days());

    const double mjd_day = epoch.to_double_days();
    const double u_time =
        -1.0 + 2.0 * (mjd_day - segment.mjd_start) / (segment.mjd_end - segment.mjd_start);
    const double u_freq = -1.0 + 2.0 * (freq_mhz - segment.freq_start_mhz) /
                                     (segment.freq_end_mhz - segment.freq_start_mhz);

    std::vector<double> time_basis;
    std::vector<double> time_basis_deriv;
    std::vector<double> freq_basis;
    eval_chebyshev_basis(u_time, segment.ncoeff_time, time_basis);
    eval_chebyshev_basis_derivative(u_time, time_basis, time_basis_deriv);
    eval_chebyshev_basis(u_freq, segment.ncoeff_freq, freq_basis);

    // Chain rule from u_time (dimensionless) back to MJD days:
    //   dphi/dmjd = (2 / (mjd_end - mjd_start)) * sum c_ij * T'_itime(u_time) * T_ifreq(u_freq)
    double surface_derivative_per_day = 0.0;
    for (std::size_t ifreq = 0; ifreq < segment.ncoeff_freq; ++ifreq) {
        const double freq_factor = freq_basis[ifreq];
        const double* row = &segment.coeffs[ifreq * segment.ncoeff_time];
        double row_sum = 0.0;
        for (std::size_t itime = 0; itime < segment.ncoeff_time; ++itime) {
            row_sum += row[itime] * time_basis_deriv[itime];
        }
        surface_derivative_per_day += freq_factor * row_sum;
    }
    surface_derivative_per_day *= 2.0 / (segment.mjd_end - segment.mjd_start);

    // The dispersion_constant/freq^2 term is time independent -> zero derivative.
    // Convert turns per day into turns per second (Hz).
    return surface_derivative_per_day / 86400.0;
}

} // namespace phasar
