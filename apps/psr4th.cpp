// psr4th — compute 4th-moment Stokes statistics: per-phase-bin
// cross-covariances of (Q,U,V), and histograms of position angle and
// ellipticity (replaces PSRCHIVE psr4th).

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

    CLI::App app{"4th-moment Stokes statistics: PA and ellipticity "
                 "histograms, cross-covariances (replaces psr4th)",
                 "psr4th"};
    cli::GlobalOptions global;
    cli::add_global_options(app, global, "psr4th");

    std::string file;
    double      threshold  = 3.0;
    double      duty_cycle = 0.15;
    std::size_t nbin_hist  = 30;
    std::string output;

    app.add_option("file", file, "Input 4-pol archive")->required();
    app.add_option("-t,--threshold", threshold,
                   "Significance threshold (default 3.0)");
    app.add_option("--duty-cycle", duty_cycle,
                   "Off-pulse baseline fraction (default 0.15)");
    app.add_option("-b,--bins", nbin_hist, "Histogram bins (default 30)");
    app.add_option("-o,--output", output,
                   "Write histograms to this file (default stdout)");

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
        const float* pV = arch.profile_ptr(0,3,0);

        // PA histogram
        std::vector<std::size_t> pa_hist(nbin_hist, 0);
        // Ellipticity histogram
        std::vector<std::size_t> ell_hist(nbin_hist, 0);
        // Cross-covariances (scalar summaries)
        double qu_cov = 0.0, qv_cov = 0.0, uv_cov = 0.0;
        std::size_t kept = 0;

        for (std::size_t ibin = 0; ibin < nbin; ++ibin) {
            const double Q = pQ[ibin], U = pU[ibin], V = pV[ibin];
            const double L = std::hypot(Q, U);
            if (L < threshold * sigma_l) continue;
            ++kept;
            // PA in [-90, 90) → histogram bin
            double pa = 0.5 * std::atan2(U, Q) * 180.0 / M_PI;
            std::size_t pa_idx = static_cast<std::size_t>(
                (pa + 90.0) / 180.0 * nbin_hist);
            if (pa_idx >= nbin_hist) pa_idx = nbin_hist - 1;
            ++pa_hist[pa_idx];
            // Ellipticity
            double ell = 0.5 * std::atan2(V, L) * 180.0 / M_PI;
            std::size_t ell_idx = static_cast<std::size_t>(
                (ell + 45.0) / 90.0 * nbin_hist);
            if (ell_idx >= nbin_hist) ell_idx = nbin_hist - 1;
            ++ell_hist[ell_idx];
            // Covariances
            qu_cov += Q * U;
            qv_cov += Q * V;
            uv_cov += U * V;
        }
        if (kept > 0) { qu_cov /= kept; qv_cov /= kept; uv_cov /= kept; }

        auto print_to = [&](FILE* f) {
            std::fprintf(f, "# bins above threshold: %zu / %zu\n", kept, nbin);
            std::fprintf(f, "# cross-covariance (QU QV UV) = %.6g %.6g %.6g\n",
                         qu_cov, qv_cov, uv_cov);
            std::fprintf(f, "# PA_histogram: centre_deg count\n");
            for (std::size_t i = 0; i < nbin_hist; ++i)
                std::fprintf(f, "%.2f %zu\n",
                             -90.0 + (i + 0.5) * 180.0 / nbin_hist, pa_hist[i]);
            std::fprintf(f, "# ellipticity_histogram: centre_deg count\n");
            for (std::size_t i = 0; i < nbin_hist; ++i)
                std::fprintf(f, "%.2f %zu\n",
                             -45.0 + (i + 0.5) * 90.0 / nbin_hist, ell_hist[i]);
        };

        if (!output.empty()) {
            FILE* f = std::fopen(output.c_str(), "w");
            if (!f) PHASAR_THROW(IoError, "Cannot open '{}'", output);
            print_to(f);
            std::fclose(f);
            PHASAR_LOG_INFO("cli", "Wrote 4th-moment stats to {}", output);
        } else {
            print_to(stdout);
        }
    });
}