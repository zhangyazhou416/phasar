// psrreslice — shift the phase of every profile in an archive by a constant
// phase offset (replaces PSRCHIVE reslice).  This is a thin wrapper around
// ops::rotate_phase.

#include "common.hpp"

#include <string>

#include "phasar/core/error.hpp"
#include "phasar/io/codec.hpp"
#include "phasar/ops/rotate.hpp"

int main(int argc, char** argv) {
    using namespace phasar;

    CLI::App app{"Shift every profile by a constant phase offset (replaces reslice)",
                 "psrreslice"};
    cli::GlobalOptions global;
    cli::add_global_options(app, global, "psrreslice");

    std::string file;
    std::string output;
    double      shift_turns = 0.0;
    bool        in_place    = false;
    bool        overwrite   = false;

    app.add_option("file", file, "Input archive")->required();
    app.add_option("-p,--phase", shift_turns,
                   "Phase shift in turns (positive = pulse moves left / earlier)")
        ->required();
    app.add_option("-o,--output", output, "Output archive path");
    app.add_flag("-m,--in-place", in_place, "Modify the input archive in place");
    app.add_flag("-f,--force", overwrite, "Overwrite output file if it exists");

    return cli::run_app(app, global, argc, argv, [&]() {
        if (output.empty() && !in_place) {
            PHASAR_THROW(InvalidArgument,
                         "Specify -o/--output or -m/--in-place");
        }
        const auto registry = io::CodecRegistry::create_default();
        Archive arch = registry.load(file);

        PHASAR_LOG_INFO("cli",
                        "psrreslice: rotating {} by {:.6f} turns", file, shift_turns);
        ops::rotate_phase(arch, shift_turns);

        io::WriteOptions write_opts;
        write_opts.overwrite = overwrite || in_place;
        if (in_place) {
            registry.save(arch, file, "psrfits", write_opts);
            PHASAR_LOG_INFO("cli", "psrreslice: updated {} in place", file);
        } else {
            registry.save(arch, output, "psrfits", write_opts);
            PHASAR_LOG_INFO("cli", "psrreslice: wrote {}", output);
        }
    });
}