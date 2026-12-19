// Timing-model evaluation, TEMPO1 polyco and tempo2-style ChebyModelSet
// generation.
//
// The model follows the standard pulsar timing decomposition:
//
//   t_psr (TDB) = t_UTC + clock + (TAI-UTC) + 32.184 s -> TT
//               + (TDB-TT)(t)                          -> TDB coordinate time
//               + (r_obs . n) / c                      -> Roemer (incl. PM,
//                                                         parallax)
//               - Shapiro                              -> solar Shapiro delay
//               - t_dis(f)                             -> dispersion delay
//               - Delta_binary(t_psr)                  -> Keplerian orbit
//
// where r_obs is the observatory's barycentric position (Earth from the
// SPK ephemeris plus the site vector rotated from ITRF to ICRS with UT1 =
// UTC + DUT1) and n is the unit vector toward the pulsar at the epoch.

#include "phasar/timing/predict.hpp"

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"
#include "phasar/timing/tdb_series.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <time.h>

namespace phasar::timing {

namespace {

constexpr double kPi = 3.14159265358979323846264338328;
constexpr double kTwoPi = 2.0 * kPi;
constexpr double kDegToRad = kPi / 180.0;
constexpr double kArcsecToRad = kDegToRad / 3600.0;
constexpr double kMasToRad = kArcsecToRad / 1000.0;
constexpr double kSpeedOfLightKmPerSec = 299792.458;
/// J2000.0 TDB Julian date (ET epoch).
constexpr double kJ2000Jd = 2451545.0;
constexpr double kSecondsPerDay = 86400.0;
/// Cold-plasma dispersion constant used by TEMPO/TEMPO2 (s MHz^2 pc^-1 cm^3
/// in the form delay = DM / (2.41e-4 * f_MHz^2)).
constexpr double kDispersionConstant = 2.41e-4;
/// tempo2's SI dispersion constant (DM in m^-2, frequency in Hz):
/// delay = DM_SI / (DM_CONST_SI * f_Hz^2).
constexpr double kDispersionConstantSi = 7.436e6;
/// GM_sun / c^3 in seconds (tempo2 GM_C3) and one AU in light seconds.
constexpr double kGmSunOverC3Sec = 4.925490947e-6;
constexpr double kAuLightSeconds = 499.00478364;

// ---------------------------------------------------------------------------
// UTC -> TT: leap seconds. The table lists the MJD at which a new
// TAI-UTC offset takes effect (IERS Bulletin C); the value before the
// first entry (1972-01-01) is 10 s.
// ---------------------------------------------------------------------------
struct LeapEntry {
    int mjd;
    int tai_minus_utc;
};

constexpr LeapEntry kLeapSeconds[] = {
    {41499, 11}, {41683, 12}, {42048, 13}, {42413, 14}, {42778, 15}, {43144, 16}, {43509, 17},
    {43874, 18}, {44239, 19}, {44786, 20}, {45151, 21}, {45516, 22}, {46247, 23}, {47161, 24},
    {47892, 25}, {48257, 26}, {48804, 27}, {49169, 28}, {49534, 29}, {50083, 30}, {50630, 31},
    {51179, 32}, {53736, 33}, {54832, 34}, {56109, 35}, {57204, 36}, {57754, 37},
};

int tai_minus_utc_seconds(int mjd_day) {
    int offset = 10;
    for (const LeapEntry& entry : kLeapSeconds) {
        if (mjd_day >= entry.mjd) {
            offset = entry.tai_minus_utc;
        } else {
            break;
        }
    }
    return offset;
}

// ---------------------------------------------------------------------------
// Small 3x3 rotation helpers (passive/active conventions follow the IAU
// 1976/1980 formulations as implemented in ERFA).
// ---------------------------------------------------------------------------
using Mat3 = std::array<std::array<double, 3>, 3>;

Mat3 multiply(const Mat3& a, const Mat3& b) {
    Mat3 out{};
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
            out[i][j] = a[i][0] * b[0][j] + a[i][1] * b[1][j] + a[i][2] * b[2][j];
        }
    }
    return out;
}

std::array<double, 3> multiply(const Mat3& m, const std::array<double, 3>& v) {
    return {m[0][0] * v[0] + m[0][1] * v[1] + m[0][2] * v[2],
            m[1][0] * v[0] + m[1][1] * v[1] + m[1][2] * v[2],
            m[2][0] * v[0] + m[2][1] * v[1] + m[2][2] * v[2]};
}

Mat3 rot_x(double angle) {
    const double c = std::cos(angle), s = std::sin(angle);
    return {{{1.0, 0.0, 0.0}, {0.0, c, s}, {0.0, -s, c}}};
}

Mat3 rot_y(double angle) {
    const double c = std::cos(angle), s = std::sin(angle);
    return {{{c, 0.0, -s}, {0.0, 1.0, 0.0}, {s, 0.0, c}}};
}

Mat3 rot_z(double angle) {
    const double c = std::cos(angle), s = std::sin(angle);
    return {{{c, s, 0.0}, {-s, c, 0.0}, {0.0, 0.0, 1.0}}};
}

Mat3 transpose(const Mat3& m) {
    Mat3 out{};
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
            out[i][j] = m[j][i];
        }
    }
    return out;
}

double dot3(const std::array<double, 3>& a, const std::array<double, 3>& b) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

double norm3(const std::array<double, 3>& a) {
    return std::sqrt(dot3(a, a));
}

/// Rotation from the terrestrial frame (ITRF) into the ICRS: Earth
/// rotation (GAST) driven by UT1, then nutation and precession (IAU
/// 1976/1980, truncating nutation to its five largest terms, which is
/// ample for a site vector: 0.1 arcsec of rotation is about 3 m at the
/// Earth's surface).
Mat3 itrf_to_icrs(int64_t ut1_mjd_day, double ut1_day_fraction) {
    // Split date arithmetic avoids quantising the rotation at the 47 us
    // level of a plain double Julian date.
    const double days_since_j2000 =
        static_cast<double>(ut1_mjd_day - 10545) + (0.5 + ut1_day_fraction);
    const double t = days_since_j2000 / 36525.0;  // Julian centuries
    // Mean sidereal time at Greenwich (IAU 1982), in degrees.
    const double gmst_deg = 280.46061837 + 360.98564736629 * days_since_j2000 +
                            0.000387933 * t * t - t * t * t / 38710000.0;
    // Nutation (main terms) and mean obliquity.
    const double omega = (125.04452 - 1934.136261 * t) * kDegToRad;
    const double l_sun = (280.4665 + 36000.7698 * t) * kDegToRad;
    const double l_moon = (218.3165 + 481267.8813 * t) * kDegToRad;
    const double dpsi_arcsec = -17.20 * std::sin(omega) - 1.32 * std::sin(2.0 * l_sun) -
                               0.23 * std::sin(2.0 * l_moon) + 0.21 * std::sin(2.0 * omega);
    const double deps_arcsec = 9.20 * std::cos(omega) + 0.57 * std::cos(2.0 * l_sun) +
                               0.10 * std::cos(2.0 * l_moon) - 0.09 * std::cos(2.0 * omega);
    const double eps0_arcsec = 84381.448 - 46.8150 * t - 0.00059 * t * t + 0.001813 * t * t * t;
    const double dpsi = dpsi_arcsec * kArcsecToRad;
    const double eps = (eps0_arcsec + deps_arcsec) * kArcsecToRad;
    const double eps0 = eps0_arcsec * kArcsecToRad;
    const double gast = gmst_deg * kDegToRad + dpsi * std::cos(eps0);

    // Precession angles (IAU 1976), radians.
    const double zeta = (2306.2181 * t + 0.30188 * t * t + 0.017998 * t * t * t) * kArcsecToRad;
    const double z = (2306.2181 * t + 1.09468 * t * t + 0.018203 * t * t * t) * kArcsecToRad;
    const double theta = (2004.3109 * t - 0.42665 * t * t - 0.041833 * t * t * t) * kArcsecToRad;

    const Mat3 nutation = multiply(multiply(rot_x(-eps), rot_z(-dpsi)), rot_x(eps0));
    const Mat3 precession = multiply(multiply(rot_z(-z), rot_y(theta)), rot_z(-zeta));
    const Mat3 earth_rotation = rot_z(gast);

    // r_J2000 = P^T N^T R3(GAST) r_ITRF.
    return multiply(multiply(transpose(precession), transpose(nutation)), earth_rotation);
}

/// Time split into an integer MJD day and a fractional day in [0, 1).
/// Keeping the day integer avoids the 47 us quantisation that a plain
/// double Julian date would impose on the phase (its ULP at JD 2.4e6).
struct SplitMjd {
    int64_t day = 0;
    double frac = 0.0;
};

SplitMjd split_mjd(const MJD& mjd) {
    SplitMjd out;
    out.day = mjd.int_day;
    out.frac = (static_cast<double>(mjd.int_sec) + mjd.frac_sec) / kSecondsPerDay;
    return out;
}

void normalize(SplitMjd& time) {
    const double whole = std::floor(time.frac);
    time.day += static_cast<int64_t>(whole);
    time.frac -= whole;
    if (time.frac >= 1.0) {
        time.frac -= 1.0;
        ++time.day;
    } else if (time.frac < 0.0) {
        time.frac += 1.0;
        --time.day;
    }
}

void add_seconds(SplitMjd& time, double seconds) {
    time.frac += seconds / kSecondsPerDay;
    normalize(time);
}

