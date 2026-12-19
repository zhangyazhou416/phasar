// psrstability — measure how the integrated pulse profile changes across
// sub-integrations: compute the RMS of the profile-minus-mean-profile
// residual for each subint, and report the trend (replaces PSRCHIVE
// psrstability).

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

    CLI::App app{"Profile stability vs time (replaces psrstability)",
                 "psrstability"};
    cli::GlobalOptions global;
    cli::add_global_options(app, global, "psrstability");

    std::string file;
    std::string output;

    app.add_option("file", file, "Input archive")->required();
    app.add_option("-o,--output", output,
                   "Write stability table to this file (default stdout)");

    return cli::run_app(app, global, argc, argv, [&]() {
        const auto registry = io::CodecRegistry::create_default();
        Archive arch = registry.load(file);

        pol::convert_state(arch, PolState::Intensity);
        ops::fscrunch(arch);
        ops::pscrunch(arch, false);
        const std::size_t nsub = arch.nsub(), nbin = arch.nbin();

        // Mean profile over all sub-integrations.
        std::vector<double> mean(nbin, 0.0);
        for (std::size_t isub = 0; isub < nsub; ++isub) {
            const float* p = arch.profile_ptr(isub, 0, 0);
            for (std::size_t ibin = 0; ibin < nbin; ++ibin)
                mean[ibin] += p[ibin];
        }
        for (double& v : mean) v /= nsub;

        // Per-subint RMS deviation from the mean.
        auto print_to = [&](FILE* f) {
            std::fprintf(f, "# subint epoch_mjd rms_deviation snr\n");
            for (std::size_t isub = 0; isub < nsub; ++isub) {
                const float* p = arch.profile_ptr(isub, 0, 0);
                double residual_sq = 0.0;
                for (std::size_t ibin = 0; ibin < nbin; ++ibin) {
                    const double d = p[ibin] - mean[ibin];
                    residual_sq += d * d;
                }
                const double rms_dev = std::sqrt(residual_sq / nbin);
                const ops::ProfileStats stats =
                    ops::compute_profile_stats(p, nbin, 0.15);
                std::fprintf(f, "%zu %.10f %.6g %.4g\n",
                             isub, arch.epochs[isub].to_double_days(),
                             rms_dev, stats.snr);
            }
        };

        if (!output.empty()) {
            FILE* f = std::fopen(output.c_str(), "w");
            if (!f) PHASAR_THROW(IoError, "Cannot open '{}'", output);
            print_to(f);
            std::fclose(f);
            PHASAR_LOG_INFO("cli", "Wrote stability table to {}", output);
        } else {
            print_to(stdout);
        }
    });
}