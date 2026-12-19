// psrflux — produce a dynamic spectrum (flux density versus time and
// frequency) from an archive by fitting every profile against a standard
// profile (replaces PSRCHIVE psrflux).

#include "common.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

#include "phasar/core/error.hpp"
#include "phasar/io/codec.hpp"
#include "phasar/ops/dispersion.hpp"
#include "phasar/ops/dynamic_spectrum.hpp"
#include "phasar/ops/profile_stats.hpp"
#include "phasar/ops/rotate.hpp"
#include "phasar/pol/stokes.hpp"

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
    CLI::App app{"Produce a dynamic spectrum (flux versus time and frequency) from "
                 "an archive (replaces psrflux)",
                 "psrflux"};
    cli::GlobalOptions global;
    cli::add_global_options(app, global, "psrflux");

    std::string file;
    std::string standard_file;
    std::string output;
    std::string ext = "ds";
    std::string align = "global";
    double duty_cycle = 0.15;

    app.add_option("file", file, "Input archive")->required();
    app.add_option("-s,--standard", standard_file,
                   "Standard profile archive (default: the input archive's own "
                   "integrated profile)");
    app.add_option("-o,--output", output,
                   "Output text file (default: <input>.<ext>)");
    app.add_option("-e,--ext", ext,
                   "Extension appended to the input filename (default ds)");
    app.add_option("-a,--align", align,
                   "Alignment: global (dedisperse and align the standard once, "
                   "default), each (fit the shift of every profile), none "
                   "(dedisperse only, no shift fit)");
    app.add_option("--duty-cycle", duty_cycle,
                   "Off-pulse baseline fraction of the standard (default 0.15)");

    return cli::run_app(app, global, argc, argv, [&]() {
        const std::string mode = lower(align);
        if (mode != "global" && mode != "each" && mode != "none") {
            PHASAR_THROW(InvalidArgument,
                         "Unknown alignment '{}' (use global, each or none)", align);
        }
        const auto registry = io::CodecRegistry::create_default();
        Archive arch = registry.load(file);
        pol::convert_state(arch, PolState::Intensity);

        // Global and no-alignment modes compare profiles at a common
        // reference frequency, so dedisperse a working copy first.
        if (mode != "each" && !arch.state.dedispersed) {
            ops::dedisperse(arch);
        }

        // Standard profile: explicit archive or the archive's own integrated
        // profile.
        std::vector<float> standard;
        if (!standard_file.empty()) {
            Archive standard_archive = registry.load(standard_file);
            pol::convert_state(standard_archive, PolState::Intensity);
            standard = ops::integrated_profile(standard_archive);
        } else {
            standard = ops::integrated_profile(arch);
        }
        if (standard.size() != arch.nbin()) {
            PHASAR_THROW(InvalidArgument,
                         "Standard profile has {} bins but archive has {}",
                         standard.size(), arch.nbin());
        }

        ops::DynamicSpectrumOptions options;
        options.baseline_duty_cycle = duty_cycle;
        options.fit_shift = (mode == "each");
        if (mode == "global") {
            // Align the standard once with the archive's integrated profile.
            const std::vector<float> integrated = ops::integrated_profile(arch);
            const double shift = ops::estimate_profile_shift_turns(
                integrated.data(), standard.data(), arch.nbin());
            ops::rotate_profile(standard.data(), arch.nbin(), -shift);
        }

        const ops::DynamicSpectrumResult spectrum =
            ops::dynamic_spectrum(arch, standard, options);

        const std::string output_path =
            output.empty() ? (file + "." + ext) : output;
        std::ofstream out(output_path);
        if (!out.is_open()) {
            PHASAR_THROW(IoError, "Cannot open '{}' for writing", output_path);
        }
        out << "# Dynamic spectrum computed by psrflux\n";
        out << "# Data file: " << file << "\n";
        out << "# Standard: " << (standard_file.empty() ? "self" : standard_file)
            << "\n";
        out << "# Alignment: " << mode << "\n";
        out << "# Flux method: standard profile least squares\n";
        out << "# Flux units: " << to_string(arch.state.flux_scale) << "\n";
        out << "# MJD0: " << arch.meta.start_epoch.to_string(10) << "\n";
        out << "# Data columns:\n";
        out << "# isub ichan time(min) freq(MHz) flux flux_err\n";
        for (std::size_t isub = 0; isub < spectrum.nsub; ++isub) {
            for (std::size_t ichan = 0; ichan < spectrum.nchan; ++ichan) {
                const ops::DynamicSpectrumCell& cell = spectrum.at(isub, ichan);
                const double flux = cell.valid ? cell.flux : 0.0;
                const double error = cell.valid ? cell.flux_error : 0.0;
                char line[256];
                std::snprintf(line, sizeof(line), "%4zu %4zu %10.4f %12.6f %+.6e %+.6e\n",
                              isub, ichan, spectrum.time_minutes[isub],
                              spectrum.frequency_mhz[ichan], flux, error);
                out << line;
            }
        }
        PHASAR_LOG_INFO("cli",
                        "Wrote dynamic spectrum ({} x {} cells, alignment={}) to {}",
                        spectrum.nsub, spectrum.nchan, mode, output_path);
    });
}