/// Civil date "dd-Mmm-yy" for an MJD day (TEMPO1 polyco date field).
std::string mjd_to_date_string(double mjd) {
    const long long jdn = static_cast<long long>(std::floor(mjd)) + 2400001LL;
    long long l = jdn + 68569LL;
    const long long n = (4LL * l) / 146097LL;
    l -= (146097LL * n + 3LL) / 4LL;
    const long long i = (4000LL * (l + 1LL)) / 1461001LL;
    l = l - (1461LL * i) / 4LL + 31LL;
    const long long j = (80LL * l) / 2447LL;
    const long long day = l - (2447LL * j) / 80LL;
    l = j / 11LL;
    const long long month = j + 2LL - 12LL * l;
    const long long year = 100LL * (n - 49LL) + i + l;
    static const char* kMonths[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                    "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    char buffer[32];
    const long long month_index =
        (month >= 1 && month <= 12) ? month : 1;
    std::snprintf(buffer, sizeof(buffer), "%02lld-%s-%02lld", day,
                  kMonths[static_cast<int>(month_index) - 1], year % 100);
    return buffer;
}

/// Reference time of day as the TEMPO1 HHMMSS.ss numeric field.
double mjd_to_utc_number(double mjd) {
    const double day_frac = mjd - std::floor(mjd);
    double seconds = day_frac * kSecondsPerDay;
    if (seconds < 0.0) seconds = 0.0;
    const int hours = static_cast<int>(seconds / 3600.0);
    seconds -= hours * 3600.0;
    const int minutes = static_cast<int>(seconds / 60.0);
    seconds -= minutes * 60.0;
    return hours * 10000.0 + minutes * 100.0 + seconds;
}

} // namespace

// ---------------------------------------------------------------------------
// Observatory database and clock table
// ---------------------------------------------------------------------------

ObservatorySite site_by_name(std::string_view name) {
    struct Entry {
        const char* name;
        const char* code;
        double x_km, y_km, z_km;
    };
    // Geocentric ITRF coordinates from published observatory tables.
    static constexpr Entry kSites[] = {
        {"nanshan", "NS", 228.310702, 4631.922905, 4367.064059},
        {"parkes", "PK", -4554.2315, 2816.7591, -3454.0363},
        {"gbt", "GB", 882.589289, -4924.872368, 3943.729418},
        {"fast", "FA", -1281.0892, 4726.9316, 4079.9650},
        {"arecibo", "AO", 2390.487, -5564.730, 1994.721},
        {"jodrell", "JB", 3822.608, -153.955, 5086.287},
        {"effelsberg", "EF", 4033.944, 486.991, 4902.949},
        {"parkes_", "PK", -4554.2315, 2816.7591, -3454.0363},
    };
    std::string lowered(name);
    for (char& ch : lowered) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    for (const Entry& entry : kSites) {
        std::string code(entry.code);
        for (char& ch : code) {
            ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        }
        if (lowered == entry.name || lowered == code) {
            return ObservatorySite{entry.code, entry.x_km, entry.y_km, entry.z_km};
        }
    }
    return ObservatorySite{};
}

ObservatorySite site_for_archive(const Archive& archive) {
    const ObservatorySite builtin = site_by_name(archive.meta.telescope);
    if (archive.meta.antenna_xyz_km) {
        ObservatorySite site;
        site.name = builtin.valid()
                        ? builtin.name
                        : (archive.meta.telescope.empty() ? "XYZ" : archive.meta.telescope);
        site.x_km = (*archive.meta.antenna_xyz_km)[0];
        site.y_km = (*archive.meta.antenna_xyz_km)[1];
        site.z_km = (*archive.meta.antenna_xyz_km)[2];
        return site;
    }
    return builtin;
}

namespace {

using ClockPoints = std::vector<std::pair<double, double>>;

/// Read one two-column (MJD, seconds) clock table, ignoring blank and '#'
/// comment lines. Trailing columns (tempo2 error limits or inline comments)
/// are ignored.
ClockPoints read_clock_points(const std::filesystem::path& path) {
    std::ifstream in(path);
    if (!in.is_open()) {
        PHASAR_THROW(IoError, "Cannot open clock correction file '{}'", path.string());
    }
    ClockPoints points;
    std::string line;
    int line_number = 0;
    while (std::getline(in, line)) {
        ++line_number;
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        const std::size_t first = line.find_first_not_of(" \t");
        if (first == std::string::npos || line[first] == '#') {
            continue;
        }
        std::istringstream stream(line.substr(first));
        double mjd = 0.0;
        double correction = 0.0;
        if (!(stream >> mjd >> correction)) {
            PHASAR_THROW(InvalidArgument,
                         "clock file '{}': malformed line {} ('{}')",
                         path.string(), line_number, line);
        }
        points.emplace_back(mjd, correction);
    }
    std::sort(points.begin(), points.end(),
              [](const auto& a, const auto& b) { return a.first < b.first; });
    if (points.empty()) {
        PHASAR_THROW(InvalidArgument, "clock file '{}' contains no data points",
                     path.string());
    }
    return points;
}

/// Piecewise-linear interpolation, held constant outside the tabulated span.
double interpolate_clock(const ClockPoints& points, double mjd) {
    if (points.empty()) {
        return 0.0;
    }
    if (mjd <= points.front().first) {
        return points.front().second;
    }
    if (mjd >= points.back().first) {
        return points.back().second;
    }
    const auto it = std::lower_bound(
        points.begin(), points.end(), mjd,
        [](const std::pair<double, double>& point, double value) {
            return point.first < value;
        });
    const auto& right = *it;
    const auto& left = *(it - 1);
    const double span = right.first - left.first;
    if (!(span > 0.0)) {
        return left.second;
    }
    const double fraction = (mjd - left.first) / span;
    return left.second + fraction * (right.second - left.second);
}

} // namespace

ClockTable ClockTable::from_file(const std::filesystem::path& path) {
    ClockTable table;
    table.components_.push_back(read_clock_points(path));
    return table;
}

ClockTable ClockTable::from_files(const std::vector<std::filesystem::path>& paths) {
    ClockTable table;
    for (const auto& path : paths) {
        table.components_.push_back(read_clock_points(path));
    }
    return table;
}

double ClockTable::correction_seconds(double mjd) const {
    double total = 0.0;
    for (const ClockPoints& component : components_) {
        total += interpolate_clock(component, mjd);
    }
    return total;
}

// ---------------------------------------------------------------------------
// Timing model
// ---------------------------------------------------------------------------

TimingModel::TimingModel(ParFile par, ObservatorySite site,
                         const JplEphemeris& ephemeris, TimingModelOptions options)
    : par_(std::move(par)),
      site_(std::move(site)),
      ephemeris_(&ephemeris),
      options_(options) {
    if (!site_.valid()) {
        PHASAR_THROW(InvalidArgument, "TimingModel: unknown observatory '{}' (no coordinates)",
                     site_.name);
    }
    posepoch_mjd_ = par_.posepoch_mjd > 0.0 ? par_.posepoch_mjd : par_.pepoch_mjd;

    const double ca = std::cos(par_.ra_rad);
    const double sa = std::sin(par_.ra_rad);
    const double cd = std::cos(par_.dec_rad);
    const double sd = std::sin(par_.dec_rad);
    direction0_ = {ca * cd, sa * cd, sd};

    // Proper-motion velocity of the unit direction vector, rad per Julian
    // century (mas/yr * 100 yr/century converted to radians). The PMRA
    // parameter already includes the cos(dec) factor.
    if (options_.apply_proper_motion &&
        (par_.pmra_mas_yr != 0.0 || par_.pmdec_mas_yr != 0.0)) {
        const double convert = kMasToRad * 100.0;
        direction_velocity_[0] =
            convert * (-par_.pmra_mas_yr * sa - par_.pmdec_mas_yr * ca * sd);
        direction_velocity_[1] =
            convert * (par_.pmra_mas_yr * ca - par_.pmdec_mas_yr * sa * sd);
        direction_velocity_[2] = convert * (par_.pmdec_mas_yr * cd);
    }
}

std::array<double, 3> TimingModel::direction_at(double tdb_mjd) const {
    const double centuries = (tdb_mjd - posepoch_mjd_) / 36525.0;
    std::array<double, 3> direction{
        direction0_[0] + centuries * direction_velocity_[0],
        direction0_[1] + centuries * direction_velocity_[1],
        direction0_[2] + centuries * direction_velocity_[2]};
    const double length = norm3(direction);
    if (length > 0.0) {
        for (double& value : direction) value /= length;
    }
    return direction;
}

