// psrfix_single — rotate every profile by half a turn (180° in phase),
// used to fix single-pulse archives where the folding convention placed
// the main pulse at phase 0.5 instead of 0.0 (replaces PSRCHIVE fix_single).

#include "common.hpp"

#include <string>

#include "phasar/core/error.hpp"
#include "phasar/io/codec.hpp"
#include "phasar/ops/rotate.hpp"

int main(int argc, char** argv) {
    using namespace phasar;

    CLI::App app{"Rotate every profile by half a turn (replaces fix_single)",
                 "psrfix_single"};
    cli::GlobalOptions global;
    cli::add_global_options(app, global, "psrfix_single");

    std::string file;
    std::string output;
    bool        overwrite = false;

    app.add_option("file", file, "Input archive")->required();
    app.add_option("-o,--output", output, "Output archive path");
    app.add_flag("-f,--force", overwrite, "Overwrite output if it exists");

    return cli::run_app(app, global, argc, argv, [&]() {
        if (output.empty()) {
            PHASAR_THROW(InvalidArgument, "Specify -o/--output");
        }
        const auto registry = io::CodecRegistry::create_default();
        Archive arch = registry.load(file);

        ops::rotate_phase(arch, 0.5);
        PHASAR_LOG_INFO("cli", "Rotated all profiles by 0.5 turns");

        io::WriteOptions wopt;
        wopt.overwrite = overwrite;
        registry.save(arch, output, "psrfits", wopt);
        PHASAR_LOG_INFO("cli", "Wrote {}", output);
    });
}