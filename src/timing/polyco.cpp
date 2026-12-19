#include "phasar/timing/polyco.hpp"

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"

#include <cmath>

namespace phasar {

namespace {

/// Convert a polyco reference MJD (stored as a plain double in the PSRFITS
/// POLYCO table) into our three-part high-precision MJD. The double carries
/// ~10 microsecond resolution at MJD 60000, which is the native precision of
/// the table itself; nothing is lost by this conversion.
MJD reference_epoch_from_row(const PolycoRow& row) {
    return MJD::from_double_days(row.ref_mjd);
}

} // namespace

PolycoPredictor::PolycoPredictor(std::vector<PolycoRow> rows) : rows_(std::move(rows)) {
    if (rows_.empty()) {
        PHASAR_THROW(InvalidArgument, "PolycoPredictor requires at least one polyco row");
    }
    for (const PolycoRow& row : rows_) {
        if (row.ncoef <= 0 || row.ncoef > static_cast<int16_t>(row.coeff.size())) {
            PHASAR_THROW(InvalidArgument, "PolycoPredictor row has invalid ncoef={}",
                         std::to_string(row.ncoef));
        }
        if (row.ref_f0 <= 0.0) {
            PHASAR_THROW(InvalidArgument, "PolycoPredictor row has non-positive REF_F0={}",
                         std::to_string(row.ref_f0));
        }
    }
}

bool PolycoPredictor::covers(const MJD& epoch, double freq_mhz) const {
    (void)freq_mhz; // TEMPO1 polyco are single-frequency topocentric models.
    for (const PolycoRow& row : rows_) {
        const MJD row_start = reference_epoch_from_row(row);
        // TEMPO1/MJD polyco reference the MIDDLE of a block and are valid
        // for +/- nspan/2 minutes around it.
        const double half_window_minutes = 0.5 * static_cast<double>(row.nspan > 0 ? row.nspan : 0);
        const double minutes_from_ref = epoch.diff_seconds(row_start) / 60.0;
        if (std::fabs(minutes_from_ref) <= half_window_minutes) {
            return true;
        }
    }
    return false;
}

const PolycoRow& PolycoPredictor::select_row(const MJD& epoch) const {
    const PolycoRow* best_row = nullptr;
    double best_distance = 0.0; // minutes to nearest window centre

    for (const PolycoRow& row : rows_) {
        const MJD row_start = reference_epoch_from_row(row);
        // TEMPO1 polyco reference the middle of the block and are valid for
        // +/- nspan/2 minutes around that reference epoch.
        const double half_window_minutes = 0.5 * static_cast<double>(row.nspan > 0 ? row.nspan : 0);

        const double minutes_from_ref = epoch.diff_seconds(row_start) / 60.0;
        if (std::fabs(minutes_from_ref) <= half_window_minutes) {
            return row; // Inside the window: exact match wins immediately.
        }

        // Outside every window candidate: remember the nearest block.
        const double minutes_to_centre = std::fabs(minutes_from_ref);
        if (best_row == nullptr || minutes_to_centre < best_distance) {
            best_row = &row;
            best_distance = minutes_to_centre;
        }
    }

    PHASAR_LOG_DEBUG("timing",
                     "Epoch {} lies outside every polyco window; using nearest row "
                     "(ref_mjd={:.6f}, nspan={} min)",
                     epoch.to_string(6), best_row->ref_mjd, best_row->nspan);
    return *best_row;
}

Phase PolycoPredictor::phase(const MJD& epoch, double freq_mhz) const {
    const PolycoRow& row = select_row(epoch);

    // Elapsed time since the row's reference epoch, in minutes (the natural
    // unit of the TEMPO1 polynomial coefficients).
    const double minutes_since_ref = epoch.diff_seconds(reference_epoch_from_row(row)) / 60.0;

    // Horner evaluation of the residual polynomial: sum_i c[i] * tm^i.
    double residual_turns = 0.0;
    for (int i = row.ncoef - 1; i >= 0; --i) {
        residual_turns =
            residual_turns * minutes_since_ref + row.coeff[static_cast<std::size_t>(i)];
    }

    // Gross spin phase: f0 [turns/s] * 60 [s/min] * tm [min] = f0*60*tm turns.
    const double spin_turns = minutes_since_ref * row.ref_f0 * 60.0;

    // Dispersion correction when the observation frequency differs from the
    // polyco reference frequency (same expression as PSRCHIVE's
    // polynomial::dispersion). PSRFITS POLYCO rows carry no DM column, so
    // this is inactive (dm == 0) for predictors loaded from FITS tables.
    double dispersion_turns = 0.0;
    if (freq_mhz > 0.0 && row.dm != 0.0 && row.ref_freq > 0.0 &&
        freq_mhz != row.ref_freq) {
        const double dm_delay_secs =
            row.dm / 2.41e-4 * (1.0 + row.doppler * 1.0e-4) *
            (1.0 / (freq_mhz * freq_mhz) - 1.0 / (row.ref_freq * row.ref_freq));
        dispersion_turns = -dm_delay_secs * spin_freq_hz(epoch, freq_mhz);
    }

    Phase result;
    const double total_turns =
        row.ref_phs + spin_turns + residual_turns + dispersion_turns;
    result.turns = static_cast<int64_t>(std::floor(total_turns));
    result.frac = total_turns - static_cast<double>(result.turns);
    return result;
}

double PolycoPredictor::spin_freq_hz(const MJD& epoch, double /*freq_mhz*/) const {
    const PolycoRow& row = select_row(epoch);
    const double minutes_since_ref = epoch.diff_seconds(reference_epoch_from_row(row)) / 60.0;

    // Analytic derivative of the residual polynomial:
    //   d/dtm [sum_i c[i] * tm^i] / 60 [s/min] -> Hz
    double derivative_turns_per_minute = 0.0;
    for (int i = row.ncoef - 1; i >= 1; --i) {
        derivative_turns_per_minute =
            derivative_turns_per_minute * minutes_since_ref +
            static_cast<double>(i) * row.coeff[static_cast<std::size_t>(i)];
    }

    return row.ref_f0 + derivative_turns_per_minute / 60.0;
}

double PolycoPredictor::folding_period_sec(const MJD& epoch, double freq_mhz) const {
    return 1.0 / spin_freq_hz(epoch, freq_mhz);
}

} // namespace phasar