namespace {

/// Shapiro delay of the ELL1H harmonic model (Freire & Wex 2010), following
/// tempo2's mode selection:
///   mode 0 (H3 only):            -(4/3) h3 sin(3 phase)
///   mode 1 (H3 + STIG):          exact orthometric form with sigma = STIG
///   mode 2/3 (H3 + H4 + NHARM):  harmonic expansion around h3, h4
double ell1h_shapiro_delay_seconds(const ParFile& par, double phase) {
    if (par.has_h4) {
        // Modes 2/3 take precedence over STIG (as in tempo2).
        const double h3 = par.h3;
        const double h4 = par.h4;
        const double s = h3 != 0.0 ? h4 / h3 : 0.0;
        double delay = -(4.0 / 3.0) * h3 * std::sin(3.0 * phase) +
                       h4 * std::cos(4.0 * phase);
        const int nharm = par.has_nharm ? par.nharm : 4;
        if (nharm > 4 && h3 != 0.0) {
            double series = s * std::sin(5.0 * phase) / 5.0;
            if (nharm > 5) {
                for (int n = 6; n <= nharm; n += 2) {
                    const double sign = (n / 2) % 2 == 0 ? 1.0 : -1.0;
                    series += sign / static_cast<double>(n) *
                              std::pow(s, static_cast<double>(n - 4)) *
                              std::cos(n * phase);
                }
            }
            if (nharm > 6) {
                for (int n = 7; n <= nharm; n += 2) {
                    const double sign = ((n - 1) / 2) % 2 == 0 ? 1.0 : -1.0;
                    series += sign / static_cast<double>(n) *
                              std::pow(s, static_cast<double>(n - 4)) *
                              std::sin(n * phase);
                }
            }
            delay += 4.0 * h4 * series;
        }
        return delay;
    }
    if (par.has_stig) {
        const double sigma = par.stig;
        if (std::fabs(sigma) < 1e-30) {
            return -(4.0 / 3.0) * par.h3 * std::sin(3.0 * phase);
        }
        const double m2_seconds = par.h3 / (sigma * sigma * sigma);
        const double sin_phase = std::sin(phase);
        const double brace = 1.0 + sigma * sigma - 2.0 * sigma * sin_phase;
        if (brace <= 1e-15) {
            return 0.0;
        }
        // Remove the first and second harmonics (absorbed by other orbital
        // parameters), leaving the harmonic Shapiro delay of order sigma^3.
        const double log_harmonic =
            std::log(brace) + 2.0 * sigma * sin_phase -
            sigma * sigma * std::cos(2.0 * phase);
        return -2.0 * m2_seconds * log_harmonic;
    }
    return -(4.0 / 3.0) * par.h3 * std::sin(3.0 * phase);
}

// ---------------------------------------------------------------------------
// Binary (orbital) delay models
// ---------------------------------------------------------------------------

/// Clamp eccentricity to a physical [0, 1) range (secular EDOT/E2DOT terms
/// can leave the valid interval far from the par epoch).
double clamp_eccentricity(double eccentricity) {
    if (eccentricity < 0.0) {
        return 0.0;
    }
    if (eccentricity >= 1.0) {
        return 1.0 - 1e-12;
    }
    return eccentricity;
}

/// Solve Kepler's equation E - e sin E = M for the eccentric anomaly.
double solve_kepler_equation(double mean_anomaly, double eccentricity) {
    double eccentric_anomaly =
        mean_anomaly + eccentricity * std::sin(mean_anomaly) *
                           (1.0 + eccentricity * std::cos(mean_anomaly));
    for (int iteration = 0; iteration < 50; ++iteration) {
        const double residual =
            mean_anomaly - (eccentric_anomaly - eccentricity * std::sin(eccentric_anomaly));
        const double derivative = 1.0 - eccentricity * std::cos(eccentric_anomaly);
        const double step = residual / derivative;
        eccentric_anomaly += step;
        if (std::fabs(step) < 1e-14) {
            break;
        }
    }
    return eccentric_anomaly;
}

/// True anomaly in [0, 2*pi) for eccentricity `eccentricity` and eccentric
/// anomaly `eccentric_anomaly`.
double true_anomaly_of(double eccentric_anomaly, double eccentricity) {
    const double sin_e = std::sin(eccentric_anomaly);
    const double cos_e = std::cos(eccentric_anomaly);
    const double sqrt_one_minus_e2 = std::sqrt(1.0 - eccentricity * eccentricity);
    double true_anomaly = std::atan2(sqrt_one_minus_e2 * sin_e, cos_e - eccentricity);
    if (true_anomaly < 0.0) {
        true_anomaly += kTwoPi;
    }
    return true_anomaly;
}

/// Combine the orbital delay derivatives (Damour & Deruelle 1986, eqs. 42
/// and 46-51) with an optional extra delay (Shapiro, aberration, ...).
double dd_combine_delay(double dre, double drep, double drepp, double ecc,
                        double sin_e, double one_minus_e_cos_e, double mean_motion,
                        double extra_delay_s) {
    const double mean_motion_hat = mean_motion / one_minus_e_cos_e;
    const double factor =
        1.0 - mean_motion_hat * drep +
        mean_motion_hat * mean_motion_hat *
            (drep * drep + 0.5 * dre * drepp -
             0.5 * ecc * sin_e * dre * drep / one_minus_e_cos_e);
    return dre * factor + extra_delay_s;
}

/// Eccentric-orbit Damour-Deruelle delay (DD equations 17, 26-27, 42,
/// 46-52): project the orbit using the radial/transverse eccentricities
/// er/eth and add the extra delay terms. `mean_motion` is 2*pi/Pb (rad/s).
double dd_eccentric_delay(double x, double er, double eth, double ecc, double omega,
                          double gamma_s, double mean_motion, double eccentric_anomaly,
                          double extra_delay_s) {
    const double sin_e = std::sin(eccentric_anomaly);
    const double cos_e = std::cos(eccentric_anomaly);
    const double one_minus_e_cos_e = 1.0 - ecc * cos_e;
    const double sin_omega = std::sin(omega);
    const double cos_omega = std::cos(omega);
    const double alpha = x * sin_omega;
    const double beta =
        x * std::sqrt(std::max(0.0, 1.0 - eth * eth)) * cos_omega;
    const double beta_gamma = beta + gamma_s;
    const double dre = alpha * (cos_e - er) + beta_gamma * sin_e;
    const double drep = -alpha * sin_e + beta_gamma * cos_e;
    const double drepp = -alpha * cos_e - beta_gamma * sin_e;
    return dd_combine_delay(dre, drep, drepp, ecc, sin_e, one_minus_e_cos_e,
                            mean_motion, extra_delay_s);
}

/// Shapiro delay of a companion with mass `m2_solar` (solar masses) whose
/// occultation geometry is described by `brace` (DD eq. 26; `brace` is
/// 1 - s sin(...)). The logarithm is capped when the pulsar passes behind
/// the companion.
double companion_shapiro_delay(double m2_solar, double brace) {
    if (m2_solar == 0.0) {
        return 0.0;
    }
    return -2.0 * m2_solar * kGmSunOverC3Sec * std::log(std::max(brace, 1e-15));
}

/// Blandford & Teukolsky (1976) binary model as implemented by tempo/tempo2:
/// Keplerian orbit plus A1DOT, PBDOT, OMDOT and GAMMA and the first-order
/// Doppler factor (2*pi/Pb) q r s.
double bt_binary_delay(const ParFile& par, double tt0_seconds) {
    const double pb_seconds = par.pb_days * kSecondsPerDay;
    const double mean_motion = kTwoPi / pb_seconds;
    const double x = par.a1_lt_s + par.a1dot * tt0_seconds;
    const double ecc = clamp_eccentricity(par.eccentricity + par.edot_per_s * tt0_seconds);
    // OMDOT is a linear drift of omega in time (deg/yr).
    const double omega =
        par.om_rad + (par.omdot_deg_per_yr * kDegToRad / (365.25 * kSecondsPerDay)) *
                         tt0_seconds;
    const double cycles = tt0_seconds / pb_seconds;
    const double orbits = cycles - 0.5 * (par.pbdot + par.xpbdot) * cycles * cycles;
    const double phase = kTwoPi * (orbits - std::floor(orbits));
    const double eccentric_anomaly = solve_kepler_equation(phase, ecc);
    const double sin_e = std::sin(eccentric_anomaly);
    const double cos_e = std::cos(eccentric_anomaly);
    const double sin_omega = std::sin(omega);
    const double cos_omega = std::cos(omega);
    const double alpha = x * sin_omega;
    const double beta = x * cos_omega * std::sqrt(1.0 - ecc * ecc);
    const double q = alpha * (cos_e - ecc) + (beta + par.gamma_s) * sin_e;
    const double r = -alpha * sin_e + beta * cos_e;
    const double s = 1.0 / (1.0 - ecc * cos_e);
    return q * (1.0 - mean_motion * r * s);
}

/// ELL1 (Lange et al. 2001) and ELL1H (Freire & Wex 2010) low-eccentricity
/// binary models, with TASC as the reference epoch and Laplace parameters
/// e1 = e sin(omega), e2 = e cos(omega). ELL1 adds the M2/SINI Shapiro
/// delay; ELL1H uses the H3/H4/STIG/NHARM harmonic Shapiro delay.
double ell1_binary_delay(const ParFile& par, double tt0_seconds, bool harmonic) {
    const double pb_seconds = par.pb_days * kSecondsPerDay;
    const double mean_motion = kTwoPi / pb_seconds;
    const double cycles = tt0_seconds / pb_seconds;
    const double orbits = cycles - 0.5 * par.pbdot * cycles * cycles;
    const double phase = kTwoPi * (orbits - std::floor(orbits));
    const double x = par.a1_lt_s + par.a1dot * tt0_seconds;
    const double e1 = par.eps1 + par.eps1dot_per_s * tt0_seconds;
    const double e2 = par.eps2 + par.eps2dot_per_s * tt0_seconds;
    // Roemer delay with the first eccentricity harmonic:
    // x [sin(phi) - 0.5 (e1 cos(2 phi) - e2 sin(2 phi))].
    const double dre =
        x * (std::sin(phase) -
             0.5 * (e1 * std::cos(2.0 * phase) - e2 * std::sin(2.0 * phase)));
    const double drep = x * std::cos(phase);
    const double drepp = -x * std::sin(phase);

    double shapiro = 0.0;
    if (!harmonic) {
        const double sin_inclination = std::clamp(par.sini, 0.0, 1.0);
        if (par.m2_solar != 0.0 && sin_inclination > 0.0) {
            shapiro = companion_shapiro_delay(par.m2_solar,
                                              1.0 - sin_inclination * std::sin(phase));
        }
    } else {
        shapiro = ell1h_shapiro_delay_seconds(par, phase);
    }
    // DD equation 52 in the e = 0 limit (anhat = an, ecc = 0).
    return dd_combine_delay(dre, drep, drepp, 0.0, 0.0, 1.0, mean_motion, shapiro);
}

/// Damour & Deruelle (1986) "DD" binary model: eccentric orbit with
/// A1DOT/EDOT/PBDOT/XPBDOT, OMDOT periastron advance, GAMMA, DR/DTHETA
/// relativistic eccentricity corrections and the M2/SINI Shapiro delay.
double dd_binary_delay(const ParFile& par, double tt0_seconds) {
    const double pb_seconds = par.pb_days * kSecondsPerDay;
    const double mean_motion = kTwoPi / pb_seconds;
    const double x = par.a1_lt_s + par.a1dot * tt0_seconds;
    const double ecc = clamp_eccentricity(par.eccentricity + par.edot_per_s * tt0_seconds);
    // Accumulated orbits with the PBDOT quadratic term; keeping the orbit
    // count lets OMDOT act per unit accumulated true anomaly.
    const double cycles = tt0_seconds / pb_seconds;
    const double orbits = cycles - 0.5 * (par.pbdot + par.xpbdot) * cycles * cycles;
    const double mean_anomaly = kTwoPi * (orbits - std::floor(orbits));
    const double eccentric_anomaly = solve_kepler_equation(mean_anomaly, ecc);
    const double true_anomaly = true_anomaly_of(eccentric_anomaly, ecc);
    const double accumulated_true_anomaly =
        kTwoPi * orbits + (true_anomaly - mean_anomaly);
    const double omega_rate =
        (par.omdot_deg_per_yr * kDegToRad / (365.25 * kSecondsPerDay)) / mean_motion;
    const double omega = par.om_rad + omega_rate * accumulated_true_anomaly;
    const double er = ecc * (1.0 + par.dr);
    const double eth = ecc * (1.0 + par.dth);

    const double sin_e = std::sin(eccentric_anomaly);
    const double cos_e = std::cos(eccentric_anomaly);
    const double one_minus_e_cos_e = 1.0 - ecc * cos_e;
    const double sqrt_one_minus_e2 = std::sqrt(1.0 - ecc * ecc);
    const double sin_inclination = std::clamp(par.sini, 0.0, 1.0);
    double shapiro = 0.0;
    if (par.m2_solar != 0.0 && sin_inclination > 0.0) {
        const double brace =
            one_minus_e_cos_e -
            sin_inclination * (std::sin(omega) * (cos_e - ecc) +
                               sqrt_one_minus_e2 * std::cos(omega) * sin_e);
        shapiro = companion_shapiro_delay(par.m2_solar, brace);
    }
    return dd_eccentric_delay(x, er, eth, ecc, omega, par.gamma_s, mean_motion,
                              eccentric_anomaly, shapiro);
}

/// "Relativistic semi-major axis" arr (seconds) of the Damour-Deruelle
/// parameterisation from the total mass m_tot (seconds) and mean motion:
/// solves arr = arr0 (1 + (m1 m2 / m^2 - 9) m / (2 arr))^(2/3).
double dd_relativistic_semi_major_axis(double m_tot, double m1, double m2,
                                       double mean_motion) {
    const double arr0 = std::cbrt(m_tot / (mean_motion * mean_motion));
    double arr = arr0;
    for (int iteration = 0; iteration < 50; ++iteration) {
        const double next =
            arr0 * std::pow(1.0 + (m1 * m2 / (m_tot * m_tot) - 9.0) * 0.5 * m_tot / arr,
                            2.0 / 3.0);
        const double change = std::fabs((next - arr) / next);
        arr = next;
        if (change <= 1e-12) {
            break;
        }
    }
    return arr;
}

/// Post-Keplerian parameters predicted by general relativity from the total
/// mass MTOT and companion mass M2 (DDGR and T2 with MTOT). Masses are in
/// seconds (G M / c^3) and `mean_motion` in rad/s.
struct GrPostKeplerian {
    double semi_major_axis = 0.0;   ///< relativistic semi-major axis arr (s)
    double projected_axis = 0.0;    ///< ar = arr * m2 / m_tot (s)
    double sin_inclination = 0.0;   ///< x / ar
    double periastron_advance_rate = 0.0; ///< d omega / d(true anomaly)
    double gamma_s = 0.0;           ///< Einstein delay, seconds
    double pbdot = 0.0;             ///< orbital period derivative
    double dr = 0.0;                ///< DD radial eccentricity correction
    double dth = 0.0;               ///< DD transverse eccentricity correction
};

GrPostKeplerian gr_post_keplerian(double m_tot, double m2, double m1, double x,
                                  double ecc, double mean_motion, bool use_keplerian_arr) {
    const double arr = dd_relativistic_semi_major_axis(m_tot, m1, m2, mean_motion);
    const double arr0 = std::cbrt(m_tot / (mean_motion * mean_motion));
    const double ar = arr * m2 / m_tot;
    GrPostKeplerian pk;
    pk.semi_major_axis = arr;
    pk.projected_axis = ar;
    pk.sin_inclination = ar > 0.0 ? x / ar : 0.0;
    // tempo2's DDGR model uses the Keplerian arr0 for the periastron advance
    // and gamma, while the T2 model's calcGR uses the corrected arr; honour
    // both conventions.
    const double reference_arr = use_keplerian_arr ? arr0 : arr;
    pk.periastron_advance_rate = 3.0 * m_tot / (reference_arr * (1.0 - ecc * ecc));
    pk.gamma_s = ecc * m2 * (m1 + 2.0 * m2) / (mean_motion * reference_arr * m_tot);
    pk.pbdot = -(96.0 * 2.0 * kPi / 5.0) * std::pow(mean_motion, 5.0 / 3.0) *
               std::pow(1.0 - ecc * ecc, -3.5) *
               (1.0 + (73.0 / 24.0) * ecc * ecc + (37.0 / 96.0) * std::pow(ecc, 4)) *
               m1 * m2 * std::pow(m_tot, -1.0 / 3.0);
    pk.dr = (3.0 * m1 * m1 + 6.0 * m1 * m2 + 2.0 * m2 * m2) / (arr * m_tot);
    pk.dth = (3.5 * m1 * m1 + 6.0 * m1 * m2 + 2.0 * m2 * m2) / (arr * m_tot);
    return pk;
}

/// DDGR: Damour-Deruelle delay with the post-Keplerian parameters derived
/// from general relativity using MTOT and M2 (tempo/tempo2 "DDGR").
double ddgr_binary_delay(const ParFile& par, double tt0_seconds) {
    const double pb_seconds = par.pb_days * kSecondsPerDay;
    const double mean_motion = kTwoPi / pb_seconds;
    const double x = par.a1_lt_s + par.a1dot * tt0_seconds;
    const double ecc = clamp_eccentricity(par.eccentricity + par.edot_per_s * tt0_seconds);
    const double m_tot = par.mtot_solar * kGmSunOverC3Sec;
    const double m2 = par.m2_solar * kGmSunOverC3Sec;
    const double m1 = m_tot - m2;
    const GrPostKeplerian pk = gr_post_keplerian(m_tot, m2, m1, x, ecc, mean_motion, true);
    const double cycles = tt0_seconds / pb_seconds;
    const double orbits = cycles - 0.5 * (pk.pbdot + par.xpbdot) * cycles * cycles;
    const double mean_anomaly = kTwoPi * (orbits - std::floor(orbits));
    const double eccentric_anomaly = solve_kepler_equation(mean_anomaly, ecc);
    const double true_anomaly = true_anomaly_of(eccentric_anomaly, ecc);
    const double accumulated_true_anomaly =
        kTwoPi * orbits + (true_anomaly - mean_anomaly);
    const double omega = par.om_rad + pk.periastron_advance_rate * accumulated_true_anomaly;
    const double er = ecc * (1.0 + pk.dr);
    const double eth = ecc * (1.0 + pk.dth);

    const double sin_e = std::sin(eccentric_anomaly);
    const double cos_e = std::cos(eccentric_anomaly);
    const double sqrt_one_minus_e2 = std::sqrt(1.0 - ecc * ecc);
    const double sin_inclination = std::clamp(pk.sin_inclination, 0.0, 1.0);
    double shapiro = 0.0;
    if (sin_inclination > 0.0) {
        const double brace =
            (1.0 - ecc * cos_e) -
            sin_inclination * (std::sin(omega) * (cos_e - ecc) +
                               sqrt_one_minus_e2 * std::cos(omega) * sin_e);
        // m2 is already in light-seconds (G M / c^3).
        shapiro = -2.0 * m2 * std::log(std::max(brace, 1e-15));
    }
    return dd_eccentric_delay(x, er, eth, ecc, omega, pk.gamma_s, mean_motion,
                              eccentric_anomaly, shapiro);
}

/// MSS (main-sequence companion) model: DD orbit with quadratic evolution of
/// ECC/X/OMEGA (E2DOT, X2DOT, OM2DOT), aberration delay A0/B0, the SHAPMAX
/// Shapiro term and the Kopeikin orbital-parallax delay (ORBPX).
double mss_binary_delay(const ParFile& par, double tt0_seconds) {
    const double pb_seconds = par.pb_days * kSecondsPerDay;
    const double mean_motion = kTwoPi / pb_seconds;
    const double e2dot = 1.0e-20 * par.e2dot;
    const double ecc = clamp_eccentricity(par.eccentricity + par.edot_per_s * tt0_seconds +
                                          0.5 * e2dot * tt0_seconds * tt0_seconds);
    const double er = ecc * (1.0 + par.dr);
    const double eth = ecc * (1.0 + par.dth);

    const double cycles = tt0_seconds / pb_seconds;
    const double orbits = cycles - 0.5 * par.pbdot * cycles * cycles;
    const double mean_anomaly = kTwoPi * (orbits - std::floor(orbits));
    const double eccentric_anomaly = solve_kepler_equation(mean_anomaly, ecc);
    const double true_anomaly = true_anomaly_of(eccentric_anomaly, ecc);
    // Accumulated true anomaly: the secular derivatives OM2DOT and X2DOT act
    // on the number of accumulated radians (tempo2 MSS convention).
    const double ae = kTwoPi * orbits + (true_anomaly - mean_anomaly);
    const double omega_rate =
        (par.omdot_deg_per_yr * kDegToRad / (365.25 * kSecondsPerDay)) / mean_motion;
    const double omega_rate2 = 1.0e-20 * par.om2dot / (mean_motion * mean_motion);
    const double omega = par.om_rad + omega_rate * ae + 0.5 * omega_rate2 * ae * ae;
    const double x_rate = par.a1dot / mean_motion;
    const double x_rate2 = 1.0e-20 * par.x2dot / (mean_motion * mean_motion);
    const double x = par.a1_lt_s + x_rate * ae + 0.5 * x_rate2 * ae * ae;

    const double sin_e = std::sin(eccentric_anomaly);
    const double cos_e = std::cos(eccentric_anomaly);
    const double one_minus_e_cos_e = 1.0 - ecc * cos_e;
    const double sqrt_one_minus_e2 = std::sqrt(1.0 - ecc * ecc);
    const double sin_omega = std::sin(omega);
    const double cos_omega = std::cos(omega);
    const double cume = cos_e - ecc;
    const double sin_inclination = std::clamp(par.sini, 0.0, 1.0);
    const double brace =
        one_minus_e_cos_e -
        sin_inclination * (sin_omega * cume + sqrt_one_minus_e2 * cos_omega * sin_e);

    double extra = 0.0;
    if (par.m2_solar != 0.0) {
        extra += companion_shapiro_delay(par.m2_solar, brace);
    }
    // Aberration delay (DD eq. 27 form with A0/B0).
    extra += par.a0 * (std::sin(omega + ae) + ecc * sin_omega) +
             par.b0 * (std::cos(omega + ae) + ecc * cos_omega);
    // SHAPMAX term: max Shapiro delay times -ln(brace).
    if (par.shapmax != 0.0) {
        extra += par.shapmax * (-std::log(std::max(brace, 1e-15)));
    }
    double delay = dd_eccentric_delay(x, er, eth, ecc, omega, par.gamma_s, mean_motion,
                                      eccentric_anomaly, extra);

    // Orbital parallax (Kopeikin 1995): delay = cpx * ORBPX. The expression
    // follows tempo2's units: c = 299792458 m/s, 1e2 converts to cm/s, and
    // ORBPX (kpc) is divided by 3.086e21 cm/kpc.
    if (par.orbpx != 0.0 && sin_inclination != 0.0) {
        const double so = sin_omega;
        const double co = cos_omega;
        const double inv_sini2 = 1.0 / (sin_inclination * sin_inclination);
        const double geometric =
            inv_sini2 - 0.5 + 0.5 * ecc * ecc * (1.0 + so * so - 3.0 * inv_sini2) -
            2.0 * ecc * (inv_sini2 - so * so) * cume +
            sqrt_one_minus_e2 * std::sin(2.0 * omega) *
                (ecc * sin_e - 0.5 * std::sin(2.0 * eccentric_anomaly)) +
            0.5 * (std::cos(2.0 * omega) +
                   ecc * ecc * (inv_sini2 + co * co)) *
                std::cos(2.0 * eccentric_anomaly);
        const double cpx =
            1.0e2 * (kSpeedOfLightKmPerSec * 1000.0) * x * x / 2.0 * geometric;
        delay += cpx * (par.orbpx / 3.086e21);
    }
    return delay;
}

/// T2 binary model (tempo2): generalised DD/ELL1 model selected by the
/// orbital parameterisation present in the .par (ECC or EPS1/EPS2), with
/// post-Keplerian terms (OMDOT, PBDOT, XPBDOT, PB2DOT, EDOT, A1DOT/A2DOT,
/// GAMMA, A0/B0, SHAPMAX, H3/H4/STIG/NHARM), optional GR post-Keplerian
/// parameters when MTOT is given (calcGR), and binary phase jumps
/// (BPJEP_n/BPJPH_n/BPJA1_n/BPJEC_n/BPJOM_n/BPJPB_n).
double t2_binary_delay(const ParFile& par, double tt0_seconds, double tdb_mjd) {
    double pb_seconds = par.pb_days * kSecondsPerDay;
    double ecc = par.eccentricity;
    double om_rad = par.om_rad;
    double x = par.a1_lt_s;
    double eps1 = par.eps1;
    double eps2 = par.eps2;

    // Binary phase jumps: applied once the barycentric TDB epoch has passed
    // the jump epoch (tempo2 addKeplerianJumps).
    double jump_delay_seconds = 0.0;
    for (const ParFile::BinaryJump& jump : par.binary_jumps) {
        if (tdb_mjd > jump.epoch_mjd) {
            // A positive phase jump adds BPJPH / F0 seconds to the delay
            // (the returned delay is subtracted from the arrival time).
            jump_delay_seconds += jump.phase_turns / par.f0_hz;
            x += jump.delta_a1;
            ecc += jump.delta_ecc;
            om_rad += jump.delta_om_deg * kDegToRad;
            pb_seconds += jump.delta_pb_days * kSecondsPerDay;
        }
    }
    const double mean_motion = kTwoPi / pb_seconds;

    // Post-Keplerian parameters (tempo2 getPostKeplerian).
    double sin_inclination = std::clamp(par.sini, -1.0, 1.0);
    const double m2 = par.m2_solar * kGmSunOverC3Sec;
    const double mtot = par.mtot_solar * kGmSunOverC3Sec;
    double omdot_rate =
        (par.omdot_deg_per_yr * kDegToRad / (365.25 * kSecondsPerDay)) / mean_motion;
    double gamma_s = par.gamma_s;
    double pbdot = par.pbdot;
    double dr = par.dr;
    double dth = par.dth;
    double a0 = par.a0;
    double b0 = par.b0;
    const double xomdot_rate =
        (par.xomdot * kDegToRad / (365.25 * kSecondsPerDay)) / mean_motion;
    if (par.mtot_solar > 0.0) {
        // calcGR: GR post-Keplerian parameters from MTOT and M2.
        const double m1 = mtot - m2;
        const GrPostKeplerian pk = gr_post_keplerian(mtot, m2, m1, x, ecc, mean_motion, false);
        sin_inclination = std::clamp(pk.sin_inclination, -1.0, 1.0);
        gamma_s = pk.gamma_s;
        pbdot = pk.pbdot;
        dr = pk.dr;
        dth = pk.dth;
        if (std::fabs(sin_inclination) > 0.0) {
            const double a0_aligned = mean_motion * pk.projected_axis /
                                      (kTwoPi * par.f0_hz * sin_inclination *
                                       std::sqrt(1.0 - ecc * ecc));
            a0 = par.afac * a0_aligned;
        } else {
            a0 = 0.0;
        }
        b0 = 0.0;
        omdot_rate = xomdot_rate + pk.periastron_advance_rate;
    }

    // Secular evolution of the Keplerian parameters.
    ecc += par.edot_per_s * tt0_seconds;
    if (ecc < 0.0 || ecc > 1.0) {
        ecc = 0.0;
    }
    x += par.a1dot * tt0_seconds + 0.5 * par.x2dot * tt0_seconds * tt0_seconds;
    eps1 += par.eps1dot_per_s * tt0_seconds;
    eps2 += par.eps2dot_per_s * tt0_seconds;
    const double er = ecc * (1.0 + dr);
    const double eth = ecc * (1.0 + dth);

    const double cycles = tt0_seconds / pb_seconds;
    const double orbits = cycles - 0.5 * (pbdot + par.xpbdot) * cycles * cycles -
                          (1.0 / 6.0) * par.pb2dot * cycles * cycles * cycles;
    const double mean_anomaly = kTwoPi * (orbits - std::floor(orbits));

    double delay = 0.0;
    if (par.has_ecc) {
        // Eccentric parameterisation (ECC/OM/T0).
        const double eccentric_anomaly = solve_kepler_equation(mean_anomaly, ecc);
        const double sin_e = std::sin(eccentric_anomaly);
        const double cos_e = std::cos(eccentric_anomaly);
        const double one_minus_e_cos_e = 1.0 - ecc * cos_e;
        const double sqrt_one_minus_e2 = std::sqrt(1.0 - ecc * ecc);
        const double true_anomaly = true_anomaly_of(eccentric_anomaly, ecc);
        const double ae = kTwoPi * orbits + (true_anomaly - mean_anomaly);
        const double omega = om_rad + omdot_rate * ae;
        const double sw = std::sin(omega);
        const double cw = std::cos(omega);
        const double cume = cos_e - ecc;
        // DDS (SHAPMAX) or standard Shapiro occultation geometry.
        double brace = one_minus_e_cos_e -
                       sin_inclination * (sw * cume + sqrt_one_minus_e2 * cw * sin_e);
        if (par.shapmax != 0.0) {
            const double sdds = 1.0 - std::exp(-par.shapmax);
            brace = one_minus_e_cos_e -
                    sdds * (sw * cume + sqrt_one_minus_e2 * cw * sin_e);
        }
        const double da = a0 * (std::sin(omega + ae) + ecc * sw) +
                          b0 * (std::cos(omega + ae) + ecc * cw);
        double ds = 0.0;
        if (m2 != 0.0) {
            ds = -2.0 * m2 * std::log(std::max(brace, 1e-15));
        }
        delay = dd_eccentric_delay(x, er, eth, ecc, omega, gamma_s, mean_motion,
                                   eccentric_anomaly, ds + da);
    } else {
        // Low-eccentricity parameterisation (EPS1/EPS2, TASC).
        const double phase = mean_anomaly;
        const double dre =
            x * (std::sin(phase) -
                 0.5 * (eps1 * std::cos(2.0 * phase) - eps2 * std::sin(2.0 * phase)));
        const double drep = x * std::cos(phase);
        const double drepp = -x * std::sin(phase);
        const double brace = 1.0 - sin_inclination * std::sin(phase);
        const double da = a0 * std::sin(phase) + b0 * std::cos(phase);
        double ds = 0.0;
        if (par.has_h3 && (par.has_stig || par.has_h4)) {
            ds = ell1h_shapiro_delay_seconds(par, phase);
        } else if (m2 != 0.0) {
            ds = -2.0 * m2 * std::log(std::max(brace, 1e-15));
        }
        delay = dd_combine_delay(dre, drep, drepp, 0.0, 0.0, 1.0, mean_motion, ds + da);
    }
    return delay + jump_delay_seconds;
}

} // namespace

