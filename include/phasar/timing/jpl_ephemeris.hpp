#pragma once

#include <array>
#include <filesystem>
#include <fstream>
#include <memory>
#include <vector>

namespace phasar::timing {

/// Bodies exposed by the SPK reader, named after the NAIF/SPICE identifiers
/// (0 = solar-system barycentre, 3 = Earth-Moon barycentre, 10 = Sun,
/// 301 = Moon, 399 = Earth). `Earth` and `Moon` are returned barycentric
/// (relative to the solar-system barycentre), reconstructed from the
/// SPK chains (Earth = EMB + (399->3), Moon = EMB + (301->3)).
enum class JplBody {
    Mercury = 1,
    Venus   = 2,
    Embary  = 3,
    Mars    = 4,
    Jupiter = 5,
    Saturn  = 6,
    Uranus  = 7,
    Neptune = 8,
    Pluto   = 9,
    Moon    = 10,
    Sun     = 11,
    Earth   = 12,
    Ssb     = 13,
};

/// Barycentric state vector in kilometres and kilometres per day.
struct JplState {
    std::array<double, 3> position_km{};
    std::array<double, 3> velocity_km_per_day{};
};

/// Reader for JPL SPK (DAF/SPK) planetary ephemerides, e.g. the public
/// de421.bsp distributed by ssd.jpl.nasa.gov, plus the Chebyshev segment
/// evaluator for SPK type 2 records.
///
/// Two segment layouts are handled transparently:
///   - the classic SPICE layout ([INIT, INTLEN, RSIZE, N] first, then the
///     [mid, radius] epoch table, then coefficients), and
///   - the "NIO2SPK" layout used by JPL's current de42x/de44x .bsp files,
///     where each record packs [mid, radius, x[nc], y[nc], z[nc]] and the
///     four-word header sits at the end of the segment.
/// The layout is detected from the values themselves; both were verified
/// against the official testpo.421 reference positions to ~1e-15 AU.
///
/// Times are TDB Julian days; internally the DAF ephemeris time argument
/// is ET (TDB seconds past J2000).
class JplEphemeris {
public:
    static std::unique_ptr<JplEphemeris> from_file(const std::filesystem::path& path);

    /// Barycentric position (km) of `body` at TDB Julian date tdb_jd.
    /// Throws when the date is outside the file's coverage or the body is
    /// not present.
    std::array<double, 3> position_of(JplBody body, double tdb_jd) const;

    /// Barycentric position and velocity (km, km/day).
    JplState state_of(JplBody body, double tdb_jd) const;

    /// Coverage of the file's first/last segment, as TDB Julian days.
    double start_jd() const { return start_jd_; }
    double end_jd() const { return end_jd_; }
    bool   covers(double tdb_jd) const {
        return tdb_jd >= start_jd_ && tdb_jd <= end_jd_;
    }

    /// Astronomical unit used by the ephemeris, in kilometres (IAU 2012).
    static constexpr double au_km() { return 149597870.700; }

private:
    JplEphemeris() = default;

    /// One DAF summary: a Chebyshev segment for (target, centre).
    struct Segment {
        int           target = 0;
        int           center = 0;
        int           type   = 0;
        double        start_et = 0.0;  // ET seconds past J2000
        double        end_et   = 0.0;
        std::streamoff start_word = 0;  // 1-based DAF word address
        std::streamoff end_word   = 0;
    };

    /// Evaluate one type-2 segment at ET, returning barycentric velocity
    /// too when the segment carries it (type 3 not used by DE421).
    JplState evaluate_segment(const Segment& segment, double et) const;

    /// Barycentric position of a NAIF body, following the summary chain
    /// (e.g. Earth = (399,3) + (3,0)).
    JplState state_relative_ssb(int naif_id, double et) const;

    const Segment* find_segment(int target, int center) const;

    std::vector<Segment> segments_;
    mutable std::ifstream file_;
    bool   swap_bytes_ = false;
    double start_jd_ = 0.0;
    double end_jd_ = 0.0;
};

} // namespace phasar::timing
