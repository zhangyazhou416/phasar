#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace phasar::timing {

/// One pulsar glitch (tempo/tempo2 GLEP_n, GLPH_n, GLF0_n, ... parameter
/// family). All parameters use the tempo conventions: GLPH in turns, GLF0 in
/// Hz, GLF1 in Hz/s, exponential amplitudes in Hz and decay times in days.
struct Glitch {
    double epoch_mjd = 0.0;      ///< GLEP_n: glitch epoch (MJD)
    double phase_turns = 0.0;    ///< GLPH_n: instantaneous phase jump
    double f0_hz = 0.0;          ///< GLF0_n: permanent frequency step
    double f1_hz_per_s = 0.0;    ///< GLF1_n: step in spin-down rate
    double f2_hz_per_s2 = 0.0;   ///< GLF2_n: second frequency derivative step
    double f0d_hz = 0.0;         ///< GLF0D_n: decaying frequency step amplitude
    double td_days = 0.0;        ///< GLTD_n: decay timescale for GLF0D_n
    double f0d2_hz = 0.0;        ///< GLF0D2_n: second decaying component
    double td2_days = 0.0;       ///< GLTD2_n
    double f0d3_hz = 0.0;        ///< GLF0D3_n: third decaying component
    double td3_days = 0.0;       ///< GLTD3_n
};

/// The subset of a tempo-style .par ephemeris needed to generate a phase
/// predictor: astrometry, spin parameters, glitches, solar wind and
/// (optionally) a binary model.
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

    /// Binary model. BT/ELL1 are the classic Keplerian models; DD is the
    /// Damour & Deruelle relativistic model; ELL1H is the low-eccentricity
    /// model with harmonic Shapiro delay (Freire & Wex 2010).
    enum class Binary { None, BT, ELL1, DD, ELL1H };
    Binary binary = Binary::None;
    double a1_lt_s = 0.0; ///< projected semi-major axis, light-seconds
    double pb_days = 0.0; ///< orbital period, days
    double eccentricity = 0.0;
    double om_rad = 0.0;   ///< longitude of periastron, radians (BT/DD)
    double t0_mjd = 0.0;   ///< epoch of periastron (BT/DD)
    double tasc_mjd = 0.0; ///< epoch of ascending node (ELL1/ELL1H)
    double eps1 = 0.0;     ///< ELL1/ELL1H e*sin(omega)
    double eps2 = 0.0;     ///< ELL1/ELL1H e*cos(omega)
    double eps1dot_per_s = 0.0; ///< EPS1DOT, s^-1
    double eps2dot_per_s = 0.0; ///< EPS2DOT, s^-1

    /// ELL1H harmonic Shapiro delay parameters (Freire & Wex 2010).
    bool has_h3 = false;
    double h3 = 0.0;
    bool has_h4 = false;
    double h4 = 0.0;
    bool has_stig = false;
    double stig = 0.0;
    int nharm = 4;
    bool has_nharm = false;

    /// Post-Keplerian and secular binary parameters, honoured by the DD
    /// model (and harmless when present for other models).
    double omdot_deg_per_yr = 0.0; ///< OMDOT, deg/yr
    double pbdot = 0.0;            ///< PBDOT, dimensionless
    double gamma_s = 0.0;          ///< GAMMA, seconds (Einstein delay)
    double m2_solar = 0.0;         ///< M2, companion mass in solar masses
    double sini = 0.0;             ///< SINI = sin(i)
    double a1dot = 0.0;            ///< A1DOT, dimensionless (dA1/dt * 1)
    double edot_per_s = 0.0;       ///< EDOT, s^-1 (dE/dt)

    /// Solar wind electron density at 1 AU, cm^-3 (tempo2's NE_SW; its
    /// default when absent is 4 cm^-3).
    double ne_sw_cm3 = 4.0;
    /// SWM solar wind model selector (0 = simple spherical model).
    int swm = 0;

    /// Glitches sorted by epoch (entries without a positive GLEP ignored).
    std::vector<Glitch> glitches;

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
