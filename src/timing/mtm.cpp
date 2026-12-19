// Matrix Template Matching (MTM): full-Stokes Fourier-domain
// phase-shift fit.  Pre-computes I and P=Q+iU cross-spectra so that
// each Newton step costs a single O(harmonics) pass — no allocations,
// no virtual dispatch, no external solver.

#include "phasar/timing/mtm.hpp"

#include <cmath>
#include <complex>
#include <limits>
#include <vector>

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"
#include "phasar/ops/baseline.hpp"
#include "phasar/ops/fft.hpp"

namespace phasar::timing {

namespace {
constexpr double kTwoPi = 6.283185307179586476925286766559;
using C = std::complex<double>;

double baseline_var(const float* p, std::size_t nbin, double duty) {
    auto b = ops::find_baseline(p, nbin, duty);
    return b.rms * b.rms;
}
} // namespace

MtmResult mtm_fit(const float* oI, const float* oQ, const float* oU, const float* oV,
                  const float* tI, const float* tQ, const float* tU, const float* tV,
                  std::size_t nbin, const MtmOptions& opt) {

    if (!oI || !oQ || !oU || !oV || !tI || !tQ || !tU || !tV)
        PHASAR_THROW(InvalidArgument, "mtm_fit: null pointer");
    if (nbin < 4 || nbin % 2)
        PHASAR_THROW(InvalidArgument, "mtm_fit: nbin must be even >=4");

    const std::size_t nh = nbin / 2 + 1;

    // ---- 1. FFT all 8 profiles into float complex, then → double --------
    ops::FftWorkspace ws(nbin);
    std::vector<std::complex<float>> buf(nh);
    auto r2c = [&](const float* in) {
        ws.forward_r2c(in, buf.data());
        std::vector<C> out(nh);
        for (std::size_t i = 0; i < nh; ++i)
            out[i] = C(buf[i].real(), buf[i].imag());
        return out;
    };
    auto OI = r2c(oI), OQ = r2c(oQ), OU = r2c(oU), OV = r2c(oV);
    auto TI = r2c(tI), TQ = r2c(tQ), TU = r2c(tU), TV = r2c(tV);

    // ---- 2. Weights from off-pulse noise variances ----------------------
    const double d = opt.baseline_duty_cycle;
    const double wI = 1.0 / std::max(1e-30,
        baseline_var(oI,nbin,d) + baseline_var(tI,nbin,d));
    const double wP = 1.0 / std::max(1e-30,
        0.5*(baseline_var(oQ,nbin,d)+baseline_var(oU,nbin,d)+
             baseline_var(tQ,nbin,d)+baseline_var(tU,nbin,d)));

    // ---- 3. Harmonic count ---------------------------------------------
    const std::size_t H = nbin / 2;
    const std::size_t max_k = (opt.max_harmonic > 0 && opt.max_harmonic < H)
                                  ? opt.max_harmonic : H;
    if (max_k < 2)
        PHASAR_THROW(InvalidState, "mtm_fit needs >=2 harmonics");

    // ---- 4. Pre-compute per-harmonic cross-products and denominators ----
    std::vector<C>    cI(max_k), cP(max_k);
    std::vector<C>    kcI(max_k), kcP(max_k);
    std::vector<C>    k2cI(max_k), k2cP(max_k);
    std::vector<double> dI(max_k, 0.0), dP(max_k, 0.0);

    double D_I_tot = 0.0, D_P_tot = 0.0;

    for (std::size_t k = 1; k < max_k; ++k) {
        const C oi = OI[k], ti = TI[k];
        // Complex linear polarisation P = Q + i·U
        const C oP = OQ[k] + C(0,1) * OU[k];
        const C tP = TQ[k] + C(0,1) * TU[k];

        cI[k] = wI * std::conj(oi) * ti;
        cP[k] = wP * std::conj(oP) * tP;
        dI[k] = wI * std::norm(ti);
        dP[k] = wP * std::norm(tP);

        const double kk = static_cast<double>(k);
        kcI[k]  = kk * cI[k];   kcP[k]  = kk * cP[k];
        k2cI[k] = kk * kcI[k];  k2cP[k] = kk * kcP[k];

        D_I_tot += dI[k];
        D_P_tot += dP[k];
    }
    if (!(D_I_tot + D_P_tot > 0.0))
        PHASAR_THROW(InvalidState, "mtm_fit: zero template power");

    // ---- 5. Fundamental-harmonic coarse start --------------------------
    double tau = std::arg(cI[1] + cP[1]);   // radians

    // ---- 6. Coarse-to-fine Newton refinement ----------------------------
    // Evaluator: compute Z(τ)=Σ c·e^{ikτ}, Z', Z'' in one pass.
    auto eval = [&](double t, std::size_t K) {
        C zI(0,0), zP(0,0), zI1(0,0), zP1(0,0), zI2(0,0), zP2(0,0);
        for (std::size_t k = 1; k <= K; ++k) {
            const C e = std::exp(C(0.0, k * t));
            zI  += cI[k]  * e;   zP  += cP[k]  * e;
            zI1 += kcI[k] * e;   zP1 += kcP[k] * e;
            zI2 += k2cI[k]* e;   zP2 += k2cP[k]* e;
        }
        return std::make_tuple(zI, zP, zI1, zP1, zI2, zP2);
    };

    const std::size_t min_band = 32;
    std::size_t band = min_band;
    while (true) {
        if (band + 1 >= max_k) band = max_k - 1;

        for (int iter = 0; iter < 20; ++iter) {
            auto [zI, zP, zI1, zP1, zI2, zP2] = eval(tau, band);

            // s_I is real, s_P is COMPLEX (captures differential phase).
            // χ²(τ) = −Re(Z_I)²/D_I − |Z_P|²/D_P
            const double rI   = zI.real();
            const double rP   = zP.real(),  iP   = zP.imag();
            const double rI1  = -zI1.imag();          // Re(Z'_I)
            const double rP1  = -zP1.imag(), iP1  = zP1.real(); // Re(Z'_P), Im(Z'_P)
            const double rI2  = -zI2.real();          // Re(Z''_I)
            const double rP2  = -zP2.real(), iP2  = -zP2.imag();// Re(Z''_P), Im(Z''_P)

            // f'(τ)
            const double f1 = -2.0 * (rI * rI1 / D_I_tot +
                (rP * rP1 + iP * iP1) / D_P_tot);
            // f''(τ)
            const double f2 = -2.0 * ((rI1*rI1 + rI*rI2) / D_I_tot +
                (rP1*rP1 + iP1*iP1 + rP*rP2 + iP*iP2) / D_P_tot);

            if (!(std::fabs(f2) > 0.0)) break;
            const double step = f1 / f2;
            tau -= step;
            if (std::fabs(step) < 1e-14) break;
        }

        if (band + 1 >= max_k) break;
        band = std::min(band * 2, max_k - 1);
    }

    // ---- 7. Final evaluation at the converged τ -------------------------
    auto [zI, zP, zI1, zP1, zI2, zP2] = [&]() {
        C zi(0,0), zp(0,0), zi1(0,0), zp1(0,0), zi2(0,0), zp2(0,0);
        for (std::size_t k = 1; k < max_k; ++k) {
            const C e = std::exp(C(0.0, k * tau));
            zi  += cI[k]  * e;  zp  += cP[k]  * e;
            zi1 += kcI[k] * e;  zp1 += kcP[k] * e;
            zi2 += k2cI[k]* e;  zp2 += k2cP[k]* e;
        }
        return std::make_tuple(zi, zp, zi1, zp1, zi2, zp2);
    }();

    const double rI = zI.real();
    const C    sP_complex = D_P_tot > 0.0 ? zP / D_P_tot : C(1,0);
    const double sI = D_I_tot > 0.0 ? rI / D_I_tot : 1.0;
    const double sL = std::abs(sP_complex);
    const double diff_phase = std::arg(sP_complex);

    const double rI1 = -zI1.imag();
    const double rP1 = -zP1.imag(), iP1 = zP1.real();
    const double rI2 = -zI2.real();
    const double rP2 = -zP2.real(), iP2 = -zP2.imag();
    const double curv = 2.0 * ((rI1*rI1 + rI*rI2) / D_I_tot +
        (rP1*rP1 + iP1*iP1 + zP.real()*rP2 + zP.imag()*iP2) / D_P_tot);

    const double chi2 = std::max(0.0,
        -rI*rI/D_I_tot - std::norm(zP)/D_P_tot);
    const double dof  = static_cast<double>(max_k - 1) * 2.0;

    MtmResult res;
    res.shift_turns       = tau / kTwoPi;
    res.shift_error_turns = (curv > 0.0) ? 1.0 / (kTwoPi * std::sqrt(curv)) : 0.0;
    res.scale_i           = sI;
    res.scale_i_error     = D_I_tot > 0.0 ? std::sqrt(1.0 / D_I_tot) : 0.0;
    res.scale_l           = sL;
    res.scale_l_error     = D_P_tot > 0.0 ? std::sqrt(1.0 / D_P_tot) : 0.0;
    res.diff_phase_deg    = diff_phase * 180.0 / M_PI;
    res.reduced_chisq     = dof > 0.0 ? chi2 / dof : 0.0;
    res.harmonics_used    = max_k;

    return res;
}

} // namespace phasar::timing