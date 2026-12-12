// Timing-model evaluation and TEMPO1 polyco generation.
//
// The model follows the standard pulsar timing decomposition:
//
//   t_psr = t_UTC + (TAI-UTC) + 32.184 s        -> TT
//         + (TDB-TT)(t)                        -> TDB coordinate time
//         + (r_obs . n) / c                    -> Roemer (barycentric)
//         - Delta_binary(t_psr)                -> Keplerian orbit
//
// where r_obs is the observatory's barycentric position (Earth from the
// SPK ephemeris plus the site vector rotated from ITRF to ICRS) and n is
// the unit vector toward the pulsar. The observed pulse phase is then the
// Taylor expansion of the spin model about PEPOCH.

#include "phasar/timing/predict.hpp"

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"
#include "phasar/timing/tdb_series.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace phasar::timing {

namespace {

constexpr double kPi = 3.14159265358979323846264338328;
constexpr double kTwoPi = 2.0 * kPi;
constexpr double kDegToRad = kPi / 180.0;
constexpr double kArcsecToRad = kDegToRad / 3600.0;
constexpr double kSpeedOfLightKmPerSec = 299792.458;
/// J2000.0 TDB Julian date (ET epoch).
constexpr double kJ2000Jd = 2451545.0;
constexpr double kSecondsPerDay = 86400.0;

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

/// Rotation from the terrestrial frame (ITRF) into the ICRS: Earth
/// rotation (GAST), then nutation and precession (IAU 1976/1980,
/// truncating nutation to its five largest terms, which is ample for a
/// site vector: 0.1 arcsec of rotation is about 3 m at the Earth's
/// surface).
Mat3 itrf_to_icrs(double jd_utc) {
    const double t = (jd_utc - 2451545.0) / 36525.0; // Julian centuries
    // Mean sidereal time at Greenwich (IAU 1982), in degrees.
    const double gmst_deg = 280.46061837 + 360.98564736629 * (jd_utc - 2451545.0) +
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

} // namespace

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
        if (lowered == entry.name) {
            return ObservatorySite{entry.code, entry.x_km, entry.y_km, entry.z_km};
        }
    }
    return ObservatorySite{};
}

TimingModel::TimingModel(ParFile par, ObservatorySite site, const JplEphemeris& ephemeris)
    : par_(std::move(par)), site_(std::move(site)), ephemeris_(&ephemeris) {
    if (!site_.valid()) {
        PHASAR_THROW(InvalidArgument, "TimingModel: unknown observatory '{}' (no coordinates)",
                     site_.name);
    }
    const double cos_dec = std::cos(par_.dec_rad);
    direction_ = {cos_dec * std::cos(par_.ra_rad), cos_dec * std::sin(par_.ra_rad),
                  std::sin(par_.dec_rad)};
}

double TimingModel::binary_delay_seconds(double dt_days) const {
    if (par_.binary == ParFile::Binary::None) {
        return 0.0;
    }
    const double phase = kTwoPi * dt_days / par_.pb_days;
    if (par_.binary == ParFile::Binary::ELL1) {
        // Low-eccentricity limit: A1 [sin(w) cos(phi) + cos(w) sin(phi)]
        // with tan(w) = eps1/eps2.
        const double omega = std::atan2(par_.eps1, par_.eps2);
        return par_.a1_lt_s *
               (std::sin(omega) * std::cos(phase) + std::cos(omega) * std::sin(phase));
    }
    // BT: solve Kepler's equation, then project the orbit on the line of
    // sight (Blandford & Teukolsky 1976).
    double eccentric_anomaly = phase;
    for (int iteration = 0; iteration < 20; ++iteration) {
        const double f =
            eccentric_anomaly - par_.eccentricity * std::sin(eccentric_anomaly) - phase;
        const double f_prime = 1.0 - par_.eccentricity * std::cos(eccentric_anomaly);
        const double step = f / f_prime;
        eccentric_anomaly -= step;
        if (std::fabs(step) < 1e-14) {
            break;
        }
    }
    const double sin_e = std::sin(eccentric_anomaly);
    const double cos_e = std::cos(eccentric_anomaly);
    return par_.a1_lt_s *
           (std::sin(par_.om_rad) * (cos_e - par_.eccentricity) +
            std::cos(par_.om_rad) * std::sqrt(1.0 - par_.eccentricity * par_.eccentricity) * sin_e);
}

namespace {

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

} // namespace

double TimingModel::barycentric_tdb_jd(const MJD& utc) const {
    // See barycentric_tdb_split for the precision-preserving computation;
    // this convenience accessor returns a plain JD (47 us resolution).
    const auto tdb = barycentric_tdb_split(utc);
    return static_cast<double>(tdb.first) + tdb.second + 2400000.5;
}

