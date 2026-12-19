// Parser for tempo/tempo2 .par ephemerides (the subset needed to build a
// phase predictor).

#include "phasar/timing/par.hpp"

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <map>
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

/// Split "<BASE>_<n>" into its base name and numeric index (returns false
/// when the key has no numeric suffix).
bool split_indexed_key(const std::string& key, std::string& base, int& index) {
    const std::size_t underscore = key.find('_');
    if (underscore == std::string::npos || underscore == 0 ||
        underscore + 1 >= key.size()) {
        return false;
    }
    const std::string suffix = key.substr(underscore + 1);
    for (char ch : suffix) {
        if (!std::isdigit(static_cast<unsigned char>(ch))) {
            return false;
        }
    }
    base = key.substr(0, underscore);
    index = std::atoi(suffix.c_str());
    return true;
}

/// Recognise tempo's indexed glitch keys ("GLEP_1", "GLF0D_2", ...).
bool split_glitch_key(const std::string& key, std::string& base, int& index) {
    if (!split_indexed_key(key, base, index)) {
        return false;
    }
    return base == "GLEP" || base == "GLPH" || base == "GLF0" || base == "GLF1" ||
           base == "GLF2" || base == "GLF0D" || base == "GLTD" || base == "GLF0D2" ||
           base == "GLTD2" || base == "GLF0D3" || base == "GLTD3";
}

