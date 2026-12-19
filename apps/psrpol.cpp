// psrpol — compute per-phase-bin polarisation statistics: fractional
// linear polarisation L/I, circular |V|/I, position angle PA, and
// ellipticity angle, with a significance threshold to blank noise bins
// (replaces PSRCHIVE psrpol).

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

    CLI::App app{"Per-phase-bin polarisation statistics (replaces psrpol)",
                 "psrpol"};
    cli::GlobalOptions global;
    cli::add_global_options(app, global, "psrpol");

    std::string file;
    double      threshold   = 3.0;
    double      duty_cycle  = 0.15;
    std::string output;

    app.add_option("file", file, "Input 4-pol archive")->required();
    app.add_option("-t,--threshold", threshold,
                   "Significance threshold for L > t·σ (default 3.0)");
    app.add_option("--duty-cycle", duty_cycle,
                   "Off-pulse baseline fraction (default 0.15)");
    app.add_option("-o,--output", output,
                   "Write per-bin table to this file (default stdout)");

    return cli::run_app(app, global, argc, argv, [&]() {
        const auto registry = io::CodecRegistry::create_default();
        Archive arch = registry.load(file);

        pol::convert_state(arch, PolState::Stokes);
        ops::fscrunch(arch);
        ops::tscrunch(arch);
        const std::size_t nbin = arch.nbin();

        // Off-pulse noise for Q, U, V.
        const auto bq = ops::find_baseline(arch.profile_ptr(0,1,0), nbin, duty_cycle);
        const auto bu = ops::find_baseline(arch.profile_ptr(0,2,0), nbin, duty_cycle);
        const auto bv = ops::find_baseline(arch.profile_ptr(0,3,0), nbin, duty_cycle);
        const double sigma_l = std::hypot(bq.rms, bu.rms);
        const double sigma_v = bv.rms;

        const float* pI = arch.profile_ptr(0,0,0);
        const float* pQ = arch.profile_ptr(0,1,0);
        const float* pU = arch.profile_ptr(0,2,0);
        const float* pV = arch.profile_ptr(0,3,0);

        auto print_to = [&](FILE* f) {
            std::fprintf(f, "# bin phase I Q U V L L/I |V|/I PA_deg ellipticity_deg\n");
            for (std::size_t ibin = 0; ibin < nbin; ++ibin) {
                const double I = pI[ibin], Q = pQ[ibin], U = pU[ibin], V = pV[ibin];
                const double L = std::hypot(Q, U);
                const double phase = (ibin + 0.5) / nbin;
                double li = 0.0, vi = 0.0, pa = 0.0, ell = 0.0;
                if (I > 0.0) {
                    li = L / I;
                    vi = std::fabs(V) / I;
                    if (L > threshold * sigma_l) {
                        pa = 0.5 * std::atan2(U, Q) * 180.0 / M_PI;
                    }
                    if (L > threshold * sigma_l && std::fabs(V) > threshold * sigma_v) {
                        ell = 0.5 * std::atan2(V, L) * 180.0 / M_PI;
                    }
                }
                std::fprintf(f, "%zu %.6f %.4g %.4g %.4g %.4g %.4g %.4g %.4g %.2f %.3f\n",
                             ibin, phase, I, Q, U, V, L, li, vi, pa, ell);
            }
        };

        if (!output.empty()) {
            FILE* f = std::fopen(output.c_str(), "w");
            if (!f) PHASAR_THROW(IoError, "Cannot open '{}'", output);
            print_to(f);
            std::fclose(f);
            PHASAR_LOG_INFO("cli", "Wrote polarisation stats to {}", output);
        } else {
            print_to(stdout);
        }
    });
}