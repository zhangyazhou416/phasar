#pragma once

#include "phasar/core/archive.hpp"
#include "phasar/core/mjd.hpp"
#include "phasar/core/predictor.hpp"
#include "phasar/timing/jpl_ephemeris.hpp"
#include "phasar/timing/par.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace phasar::timing {

/// Observatory position in the terrestrial reference frame, kilometres.
struct ObservatorySite {
    std::string name; ///< short code/name written to the polyco header
    double x_km = 0.0;
    double y_km = 0.0;
    double z_km = 0.0;

    bool valid() const { return x_km != 0.0 || y_km != 0.0 || z_km != 0.0; }
};

/// Look up a built-in observatory by name/code (Nanshan, Parkes, GBT,
/// FAST, and a few aliases). Returns an invalid site when unknown.
ObservatorySite site_by_name(std::string_view name);

/// Resolve the observatory for an archive: the ANT_X/ANT_Y/ANT_Z PRIMARY
/// keywords (PSRFITS stores them in metres) take precedence over the
/// built-in table keyed by the archive's TELESCOP value.
ObservatorySite site_for_archive(const Archive& archive);

/// Tabulated observatory clock correction: pairs (MJD, seconds) read from a
/// two-column ASCII file (data lines "MJD CORRECTION"; '#' lines ignored).
/// The correction is ADDED to a raw observatory timestamp to obtain UTC,
/// linearly interpolated and clamped to the end values outside the table.
/// Several tables can be chained (tempo2 style, e.g. observatory -> GPS ->
/// UTC): each table is interpolated on its own and the corrections are summed.
class ClockTable {
  public:
    static ClockTable from_file(const std::filesystem::path& path);
    static ClockTable from_files(const std::vector<std::filesystem::path>& paths);

    double correction_seconds(double mjd) const;
    bool   empty() const noexcept { return components_.empty(); }

  private:
    using Points = std::vector<std::pair<double, double>>;
    std::vector<Points> components_;
};

/// Optional refinements of the timing model.
struct TimingModelOptions {
    double dut1_seconds = 0.0;          ///< UT1 - UTC (used by sidereal time)
    const ClockTable* clock = nullptr;  ///< Raw observatory clock -> UTC
    bool include_shapiro = true;        ///< Solar-system Shapiro delay
    bool include_solar_wind = true;     ///< Spherical solar wind delay (NE_SW)
    bool apply_proper_motion = true;    ///< PMRA/PMDEC about POSEPOCH
    bool apply_parallax = true;         ///< PX annual timing parallax
};

/// A timing model built from a .par file, an observatory and the JPL
/// ephemeris. Evaluates the observed (topocentric) pulse phase in turns,
/// including:
///   - optional observatory clock correction, UTC -> TT (leap seconds) ->
///     TDB (Fairhead-Bretagnon series with the topocentric term);
///   - the Roemer delay from the observatory's barycentric position
///     (Earth from SPK, site rotated ITRF -> ICRS with precession,
///     nutation and Greenwich sidereal time driven by UT1 = UTC + DUT1),
///     with proper motion (PMRA/PMDEC around POSEPOCH) and annual timing
///     parallax (PX) in the pulsar direction;
///   - the solar-system Shapiro delay (Sun position from the SPK);
///   - the dispersion delay at the requested observing frequency when one
///     is supplied (tempo2's DM convention, 1/(2.41e-4) s MHz^2 pc^-1 cm^3)
///     plus the spherical solar-wind delay (NE_SW, cm^-3 at 1 AU);
///   - glitch phase terms (GLEP_n / GLPH_n / GLF0_n / GLF1_n / GLF2_n and
///     the GLF0D/GLTD exponential family);
///   - the binary delay: BT, ELL1/ELL1H (Laplace parameters, harmonic
///     Shapiro delay), Damour-Deruelle DD (OMDOT, PBDOT, GAMMA, A1DOT,
///     EDOT, DR/DTHETA, M2/SINI Shapiro delay), DDGR (DD with GR
///     post-Keplerian parameters from MTOT/M2), T2 (tempo2's general model
///     with post-Keplerian terms and binary phase jumps), and MSS
///     (main-sequence companion model with quadratic orbital derivatives
///     and orbital parallax).
class TimingModel {
  public:
    TimingModel(ParFile par, ObservatorySite site, const JplEphemeris& ephemeris,
                TimingModelOptions options = {});

    /// Observed pulse phase (absolute turns) at a UTC epoch. When
    /// freq_mhz > 0 the cold-plasma dispersion delay at that frequency is
    /// included; freq_mhz <= 0 means the infinite-frequency (geometric)
    /// phase.
    double observed_phase_turns(const MJD& utc, double freq_mhz = 0.0) const;

