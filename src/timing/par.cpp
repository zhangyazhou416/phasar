// Parser for tempo/tempo2 .par ephemerides (the subset needed to build a
// phase predictor).

#include "phasar/timing/par.hpp"

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"

#include <cctype>
#include <cmath>
#include <cstdlib>
#include <sstream>
#include <string>
#include <vector>

namespace phasar::timing {

namespace {

constexpr double kPi = 3.14159265358979323846264338328;
constexpr double kDegToRad = kPi / 180.0;

/// Uppercase a token (tempo keys are case-insensitive).
std::string upper(std::string_view text) {
    std::string out(text);
    for (char& ch : out) {
        ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    }
    return out;
}

/// Split a sexagesimal value "a:b:c" into its numeric fields.
std::vector<double> split_sexagesimal(std::string_view value) {
    std::vector<double> fields;
    std::string current;
    for (char ch : value) {
        if (ch == ':') {
            fields.push_back(std::strtod(current.c_str(), nullptr));
            current.clear();
        } else {
            current.push_back(ch);
        }
    }
    fields.push_back(std::strtod(current.c_str(), nullptr));
    return fields;
}

/// First token of a .par line's value (the number, fit flag separated by
/// whitespace).
double first_number(std::string_view value) {
    std::string text(value);
    std::istringstream stream(text);
    double number = 0.0;
    if (!(stream >> number)) {
        PHASAR_THROW(InvalidArgument, "par: cannot parse numeric value '{}'", std::string(value));
    }
    return number;
}

} // namespace

double parse_ra_radians(std::string_view value) {
    const std::vector<double> fields = split_sexagesimal(value);
    double hours = 0.0;
    if (fields.size() >= 3) {
        hours = fields[0] + fields[1] / 60.0 + fields[2] / 3600.0;
    } else if (fields.size() == 2) {
        hours = fields[0] + fields[1] / 60.0;
    } else {
        // Bare degrees (tempo's RA in some par files).
        return std::fmod(fields[0], 360.0) * kDegToRad;
    }
    return std::fmod(hours * 15.0, 360.0) * kDegToRad;
}

double parse_dec_radians(std::string_view value) {
    const std::vector<double> fields = split_sexagesimal(value);
    const double sign = (!value.empty() && value.front() == '-') ? -1.0 : 1.0;
    if (fields.size() >= 3) {
        return sign * (std::fabs(fields[0]) + fields[1] / 60.0 + fields[2] / 3600.0) * kDegToRad;
    }
    if (fields.size() == 2) {
        return sign * (std::fabs(fields[0]) + fields[1] / 60.0) * kDegToRad;
    }
    return first_number(value) * kDegToRad;
}

ParFile parse_par(std::string_view text) {
    ParFile par;
    std::istringstream stream{std::string(text)};
    std::string line;

    while (std::getline(stream, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        const std::size_t key_end = line.find_first_of(" \t");
        if (key_end == std::string::npos) {
            continue;
        }
        const std::string key = upper(line.substr(0, key_end));
        if (key.empty() || key[0] == '#') {
            continue;
        }
        const std::string value = line.substr(line.find_first_not_of(" \t", key_end));
        if (value.empty() || value[0] == '#') {
            continue;
        }

        if (key == "PSRJ" || key == "PSRB" || key == "PSR") {
            par.name = value;
            // Trim trailing whitespace/comments.
            while (!par.name.empty() && std::isspace(static_cast<unsigned char>(par.name.back()))) {
                par.name.pop_back();
            }
        } else if (key == "RAJ") {
            par.ra_rad = parse_ra_radians(value);
        } else if (key == "DECJ") {
            par.dec_rad = parse_dec_radians(value);
        } else if (key == "RA") {
            par.ra_rad = std::fmod(first_number(value), 360.0) * kDegToRad;
        } else if (key == "DEC") {
            par.dec_rad = first_number(value) * kDegToRad;
        } else if (key == "F0") {
            par.f0_hz = first_number(value);
        } else if (key == "F1") {
            par.f1 = first_number(value);
        } else if (key == "F2") {
            par.f2 = first_number(value);
        } else if (key == "F3") {
            par.f3 = first_number(value);
        } else if (key == "PEPOCH") {
            par.pepoch_mjd = first_number(value);
        } else if (key == "DM") {
            par.dm = first_number(value);
        } else if (key == "POSEPOCH") {
            par.posepoch_mjd = first_number(value);
        } else if (key == "PMRA") {
            par.pmra_mas_yr = first_number(value);
        } else if (key == "PMDEC") {
            par.pmdec_mas_yr = first_number(value);
        } else if (key == "PX") {
            par.px_mas = first_number(value);
        } else if (key == "EPHEM") {
            par.ephem = value;
        } else if (key == "SITE") {
            par.site = value;
        } else if (key == "BINARY") {
            const std::string model = upper(value.substr(0, value.find(' ')));
            if (model == "BT") {
                par.binary = ParFile::Binary::BT;
            } else if (model == "ELL1") {
                par.binary = ParFile::Binary::ELL1;
            } else {
                PHASAR_LOG_WARN("timing",
                                "par: binary model '{}' is not supported; "
                                "generating an isolated-pulsar predictor",
                                model);
                par.binary = ParFile::Binary::None;
            }
        } else if (key == "A1") {
            par.a1_lt_s = first_number(value);
        } else if (key == "PB") {
            par.pb_days = first_number(value);
        } else if (key == "ECC") {
            par.eccentricity = first_number(value);
        } else if (key == "OM") {
            par.om_rad = std::fmod(first_number(value), 360.0) * kDegToRad;
        } else if (key == "T0") {
            par.t0_mjd = first_number(value);
        } else if (key == "TASC") {
            par.tasc_mjd = first_number(value);
        } else if (key == "EPS1") {
            par.eps1 = first_number(value);
        } else if (key == "EPS2") {
            par.eps2 = first_number(value);
        }
    }

    if (par.f0_hz <= 0.0) {
        PHASAR_THROW(InvalidArgument, "par: F0 is missing or non-positive");
    }
    if (par.pepoch_mjd <= 0.0) {
        PHASAR_THROW(InvalidArgument, "par: PEPOCH is missing");
    }
    if (par.binary != ParFile::Binary::None) {
        if (par.a1_lt_s <= 0.0 || par.pb_days <= 0.0) {
            PHASAR_THROW(InvalidArgument, "par: binary model needs positive A1 and PB");
        }
        if (par.binary == ParFile::Binary::BT &&
            (par.t0_mjd <= 0.0 || par.eccentricity < 0.0 || par.eccentricity >= 1.0)) {
            PHASAR_THROW(InvalidArgument, "par: BT model has invalid T0 or eccentricity");
        }
    }
    return par;
}

} // namespace phasar::timing
