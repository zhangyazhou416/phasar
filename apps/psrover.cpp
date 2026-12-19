// psrover — add Gaussian noise to every profile in an archive at a
// specified RMS amplitude, useful for simulating noisier observations
// (replaces PSRCHIVE psrover).

#include "common.hpp"

#include <random>
#include <string>

#include "phasar/core/error.hpp"
#include "phasar/io/codec.hpp"

int main(int argc, char** argv) {
    using namespace phasar;

    CLI::App app{"Add Gaussian noise to profiles (replaces psrover)", "psrover"};
    cli::GlobalOptions global;
    cli::add_global_options(app, global, "psrover");

    std::string file;
    std::string output;
    double      amplitude = 1.0;
    unsigned    seed      = 42;
    bool        overwrite = false;

    app.add_option("file", file, "Input archive")->required();
    app.add_option("-a,--amplitude", amplitude,
                   "Noise RMS amplitude added to each profile bin (default 1.0)");
    app.add_option("--seed", seed, "Random seed (default 42)");
    app.add_option("-o,--output", output, "Output archive path");
    app.add_flag("-f,--force", overwrite, "Overwrite output if it exists");

    return cli::run_app(app, global, argc, argv, [&]() {
        if (output.empty()) {
            PHASAR_THROW(InvalidArgument, "Specify -o/--output");
        }
        const auto registry = io::CodecRegistry::create_default();
        Archive arch = registry.load(file);

        std::mt19937                          rng(seed);
        std::normal_distribution<double>      dist(0.0, amplitude);

        const std::size_t nsub  = arch.nsub();
        const std::size_t npol  = arch.npol();
        const std::size_t nchan = arch.nchan();
        const std::size_t nbin  = arch.nbin();
        for (std::size_t isub = 0; isub < nsub; ++isub)
            for (std::size_t ichan = 0; ichan < nchan; ++ichan) {
                if (arch.weight(isub, ichan) <= 0.0f) continue;
                for (std::size_t ipol = 0; ipol < npol; ++ipol) {
                    float* p = arch.profile_ptr(isub, ipol, ichan);
                    for (std::size_t ibin = 0; ibin < nbin; ++ibin)
                        p[ibin] += static_cast<float>(dist(rng));
                }
            }

        PHASAR_LOG_INFO("cli", "Added noise (ampl={}, seed={}) to {} profile cells",
                        amplitude, seed, nsub * npol * nchan);

        io::WriteOptions wopt;
        wopt.overwrite = overwrite;
        registry.save(arch, output, "psrfits", wopt);
        PHASAR_LOG_INFO("cli", "Wrote {}", output);
    });
}