#pragma once

#include "phasar/core/mjd.hpp"
#include "phasar/core/predictor.hpp"

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace phasar {

/// One tempo2 ChebyModelSet segment: a 2D Chebyshev surface over
/// (time, observing frequency) plus an explicit dispersion term.
struct ChebyshevSegment {
    std::string pulsar_name;
    std::string site_name;

    double mjd_start = 0.0; // Segment validity window [mjd_start, mjd_end)
    double mjd_end = 0.0;
    double freq_start_mhz = 0.0; // Frequency span covered by the fit (linear MHz)
    double freq_end_mhz = 0.0;

    /// Dispersive phase constant (turns * MHz^2): the cold-plasma phase delay
    /// K / freq_mhz^2 is added to the Chebyshev surface during evaluation.
    double dispersion_constant = 0.0;

    std::size_t ncoeff_time = 0; // Number of Chebyshev coefficients along time
    std::size_t ncoeff_freq = 0; // Number of Chebyshev coefficients along frequency

    /// Flat coefficient matrix, laid out as coeffs[ifreq * ncoeff_time + itime].
    std::vector<double> coeffs;
};

/// Tempo2 Chebyshev phase predictor ("ChebyModelSet" T2PREDICT text format).
///
/// Phase model (per segment), following the tempo2 cheby2d definition:
///
///   u_time  = -1 + 2 * (mjd      - mjd_start)      / (mjd_end   - mjd_start)
///   u_freq  = -1 + 2 * (freq_mhz - freq_start_mhz) / (freq_end  - freq_start_mhz)
///
///   phi(mjd, freq_mhz) = sum_{i,j} coeff[i,j] * T_i(u_time) * T_j(u_freq)
///                        + dispersion_constant / freq_mhz^2      [turns]
///
/// where T_i is the Chebyshev polynomial of the first kind. The spin
/// frequency is obtained analytically by differentiating the surface with
/// respect to time (the dispersion term is time independent and contributes
/// nothing):
///
///   dphi/dmjd = (2 / (mjd_end - mjd_start))
///             * sum_{i,j} coeff[i,j] * T_i'(u_time) * T_j(u_freq)
///   f(t)      = (dphi/dmjd) / 86400                  [Hz]
///
/// using the standard derivative recurrence T'_{k+1} = 2*u*T'_k + 2*T_k - T'_{k-1}.
class Chebyshev2DPredictor final : public PhasePredictor {
  public:
    /// Parse a tempo2 "ChebyModelSet ... ChebyModel BEGIN ... END" text block,
    /// e.g. the raw T2PREDICT table contents stored in ObsMetadata::predictor_raw.
    static Chebyshev2DPredictor from_text(std::string_view t2predict_text);

    explicit Chebyshev2DPredictor(std::vector<ChebyshevSegment> segments);

    /// Segment covering the epoch; when no window contains it, the nearest
    /// segment by distance of the epoch to the window centre.
    const ChebyshevSegment& select_segment(double mjd_day) const;

    /// True when some segment's time window contains the epoch AND that
    /// segment's frequency range contains freq_mhz. Outside the window the
    /// Chebyshev surface extrapolates and diverges.
    bool covers(const MJD& epoch, double freq_mhz) const override;

    Phase phase(const MJD& epoch, double freq_mhz) const override;
    double spin_freq_hz(const MJD& epoch, double freq_mhz) const override;

    const std::vector<ChebyshevSegment>& segments() const noexcept { return segments_; }

  private:
    std::vector<ChebyshevSegment> segments_;
};

} // namespace phasar
