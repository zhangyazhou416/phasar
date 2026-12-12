#include "common.hpp"

#include <cstdio>
#include <string>

#include "phasar/core/error.hpp"
#include "phasar/io/codec.hpp"
#include "phasar/ops/dm_search.hpp"

int main(int argc, char** argv) {
    using namespace phasar;

    CLI::App app{"Search for the optimal dispersion measure (replaces pdmp DM sweep)",
                 "psrdm"};
    cli::GlobalOptions global;
    cli::add_global_options(app, global, "psrdm");

    std::string file;
    double dm_min = 0.0, dm_max = 1000.0, dm_step = 1.0;

    app.add_option("file", file, "Input archive")->required();
    app.add_option("--dm-min", dm_min, "Search range lower bound (default 0)");
    app.add_option("--dm-max", dm_max, "Search range upper bound (default 1000)");
    app.add_option("--dm-step", dm_step, "Grid step (default 1.0)");

    return cli::run_app(app, global, argc, argv, [&]() {
        const auto registry = io::CodecRegistry::create_default();
        const Archive arch = registry.load(file);

        ops::DmSearchOptions opt;
        opt.dm_min = dm_min;
        opt.dm_max = dm_max;
        opt.dm_step = dm_step;
        const auto result = ops::dm_search(arch, opt);

        std::printf("# best_dm = %.4f pc/cm^3, S/N = %.2f (%zu trials)\n",
                    result.best_dm, result.best_snr, result.dm_grid.size());
        for (std::size_t i = 0; i < result.dm_grid.size(); ++i) {
            std::printf("%.4f %.4f\n", result.dm_grid[i], result.snr[i]);
        }
    });
}
