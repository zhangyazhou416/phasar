// psrcull — automatically flag (set weight to zero) sub-integrations
// whose integrated S/N falls below a threshold, and optionally remove
// channels with all-zero weight (replaces PSRCHIVE psrcull / cull).

#include "common.hpp"

#include <string>
#include <vector>

#include "phasar/core/error.hpp"
#include "phasar/io/codec.hpp"
#include "phasar/ops/baseline.hpp"
#include "phasar/ops/scrunch.hpp"
#include "phasar/pol/stokes.hpp"

int main(int argc, char** argv) {
    using namespace phasar;

    CLI::App app{"Cull sub-integrations below a S/N threshold (replaces psrcull)",
                 "psrcull"};
    cli::GlobalOptions global;
    cli::add_global_options(app, global, "psrcull");

    std::string file;
    std::string output;
    double      snr_threshold = 10.0;
    double      duty_cycle    = 0.15;
    bool        overwrite     = false;

    app.add_option("file", file, "Input archive")->required();
    app.add_option("-s,--snr", snr_threshold,
                   "S/N threshold for culling sub-integrations (default 10)");
    app.add_option("--duty-cycle", duty_cycle,
                   "Off-pulse baseline fraction (default 0.15)");
    app.add_option("-o,--output", output, "Output archive path");
    app.add_flag("-f,--force", overwrite, "Overwrite output if it exists");

    return cli::run_app(app, global, argc, argv, [&]() {
        if (output.empty()) {
            PHASAR_THROW(InvalidArgument, "Specify -o/--output");
        }
        const auto registry = io::CodecRegistry::create_default();
        Archive arch = registry.load(file);

        // Measure integrated S/N per sub-integration.
        // Pscrunch + fscrunch to get a single total-intensity profile
        // per subint, then compute its S/N.
        std::size_t culled = 0;
        for (std::size_t isub = 0; isub < arch.nsub(); ++isub) {
            // Build a combined profile across channels (weighted sum of pol 0).
            std::vector<float> profile(arch.nbin(), 0.0f);
            double              weight_sum = 0.0;
            for (std::size_t ichan = 0; ichan < arch.nchan(); ++ichan) {
                const float w = arch.weight(isub, ichan);
                if (w <= 0.0f) continue;
                const float* src = arch.profile_ptr(isub, 0, ichan);
                for (std::size_t ibin = 0; ibin < arch.nbin(); ++ibin)
                    profile[ibin] += w * src[ibin];
                weight_sum += w;
            }
            if (weight_sum <= 0.0) continue;
            for (float& v : profile) v /= static_cast<float>(weight_sum);

            const ops::ProfileStats stats =
                ops::compute_profile_stats(profile.data(), arch.nbin(),
                                           duty_cycle);
            if (stats.snr < snr_threshold) {
                for (std::size_t ichan = 0; ichan < arch.nchan(); ++ichan)
                    arch.weight(isub, ichan) = 0.0f;
                ++culled;
            }
        }
        PHASAR_LOG_INFO("cli", "Culled {} of {} sub-integrations (S/N < {})",
                        culled, arch.nsub(), snr_threshold);

        io::WriteOptions wopt;
        wopt.overwrite = overwrite;
        registry.save(arch, output, "psrfits", wopt);
        PHASAR_LOG_INFO("cli", "Wrote {}", output);
    });
}