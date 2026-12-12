#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "phasar/core/extension.hpp"
#include "phasar/core/mjd.hpp"

namespace phasar {

/// One TEMPO1 polynomial coefficient block (maps 1:1 to PSRFITS POLYCO rows).
struct PolycoRow {
    std::string            date_pro;
    std::string            polyver;
    int16_t                nspan    = 0;     // Span in minutes
    int16_t                ncoef    = 0;     // Number of valid coefficients (<= 15)
    int16_t                npblk    = 0;     // Number of blocks in set
    std::string            nsite;            // Observatory code
    double                 ref_freq = 0.0;   // MHz
    double                 pred_phs = 0.0;
    double                 ref_mjd  = 0.0;
    double                 ref_phs  = 0.0;
    double                 ref_f0   = 0.0;   // Hz
    double                 lgfiterr = 0.0;
    std::array<double, 15> coeff{};
};

/// Typed Archive extension holding TEMPO1 POLYCO table blocks.
class PolycoExtension final : public Extension {
public:
    std::string_view name() const noexcept override { return "POLYCO"; }
    std::unique_ptr<Extension> clone() const override {
        return std::make_unique<PolycoExtension>(*this);
    }

    std::vector<PolycoRow> rows;
};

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
