#pragma once

#include <cmath>
#include <cstdint>

#include "phasar/core/mjd.hpp"

namespace phasar {

/// Rotational pulse phase split into integer turns + fractional turn in [0, 1).
struct Phase {
    int64_t turns = 0;
    double  frac  = 0.0;

    void normalize() noexcept {
        double whole = std::floor(frac);
        turns += static_cast<int64_t>(whole);
        frac -= whole;
        if (frac >= 1.0) {
            frac -= 1.0;
            ++turns;
        } else if (frac < 0.0) {
            frac = 0.0;
        }
    }

    double diff_turns(const Phase& other) const noexcept {
        return static_cast<double>(turns - other.turns) + (frac - other.frac);
    }
};

/// Abstract phase predictor interface (Polyco, Tempo2 Chebyshev2D, or external plugins).
class PhasePredictor {
public:
    virtual ~PhasePredictor() = default;

    /// Predicted pulse phase at given topocentric epoch and observing frequency (MHz).
    virtual Phase phase(const MJD& epoch, double freq_mhz) const = 0;

    /// Predicted topocentric spin frequency (Hz) at given epoch and observing frequency (MHz).
    virtual double spin_freq_hz(const MJD& epoch, double freq_mhz) const = 0;
};

} // namespace phasar