double TimingModel::binary_delay_seconds(double dt_days, double tdb_mjd) const {
    if (par_.binary == ParFile::Binary::None) {
        return 0.0;
    }
    const double tt0_seconds = dt_days * kSecondsPerDay;
    switch (par_.binary) {
        case ParFile::Binary::BT:
            return bt_binary_delay(par_, tt0_seconds);
        case ParFile::Binary::ELL1:
            return ell1_binary_delay(par_, tt0_seconds, false);
        case ParFile::Binary::ELL1H:
            return ell1_binary_delay(par_, tt0_seconds, true);
        case ParFile::Binary::DD:
            return dd_binary_delay(par_, tt0_seconds);
        case ParFile::Binary::DDGR:
            return ddgr_binary_delay(par_, tt0_seconds);
        case ParFile::Binary::MSS:
            return mss_binary_delay(par_, tt0_seconds);
        case ParFile::Binary::T2:
            return t2_binary_delay(par_, tt0_seconds, tdb_mjd);
        case ParFile::Binary::None:
            break;
    }
    return 0.0;
}

double TimingModel::dispersion_delay_seconds(double freq_mhz) const {
    if (freq_mhz <= 0.0 || par_.dm == 0.0) {
        return 0.0;
    }
    return par_.dm / (kDispersionConstant * freq_mhz * freq_mhz);
}

