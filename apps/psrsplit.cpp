#include "common.hpp"

#include <cstdio>
#include <string>

#include "phasar/core/error.hpp"
#include "phasar/io/codec.hpp"
#include "phasar/ops/combine.hpp"

int main(int argc, char** argv) {
    using namespace phasar;

    CLI::App app{"Split an archive along time or frequency (replaces psrsplit)", "psrsplit"};
    cli::GlobalOptions global;
    cli::add_global_options(app, global, "psrsplit");

    std::string input;
    std::string prefix;
    std::size_t nsub      = 0;
    std::size_t nchan     = 0;
    bool        overwrite = false;
    bool        use_f32   = false;

    app.add_option("file", input, "Input archive file")->required();
    app.add_option("-o,--prefix", prefix, "Output filename prefix")->required();
    app.add_option("--nsub", nsub, "Subintegrations per output chunk");
    app.add_option("--nchan", nchan, "Frequency channels per output chunk");
    app.add_flag("-f,--force", overwrite, "Overwrite existing files");
    app.add_flag("--float32", use_f32, "Write amplitudes as IEEE float32");

    return cli::run_app(app, global, argc, argv, [&]() {
        if ((nsub == 0 && nchan == 0) || (nsub > 0 && nchan > 0)) {
            throw Error(ErrorCode::InvalidArgument,
                        "Specify exactly one of --nsub <N> or --nchan <N>");
        }

        const auto registry = io::CodecRegistry::create_default();
        Archive    arch     = registry.load(input);
        auto       chunks =
            (nsub > 0) ? ops::split_time(arch, nsub) : ops::split_freq(arch, nchan);

        io::WriteOptions wopt;
        wopt.overwrite = overwrite;
        wopt.storage   = use_f32 ? io::WriteOptions::StorageType::Float32
                                 : io::WriteOptions::StorageType::Int16Scaled;

        for (std::size_t i = 0; i < chunks.size(); ++i) {
            char suffix[32];
            std::snprintf(suffix, sizeof(suffix), "_%04zu.fits", i);
            registry.save(chunks[i], prefix + suffix, "psrfits", wopt);
        }
        PHASAR_LOG_INFO("cli", "Split {} into {} chunk(s)", input, chunks.size());
    });
}
