// psrmodel — evaluate the Rotating Vector Model (RVM) for a given set
// of parameters and compare against the observed position-angle data,
// printing the PA residual (replaces PSRCHIVE psrmodel).  When model
// parameters are not supplied, only the observed PA-vs-phase table is
// printed.
//
// RVM formula (Radhakrishnan & Cooke 1969):
//   PA = atan( sin(α)·sin(φ-φ₀) / (sin(ζ)·cos(α) - cos(ζ)·sin(α)·cos(φ-φ₀)) ) + PA₀
// where α = inclination of magnetic axis, ζ = observer line-of-sight angle.

#include "common.hpp"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "phasar/core/error.hpp"
#include "phasar/io/codec.hpp"
#include "phasar/ops/baseline.hpp"
#include "phasar/ops/scrunch.hpp"
#include "phasar/pol/stokes.hpp"

int main(int argc, char** argv) {
    using namespace phasar;

    CLI::App app{"RVM evaluation against observed PA data (replaces psrmodel)",
                 "psrmodel"};
    cli::GlobalOptions global;
    cli::add_global_options(app, global, "psrmodel");

    std::string file;
    double      alpha_deg  = 0.0;
    double      zeta_deg   = 0.0;
    double      phi0       = 0.0;
    double      pa0_deg    = 0.0;
    double      threshold  = 3.0;
    double      duty_cycle = 0.15;
    std::string output;

    app.add_option("file", file, "Input 4-pol archive")->required();
    app.add_option("--alpha", alpha_deg,
                   "RVM α parameter (deg); omit for data-only output");
    app.add_option("--zeta", zeta_deg,
                   "RVM ζ parameter (deg)");
    app.add_option("--phi0", phi0,
                   "Phase offset φ₀ (turns, default 0)");
    app.add_option("--pa0", pa0_deg,
                   "PA offset PA₀ (deg, default 0)");
    app.add_option("-t,--threshold", threshold,
                   "Significance threshold L > t·σ (default 3.0)");
    app.add_option("--duty-cycle", duty_cycle,
                   "Off-pulse baseline fraction (default 0.15)");
    app.add_option("-o,--output", output,
                   "Write PA table to this file (default stdout)");

    return cli::run_app(app, global, argc, argv, [&]() {
        const auto registry = io::CodecRegistry::create_default();
        Archive arch = registry.load(file);

        pol::convert_state(arch, PolState::Stokes);
        ops::fscrunch(arch);
        ops::tscrunch(arch);
        const std::size_t nbin = arch.nbin();

        const auto bq = ops::find_baseline(arch.profile_ptr(0,1,0), nbin, duty_cycle);
        const auto bu = ops::find_baseline(arch.profile_ptr(0,2,0), nbin, duty_cycle);
        const double sigma_l = std::hypot(bq.rms, bu.rms);

        const float* pQ = arch.profile_ptr(0,1,0);
        const float* pU = arch.profile_ptr(0,2,0);

        const bool have_model = (app.count("--alpha") > 0 &&
                                 app.count("--zeta") > 0);
        const double alpha_rad = alpha_deg * M_PI / 180.0;
        const double zeta_rad  = zeta_deg  * M_PI / 180.0;
        const double sa = std::sin(alpha_rad);
        const double ca = std::cos(alpha_rad);
        const double sz = std::sin(zeta_rad);
        const double cz = std::cos(zeta_rad);

        auto rvm_pa = [&](double phase) -> double {
            const double dphi = 2.0 * M_PI * (phase - phi0);
            const double num = sa * std::sin(dphi);
            const double den = sz * ca - cz * sa * std::cos(dphi);
            return std::atan2(num, den) * 180.0 / M_PI + pa0_deg;
        };

        auto print_to = [&](FILE* f) {
            if (have_model) {
                std::fprintf(f, "# RVM: alpha=%.2f zeta=%.2f phi0=%.4f "
                             "pa0=%.1f\n", alpha_deg, zeta_deg, phi0, pa0_deg);
                std::fprintf(f, "# bin phase PA_obs PA_rvm residual_deg\n");
            } else {
                std::fprintf(f, "# bin phase PA_obs\n");
            }
            for (std::size_t ibin = 0; ibin < nbin; ++ibin) {
                const double Q = pQ[ibin], U = pU[ibin];
                const double L = std::hypot(Q, U);
                const double phase = (ibin + 0.5) / nbin;
                if (L > threshold * sigma_l) {
                    const double pa_obs =
                        0.5 * std::atan2(U, Q) * 180.0 / M_PI;
                    if (have_model) {
                        const double pa_rvm = rvm_pa(phase);
                        double resid = pa_obs - pa_rvm;
                        resid -= std::round(resid / 180.0) * 180.0;
                        std::fprintf(f, "%zu %.6f %.3f %.3f %.3f\n",
                                     ibin, phase, pa_obs, pa_rvm, resid);
                    } else {
                        std::fprintf(f, "%zu %.6f %.3f\n", ibin, phase, pa_obs);
                    }
                }
            }
        };

        if (!output.empty()) {
            FILE* f = std::fopen(output.c_str(), "w");
            if (!f) PHASAR_THROW(IoError, "Cannot open '{}'", output);
            print_to(f);
            std::fclose(f);
            PHASAR_LOG_INFO("cli", "Wrote RVM evaluation to {}", output);
        } else {
            print_to(stdout);
        }
    });
}