/// Recognise tempo2's binary phase-jump keys ("BPJEP_1", "BPJPB_2", ...).
bool split_binary_jump_key(const std::string& key, std::string& base, int& index) {
    if (!split_indexed_key(key, base, index)) {
        return false;
    }
    return base == "BPJEP" || base == "BPJPH" || base == "BPJA1" || base == "BPJEC" ||
           base == "BPJOM" || base == "BPJPB";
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
    std::map<int, Glitch> glitch_map;
    std::map<int, ParFile::BinaryJump> jump_map;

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
            } else if (model == "ELL1H") {
                par.binary = ParFile::Binary::ELL1H;
            } else if (model == "DD") {
                par.binary = ParFile::Binary::DD;
            } else if (model == "DDGR") {
                par.binary = ParFile::Binary::DDGR;
            } else if (model == "T2") {
                par.binary = ParFile::Binary::T2;
            } else if (model == "MSS") {
                par.binary = ParFile::Binary::MSS;
            } else {
                PHASAR_LOG_WARN("timing",
                                "par: binary model '{}' is not supported (supported: "
                                "BT, ELL1, ELL1H, DD, DDGR, T2, MSS); generating an "
                                "isolated-pulsar predictor",
                                model);
                par.binary = ParFile::Binary::None;
            }
        } else if (key == "A1") {
            par.a1_lt_s = first_number(value);
        } else if (key == "PB") {
            par.pb_days = first_number(value);
        } else if (key == "ECC") {
            par.has_ecc = true;
            par.eccentricity = first_number(value);
        } else if (key == "OM") {
            par.om_rad = std::fmod(first_number(value), 360.0) * kDegToRad;
        } else if (key == "T0") {
            par.has_t0 = true;
            par.t0_mjd = first_number(value);
        } else if (key == "TASC") {
            par.has_tasc = true;
            par.tasc_mjd = first_number(value);
        } else if (key == "EPS1") {
            par.has_eps1 = true;
            par.eps1 = first_number(value);
        } else if (key == "EPS2") {
            par.eps2 = first_number(value);
        } else if (key == "EPS1DOT") {
            // Match tempo2's legacy scaling: values larger than 1e-7 are
            // written in units of 1e-12 s^-1.
            const double number = first_number(value);
            par.eps1dot_per_s = std::fabs(number) > 1e-7 ? number * 1.0e-12 : number;
        } else if (key == "EPS2DOT") {
            const double number = first_number(value);
            par.eps2dot_per_s = std::fabs(number) > 1e-7 ? number * 1.0e-12 : number;
        } else if (key == "H3") {
            par.has_h3 = true;
            par.h3 = first_number(value);
        } else if (key == "H4") {
            par.has_h4 = true;
            par.h4 = first_number(value);
        } else if (key == "STIG") {
            par.has_stig = true;
            par.stig = first_number(value);
        } else if (key == "NHARM" || key == "NHARMS") {
            par.has_nharm = true;
            par.nharm = static_cast<int>(std::lround(first_number(value)));
        } else if (key == "OMDOT") {
            par.omdot_deg_per_yr = first_number(value);
        } else if (key == "PBDOT") {
            par.pbdot = first_number(value);
        } else if (key == "XPBDOT") {
            par.xpbdot = first_number(value);
        } else if (key == "PB2DOT") {
            par.pb2dot = first_number(value);
        } else if (key == "XOMDOT") {
            par.xomdot = first_number(value);
        } else if (key == "GAMMA") {
            par.gamma_s = first_number(value);
        } else if (key == "M2") {
            par.m2_solar = first_number(value);
        } else if (key == "MTOT") {
            par.mtot_solar = first_number(value);
        } else if (key == "SINI") {
            par.sini = first_number(value);
        } else if (key == "A1DOT" || key == "XDOT") {
            par.a1dot = first_number(value);
        } else if (key == "A2DOT" || key == "X2DOT") {
            par.x2dot = first_number(value);
        } else if (key == "EDOT") {
            par.edot_per_s = first_number(value);
        } else if (key == "E2DOT") {
            par.e2dot = first_number(value);
        } else if (key == "OM2DOT") {
            par.om2dot = first_number(value);
        } else if (key == "A0") {
            par.a0 = first_number(value);
        } else if (key == "B0") {
            par.b0 = first_number(value);
        } else if (key == "AFAC") {
            par.afac = first_number(value);
        } else if (key == "DR") {
            par.dr = first_number(value);
        } else if (key == "DTHETA") {
            par.dth = first_number(value);
        } else if (key == "KOM") {
            par.has_kom = true;
            par.kom_deg = first_number(value);
        } else if (key == "KIN") {
            par.has_kin = true;
            par.kin_deg = first_number(value);
        } else if (key == "SHAPMAX") {
            par.shapmax = first_number(value);
        } else if (key == "ORBPX") {
            par.orbpx = first_number(value);
        } else if (key == "NE_SW") {
            par.ne_sw_cm3 = first_number(value);
        } else if (key == "SWM") {
            par.swm = static_cast<int>(std::lround(first_number(value)));
            if (par.swm != 0) {
                PHASAR_LOG_WARN("timing",
                                "par: SWM={} (non-spherical solar wind model) is not "
                                "supported; using the spherical model instead",
                                par.swm);
            }
        } else if (key == "CORRECT_TROPOSPHERE") {
            const char first = value.empty() ? '0' : value.front();
            if (first == '1' || first == 'y' || first == 'Y') {
                PHASAR_LOG_WARN("timing",
                                "par: CORRECT_TROPOSPHERE is requested but tropospheric "
                                "delay needs observatory weather data and is not applied");
            }
        } else {
            std::string indexed_base;
            int indexed_number = 0;
            if (split_glitch_key(key, indexed_base, indexed_number)) {
                Glitch& glitch = glitch_map[indexed_number];
                const double number = first_number(value);
                if (indexed_base == "GLEP") {
                    glitch.epoch_mjd = number;
                } else if (indexed_base == "GLPH") {
                    glitch.phase_turns = number;
                } else if (indexed_base == "GLF0") {
                    glitch.f0_hz = number;
                } else if (indexed_base == "GLF1") {
                    glitch.f1_hz_per_s = number;
                } else if (indexed_base == "GLF2") {
                    glitch.f2_hz_per_s2 = number;
                } else if (indexed_base == "GLF0D") {
                    glitch.f0d_hz = number;
                } else if (indexed_base == "GLTD") {
                    glitch.td_days = number;
                } else if (indexed_base == "GLF0D2") {
                    glitch.f0d2_hz = number;
                } else if (indexed_base == "GLTD2") {
                    glitch.td2_days = number;
                } else if (indexed_base == "GLF0D3") {
                    glitch.f0d3_hz = number;
                } else if (indexed_base == "GLTD3") {
                    glitch.td3_days = number;
                }
            } else if (split_binary_jump_key(key, indexed_base, indexed_number)) {
                ParFile::BinaryJump& jump = jump_map[indexed_number];
                const double number = first_number(value);
                if (indexed_base == "BPJEP") {
                    jump.epoch_mjd = number;
                } else if (indexed_base == "BPJPH") {
                    jump.phase_turns = number;
                } else if (indexed_base == "BPJA1") {
                    jump.delta_a1 = number;
                } else if (indexed_base == "BPJEC") {
                    jump.delta_ecc = number;
                } else if (indexed_base == "BPJOM") {
                    jump.delta_om_deg = number;
                } else if (indexed_base == "BPJPB") {
                    jump.delta_pb_days = number;
                }
            }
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
        const bool periastron_models =
            par.binary == ParFile::Binary::BT || par.binary == ParFile::Binary::DD ||
            par.binary == ParFile::Binary::DDGR || par.binary == ParFile::Binary::MSS;
        if (periastron_models &&
            (par.t0_mjd <= 0.0 || par.eccentricity < 0.0 || par.eccentricity >= 1.0)) {
            const char* model_name = "BT";
            if (par.binary == ParFile::Binary::DD) model_name = "DD";
            if (par.binary == ParFile::Binary::DDGR) model_name = "DDGR";
            if (par.binary == ParFile::Binary::MSS) model_name = "MSS";
            PHASAR_THROW(InvalidArgument, "par: {} model has invalid T0 or eccentricity",
                         model_name);
        }
        if ((par.binary == ParFile::Binary::ELL1 || par.binary == ParFile::Binary::ELL1H) &&
            par.tasc_mjd <= 0.0) {
            PHASAR_THROW(InvalidArgument, "par: {} model needs TASC",
                         par.binary == ParFile::Binary::ELL1 ? "ELL1" : "ELL1H");
        }
        if (par.binary == ParFile::Binary::ELL1H && !par.has_h3) {
            PHASAR_THROW(InvalidArgument, "par: ELL1H model needs H3");
        }
        if ((par.binary == ParFile::Binary::DDGR || par.binary == ParFile::Binary::T2) &&
            par.mtot_solar > 0.0 &&
            (par.m2_solar <= 0.0 || par.m2_solar >= par.mtot_solar)) {
            PHASAR_THROW(InvalidArgument,
                         "par: {} model with MTOT={} needs 0 < M2 < MTOT (got M2={})",
                         par.binary == ParFile::Binary::DDGR ? "DDGR" : "T2",
                         par.mtot_solar, par.m2_solar);
        }
        if (par.binary == ParFile::Binary::DDGR &&
            (par.mtot_solar <= 0.0 || par.m2_solar <= 0.0)) {
            PHASAR_THROW(InvalidArgument, "par: DDGR model needs MTOT and M2");
        }
        if (par.binary == ParFile::Binary::T2) {
            if (!par.has_ecc && !par.has_eps1) {
                PHASAR_THROW(InvalidArgument,
                             "par: T2 model needs either ECC or EPS1/EPS2");
            }
            if (!par.has_t0 && !par.has_tasc) {
                PHASAR_THROW(InvalidArgument, "par: T2 model needs T0 or TASC");
            }
            if (par.has_kin && par.has_kom &&
                (par.pmra_mas_yr != 0.0 || par.pmdec_mas_yr != 0.0)) {
                PHASAR_LOG_WARN("timing",
                                "par: T2 Kopeikin terms (KIN/KOM with PMRA/PMDEC) are "
                                "not implemented; ignored");
            }
        }
    }

    for (const auto& [index, glitch] : glitch_map) {
        if (glitch.epoch_mjd > 0.0) {
            par.glitches.push_back(glitch);
        } else {
            PHASAR_LOG_WARN("timing",
                            "par: glitch component {} has no GLEP_{} epoch; ignored",
                            index, index);
        }
    }
    std::sort(par.glitches.begin(), par.glitches.end(),
              [](const Glitch& a, const Glitch& b) { return a.epoch_mjd < b.epoch_mjd; });

    for (const auto& [index, jump] : jump_map) {
        if (jump.epoch_mjd > 0.0) {
            par.binary_jumps.push_back(jump);
        } else {
            PHASAR_LOG_WARN("timing",
                            "par: binary jump component {} has no BPJEP_{} epoch; ignored",
                            index, index);
        }
    }
    std::sort(par.binary_jumps.begin(), par.binary_jumps.end(),
              [](const ParFile::BinaryJump& a, const ParFile::BinaryJump& b) {
                  return a.epoch_mjd < b.epoch_mjd;
              });
    return par;
}

} // namespace phasar::timing
