// psrdnu — search for the frequency offset that maximises the integrated
// profile S/N by re-dedispersing at trial frequency grids (replaces PSRCHIVE
// psrdnu). This is equivalent to a fine DM search or a correction for an
// inaccurate receiver frequency calibration.
//
// At every trial the channel centre frequencies are shifted by a small step
// covering one channel bandwidth, the archive is re-dedispersed with the new
// grid and frequency-scrunched, and the integrated S/N of the resulting
// profile is recorded.  The sweep finds the smallest frequency offset that
// makes the pulse sharpest and therefore identifies systematic frequency
// errors.

#include "common.hpp"

#include <cstdio>
#include <string>

#include "phasar/core/error.hpp"
#include "phasar/io/codec.hpp"
#include "phasar/ops/frequency_offset.hpp"
#include "phasar/ops/scrunch.hpp"
#include "phasar/pol/stokes.hpp"

int main(int argc, char** argv) {
    using namespace phasar;

    CLI::App app{"Search for the frequency offset that maximises the "
                 "integrated S/N (replaces psrdnu)",
                 "psrdnu"};
    cli::GlobalOptions global;
    cli::add_global_options(app, global, "psrdnu");

    std::string file;
    int         ntrial = 100;
    double      duty_cycle = 0.15;

    app.add_option("file", file, "Input archive")->required();
    app.add_option("-n,--trials", ntrial,
                   "Number of trial frequency steps (default 100, covering "
                   "±0.5 channel bandwidth)");
    app.add_option("-d,--duty-cycle", duty_cycle,
                   "Off-pulse baseline fraction of phase (default 0.15)");

    return cli::run_app(app, global, argc, argv, [&]() {
        const auto registry = io::CodecRegistry::create_default();
        Archive arch = registry.load(file);

        // Pre-processing: total intensity, single time and polarisation
        // integration (the S/N of the combined profile drives the sweep).
        pol::convert_state(arch, PolState::Intensity);
        ops::tscrunch(arch);
        ops::pscrunch(arch);

        PHASAR_LOG_INFO("cli",
                        "psrdnu: loaded {} ({} channels, {} bins, centre={:.2f} MHz, "
                        "bw={:.2f} MHz), {} trials over ±{:g} MHz",
                        file, arch.nchan(), arch.nbin(),
                        arch.meta.centre_freq_mhz, arch.meta.bandwidth_mhz,
                        ntrial,
                        0.5 * arch.meta.bandwidth_mhz / arch.nchan());

        ops::FrequencyOffsetOptions options;
        options.ntrial = ntrial;
        options.baseline_duty_cycle = duty_cycle;
        const auto trials = ops::search_frequency_offset(arch, options);

        std::printf("# frequency_offset snr\n");
        for (const ops::FrequencyOffsetTrial& trial : trials) {
            std::printf("%.6f %.6g\n", trial.frequency_mhz, trial.snr);
        }

        PHASAR_LOG_INFO("cli",
                        "psrdnu: {} trials written to stdout", trials.size());
    });
}