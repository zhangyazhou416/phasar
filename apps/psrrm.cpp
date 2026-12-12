#include "common.hpp"

#include <filesystem>
#include <string>

#include "phasar/core/error.hpp"
#include "phasar/io/codec.hpp"
#include "phasar/pol/faraday.hpp"
#include "phasar/pol/stokes.hpp"

int main(int argc, char** argv) {
    using namespace phasar;

    CLI::App app{"Search for the rotation measure and/or apply Faraday correction "
                 "(replaces rmfit / pam --defaray)",
                 "psrrm"};
    cli::GlobalOptions global;
    cli::add_global_options(app, global, "psrrm");

    std::string file;
    std::string output;
    bool        in_place  = false;
    bool        overwrite = false;
    double      rm_fixed  = 0.0;
    double      rm_min    = -2000.0;
    double      rm_max    = 2000.0;
    double      rm_step   = 1.0;
    double      ref_freq  = 0.0;

    app.add_option("file", file, "Input 4-pol archive")->required();
    app.add_option("-o,--output", output, "Corrected archive path");
    app.add_flag("-m,--in-place", in_place, "Modify input file in place");
    app.add_flag("-f,--force", overwrite, "Overwrite output file if it exists");
    app.add_option("--rm", rm_fixed, "Skip the search and apply this RM (rad m^-2)");
    app.add_option("--rm-min", rm_min, "Search range lower bound (default -2000)");
    app.add_option("--rm-max", rm_max, "Search range upper bound (default 2000)");
    app.add_option("--rm-step", rm_step, "Search grid step (default 1.0)");
    app.add_option("--ref-freq", ref_freq, "Correction reference frequency (MHz; default band centre)");

    return cli::run_app(app, global, argc, argv, [&]() {
        const auto registry = io::CodecRegistry::create_default();
        Archive arch = registry.load(file);

        pol::convert_state(arch, PolState::Stokes);

        double rm = 0.0;
        if (app.get_option("--rm")->count() == 0) {
            pol::RmSynthesisOptions synth;
            synth.rm_min  = rm_min;
            synth.rm_max  = rm_max;
            synth.rm_step = rm_step;
            const pol::RmSynthesisResult result = pol::rm_synthesis(arch, synth);
            rm = result.best_rm;
            std::printf("# rm_synthesis: best_rm = %.3f rad/m^2 (peak |L| = %.4g, "
                        "channels = %zu)\n",
                        result.best_rm, result.peak_amplitude, result.channels_used);
        } else {
            rm = rm_fixed;
        }

        pol::DefaradayOptions defaraday_options;
        defaraday_options.rm          = rm;
        if (ref_freq > 0.0) {
            defaraday_options.ref_freq_mhz = ref_freq;
        }
        pol::defaraday(arch, defaraday_options);

        std::printf("# applied_rm = %.3f rad/m^2, reference = %.3f MHz\n",
                    arch.state.applied_rm, arch.state.applied_rm_ref_mhz);

        if (in_place || !output.empty()) {
            io::WriteOptions write_options;
            write_options.overwrite = in_place || overwrite;
            const std::filesystem::path dst =
                in_place ? std::filesystem::path(file) : std::filesystem::path(output);
            if (in_place) {
                const std::filesystem::path tmp = dst.string() + ".phasar_tmp";
                write_options.overwrite         = true;
                registry.save(arch, tmp, "psrfits", write_options);
                std::filesystem::rename(tmp, dst);
            } else {
                registry.save(arch, dst, "psrfits", write_options);
            }
            PHASAR_LOG_INFO("cli", "RM-corrected archive written to {}", dst.string());
        }
    });
}