double TimingModel::dispersion_phase_constant() const {
    // Phase contribution of the dispersion delay: -F0 * t_dis(f)
    // = (-F0 * DM / 2.41e-4) / f_MHz^2 turns.
    return -par_.f0_hz * par_.dm / kDispersionConstant;
}

std::pair<int64_t, double> TimingModel::arrival_tdb_split(const MJD& utc,
                                                          bool subtract_binary,
                                                          bool subtract_dispersion,
                                                          double freq_mhz) const {
    SplitMjd time = split_mjd(utc);

    // Optional observatory clock correction (raw clock -> UTC).
    if (options_.clock != nullptr && !options_.clock->empty()) {
        add_seconds(time, options_.clock->correction_seconds(
                              static_cast<double>(time.day) + time.frac));
    }

    const int mjd_day = static_cast<int>(time.day);
    const double utc_jd = static_cast<double>(time.day) + time.frac + 2400000.5;
    const double tt_jd =
        utc_jd + (tai_minus_utc_seconds(mjd_day) + 32.184) / kSecondsPerDay;

    // UT1 = UTC + DUT1 drives the Earth rotation and the topocentric TDB
    // term.
    SplitMjd ut1 = time;
    add_seconds(ut1, options_.dut1_seconds);

    const double u_km = std::hypot(site_.x_km, site_.y_km);
    const double v_km = site_.z_km;
    const double east_longitude = std::atan2(site_.y_km, site_.x_km);
    const double tdb_minus_tt =
        tdb_minus_tt_seconds(tt_jd, ut1.frac, east_longitude, u_km, v_km);

    add_seconds(time, tai_minus_utc_seconds(mjd_day) + 32.184 + tdb_minus_tt);

    // Planetary positions at the barycentric TDB epoch. The absolute JD has
    // 47 us resolution, which corresponds to ~1 m of Earth motion.
    const double tdb_jd = static_cast<double>(time.day) + time.frac + 2400000.5;
    const auto earth = ephemeris_->position_of(JplBody::Earth, tdb_jd);
    const auto sun = ephemeris_->position_of(JplBody::Sun, tdb_jd);

    const Mat3 rotation = itrf_to_icrs(ut1.day, ut1.frac);
    const std::array<double, 3> site_local{site_.x_km, site_.y_km, site_.z_km};
    const std::array<double, 3> site_eci = multiply(rotation, site_local);
    const std::array<double, 3> observatory{earth[0] + site_eci[0], earth[1] + site_eci[1],
                                            earth[2] + site_eci[2]};

    const double tdb_mjd = static_cast<double>(time.day) + time.frac;
    const std::array<double, 3> direction = direction_at(tdb_mjd);

    std::array<double, 3> observatory_ltsec;
    for (int k = 0; k < 3; ++k) {
        observatory_ltsec[static_cast<std::size_t>(k)] =
            observatory[static_cast<std::size_t>(k)] / kSpeedOfLightKmPerSec;
    }

    const double rcos = dot3(direction, observatory_ltsec);
    const double rr = dot3(observatory_ltsec, observatory_ltsec);
    double roemer_sec = rcos;

    // Annual timing parallax (tempo2 expression): -0.5 * PX * (r^2 - (n.r)^2) / AU.
    if (options_.apply_parallax && par_.px_mas != 0.0) {
        const double px_rad = par_.px_mas * kMasToRad;
        roemer_sec += -0.5 * px_rad * (rr - rcos * rcos) / kAuLightSeconds;
    }

    // Solar-system Shapiro delay and solar wind delay share the geometry of
    // the Sun-observer line of sight.
    double shapiro_sec = 0.0;
    double solar_wind_sec = 0.0;
    const bool want_solar_wind =
        subtract_dispersion && freq_mhz > 0.0 && options_.include_solar_wind &&
        par_.ne_sw_cm3 > 0.0;
    if (options_.include_shapiro || want_solar_wind) {
        const std::array<double, 3> sun_to_obs{
            observatory[0] - sun[0], observatory[1] - sun[1], observatory[2] - sun[2]};
        const double distance_km = norm3(sun_to_obs);
        if (distance_km > 0.0) {
            const double ctheta = dot3(direction, sun_to_obs) / distance_km;
            if (options_.include_shapiro) {
                // Standard Shapiro delay: +2 GM/c^3 ln(...) subtracted from
                // the arrival time (tempo2 sign convention).
                const double arg =
                    (distance_km / JplEphemeris::au_km()) * (1.0 + ctheta);
                if (arg > 1e-15) {
                    shapiro_sec = -2.0 * kGmSunOverC3Sec * std::log(arg);
                } else {
                    shapiro_sec = -2.0 * kGmSunOverC3Sec * std::log(1e-15);
                }
            }
            if (want_solar_wind) {
                // Spherical solar wind (tempo2 NE_SW model): electron density
                // falls as (1 AU / r)^2, giving the effective column
                //   integral dl (AU/r)^2 = AU^2 * theta / (r * sin(theta))
                // and the SI dispersion delay
                //   t = N_e(cm^-3) * 1e6 * AU_m^2 / (DM_CONST_SI * f_Hz^2)
                //       * theta / (r_m * sin(theta)).
                const double clamped_ctheta = std::clamp(ctheta, -1.0, 1.0);
                const double theta = std::acos(clamped_ctheta);
                const double sin_theta =
                    std::sqrt(std::max(0.0, 1.0 - clamped_ctheta * clamped_ctheta));
                const double au_m = JplEphemeris::au_km() * 1000.0;
                const double distance_m = distance_km * 1000.0;
                const double f_hz = freq_mhz * 1.0e6;
                const double geometry =
                    sin_theta > 1e-8 ? theta / (distance_m * sin_theta)
                                     : 1.0 / distance_m;
                solar_wind_sec = par_.ne_sw_cm3 * 1.0e6 * au_m * au_m *
                                 geometry / (kDispersionConstantSi * f_hz * f_hz);
            }
        }
    }

    add_seconds(time, roemer_sec - shapiro_sec);

    if (subtract_binary && par_.binary != ParFile::Binary::None) {
        // ELL1/ELL1H are referenced to the ascending node (TASC); BT, DD,
        // DDGR and MSS are referenced to periastron passage (T0); T2 uses
        // whichever of T0/TASC is present in the .par.
        SplitMjd binary_epoch;
        if (par_.binary == ParFile::Binary::ELL1 ||
            par_.binary == ParFile::Binary::ELL1H ||
            (par_.binary == ParFile::Binary::T2 && !par_.has_t0)) {
            binary_epoch = split_mjd(MJD::from_double_days(par_.tasc_mjd));
        } else {
            binary_epoch = split_mjd(MJD::from_double_days(par_.t0_mjd));
        }
        const double dt_days =
            static_cast<double>(time.day - binary_epoch.day) + (time.frac - binary_epoch.frac);
        // Barycentric TDB epoch after Roemer/Shapiro (used by T2 binary
        // phase jumps to decide whether a jump epoch has passed).
        const double binary_tdb_mjd = static_cast<double>(time.day) + time.frac;
        add_seconds(time, -binary_delay_seconds(dt_days, binary_tdb_mjd));
    }

    if (subtract_dispersion && freq_mhz > 0.0) {
        add_seconds(time, -dispersion_delay_seconds(freq_mhz));
        if (solar_wind_sec != 0.0) {
            add_seconds(time, -solar_wind_sec);
        }
    }
    return {time.day, time.frac};
}

