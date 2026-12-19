// psrspa — single-pulse analysis: measure the flux of every sub-integration
// as one pulse, detect giant pulses and print the flux probability histogram
// (replaces PSRCHIVE spa).

#include "common.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <string>
#include <vector>

#include "phasar/core/error.hpp"
#include "phasar/io/codec.hpp"
#include "phasar/ops/single_pulse.hpp"

namespace {

using namespace phasar;

std::string lower(std::string value) {
    for (char& ch : value) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return value;
}

} // namespace

int main(int argc, char** argv) {
    CLI::App app{"Single-pulse analysis: giant-pulse detection and flux "
                 "probability histogram (replaces spa)",
                 "psrspa"};
    cli::GlobalOptions global;
    cli::add_global_options(app, global, "psrspa");

    std::vector<std::string> files;
    std::string method = "total";
    double      factor = 5.0;
    double      norm = 0.0;
    double      offset = 0.0;
    double      phase = 0.0;
    double      width = 0.0;
    double      duty_cycle = 0.15;
    std::size_t bins = 30;
    bool        log_scale = false;

    app.add_option("files", files, "Input archive file(s)")->required();
    app.add_option("-m,--method", method,
                   "Flux measurement: total (default), peak, phase (fixed phase window)");
    app.add_option("-g,--factor", factor,
                   "Giant-pulse threshold in units of the mean flux (default 5)");
    app.add_option("-n,--norm", norm,
                   "Flux normalisation (default: mean flux of the pulses)");
    app.add_option("--offset", offset,
                   "Additive offset applied to the normalised fluxes (e.g. a noise "
                   "baseline; default 0)");
    app.add_option("-p,--phase", phase,
                   "Phase centre (turns, 0..1) for peak windows and phase mode");
    app.add_option("-w,--width", width,
                   "Phase window width in turns (required in phase mode; optional "
                   "for peak)");
    app.add_option("-b,--bins", bins, "Histogram bins (default 30)");
    app.add_flag("-l,--log", log_scale,
                 "Histogram the log of the positive normalised fluxes");
    app.add_option("--duty-cycle", duty_cycle,
                   "Off-pulse baseline fraction of phase (default 0.15)");

    return cli::run_app(app, global, argc, argv, [&]() {
        const std::string method_lower = lower(method);
        ops::SinglePulseOptions options;
        options.baseline_duty_cycle = duty_cycle;
        options.phase_centre = phase;
        options.window_turns = width;
        if (method_lower == "total") {
            options.method = ops::PulseFluxMethod::Total;
        } else if (method_lower == "peak") {
            options.method = ops::PulseFluxMethod::Peak;
        } else if (method_lower == "phase" || method_lower == "fixed-phase") {
            options.method = ops::PulseFluxMethod::FixedPhase;
        } else {
            PHASAR_THROW(InvalidArgument,
                         "Unknown flux method '{}' (use total, peak or phase)", method);
        }

        const auto registry = io::CodecRegistry::create_default();
        for (const std::string& file : files) {
            const Archive arch = registry.load(file);
            const auto pulses = ops::measure_single_pulses(arch, options);
            const auto giants = ops::find_giant_pulses(pulses, factor, norm, offset);
            const auto histogram = ops::pulse_flux_histogram(
                giants.normalised_flux, bins, 0.0, 0.0, log_scale);

            std::printf("# file: %s pulses: %zu mean_flux: %.6g detection_threshold: "
                        "%.6g giants: %zu\n",
                        file.c_str(), pulses.size(), giants.mean_flux,
                        giants.threshold, giants.giant_indices.size());
            std::printf("# giant pulses: subint raw_flux normalised_flux phase noise\n");
            for (std::size_t index : giants.giant_indices) {
                const ops::SinglePulseMeasurement& pulse = pulses[index];
                std::printf("%zu %.6g %.6g %.6f %.6g\n", pulse.subint, pulse.flux,
                            giants.normalised_flux[index], pulse.phase, pulse.noise);
            }
            std::printf("# histogram: centre probability error\n");
            for (const ops::HistogramBin& bin : histogram) {
                std::printf("%.6g %.6g %.6g\n", bin.centre, bin.probability,
                            bin.error);
            }
        }
    });
}