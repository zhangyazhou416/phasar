// psrdm — search for the optimal dispersion measure and/or folding period
// offset (replaces PSRCHIVE pdmp DM sweep and period-offset search).

#include "common.hpp"

#include <cstdio>
#include <string>

#include "phasar/core/error.hpp"
#include "phasar/io/codec.hpp"
#include "phasar/ops/dispersion.hpp"
#include "phasar/ops/dm_search.hpp"
#include "phasar/ops/period_offset.hpp"
#include "phasar/ops/scrunch.hpp"
#include "phasar/pol/stokes.hpp"

int main(int argc, char** argv) {
    using namespace phasar;

    CLI::App app{"Search for the optimal dispersion measure and/or folding "
                 "period offset (replaces pdmp)",
                 "psrdm"};
    cli::GlobalOptions global;
    cli::add_global_options(app, global, "psrdm");

    std::string file;
    double dm_min   = 0.0, dm_max = 1000.0, dm_step = 1.0;
    double p_range  = 0.0, p_step = 0.1; // period offset, µs
    bool   no_dedisperse = false;

    app.add_option("file", file, "Input archive")->required();
    app.add_option("--dm-min", dm_min, "DM search lower bound (default 0)");
    app.add_option("--dm-max", dm_max, "DM search upper bound (default 1000)");
    app.add_option("--dm-step", dm_step, "DM grid step (default 1.0)");
    app.add_option("--period-range", p_range,
                   "Period-offset sweep half-range (µs).  When > 0, also "
                   "search for the best folding-period correction");
    app.add_option("--period-step", p_step,
                   "Period-offset trial step (µs, default 0.1)");
    app.add_flag("--no-dedisperse", no_dedisperse,
                 "Skip dedispersion before the period-offset search");

    return cli::run_app(app, global, argc, argv, [&]() {
        const auto registry = io::CodecRegistry::create_default();
        Archive arch = registry.load(file);

        // ---- DM search --------------------------------------------------
        if (dm_max > dm_min) {
            ops::DmSearchOptions opt;
            opt.dm_min  = dm_min;
            opt.dm_max  = dm_max;
            opt.dm_step = dm_step;
            const auto result = ops::dm_search(arch, opt);

            std::printf("# best_dm = %.4f pc/cm^3, S/N = %.2f (%zu trials)\n",
                        result.best_dm, result.best_snr, result.dm_grid.size());
            for (std::size_t i = 0; i < result.dm_grid.size(); ++i) {
                std::printf("%.4f %.4f\n", result.dm_grid[i], result.snr[i]);
            }
        }

        // ---- Period-offset search ---------------------------------------
        if (p_range > 0.0) {
            ops::PeriodOffsetOptions opt;
            opt.range_us = p_range;
            opt.step_us  = p_step;

            auto trial_arch = arch;
            pol::convert_state(trial_arch, PolState::Intensity);
            ops::pscrunch(trial_arch, false);
            if (!no_dedisperse && !trial_arch.state.dedispersed &&
                trial_arch.meta.centre_freq_mhz > 0.0)
                ops::dedisperse(trial_arch, {false, false});

            const auto results =
                ops::search_period_offset(trial_arch, opt);

            if (!results.empty()) {
                double best_snr = results[0].snr;
                double best_offset = results[0].period_offset_us;
                for (const auto& trial : results) {
                    if (trial.snr > best_snr) {
                        best_snr = trial.snr;
                        best_offset = trial.period_offset_us;
                    }
                }
                std::printf("# best_period_offset = %+.4f µs, S/N = %.2f "
                            "(%zu trials)\n",
                            best_offset, best_snr, results.size());
                for (const auto& trial : results)
                    std::printf("%+.6f %.4f\n", trial.period_offset_us,
                                trial.snr);
            }
        }
    });
}