double TimingModel::barycentric_tdb_jd(const MJD& utc) const {
    const auto tdb = barycentric_tdb_split(utc);
    return static_cast<double>(tdb.first) + tdb.second + 2400000.5;
}

std::pair<int64_t, double> TimingModel::barycentric_tdb_split(const MJD& utc) const {
    return arrival_tdb_split(utc, true, false, 0.0);
}

double TimingModel::observed_phase_turns(const MJD& utc, double freq_mhz) const {
    const auto tdb = arrival_tdb_split(utc, true, true, freq_mhz);
    const double pepoch_day = std::floor(par_.pepoch_mjd);
    const double pepoch_frac = par_.pepoch_mjd - pepoch_day;
    // Seconds since PEPOCH, computed from the split so the large integer
    // day count is cancelled exactly.
    const double seconds =
        (static_cast<double>(tdb.first) - pepoch_day) * kSecondsPerDay +
        (tdb.second - pepoch_frac) * kSecondsPerDay;
    double phase = par_.f0_hz * seconds + 0.5 * par_.f1 * seconds * seconds +
                   (1.0 / 6.0) * par_.f2 * seconds * seconds * seconds +
                   (1.0 / 24.0) * par_.f3 * seconds * seconds * seconds * seconds;

    // Glitch contributions: each glitch switches on at its GLEP epoch and
    // adds a phase jump, polynomial frequency steps and up to three
    // decaying exponential terms (tempo2 formResiduals convention). The
    // elapsed time is measured from the glitch epoch in seconds.
    for (const Glitch& glitch : par_.glitches) {
        const double glitch_day = std::floor(glitch.epoch_mjd);
        const double glitch_frac = glitch.epoch_mjd - glitch_day;
        const double glitch_seconds =
            ((glitch_day - pepoch_day) + (glitch_frac - pepoch_frac)) * kSecondsPerDay;
        const double dt = seconds - glitch_seconds;
        if (dt < 0.0) {
            continue;
        }
        double glitch_phase =
            glitch.phase_turns + glitch.f0_hz * dt +
            0.5 * glitch.f1_hz_per_s * dt * dt +
            (1.0 / 6.0) * glitch.f2_hz_per_s2 * dt * dt * dt;
        auto add_decay = [&](double amplitude_hz, double tau_days) {
            if (amplitude_hz == 0.0 || tau_days == 0.0) {
                return;
            }
            const double tau_seconds = tau_days * kSecondsPerDay;
            glitch_phase +=
                amplitude_hz * tau_seconds * (1.0 - std::exp(-dt / tau_seconds));
        };
        add_decay(glitch.f0d_hz, glitch.td_days);
        add_decay(glitch.f0d2_hz, glitch.td2_days);
        add_decay(glitch.f0d3_hz, glitch.td3_days);
        phase += glitch_phase;
    }
    return phase;
}

