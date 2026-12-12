#include "common.hpp"

#include <filesystem>
#include <string>

#include "phasar/core/error.hpp"
#include "phasar/io/codec.hpp"
#include "phasar/pol/calibrator.hpp"

int main(int argc, char** argv) {
    using namespace phasar;

    CLI::App app{"Noise-diode single-axis calibration: estimate feed gain/phase from a "
                 "CAL observation and correct a pulsar archive (replaces part of pac)",
                 "psrcal"};
    cli::GlobalOptions global;
    cli::add_global_options(app, global, "psrcal");

    std::string pulsar_file;
    std::string cal_on_file;
    std::string cal_off_file;
    std::string output;
    bool        in_place  = false;
    bool        overwrite = false;
    bool        estimate_only = false;
    double      duty_cycle    = 0.15;

    app.add_option("file", pulsar_file, "Pulsar archive to calibrate")->required();
    app.add_option("--cal", cal_on_file, "CAL observation (diode ON)")->required();
    app.add_option("--cal-off", cal_off_file,
                   "CAL off observation (omit if --cal is already diode-differenced)");
    app.add_option("-o,--output", output, "Calibrated archive path");
    app.add_flag("-m,--in-place", in_place, "Modify pulsar archive in place");
    app.add_flag("-f,--force", overwrite, "Overwrite output file if it exists");
    app.add_flag("--estimate-only", estimate_only,
                 "Only print the per-channel solution (JSON lines to stdout)");
    app.add_option("--duty-cycle", duty_cycle, "Off-pulse fraction (default 0.15)");

    return cli::run_app(app, global, argc, argv, [&]() {
        const auto registry = io::CodecRegistry::create_default();

        const Archive cal_on  = registry.load(cal_on_file);
        Archive       cal_off = cal_on;
        if (!cal_off_file.empty()) {
            cal_off = registry.load(cal_off_file);
        }

        pol::SingleAxisOptions options;
        options.baseline_duty_cycle = duty_cycle;
        const auto correction = pol::estimate_single_axis(cal_on, cal_off, options);

        if (estimate_only) {
            std::printf("# channel differential_gain differential_phase_rad\n");
            for (std::size_t i = 0; i < correction.size(); ++i) {
                std::printf("%zu %.6f %.6f\n", i, correction[i].differential_gain,
                            correction[i].differential_phase);
            }
            return;
        }

        if (output.empty() && !in_place) {
            throw Error(ErrorCode::InvalidArgument,
                        "Specify -o/--output, -m/--in-place, or --estimate-only");
        }

        Archive pulsar = registry.load(pulsar_file);
        pol::apply_single_axis(pulsar, correction);

        io::WriteOptions write_options;
        write_options.overwrite = in_place || overwrite;
        const std::filesystem::path dst =
            in_place ? std::filesystem::path(pulsar_file) : std::filesystem::path(output);
        if (in_place) {
            const std::filesystem::path tmp = dst.string() + ".phasar_tmp";
            write_options.overwrite         = true;
            registry.save(pulsar, tmp, "psrfits", write_options);
            std::filesystem::rename(tmp, dst);
        } else {
            registry.save(pulsar, dst, "psrfits", write_options);
        }
        PHASAR_LOG_INFO("cli", "Single-axis calibrated archive written to {}", dst.string());
    });
}
