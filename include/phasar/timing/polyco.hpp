#pragma once

#include "phasar/core/mjd.hpp"
#include "phasar/core/predictor.hpp"

#include <memory>
#include <string_view>
#include <vector>

namespace phasar {

/// TEMPO1 polynomial phase predictor ("polyco").
///
/// A polyco row approximates the topocentric pulse phase (in turns) as a Taylor
/// series in minutes about a reference epoch:
///
///   phi(t) = ref_phase + f0 * 60 * tm + sum_{i=0}^{ncoef-1} c[i] * tm^i
///
/// where tm = (t - ref_mjd) * 1440 is the elapsed time in *minutes* and f0 is
/// the topocentric spin frequency (Hz) at the reference epoch; the f0*60 term
/// carries the gross spin (turns per minute) while the coefficients model the
/// residual drift. The corresponding spin frequency is
///
///   f(t) = f0 + sum_{i=1}^{ncoef-1} i * c[i] * tm^(i-1) / 60   [Hz]
///
/// TEMPO1 polyco are topocentric and referenced to a single observing
/// frequency, so the freq_mhz argument of the PhasePredictor interface is
/// deliberately ignored here; per-channel dispersive corrections are the job
/// of the ops::dedisperse operator, not of the phase model.
class PolycoPredictor final : public PhasePredictor {
  public:
    /// Wrap rows loaded from a PSRFITS POLYCO table (PolycoExtension::rows).
    explicit PolycoPredictor(std::vector<PolycoRow> rows);

    /// Select the row covering the given epoch: the row whose validity window
    /// [ref_mjd, ref_mjd + nspan_minutes/1440] contains it; when no window
    /// contains the epoch, the row with the nearest window centre is used.
    const PolycoRow& select_row(const MJD& epoch) const;

    /// True when the epoch falls inside a row's validity window
    /// [ref_mjd, ref_mjd + nspan minutes]. TEMPO1 polyco are topocentric
    /// and referenced to a single frequency, so freq_mhz is not checked.
    bool covers(const MJD& epoch, double freq_mhz) const override;

    Phase phase(const MJD& epoch, double freq_mhz) const override;
    double spin_freq_hz(const MJD& epoch, double freq_mhz) const override;

    /// Topocentric folding period (seconds) = 1 / spin_freq_hz.
    double folding_period_sec(const MJD& epoch, double freq_mhz) const;

    const std::vector<PolycoRow>& rows() const noexcept { return rows_; }

  private:
    std::vector<PolycoRow> rows_;
};

} // namespace phasar