double TimingModel::observed_frequency_hz(const MJD& utc, double freq_mhz) const {
    constexpr double kDeltaSeconds = 0.5;
    auto shifted = [&](double offset_seconds) {
        return observed_phase_turns(utc.add_seconds(offset_seconds), freq_mhz);
    };
    return (shifted(kDeltaSeconds) - shifted(-kDeltaSeconds)) / (2.0 * kDeltaSeconds);
}

double TimingModel::barycentric_frequency_hz(const MJD& utc) const {
    // Spin frequency at the barycentric epoch from the Taylor expansion
    // (geometric delay excluded; this is the SSB-frame rotation rate used
    // for the TEMPO1 Doppler header column).
    const auto tdb = arrival_tdb_split(utc, false, false, 0.0);
    const double pepoch_day = std::floor(par_.pepoch_mjd);
    const double pepoch_frac = par_.pepoch_mjd - pepoch_day;
    const double seconds =
        (static_cast<double>(tdb.first) - pepoch_day) * kSecondsPerDay +
        (tdb.second - pepoch_frac) * kSecondsPerDay;
    return par_.f0_hz + par_.f1 * seconds +
           0.5 * par_.f2 * seconds * seconds +
           (1.0 / 6.0) * par_.f3 * seconds * seconds * seconds;
}

// ---------------------------------------------------------------------------
// TEMPO1 polyco generation
// ---------------------------------------------------------------------------

std::vector<PolycoRow> generate_polyco(const TimingModel& model, const MJD& start_mjd,
                                       const MJD& end_mjd, const PolycoOptions& options) {
    if (options.ncoef < 2 || options.ncoef > 15) {
        PHASAR_THROW(InvalidArgument, "generate_polyco: ncoef must be in [2, 15] (got {})",
                     options.ncoef);
    }
    if (options.nspan_minutes < 1) {
        PHASAR_THROW(InvalidArgument, "generate_polyco: nspan must be positive minutes");
    }
    const double start_days = start_mjd.to_double_days();
    const double end_days = end_mjd.to_double_days();
    if (!(end_days > start_days)) {
        PHASAR_THROW(InvalidArgument, "generate_polyco: end epoch must follow start epoch");
    }

    const double block_days = options.nspan_minutes / (24.0 * 60.0);
    const double span_days = end_days - start_days;
    // Number of blocks, computed from the span rather than by accumulating
    // floating-point steps (which can leave a spurious sliver block at the
    // end).
    const int nblocks = std::max(1, static_cast<int>(std::ceil(span_days / block_days - 1e-9)));
    std::vector<PolycoRow> rows;

    for (int block = 0; block < nblocks; ++block) {
        const double block_start = start_days + block * block_days;
        const double block_end = std::min(block_start + block_days, end_days);
        const double mid_days = 0.5 * (block_start + block_end);
        const double half_span_minutes = 0.5 * (block_end - block_start) * 24.0 * 60.0;

        // Sample the model densely: a degree-14 polynomial over two hours
        // is fitted to a few hundred points, which keeps the residual at
        // the numerical floor.
        const MJD mid = MJD::from_double_days(mid_days);
        const double phase_mid = model.observed_phase_turns(mid, options.ref_freq_mhz);
        const double n0 = std::floor(phase_mid);
        const double ref_frac = phase_mid - n0;
        const double f0_ref = model.observed_frequency_hz(mid, options.ref_freq_mhz);

        // Fit the residual about the linear prediction by projecting onto
        // Chebyshev polynomials at their nodes (an exact, well-conditioned
        // least-squares solution for degree < number of nodes), then
        // converting the Chebyshev series to powers of tm in minutes.
        const int ncoef = options.ncoef;
        constexpr int kNodes = 256;
        std::vector<double> residuals(kNodes);
        for (int sample = 0; sample < kNodes; ++sample) {
            const double theta = kPi * (sample + 0.5) / static_cast<double>(kNodes);
            const double x = std::cos(theta);
            const double tm = x * half_span_minutes;
            const MJD epoch = MJD::from_double_days(mid_days + tm / (24.0 * 60.0));
            residuals[static_cast<std::size_t>(sample)] =
                (model.observed_phase_turns(epoch, options.ref_freq_mhz) - n0) -
                (ref_frac + f0_ref * 60.0 * tm);
        }
        auto chebyshev_at = [kNodes](int order, int sample) {
            return std::cos(order * kPi * (sample + 0.5) / static_cast<double>(kNodes));
        };
        std::vector<double> cheb(static_cast<std::size_t>(ncoef), 0.0);
        for (int k = 0; k < ncoef; ++k) {
            double sum = 0.0;
            for (int sample = 0; sample < kNodes; ++sample) {
                sum += residuals[static_cast<std::size_t>(sample)] * chebyshev_at(k, sample);
            }
            cheb[static_cast<std::size_t>(k)] =
                (k == 0 ? sum : 2.0 * sum) / static_cast<double>(kNodes);
        }

        // RMS of the polynomial fit (used for the TEMPO1 log-residual
        // header column, log10 of the phase RMS in turns).
        double rms_squared = 0.0;
        for (int sample = 0; sample < kNodes; ++sample) {
            double fitted = 0.0;
            for (int k = 0; k < ncoef; ++k) {
                fitted += cheb[static_cast<std::size_t>(k)] * chebyshev_at(k, sample);
            }
            const double difference =
                fitted - residuals[static_cast<std::size_t>(sample)];
            rms_squared += difference * difference;
        }
        const double rms_turns =
            std::sqrt(rms_squared / static_cast<double>(kNodes));

        // Convert sum_k cheb[k] T_k(x) into sum_d mono[d] x^d.
        std::vector<std::vector<double>> mono(
            static_cast<std::size_t>(ncoef),
            std::vector<double>(static_cast<std::size_t>(ncoef), 0.0));
        mono[0][0] = 1.0;
        if (ncoef > 1) {
            mono[1][1] = 1.0;
        }
        for (int k = 2; k < ncoef; ++k) {
            for (int d = 0; d < ncoef; ++d) {
                mono[static_cast<std::size_t>(k)][static_cast<std::size_t>(d)] =
                    2.0 * (d > 0 ? mono[static_cast<std::size_t>(k - 1)]
                                       [static_cast<std::size_t>(d - 1)]
                                 : 0.0) -
                    mono[static_cast<std::size_t>(k - 2)][static_cast<std::size_t>(d)];
            }
        }
        std::vector<double> poly_x(static_cast<std::size_t>(ncoef), 0.0);
        for (int k = 0; k < ncoef; ++k) {
            for (int d = 0; d < ncoef; ++d) {
                poly_x[static_cast<std::size_t>(d)] +=
                    cheb[static_cast<std::size_t>(k)] *
                    mono[static_cast<std::size_t>(k)][static_cast<std::size_t>(d)];
            }
        }

        PolycoRow row;
        row.psr_name = model.par().name;
        row.date_pro = mjd_to_date_string(mid_days);
        row.polyver = "tempo1";
        row.utc = mjd_to_utc_number(mid_days);
        row.nspan = static_cast<int16_t>(options.nspan_minutes);
        row.ncoef = static_cast<int16_t>(ncoef);
        row.npblk = 1;
        row.nsite = model.site().name;
        row.ref_freq = options.ref_freq_mhz;
        row.dm = model.par().dm;
        row.pred_phs = 0.0;
        row.ref_mjd = mid_days;
        row.ref_phs = ref_frac;
        row.ref_f0 = f0_ref;
        row.lgfiterr = std::log10(std::max(rms_turns, 1e-300));
        const double f_bary = model.barycentric_frequency_hz(mid);
        row.doppler = (f_bary - f0_ref) / f0_ref * 1.0e4;
        for (int k = 0; k < ncoef; ++k) {
            // Convert from the normalised variable x = tm / half-span back
            // to powers of tm in minutes.
            row.coeff[static_cast<std::size_t>(k)] =
                poly_x[static_cast<std::size_t>(k)] /
                std::pow(half_span_minutes, static_cast<double>(k));
        }
        rows.push_back(row);
    }
    return rows;
}

