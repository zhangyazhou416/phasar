// Instrumental reception model: estimate the per-channel parameters of a
// dual-receptor receiver (differential gain and phase, leakages) from
// noise-diode calibration observations, and correct pulsar archives with
// the inverse Mueller matrix (replaces PSRCHIVE pac).

#include "phasar/pol/reception.hpp"

#include <algorithm>
#include <cmath>
#include <array>
#include <sstream>
#include <vector>

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"
#include "phasar/ops/baseline.hpp"
#include "phasar/pol/stokes.hpp"

namespace phasar::pol {

// ---------------------------------------------------------------------------
// Internal helpers
// ---------------------------------------------------------------------------

namespace {

/// Mean of one polarisation profile over the off-pulse window.
double off_pulse_mean(const float* profile, std::size_t nbin,
                      double duty_cycle) {
    const ops::BaselineEstimate base =
        ops::find_baseline(profile, nbin, duty_cycle);
    return base.mean;
}

/// Accumulate the weighted on-minus-off Stokes of one channel over all
/// sub-integrations.
void accumulate_cal_stokes(const Archive& cal_on, const Archive& cal_off,
                           std::size_t ichan, double duty_cycle,
                           double& sum_i, double& sum_q,
                           double& sum_u, double& sum_v,
                           double& weight_sum) {
    const std::size_t nbin  = cal_on.nbin();
    const std::size_t nsub  = cal_on.nsub();
    for (std::size_t isub = 0; isub < nsub; ++isub) {
        const float w = cal_on.weight(isub, ichan) *
                        cal_off.weight(isub, ichan);
        if (w <= 0.0f) { continue; }
        const double wd = static_cast<double>(w);
        // Off-pulse baseline per Stokes parameter
        const double off_i_on  = off_pulse_mean(
            cal_on.profile_ptr(isub, 0, ichan), nbin, duty_cycle);
        const double off_q_on  = off_pulse_mean(
            cal_on.profile_ptr(isub, 1, ichan), nbin, duty_cycle);
        const double off_u_on  = off_pulse_mean(
            cal_on.profile_ptr(isub, 2, ichan), nbin, duty_cycle);
        const double off_v_on  = off_pulse_mean(
            cal_on.profile_ptr(isub, 3, ichan), nbin, duty_cycle);
        const double off_i_off = off_pulse_mean(
            cal_off.profile_ptr(isub, 0, ichan), nbin, duty_cycle);
        const double off_q_off = off_pulse_mean(
            cal_off.profile_ptr(isub, 1, ichan), nbin, duty_cycle);
        const double off_u_off = off_pulse_mean(
            cal_off.profile_ptr(isub, 2, ichan), nbin, duty_cycle);
        const double off_v_off = off_pulse_mean(
            cal_off.profile_ptr(isub, 3, ichan), nbin, duty_cycle);

        // On-minus-off Stokes: baseline-mean difference, integrated
        // over the profile (× nbin).  For constant/cw diode profiles
        // the baseline mean equals the profile value.
        const double diff_i = (off_i_on  - off_i_off) * nbin;
        const double diff_q = (off_q_on  - off_q_off) * nbin;
        const double diff_u = (off_u_on  - off_u_off) * nbin;
        const double diff_v = (off_v_on  - off_v_off) * nbin;

        sum_i += wd * diff_i;
        sum_q += wd * diff_q;
        sum_u += wd * diff_u;
        sum_v += wd * diff_v;
        weight_sum += wd;
    }
}

} // namespace

// ---------------------------------------------------------------------------
// estimate_reception
// ---------------------------------------------------------------------------
// For each channel the observed on-minus-off Stokes vector
//   S_obs = (I_o, Q_o, U_o, V_o) / weight_sum
// is compared with the known calibration Stokes S_c = (I_c, Q_c, U_c, V_c).
// The first-order Mueller matrix model (valid for small leakages and phase
// errors) is solved algebraically:
//
//   I_o = G*( I_c + (l_ab + l_ba) * Q_c )
//   Q_o = G*( (l_ab - l_ba) * I_c + Q_c - φ * U_c )
//   U_o = G*( φ * Q_c + U_c )
//   V_o = G*V_c
//
// For a noise diode in receptor A (Q_c = I_c, U_c = V_c = 0) this
// simplifies to:
//   l_ab ≈ (I_o - Q_o) / (2*I_c),  l_ba ≈ 0,  φ ≈ U_o / I_c.
// ---------------------------------------------------------------------------

std::vector<ReceptionParameters> estimate_reception(
    const Archive& cal_on, const Archive& cal_off,
    const ReceptionEstimateOptions& opt) {

    cal_on.validate();
    cal_off.validate();
    if (!cal_on.has_data() || !cal_off.has_data()) {
        PHASAR_THROW(InvalidState,
                     "estimate_reception requires data archives");
    }
    if (cal_on.nsub() != cal_off.nsub() ||
        cal_on.nchan() != cal_off.nchan() ||
        cal_on.nbin()  != cal_off.nbin()) {
        PHASAR_THROW(InvalidArgument,
                     "CAL on/off shape mismatch");
    }

    Archive on  = cal_on;
    Archive off = cal_off;
    if (on.state.pol_state != PolState::Stokes) {
        convert_state(on, PolState::Stokes);
    }
    if (off.state.pol_state != PolState::Stokes) {
        convert_state(off, PolState::Stokes);
    }
    if (on.npol() != 4 || off.npol() != 4) {
        PHASAR_THROW(InvalidState,
                     "estimate_reception requires 4-pol Stokes archives");
    }

    const std::size_t nchan = on.nchan();
    const double duty = opt.baseline_duty_cycle;
    const double cal_i = opt.cal_stokes_i;
    const double cal_q = opt.cal_stokes_q;
    const double cal_u = opt.cal_stokes_u;
    const double cal_v = opt.cal_stokes_v;

    PHASAR_LOG_INFO("pol",
                    "estimate_reception: {} channels, cal Stokes (I={:.3g},"
                    "Q={:.3g},U={:.3g},V={:.3g})",
                    nchan, cal_i, cal_q, cal_u, cal_v);

    std::vector<ReceptionParameters> params(nchan);

    for (std::size_t ichan = 0; ichan < nchan; ++ichan) {
        double sum_i = 0.0, sum_q = 0.0, sum_u = 0.0, sum_v = 0.0;
        double weight_sum = 0.0;
        accumulate_cal_stokes(on, off, ichan, duty,
                              sum_i, sum_q, sum_u, sum_v, weight_sum);

        ReceptionParameters& p = params[ichan];
        if (weight_sum <= 0.0) { continue; }
        const double obs_i = sum_i / weight_sum;
        const double obs_q = sum_q / weight_sum;
        const double obs_u = sum_u / weight_sum;
        const double obs_v = sum_v / weight_sum;

        // Normalise by cal_i
        const double cq = cal_q / cal_i;
        const double cu = cal_u / cal_i;

        double l_sum = 0.0, l_diff = 0.0, phi = 0.0;

        // Normalise by the observed Stokes I (ratios are independent
        // of the absolute calibration-signal amplitude).
        const double rq = obs_i > 0.0 ? obs_q / obs_i : 0.0;
        const double ru = obs_i > 0.0 ? obs_u / obs_i : 0.0;

        if (std::fabs(cq) > 1e-12) {
            // Diode-in-A case (cq = 1, cu = 0) is the most common.
            // General case: compare observed Stokes ratios with the
            // known calibration Stokes ratios.
            //   rq ≈ cq + l_diff  (for small leakages and phases)
            //   ru ≈ cu + phi*cq
            phi    = (ru - cu) / cq;
            l_diff = rq - cq + phi * cu;
            // l_sum ≈ (ni - 1)/cq from the absolute I scale, but ni
            // depends on the unknown gain.  Use the symmetric leakage
            // approximation: l_ab ≈ (1 - rq) / 2  when cq = 1, cu = 0.
            // In the general case l_sum ≈ l_diff when only receptor A is
            // illuminated.
            l_sum  = l_diff;  // assume l_ba ≈ 0 → l_sum ≈ l_diff
            l_sum  = std::clamp(l_sum,  -1.0, 1.0);
            l_diff = std::clamp(l_diff, -1.0, 1.0);
            phi    = std::remainder(phi, 2.0 * M_PI);
        } else if (std::fabs(cu) > 1e-12) {
            phi = (ru - cu) / cu;
            phi = std::remainder(phi, 2.0 * M_PI);
        }

        p.leakage_ab = (l_sum + l_diff) * 0.5;
        p.leakage_ba = (l_sum - l_diff) * 0.5;
        p.differential_phase = phi;
        p.gain_a = 1.0;
        p.gain_b = 1.0;
        p.absolute_angle = 0.0;

        PHASAR_LOG_DEBUG("pol",
                         "estimate_reception ichan={}: obs(I,Q,U,V)="
                         "({:.4g},{:.4g},{:.4g},{:.4g}) → l_ab={:.4g}, "
                         "l_ba={:.4g}, φ={:.4g} rad",
                         ichan, obs_i, obs_q, obs_u, obs_v,
                         p.leakage_ab, p.leakage_ba, p.differential_phase);
    }

    std::size_t valid = 0;
    for (const auto& p : params) {
        if (p.leakage_ab != 0.0 || p.leakage_ba != 0.0 ||
            p.differential_phase != 0.0) { ++valid; }
    }
    PHASAR_LOG_INFO("pol",
                    "estimate_reception: {} / {} channels with non-trivial "
                    "parameters", valid, nchan);
    return params;
}

// ---------------------------------------------------------------------------
// reception_mueller
// ---------------------------------------------------------------------------
// Build the first-order Mueller matrix such that S_obs = M · S_true.
//
//    M = [ 1,  l_sum,  0,  0 ]
//        [ l_diff, 1, -φ,  0 ]
//        [ 0,     φ,   1,  0 ]
//        [ 0,     0,   0,  1 ]
// ---------------------------------------------------------------------------

std::array<double, 16> reception_mueller(const ReceptionParameters& p) {
    const double l_sum  = p.leakage_ab + p.leakage_ba;
    const double l_diff = p.leakage_ab - p.leakage_ba;
    const double phi    = p.differential_phase;

    std::array<double, 16> m{};
    m[0] = 1.0;   m[1] = l_sum;   m[2] = 0.0;  m[3] = 0.0;
    m[4] = l_diff; m[5] = 1.0;    m[6] = -phi; m[7] = 0.0;
    m[8] = 0.0;    m[9] = phi;    m[10]= 1.0;  m[11]= 0.0;
    m[12]= 0.0;    m[13]= 0.0;    m[14]= 0.0;  m[15]= 1.0;
    return m;
}

// ---------------------------------------------------------------------------
// correct_reception
// ---------------------------------------------------------------------------
// Applies the inverse Mueller matrix M^{-1} to each (subint, channel).
// For the first-order matrix
//
//    M = [  1   l_sum    0   0 ]
//        [ l_diff  1    -φ   0 ]
//        [   0     φ     1   0 ]
//        [   0     0     0   1 ]
//
// the cofactor-based inverse (V unchanged) is:
//
//    M^{-1} = 1/det ×
//      [ 1+φ²,  -l_sum,  -l_sum·φ,  0 ]
//      [-l_diff,  1,      φ,         0 ]
//      [l_diff·φ, -φ,  1-l_sum·l_diff,0 ]
//      [   0,      0,      0,       1 ]
//
//    det = 1 + φ² - l_sum · l_diff
// ---------------------------------------------------------------------------

void correct_reception(Archive& arch,
                       const std::vector<ReceptionParameters>& params,
                       bool record_history) {
    arch.validate();
    if (!arch.has_data()) {
        PHASAR_THROW(InvalidState, "correct_reception requires a data archive");
    }
    if (arch.state.pol_state != PolState::Stokes) {
        // Works best in Stokes; non-Stokes archives are rare for
        // polarisation correction.
        PHASAR_LOG_WARN("pol",
                        "correct_reception: archive in '{}', converting to "
                        "Stokes",
                        to_string(arch.state.pol_state));
        convert_state(arch, PolState::Stokes);
    }
    if (arch.npol() != 4) {
        PHASAR_THROW(InvalidState,
                     "correct_reception requires 4-pol (npol={})",
                     arch.npol());
    }

    const std::size_t nsub  = arch.nsub();
    const std::size_t nchan = arch.nchan();
    const std::size_t nbin  = arch.nbin();

    PHASAR_LOG_INFO("pol",
                    "correct_reception: {} sub-ints × {} chans × {} bins",
                    nsub, nchan, nbin);

    for (std::size_t isub = 0; isub < nsub; ++isub) {
        for (std::size_t ichan = 0; ichan < nchan; ++ichan) {
            if (arch.weight(isub, ichan) <= 0.0f) { continue; }
            if (ichan >= params.size()) { continue; }

            const ReceptionParameters& p = params[ichan];
            const double l_sum  = p.leakage_ab + p.leakage_ba;
            const double l_diff = p.leakage_ab - p.leakage_ba;
            const double phi    = p.differential_phase;

            // Determinant and inverse elements (V unchanged, row/col 3 trivial)
            const double det = 1.0 + phi * phi - l_sum * l_diff;
            const double inv_det = 1.0 / det;

            // Inverse Mueller multiplied by Stokes vector S
            float* ip = arch.profile_ptr(isub, 0, ichan);
            float* qp = arch.profile_ptr(isub, 1, ichan);
            float* up = arch.profile_ptr(isub, 2, ichan);

            for (std::size_t ibin = 0; ibin < nbin; ++ibin) {
                const double I = ip[ibin];
                const double Q = qp[ibin];
                const double U = up[ibin];

                ip[ibin] = static_cast<float>(
                    ((1.0 + phi * phi) * I - l_sum * Q - l_sum * phi * U) * inv_det);
                qp[ibin] = static_cast<float>(
                    (-l_diff * I + 1.0 * Q + phi * U) * inv_det);
                up[ibin] = static_cast<float>(
                    (l_diff * phi * I - phi * Q + (1.0 - l_sum * l_diff) * U) * inv_det);
            }
        }
    }

    arch.state.poln_calibrated = true;

    if (record_history) {
        std::ostringstream oss;
        oss << "{\"channels\":" << params.size() << "}";
        arch.record_history("correct_reception", oss.str());
    }

    PHASAR_LOG_INFO("pol", "correct_reception: done");
}

} // namespace phasar::pol