// psrsp — pulsar spectral power: total flux spectrum and bin-by-bin
// spectral slope versus frequency (replaces PSRCHIVE psrsp).
//
// The PSRCHIVE psrsp tool time- and polarisation-scrunches an archive,
// dedisperses it, and then produces two diagnostics:
//
//   1. TOTAL FLUX SPECTRUM — integrated (on-pulse minus off-pulse) flux
//      per frequency channel, shown as a table and optionally plotted.
//
//   2. BIN-BY-BIN SPECTRAL SLOPE — weighted linear fit of the profile
//      amplitude against frequency at every phase bin, revealing how the
//      pulse spectrum evolves across the pulse profile.
//
// This CLI mirrors that workflow and writes the two tables to stdout or
// to <prefix>_total_flux.txt and <prefix>_bin_flux.txt.

#include "common.hpp"

#include <cstdio>
#include <fstream>
#include <string>

#include "phasar/core/error.hpp"
#include "phasar/io/codec.hpp"
#include "phasar/ops/dispersion.hpp"
#include "phasar/ops/scrunch.hpp"
#include "phasar/ops/spectral_power.hpp"
#include "phasar/pol/stokes.hpp"

int main(int argc, char** argv) {
    using namespace phasar;

    CLI::App app{"Pulsar spectral power: total flux spectrum (flux vs "
                 "frequency) and bin-by-bin spectral slope (replaces psrsp)",
                 "psrsp"};
    cli::GlobalOptions global;
    cli::add_global_options(app, global, "psrsp");

    std::string file;
    std::string output_prefix;
    double      duty_cycle = 0.15;

    app.add_option("file", file, "Input archive")->required();
    app.add_option("-o,--output", output_prefix,
                   "Output file prefix (writes <prefix>_total_flux.txt and "
                   "<prefix>_bin_flux.txt instead of printing to stdout)");
    app.add_option("-d,--duty-cycle", duty_cycle,
                   "Off-pulse baseline fraction of phase (default 0.15)");

    return cli::run_app(app, global, argc, argv, [&]() {
        const auto registry = io::CodecRegistry::create_default();
        Archive arch = registry.load(file);

        const std::size_t nsub0  = arch.nsub();
        const std::size_t npol0  = arch.npol();
        const std::size_t nchan0 = arch.nchan();
        const std::size_t nbin0  = arch.nbin();

        PHASAR_LOG_INFO("cli",
                        "psrsp: loaded {} ({} sub, {} pol, {} chan, {} bins)",
                        file, nsub0, npol0, nchan0, nbin0);

        // Pre-processing matching PSRCHIVE psrsp: collapse to a single
        // total-intensity pulse profile and align the channels in phase
        // through dedispersion.
        PHASAR_LOG_DEBUG("cli", "psrsp: converting to total intensity …");
        pol::convert_state(arch, PolState::Intensity);
        PHASAR_LOG_DEBUG("cli", "psrsp: time-scrunching …");
        ops::tscrunch(arch);
        PHASAR_LOG_DEBUG("cli", "psrsp: polarisation-scrunching …");
        ops::pscrunch(arch);

        if (!arch.state.dedispersed) {
            PHASAR_LOG_DEBUG("cli", "psrsp: dedispersing (DM={:.4f}) …",
                             arch.state.dm);
            ops::dedisperse(arch);
        } else {
            PHASAR_LOG_DEBUG("cli", "psrsp: archive already dedispersed");
        }

        PHASAR_LOG_INFO("cli",
                        "psrsp: pre-processing done — computing spectral power "
                        "on a {} bin × {} channel archive",
                        arch.nbin(), arch.nchan());

        // Compute the two spectral-power products.
        const auto total = ops::total_flux_spectrum(arch, duty_cycle);
        const auto bins  = ops::bin_flux_spectrum(arch, duty_cycle);

        PHASAR_LOG_INFO("cli",
                        "psrsp: total flux spectrum: {} channels; "
                        "bin-by-bin slope: {} phase bins",
                        total.size(), bins.size());

        auto write_spectrum = [&](std::ostream& out) {
            out.precision(8);
            out << "# total_flux_spectrum: freq flux flux_error\n";
            for (const ops::TotalFluxEstimate& entry : total) {
                char line[192];
                std::snprintf(line, sizeof(line), "%.6f %.6g %.6g\n",
                              entry.frequency_mhz, entry.flux, entry.flux_error);
                out << line;
            }
            out << "# bin_flux_spectrum: phase slope slope_error intercept\n";
            for (const ops::BinFluxSlope& bin : bins) {
                char line[192];
                std::snprintf(line, sizeof(line), "%.6f %.6g %.6g %.6g\n",
                              bin.phase, bin.slope, bin.slope_error, bin.intercept);
                out << line;
            }
        };

        if (!output_prefix.empty()) {
            // Write the two spectra into separate text files.
            std::ofstream out_total(output_prefix + "_total_flux.txt");
            if (!out_total.is_open()) {
                PHASAR_THROW(IoError,
                             "Cannot open output file '{}_total_flux.txt'",
                             output_prefix);
            }
            out_total.precision(8);
            out_total << "# total_flux_spectrum: freq flux flux_error\n";
            for (const ops::TotalFluxEstimate& entry : total) {
                char line[192];
                std::snprintf(line, sizeof(line), "%.6f %.6g %.6g\n",
                              entry.frequency_mhz, entry.flux, entry.flux_error);
                out_total << line;
            }

            std::ofstream out_bin(output_prefix + "_bin_flux.txt");
            if (!out_bin.is_open()) {
                PHASAR_THROW(IoError,
                             "Cannot open output file '{}_bin_flux.txt'",
                             output_prefix);
            }
            out_bin.precision(8);
            out_bin << "# bin_flux_spectrum: phase slope slope_error intercept\n";
            for (const ops::BinFluxSlope& bin : bins) {
                char line[192];
                std::snprintf(line, sizeof(line), "%.6f %.6g %.6g %.6g\n",
                              bin.phase, bin.slope, bin.slope_error, bin.intercept);
                out_bin << line;
            }
            PHASAR_LOG_INFO("cli",
                            "psrsp: wrote total flux spectrum → '{}_total_flux.txt' "
                            "and bin-by-bin slopes → '{}_bin_flux.txt'",
                            output_prefix, output_prefix);
        } else {
            write_spectrum(std::cout);
            PHASAR_LOG_DEBUG("cli",
                             "psrsp: wrote {} total-flux entries and {} "
                             "bin-slope entries to stdout",
                             total.size(), bins.size());
        }
    });
}