std::string format_polyco_text(const std::vector<PolycoRow>& rows) {
    std::ostringstream out;
    for (const PolycoRow& row : rows) {
        // TEMPO1 header line 1: name, date, UTC, reference MJD, DM,
        // Doppler shift, log residual. A leading 'J' is stripped from the
        // pulsar name as TEMPO does.
        std::string name = row.psr_name.empty() ? row.nsite : row.psr_name;
        if (!name.empty() && name[0] == 'J') {
            name.erase(0, 1);
        }
        const double utc = row.utc != 0.0 ? row.utc : mjd_to_utc_number(row.ref_mjd);
        char line[192];
        std::snprintf(line, sizeof(line), "%-10.10s %9.9s %11.2f %20.11f %21.6f %6.3f %7.3f\n",
                      name.c_str(), row.date_pro.c_str(), utc, row.ref_mjd, row.dm,
                      row.doppler, row.lgfiterr);
        out << line;
        // Header line 2: reference phase, F0, site, span, ncoef, frequency,
        // binary phase pair.
        std::snprintf(line, sizeof(line), "%20.6f %18.12f %5s %5d %5d %10.3f %16s\n", row.ref_phs,
                      row.ref_f0, row.nsite.c_str(), static_cast<int>(row.nspan),
                      static_cast<int>(row.ncoef), row.ref_freq, "0.000000 0.00000");
        out << line;
        for (int k = 0; k < row.ncoef; ++k) {
            std::snprintf(line, sizeof(line), "%25.17e", row.coeff[static_cast<std::size_t>(k)]);
            out << line;
            if ((k + 1) % 3 == 0) {
                out << '\n';
            }
        }
        if (row.ncoef % 3 != 0) {
            out << '\n';
        }
    }
    return out.str();
}

std::vector<PolycoRow> parse_polyco_text(std::string_view text) {
    std::vector<std::string> lines;
    {
        std::istringstream stream{std::string(text)};
        std::string line;
        while (std::getline(stream, line)) {
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            lines.push_back(line);
        }
    }

    // Detect tempo2's "TEMPO2: POLYCO TEMPO1 emulation" layout (one field
    // per line, coefficients one per line).
    auto trim = [](const std::string& value) {
        const std::size_t first = value.find_first_not_of(" \t");
        if (first == std::string::npos) return std::string();
        const std::size_t last = value.find_last_not_of(" \t");
        return value.substr(first, last - first + 1);
    };
    auto parse_double = [&](const std::string& value, const char* context) {
        try {
            return std::stod(trim(value));
        } catch (const std::exception&) {
            PHASAR_THROW(InvalidArgument, "polyco: cannot parse '{}' in {}", value, context);
        }
    };

    std::vector<PolycoRow> rows;
    std::size_t index = 0;
    while (index < lines.size()) {
        if (trim(lines[index]).empty()) {
            ++index;
            continue;
        }
        if (trim(lines[index]) == "TEMPO2: POLYCO TEMPO1 emulation") {
            ++index;
            while (index + 13 < lines.size()) {
                if (trim(lines[index]).empty()) {
                    ++index;
                    continue;
                }
                PolycoRow row;
                row.psr_name = trim(lines[index]);
                row.date_pro = trim(lines[index + 1]);
                row.utc = parse_double(lines[index + 2], "utc");
                row.ref_mjd = parse_double(lines[index + 3], "ref_mjd");
                row.dm = parse_double(lines[index + 4], "dm");
                row.doppler = parse_double(lines[index + 5], "doppler");
                row.lgfiterr = parse_double(lines[index + 6], "rms");
                row.ref_phs = parse_double(lines[index + 7], "ref_phs");
                row.ref_f0 = parse_double(lines[index + 8], "f0");
                row.nsite = trim(lines[index + 9]);
                row.nspan = static_cast<int16_t>(
                    std::stoi(trim(lines[index + 10])));
                row.ncoef = static_cast<int16_t>(
                    std::stoi(trim(lines[index + 11])));
                row.ref_freq = parse_double(lines[index + 12], "freq");
                row.npblk = 1;
                index += 14;  // skip bin phase line
                for (int k = 0; k < row.ncoef; ++k) {
                    if (index >= lines.size()) {
                        PHASAR_THROW(InvalidArgument,
                                     "polyco: truncated coefficients (expected {})",
                                     static_cast<int>(row.ncoef));
                    }
                    row.coeff[static_cast<std::size_t>(k)] =
                        parse_double(lines[index++], "coefficient");
                }
                rows.push_back(row);
            }
            break;
        }

        // Classic two-line header.
        const std::string& line1 = lines[index++];
        char name[32] = {0}, date[32] = {0};
        double utc = 0.0, ref_mjd = 0.0, dm = 0.0, doppler = 0.0, rms = 0.0;
        const int tokens1 =
            std::sscanf(line1.c_str(), "%31s %31s %lf %lf %lf %lf %lf", name, date, &utc,
                        &ref_mjd, &dm, &doppler, &rms);
        if (tokens1 < 4) {
            PHASAR_THROW(InvalidArgument, "polyco: malformed header line '{}'", line1);
        }
        while (index < lines.size() && trim(lines[index]).empty()) {
            ++index;
        }
        if (index >= lines.size()) {
            PHASAR_THROW(InvalidArgument, "polyco: missing second header line");
        }
        const std::string& line2 = lines[index++];
        double ref_phs = 0.0, f0 = 0.0, freq = 0.0;
        char site[32] = {0}, binary_phase[64] = {0};
        int nspan = 0, ncoef = 0;
        const int tokens2 = std::sscanf(line2.c_str(), "%lf %lf %31s %d %d %lf %63[^\n]", &ref_phs,
                                        &f0, site, &nspan, &ncoef, &freq, binary_phase);
        if (tokens2 < 6 || ncoef < 1 || ncoef > 15) {
            PHASAR_THROW(InvalidArgument, "polyco: malformed second header line '{}'", line2);
        }
        PolycoRow row;
        row.psr_name = name;
        row.date_pro = date;
        row.utc = utc;
        row.ref_mjd = ref_mjd;
        row.dm = dm;
        row.doppler = doppler;
        row.lgfiterr = rms;
        row.ref_phs = ref_phs;
        row.ref_f0 = f0;
        row.nsite = site;
        row.nspan = static_cast<int16_t>(nspan);
        row.ncoef = static_cast<int16_t>(ncoef);
        row.ref_freq = freq;
        row.npblk = 1;
        int collected = 0;
        while (collected < ncoef && index < lines.size()) {
            std::istringstream values(lines[index++]);
            double value = 0.0;
            while (values >> value && collected < ncoef) {
                row.coeff[static_cast<std::size_t>(collected++)] = value;
            }
        }
        if (collected < ncoef) {
            PHASAR_THROW(InvalidArgument, "polyco: truncated coefficients (expected {})", ncoef);
        }
        rows.push_back(row);
    }
    if (rows.empty()) {
        PHASAR_THROW(InvalidArgument, "polyco: no blocks found in text");
    }
    return rows;
}

std::string generate_cheby_text(const TimingModel& model, const MJD& start_mjd, const MJD& end_mjd,
                                const PolycoOptions& options, double freq_lo_mhz,
                                double freq_hi_mhz) {
    if (options.ncoef < 2) {
        PHASAR_THROW(InvalidArgument, "generate_cheby_text: ncoef must be >= 2");
    }
    if (!(freq_hi_mhz > freq_lo_mhz)) {
        PHASAR_THROW(InvalidArgument, "generate_cheby_text: frequency range must be positive");
    }
    const double start_days = start_mjd.to_double_days();
    const double end_days = end_mjd.to_double_days();
    if (!(end_days > start_days)) {
        PHASAR_THROW(InvalidArgument, "generate_cheby_text: end epoch must follow start epoch");
    }

    const double block_days = options.nspan_minutes / (24.0 * 60.0);
    const double span_days = end_days - start_days;
    const int nblocks = std::max(1, static_cast<int>(std::ceil(span_days / block_days - 1e-9)));

    const double dispersion_constant =
        -model.par().f0_hz * model.par().dm / kDispersionConstant;

    std::ostringstream out;
    out.precision(17);
    out << "ChebyModelSet " << nblocks << " segments\n";

    for (int block = 0; block < nblocks; ++block) {
        const double block_start = start_days + block * block_days;
        const double block_end = std::min(block_start + block_days, end_days);
        if (!(block_end > block_start)) {
            continue;
        }
        const double mid_days = 0.5 * (block_start + block_end);
        const double half_days = 0.5 * (block_end - block_start);

        // Project the infinite-frequency observed phase onto the Chebyshev
        // basis at its nodes: exact for the fitted degree and perfectly
        // conditioned. (The dispersion term is carried separately by
        // DISPERSION_CONSTANT.)
        const int ncoef = options.ncoef;
        constexpr int kNodes = 256;
        std::vector<double> cheb(static_cast<std::size_t>(ncoef), 0.0);
        for (int k = 0; k < ncoef; ++k) {
            double sum = 0.0;
            for (int j = 0; j < kNodes; ++j) {
                const double theta = kPi * (j + 0.5) / static_cast<double>(kNodes);
                const double x = std::cos(theta);
                const MJD epoch = MJD::from_double_days(mid_days + x * half_days);
                const double phase = model.observed_phase_turns(epoch);
                sum += phase * std::cos(k * theta);
            }
            cheb[static_cast<std::size_t>(k)] =
                (k == 0 ? sum : 2.0 * sum) / static_cast<double>(kNodes);
        }

        out << "ChebyModel BEGIN\n";
        out << "PSRNAME " << model.par().name << "\n";
        out << "SITENAME " << model.site().name << "\n";
        out << "TIME_RANGE " << block_start << " " << block_end << "\n";
        out << "FREQ_RANGE " << freq_lo_mhz << " " << freq_hi_mhz << "\n";
        out << "DISPERSION_CONSTANT " << dispersion_constant << "\n";
        out << "NCOEFF_TIME " << ncoef << "\n";
        out << "NCOEFF_FREQ 1\n";
        for (int k = 0; k < ncoef; ++k) {
            out << "COEFFS " << cheb[static_cast<std::size_t>(k)] << "\n";
        }
        out << "ChebyModel END\n";
    }
    return out.str();
}

} // namespace phasar::timing