    /// Observed spin frequency (Hz) at a UTC epoch (central difference).
    double observed_frequency_hz(const MJD& utc, double freq_mhz = 0.0) const;

    /// Barycentric (SSB) spin frequency from F0/F1/F2/F3 at this epoch, Hz.
    double barycentric_frequency_hz(const MJD& utc) const;

    /// Cold-plasma delay at freq_mhz for the archive DM, seconds.
    double dispersion_delay_seconds(double freq_mhz) const;

    /// Coefficient K of the frequency-dependent phase term K / f_MHz^2
    /// (turns * MHz^2) produced by the dispersion delay at infinite
    /// frequency spin rate; used by the T2PREDICT ChebyModelSet writer.
    double dispersion_phase_constant() const;

    /// Barycentric (SSB) arrival time of the pulse observed at `utc`,
    /// expressed as a TDB Julian date (47 us resolution; the split form is
    /// used internally for phase evaluation).
    double barycentric_tdb_jd(const MJD& utc) const;

    /// Barycentric TDB arrival as {integer MJD day, fractional day}; this
    /// preserves sub-microsecond precision for phase computations.
    std::pair<int64_t, double> barycentric_tdb_split(const MJD& utc) const;

    const ParFile& par() const { return par_; }
    const ObservatorySite& site() const { return site_; }
    const TimingModelOptions& options() const { return options_; }

  private:
    double binary_delay_seconds(double days_since_reference, double tdb_mjd) const;

    /// Unit vector toward the pulsar at TDB MJD, including proper motion.
    std::array<double, 3> direction_at(double tdb_mjd) const;

    /// Full delay chain. Returns the barycentric TDB arrival time split into
    /// {integer MJD day, fractional day}.
    std::pair<int64_t, double> arrival_tdb_split(const MJD& utc, bool subtract_binary,
                                                 bool subtract_dispersion,
                                                 double freq_mhz) const;

    ParFile             par_;
    ObservatorySite     site_;
    const JplEphemeris* ephemeris_ = nullptr;
    TimingModelOptions  options_;
    double              posepoch_mjd_ = 0.0;
    std::array<double, 3> direction0_{};           // unit vector at POSEPOCH
    std::array<double, 3> direction_velocity_{};   // rad per Julian century
};

struct PolycoOptions {
    /// Coefficients per polyco block (TEMPO1 default 15).
    int ncoef = 15;
    /// Validity span of each block, minutes.
    int nspan_minutes = 120;
    /// Reference frequency written to the header, MHz.
    double ref_freq_mhz = 1400.0;
};

/// Generate TEMPO1 polyco rows covering [start_mjd, end_mjd] (UTC) for one
/// site. The span is split into blocks of PolycoOptions::nspan_minutes;
/// each block is fit with a degree (ncoef-1) polynomial in minutes about
/// its centre. The phase includes the dispersion delay at ref_freq_mhz.
std::vector<PolycoRow> generate_polyco(const TimingModel& model, const MJD& start_mjd,
                                       const MJD& end_mjd, const PolycoOptions& options = {});

/// Render TEMPO1 polyco rows in the classic "polyco.dat" text format
/// (the format read by tempo1 / psrchive's polyco parser).
std::string format_polyco_text(const std::vector<PolycoRow>& rows);

/// Parse a TEMPO1 polyco.dat text document: either the classic
/// two-header-lines format or tempo2's "TEMPO2: POLYCO TEMPO1 emulation"
/// one-value-per-line variant. Returns one row per block.
std::vector<PolycoRow> parse_polyco_text(std::string_view text);

/// Generate a tempo2-style T2PREDICT "ChebyModelSet" text covering
/// [start_mjd, end_mjd] with one segment per polyco block.
///
/// The surface is fitted to the infinite-frequency observed phase as a
/// function of topocentric UTC MJD (the same independent variable tempo2
/// uses: its predictor grid is built from the observatory time `sat`), with
/// a single frequency coefficient. The dispersion delay is represented by
/// the explicit DISPERSION_CONSTANT = K (turns * MHz^2) so that evaluation
/// at frequency f gives phase(t) + K/f^2; FREQ_RANGE is the observing band.
std::string generate_cheby_text(const TimingModel& model, const MJD& start_mjd, const MJD& end_mjd,
                                const PolycoOptions& options, double freq_lo_mhz,
                                double freq_hi_mhz);

} // namespace phasar::timing
