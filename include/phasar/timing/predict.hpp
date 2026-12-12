#pragma once

#include "phasar/core/mjd.hpp"
#include "phasar/core/predictor.hpp"
#include "phasar/timing/jpl_ephemeris.hpp"
#include "phasar/timing/par.hpp"

#include <array>
#include <cstdint>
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

/// A timing model built from a .par file, an observatory and the JPL
/// ephemeris. Evaluates the observed (topocentric) pulse phase in turns,
/// including:
///   - UTC -> TT (leap seconds) -> TDB (Fairhead-Bretagnon series);
///   - the Roemer delay from the observatory's barycentric position
///     (Earth from SPK, site rotated ITRF -> ICRS with precession,
///     nutation and Earth rotation);
///   - the Einstein delay via TDB-TT (geocentric + topocentric terms);
///   - the Keplerian binary delay (BT or ELL1).
/// Shapiro delay is not included (typically < 100 us and a smooth
/// function of epoch; predictors are self-consistent with this choice).
class TimingModel {
  public:
    TimingModel(ParFile par, ObservatorySite site, const JplEphemeris& ephemeris);

    /// Observed pulse phase (absolute turns) at a UTC epoch.
    double observed_phase_turns(const MJD& utc) const;

    /// Observed spin frequency (Hz) at a UTC epoch (central difference).
    double observed_frequency_hz(const MJD& utc) const;

    /// Barycentric (SSB) arrival time of the pulse observed at `utc`,
    /// expressed as a TDB Julian date (47 us resolution; the split form is
    /// used internally for phase evaluation).
    double barycentric_tdb_jd(const MJD& utc) const;

    /// Barycentric TDB arrival as {integer MJD day, fractional day}; this
    /// preserves sub-microsecond precision for phase computations.
    std::pair<int64_t, double> barycentric_tdb_split(const MJD& utc) const;

    const ParFile& par() const { return par_; }
    const ObservatorySite& site() const { return site_; }

  private:
    double binary_delay_seconds(double days_since_reference) const;

    ParFile par_;
    ObservatorySite site_;
    const JplEphemeris* ephemeris_ = nullptr;
    std::array<double, 3> direction_{}; // unit vector toward the pulsar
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
/// its centre.
std::vector<PolycoRow> generate_polyco(const TimingModel& model, const MJD& start_mjd,
                                       const MJD& end_mjd, const PolycoOptions& options = {});

/// Render TEMPO1 polyco rows in the classic "polyco.dat" text format
/// (the format read by tempo1 / psrchive's polyco parser).
std::string format_polyco_text(const std::vector<PolycoRow>& rows);

/// Generate a tempo2-style T2PREDICT "ChebyModelSet" text covering
/// [start_mjd, end_mjd] with one segment per polyco block.
///
/// The Chebyshev surface is fitted directly to the observed (topocentric)
/// phase as a function of UTC MJD, with a single frequency coefficient
/// (the model is frequency independent apart from the dispersion term,
/// which is set to zero). FREQ_RANGE is emitted purely so that frequency
/// lookups remain covered; pass the observing band edges. This format is
/// self-consistent with phasar's other predictors (phase versus UTC
/// epochs), whereas tempo2's own T2PREDICT files describe barycentric TDB
/// phase; do not mix the two conventions.
std::string generate_cheby_text(const TimingModel& model, const MJD& start_mjd, const MJD& end_mjd,
                                const PolycoOptions& options, double freq_lo_mhz,
                                double freq_hi_mhz);

} // namespace phasar::timing
