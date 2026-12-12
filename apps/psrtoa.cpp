#include "common.hpp"

#include <fstream>
#include <string>
#include <vector>

#include "phasar/core/error.hpp"
#include "phasar/io/codec.hpp"
#include "phasar/timing/predictor.hpp"
#include "phasar/timing/toa.hpp"

int main(int argc, char** argv) {
    using namespace phasar;

    CLI::App app{"Measure pulse times-of-arrival with Fourier-domain template matching "
                 "(replaces pat)",
                 "psrtoa"};
    cli::GlobalOptions global;
    cli::add_global_options(app, global, "psrtoa");

    std::vector<std::string> files;
    std::string              template_file;
    std::string              output_path;
    std::string              format_str = "tempo2";
    std::size_t              max_harmonic = 0;
    double                   baseline_duty_cycle = 0.15;
    bool                     no_backend_delay = false;

    app.add_option("files", files, "Input archive file(s)")->required();
    app.add_option("-s,--template", template_file,
                   "Standard/template archive (frequency+time scrunched internally)")
        ->required();
    app.add_option("-o,--output", output_path,
                   "Output .tim path (omit to print to stdout)");
    app.add_option("--format", format_str, "Output .tim format: tempo2 | format1 (default tempo2)");
    app.add_option("-n,--harmonics", max_harmonic,
                   "Use up to N Fourier harmonics (0 = all, default)");
    app.add_option("--duty-cycle", baseline_duty_cycle,
                   "Off-pulse fraction for error bars (default 0.15)");
    app.add_flag("--no-be-delay", no_backend_delay, "Do not add PSRFITS BE_DELAY to arrival times");

    return cli::run_app(app, global, argc, argv, [&]() {
        const auto registry = io::CodecRegistry::create_default();

        // The template is reduced to one total-intensity profile; its nbin
        // must match every observation (checked inside compute_toas).
        const Archive template_archive = registry.load(template_file);
        const std::vector<float> template_profile = timing::make_template_profile(template_archive);

        timing::ToaOptions options;
        options.max_harmonic        = max_harmonic;
        options.baseline_duty_cycle = baseline_duty_cycle;
        options.apply_backend_delay = !no_backend_delay;

        std::vector<timing::ToaEntry> all_toas;
        for (const auto& file : files) {
            const Archive observation = registry.load(file);
            auto toas = timing::compute_toas(observation, template_profile.data(),
                                             template_profile.size(), options);
            all_toas.insert(all_toas.end(), toas.begin(), toas.end());
        }

        const std::string tim_text = timing::format_tim(all_toas, format_str);
        if (output_path.empty()) {
            std::fputs(tim_text.c_str(), stdout);  // stdout stays reserved for data.
        } else {
            std::ofstream out(output_path);
            if (!out.is_open()) {
                throw Error(ErrorCode::IoError,
                            "Cannot open .tim output file: " + output_path);
            }
            out << tim_text;
            PHASAR_LOG_INFO("cli", "Wrote {} TOA(s) to {}", all_toas.size(), output_path);
        }
    });
}
