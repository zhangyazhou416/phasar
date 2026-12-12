#include "phasar/pol/stokes.hpp"

#include <cmath>
#include <vector>

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"
#include "phasar/ops/scrunch.hpp"

namespace phasar::pol {

namespace {

/// In-place "sum & difference" of two profile buffers (PSRCHIVE
/// PolnProfile::sum_difference): on return
///   a[i] = a[i] + b[i]      (becomes the SUM)
///   b[i] = a_old[i] - b[i]  (becomes the DIFFERENCE)
void sum_difference(float* sum, float* difference, std::size_t n) {
    for (std::size_t i = 0; i < n; ++i) {
        const float temp = sum[i];
        sum[i]       = temp + difference[i];
        difference[i] = temp - difference[i];
    }
}

/// Scale a profile buffer in place.
void scale_buffer(float* data, std::size_t n, float factor) {
    for (std::size_t i = 0; i < n; ++i) {
        data[i] *= factor;
    }
}

} // namespace

void convert_state(Archive& arch, PolState target) {
    arch.validate();
    if (!arch.has_data()) {
        PHASAR_THROW(InvalidState, "convert_state requires a data archive");
    }

    const PolState source = arch.state.pol_state;
    if (source == target) {
        PHASAR_LOG_DEBUG("pol", "convert_state: already in target state '{}'", to_string(target));
        return;
    }

    log::detail::ScopedTimer timer("pol", "convert_state");
    timer.dismiss();

    // ------------------- Intensity target: collapse to pol 0 -------------------
    if (target == PolState::Intensity) {
        ops::pscrunch(arch, false);
        arch.state.pol_state = PolState::Intensity;
        PHASAR_LOG_INFO("pol", "convert_state: {} -> Intensity ({:.2f} ms)",
                        to_string(source), timer.elapsed_ms());
        return;
    }

    // ------------------- PPQQ target: keep only auto-correlations --------------
    if (target == PolState::PPQQ) {
        if (source == PolState::Stokes) {
            convert_state(arch, PolState::Coherence);
        }
        if (arch.state.pol_state != PolState::Coherence) {
            PHASAR_THROW(InvalidState,
                         "convert_state to PPQQ requires Coherence or Stokes input "
                         "(got '{}')", to_string(arch.state.pol_state));
        }
        // Drop the two cross-correlation profiles: shrink npol from 4 to 2.
        const std::size_t nsub  = arch.nsub();
        const std::size_t nchan = arch.nchan();
        const std::size_t nbin  = arch.nbin();
        Archive reduced(nsub, 2, nchan, nbin);
        reduced.meta       = arch.meta;
        reduced.state      = arch.state;
        reduced.state.pol_state = PolState::PPQQ;
        reduced.history    = arch.history;
        reduced.extensions = arch.extensions;
        reduced.weights    = arch.weights;
        reduced.freqs_mhz  = arch.freqs_mhz;
        reduced.epochs     = arch.epochs;
        reduced.durations_sec = arch.durations_sec;
        reduced.folding_periods = arch.folding_periods;
        for (std::size_t isub = 0; isub < nsub; ++isub) {
            for (std::size_t ipol = 0; ipol < 2; ++ipol) {
                for (std::size_t ichan = 0; ichan < nchan; ++ichan) {
                    std::copy_n(arch.profile_ptr(isub, ipol, ichan), nbin,
                                reduced.profile_ptr(isub, ipol, ichan));
                }
            }
        }
        arch = std::move(reduced);
        PHASAR_LOG_INFO("pol", "convert_state: Coherence -> PPQQ (npol 4 -> 2) ({:.2f} ms)",
                        timer.elapsed_ms());
        return;
    }

    // ------------------- Coherence <-> Stokes conversions ----------------------
    if ((source != PolState::Coherence && source != PolState::Stokes) ||
        (target != PolState::Coherence && target != PolState::Stokes)) {
        PHASAR_THROW(InvalidState,
                     "convert_state cannot map '{}' -> '{}'",
                     to_string(source), to_string(target));
    }
    if (arch.npol() != 4) {
        PHASAR_THROW(InvalidState,
                     "convert_state between Coherence and Stokes requires npol == 4 "
                     "(got npol={})", arch.npol());
    }

    const bool circular_basis =
        arch.meta.receiver.has_value() &&
        arch.meta.receiver->basis == ReceiverInfo::Basis::Circular;

    const std::size_t nbin_per_profile = arch.nbin();

    // Per (isub, ichan) work buffers for the four profile slots.
    std::vector<float> slot0(nbin_per_profile), slot1(nbin_per_profile),
                       slot2(nbin_per_profile), slot3(nbin_per_profile);

    const auto load_slots = [&](std::size_t isub, std::size_t ichan) {
        std::copy_n(arch.profile_ptr(isub, 0, ichan), nbin_per_profile, slot0.begin());
        std::copy_n(arch.profile_ptr(isub, 1, ichan), nbin_per_profile, slot1.begin());
        std::copy_n(arch.profile_ptr(isub, 2, ichan), nbin_per_profile, slot2.begin());
        std::copy_n(arch.profile_ptr(isub, 3, ichan), nbin_per_profile, slot3.begin());
    };
    const auto store_slots = [&](std::size_t isub, std::size_t ichan) {
        std::copy_n(slot0.begin(), nbin_per_profile, arch.profile_ptr(isub, 0, ichan));
        std::copy_n(slot1.begin(), nbin_per_profile, arch.profile_ptr(isub, 1, ichan));
        std::copy_n(slot2.begin(), nbin_per_profile, arch.profile_ptr(isub, 2, ichan));
        std::copy_n(slot3.begin(), nbin_per_profile, arch.profile_ptr(isub, 3, ichan));
    };

    for (std::size_t isub = 0; isub < arch.nsub(); ++isub) {
        for (std::size_t ichan = 0; ichan < arch.nchan(); ++ichan) {
            load_slots(isub, ichan);

            if (target == PolState::Stokes) {
                // I = A + B, Q = A - B
                sum_difference(slot0.data(), slot1.data(), nbin_per_profile);
                // U = 2·Re[A·B*], V = 2·Im[A·B*]
                scale_buffer(slot2.data(), nbin_per_profile, 2.0f);
                scale_buffer(slot3.data(), nbin_per_profile, 2.0f);

                if (circular_basis) {
                    // Circular receptors (L/R): after sum/diff the arrangement
                    // is [I, V(=L-R), Q(=2Re), U(=2Im)]; PSRCHIVE permutes it
                    // into [I, Q, U, V] with the 3-cycle 1<-2, 2<-3, 3<-1.
                    std::swap(slot1, slot3);  // [I, U, Q, V]
                    std::swap(slot1, slot2);  // [I, Q, U, V]
                }
            } else {
                // Stokes -> Coherence (exact inverse of the above).
                if (circular_basis) {
                    // Inverse 3-cycle: [I, Q, U, V] -> [I, V, Q, U] so that
                    // slot1 holds V(=L-R) for the sum/difference below.
                    std::swap(slot1, slot2);  // [I, U, Q, V]
                    std::swap(slot1, slot3);  // [I, V, Q, U]
                }

                // Recover A and B from I and Q(=V for circular): PSRCHIVE
                // sum/differences slots 0 and 1, then halves ALL FOUR slots.
                sum_difference(slot0.data(), slot1.data(), nbin_per_profile);
                scale_buffer(slot0.data(), nbin_per_profile, 0.5f);
                scale_buffer(slot1.data(), nbin_per_profile, 0.5f);
                scale_buffer(slot2.data(), nbin_per_profile, 0.5f);
                scale_buffer(slot3.data(), nbin_per_profile, 0.5f);
            }

            store_slots(isub, ichan);
        }
    }

    arch.state.pol_state = target;
    PHASAR_LOG_INFO("pol", "convert_state: {} -> {} (basis={}, {:.2f} ms)",
                    to_string(source), to_string(target),
                    circular_basis ? "circular" : "linear", timer.elapsed_ms());
}

void stokes_to_lpa(Archive& arch) {
    arch.validate();
    if (!arch.has_data()) {
        PHASAR_THROW(InvalidState, "stokes_to_lpa requires a data archive");
    }
    if (arch.state.pol_state != PolState::Stokes || arch.npol() != 4) {
        PHASAR_THROW(InvalidState,
                     "stokes_to_lpa requires a Stokes archive with npol == 4 "
                     "(state='{}', npol={})", to_string(arch.state.pol_state), arch.npol());
    }

    const std::size_t nbin = arch.nbin();
    for (std::size_t isub = 0; isub < arch.nsub(); ++isub) {
        for (std::size_t ichan = 0; ichan < arch.nchan(); ++ichan) {
            const float* q = arch.profile_ptr(isub, 1, ichan);
            const float* u = arch.profile_ptr(isub, 2, ichan);
            float*       l = arch.profile_ptr(isub, 1, ichan);
            float*       pa = arch.profile_ptr(isub, 2, ichan);
            for (std::size_t i = 0; i < nbin; ++i) {
                const double qv = static_cast<double>(q[i]);
                const double uv = static_cast<double>(u[i]);
                l[i]  = static_cast<float>(std::hypot(qv, uv));
                pa[i] = static_cast<float>(0.5 * std::atan2(uv, qv));
            }
        }
    }
}

} // namespace phasar::pol