std::pair<int64_t, double> TimingModel::barycentric_tdb_split(const MJD& utc) const {
    SplitMjd time = split_mjd(utc);

    // UTC -> TT -> TDB: leap seconds + 32.184 s, then the Fairhead series
    // (clock offsets at the millisecond level do not need the split).
    const int mjd_day = static_cast<int>(time.day);
    const double utc_jd = static_cast<double>(time.day) + time.frac + 2400000.5;
    const double tt_jd = utc_jd + (tai_minus_utc_seconds(mjd_day) + 32.184) / kSecondsPerDay;

    const double u_km = std::hypot(site_.x_km, site_.y_km);
    const double v_km = site_.z_km;
    const double east_longitude = std::atan2(site_.y_km, site_.x_km);
    const double tdb_minus_tt = tdb_minus_tt_seconds(tt_jd, time.frac, east_longitude, u_km, v_km);

    add_seconds(time, tai_minus_utc_seconds(mjd_day) + 32.184 + tdb_minus_tt);

    // The ephemeris and the Roemer delay need the absolute TDB epoch as a
    // Julian date; compute ET from the split to keep sub-microsecond
    // resolution (JD day is exact, fraction stays small).
    auto ephemeris_state = [&](JplBody body) {
        const double jd_day = static_cast<double>(time.day) + 2400000.0;
        const double jd_frac = time.frac + 0.5;
        const double et = (jd_day - kJ2000Jd) * kSecondsPerDay + jd_frac * kSecondsPerDay;
        return ephemeris_->position_of(body, et / kSecondsPerDay + kJ2000Jd);
    };
    const auto earth = ephemeris_state(JplBody::Earth);
    const Mat3 rotation = itrf_to_icrs(static_cast<double>(time.day) + time.frac + 2400000.5);
    const std::array<double, 3> site_local{site_.x_km, site_.y_km, site_.z_km};
    const std::array<double, 3> site_eci = multiply(rotation, site_local);
    const std::array<double, 3> observatory{earth[0] + site_eci[0], earth[1] + site_eci[1],
                                            earth[2] + site_eci[2]};
    const double roemer_sec = (observatory[0] * direction_[0] + observatory[1] * direction_[1] +
                               observatory[2] * direction_[2]) /
                              kSpeedOfLightKmPerSec;

    add_seconds(time, roemer_sec);
    if (par_.binary != ParFile::Binary::None) {
        const SplitMjd binary_epoch = par_.binary == ParFile::Binary::BT
                                          ? split_mjd(MJD::from_double_days(par_.t0_mjd))
                                          : split_mjd(MJD::from_double_days(par_.tasc_mjd));
        const double dt_days =
            static_cast<double>(time.day - binary_epoch.day) + (time.frac - binary_epoch.frac);
        add_seconds(time, -binary_delay_seconds(dt_days));
    }
    return {time.day, time.frac};
}

double TimingModel::observed_phase_turns(const MJD& utc) const {
    const auto tdb = barycentric_tdb_split(utc);
    const double pepoch_day = static_cast<double>(std::floor(par_.pepoch_mjd));
    const double pepoch_frac = par_.pepoch_mjd - pepoch_day;
    // Seconds since PEPOCH, computed from the split so the large integer
    // day count is cancelled exactly.
    const double seconds = (static_cast<double>(tdb.first) - pepoch_day) * kSecondsPerDay +
                           (tdb.second - pepoch_frac) * kSecondsPerDay;
    return par_.f0_hz * seconds + 0.5 * par_.f1 * seconds * seconds +
           (1.0 / 6.0) * par_.f2 * seconds * seconds * seconds +
           (1.0 / 24.0) * par_.f3 * seconds * seconds * seconds * seconds;
}

double TimingModel::observed_frequency_hz(const MJD& utc) const {
    constexpr double kDeltaSeconds = 0.5;
    auto shifted = [&](double offset_seconds) {
        return observed_phase_turns(utc.add_seconds(offset_seconds));
    };
    return (shifted(kDeltaSeconds) - shifted(-kDeltaSeconds)) / (2.0 * kDeltaSeconds);
}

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
        const double phase_mid = model.observed_phase_turns(mid);
        const double n0 = std::floor(phase_mid);
        const double ref_frac = phase_mid - n0;
        const double f0_ref = model.observed_frequency_hz(mid);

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
                (model.observed_phase_turns(epoch) - n0) - (ref_frac + f0_ref * 60.0 * tm);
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
        row.date_pro = "phasar";
        row.polyver = "tempo1";
        row.nspan = static_cast<int16_t>(options.nspan_minutes);
        row.ncoef = static_cast<int16_t>(ncoef);
        row.npblk = 1;
        row.nsite = model.site().name;
        row.ref_freq = options.ref_freq_mhz;
        row.pred_phs = 0.0;
        row.ref_mjd = mid_days;
        row.ref_phs = ref_frac;
        row.ref_f0 = f0_ref;
        row.lgfiterr = 0.0;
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

        // Project the absolute observed phase onto the Chebyshev basis at
        // its nodes: exact for the fitted degree and perfectly conditioned.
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
        out << "DISPERSION_CONSTANT 0.0\n";
        out << "NCOEFF_TIME " << ncoef << "\n";
        out << "NCOEFF_FREQ 1\n";
        for (int k = 0; k < ncoef; ++k) {
            out << "COEFFS " << cheb[static_cast<std::size_t>(k)] << "\n";
        }
        out << "ChebyModel END\n";
    }
    return out.str();
}

std::string format_polyco_text(const std::vector<PolycoRow>& rows) {
    std::ostringstream out;
    for (const PolycoRow& row : rows) {
        char line[128];
        std::snprintf(line, sizeof(line), "%-10.10s %-9.9s %11.2f %20.11f %21.6f %6.3f %7.3f\n",
                      row.nsite.c_str(), row.date_pro.c_str(), 0.0, row.ref_mjd, row.ref_freq, 0.0,
                      row.lgfiterr);
        out << line;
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

} // namespace phasar::timing
