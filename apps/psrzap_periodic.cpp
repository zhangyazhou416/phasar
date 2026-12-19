// psrzap_periodic — detect and flag periodic phase-bin spikes (narrow
// features that repeat at a fixed phase across sub-integrations) by
// comparing each phase bin's RMS across channels against the median
// channel RMS (replaces PSRCHIVE zap_periodic_spikes).

#include "common.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "phasar/core/error.hpp"
#include "phasar/io/codec.hpp"

int main(int argc, char** argv) {
    using namespace phasar;

    CLI::App app{"Flag periodic phase-bin spikes (replaces zap_periodic_spikes)",
                 "psrzap_periodic"};
    cli::GlobalOptions global;
    cli::add_global_options(app, global, "psrzap_periodic");

    std::string file;
    std::string output;
    double      threshold  = 5.0;
    bool        overwrite  = false;

    app.add_option("file", file, "Input archive")->required();
    app.add_option("-t,--threshold", threshold,
                   "RMS ratio threshold (default 5.0)");
    app.add_option("-o,--output", output, "Output archive path");
    app.add_flag("-f,--force", overwrite, "Overwrite output if it exists");

    return cli::run_app(app, global, argc, argv, [&]() {
        if (output.empty()) {
            PHASAR_THROW(InvalidArgument, "Specify -o/--output");
        }
        const auto    registry = io::CodecRegistry::create_default();
        Archive       arch = registry.load(file);
        const std::size_t nsub = arch.nsub(), nchan = arch.nchan(),
                           nbin = arch.nbin();

        // Per-phase-bin RMS of the profile amplitude across all channels
        // and sub-integrations.
        std::vector<double> bin_rms(nbin, 0.0);
        std::vector<double> bin_mean(nbin, 0.0);
        std::size_t count = 0;
        for (std::size_t isub = 0; isub < nsub; ++isub)
            for (std::size_t ichan = 0; ichan < nchan; ++ichan) {
                if (arch.weight(isub, ichan) <= 0.0f) continue;
                const float* p = arch.profile_ptr(isub, 0, ichan);
                for (std::size_t ibin = 0; ibin < nbin; ++ibin) {
                    const double v = p[ibin];
                    bin_mean[ibin] += v;
                    bin_rms[ibin]  += v * v;
                }
                ++count;
            }
        if (count == 0) return;
        std::vector<double> rms_values;
        for (std::size_t ibin = 0; ibin < nbin; ++ibin) {
            bin_mean[ibin] /= count;
            bin_rms[ibin] =
                std::sqrt(bin_rms[ibin] / count - bin_mean[ibin] * bin_mean[ibin]);
            rms_values.push_back(bin_rms[ibin]);
        }
        // Median RMS: robust baseline for "normal" bins.
        std::nth_element(rms_values.begin(),
                         rms_values.begin() + rms_values.size() / 2,
                         rms_values.end());
        const double median_rms = rms_values[rms_values.size() / 2];

        // Flag bins where the RMS exceeds the threshold × median.
        std::size_t flagged = 0;
        for (std::size_t isub = 0; isub < nsub; ++isub)
            for (std::size_t ichan = 0; ichan < nchan; ++ichan) {
                if (arch.weight(isub, ichan) <= 0.0f) continue;
                float* p = arch.profile_ptr(isub, 0, ichan);
                for (std::size_t ibin = 0; ibin < nbin; ++ibin) {
                    if (bin_rms[ibin] > threshold * median_rms) {
                        p[ibin] = 0.0f;
                        ++flagged;
                    }
                }
            }
        PHASAR_LOG_INFO("cli",
                        "Flagged {} periodic spike cells ({} of {} bins "
                        "exceeded {}× median RMS)",
                        flagged,
                        std::count_if(bin_rms.begin(), bin_rms.end(),
                            [&](double v){ return v > threshold * median_rms; }),
                        nbin, threshold);

        io::WriteOptions wopt;
        wopt.overwrite = overwrite;
        registry.save(arch, output, "psrfits", wopt);
        PHASAR_LOG_INFO("cli", "Wrote {}", output);
    });
}