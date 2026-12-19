#pragma once

#include <string>
#include <string_view>

namespace phasar::timing {

/// The subset of a tempo-style .par ephemeris needed to generate a phase
/// predictor: astrometry, spin parameters and (optionally) a Keplerian
/// binary model.
struct ParFile {
    std::string name; ///< PSRJ/PSRB value (without the key)

    double ra_rad = 0.0;  ///< right ascension (ICRS), radians
    double dec_rad = 0.0; ///< declination (ICRS), radians

    double f0_hz = 0.0; ///< spin frequency at PEPOCH, Hz
    double f1 = 0.0;    ///< Hz/s
    double f2 = 0.0;    ///< Hz/s^2
    double f3 = 0.0;    ///< Hz/s^3
    double pepoch_mjd = 0.0;

    double dm = 0.0;
    std::string ephem; ///< EPHEM value (informational)
    std::string site;  ///< SITE value (observatory code, if present)

    /// Astrometry at POSEPOCH (defaults to PEPOCH when absent).
    double posepoch_mjd = 0.0;
    double pmra_mas_yr = 0.0;  ///< proper motion in RA, mas/yr (includes cos(dec))
    double pmdec_mas_yr = 0.0; ///< proper motion in Dec, mas/yr
    double px_mas = 0.0;       ///< parallax, mas

    /// Binary model: only the two Keplerian flavours used by most pulsars.
    enum class Binary { None, BT, ELL1 };
    Binary binary = Binary::None;
    double a1_lt_s = 0.0; ///< projected semi-major axis, light-seconds
    double pb_days = 0.0; ///< orbital period, days
    double eccentricity = 0.0;
    double om_rad = 0.0;   ///< longitude of periastron, radians (BT)
    double t0_mjd = 0.0;   ///< epoch of periastron (BT)
    double tasc_mjd = 0.0; ///< epoch of ascending node (ELL1)
    double eps1 = 0.0;     ///< ELL1 e*sin(omega)
    double eps2 = 0.0;     ///< ELL1 e*cos(omega)

    /// True when the mandatory astrometry/spin fields were present.
    bool valid() const { return f0_hz > 0.0 && pepoch_mjd > 0.0; }
};

/// Parse a tempo/tempo2 .par document. Keys are case-insensitive; the
/// second token is the value, with tempo's optional fit/error columns
/// ignored. Sexagesimal RAJ/DECJ and degree-valued RA/DEC are accepted.
/// Throws phasar::Error when a required field (F0, PEPOCH) is malformed,
/// but stays silent about absent optional fields.
ParFile parse_par(std::string_view text);

/// Convert a sexagesimal "hh:mm:ss.sss" or plain-degree string to radians.
double parse_ra_radians(std::string_view value);
/// Convert "sdd:mm:ss.ss" or plain degrees to radians.
double parse_dec_radians(std::string_view value);

} // namespace phasar::timing
