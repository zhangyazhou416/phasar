// psrpredict — generate a TEMPO1 polyco phase predictor from a tempo .par
// ephemeris, covering a whole observation.
//
// The ephemeris text comes from --par or from the archive's PSRPARAM table;
// the observatory from --site (built-in table by name) or --site-xyz; the
// planetary ephemeris from --ephemeris (defaults to the vendored de421.bsp).
//
// Outputs:
//   --output <file>   tempo1 polyco.dat-style text
//   --apply <archive> write the POLYCO table back into the archive

#include "common.hpp"
#include "phasar/core/error.hpp"
#include "phasar/io/codec.hpp"
#include "phasar/timing/jpl_ephemeris.hpp"
#include "phasar/timing/par.hpp"
#include "phasar/timing/predict.hpp"

#include <CLI/CLI.hpp>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#ifndef PHASAR_VERSION_STRING
#define PHASAR_VERSION_STRING "0.1.0"
#endif
#ifndef PHASAR_DEFAULT_EPHEMERIS
#define PHASAR_DEFAULT_EPHEMERIS "third_party/ephemeris/de421.bsp"
#endif

namespace {

using namespace phasar;

/// Locate the JPL SPK ephemeris: --ephemeris, $PHASAR_EPHEMERIS, the
/// configured default, then the usual installed share directory.
std::string resolve_ephemeris(const std::string& requested) {
    auto exists = [](const std::string& path) {
        std::ifstream probe(path, std::ios::binary);
        return probe.good();
    };
    if (!requested.empty()) {
        if (!exists(requested)) {
            PHASAR_THROW(IoError, "Ephemeris file '{}' not found", requested);
        }
        return requested;
    }
    if (const char* env = std::getenv("PHASAR_EPHEMERIS")) {
        if (exists(env)) {
            return env;
        }
    }
    if (exists(PHASAR_DEFAULT_EPHEMERIS)) {
        return PHASAR_DEFAULT_EPHEMERIS;
    }
    for (const char* candidate :
         {"/usr/share/phasar/ephemeris/de421.bsp", "/usr/local/share/phasar/ephemeris/de421.bsp",
          "/opt/homebrew/share/phasar/ephemeris/de421.bsp"}) {
        if (exists(candidate)) {
            return candidate;
        }
    }
    PHASAR_THROW(IoError, "No JPL ephemeris found; pass --ephemeris <de421.bsp> or "
                          "set PHASAR_EPHEMERIS");
}

} // namespace

int main(int argc, char** argv) {
    CLI::App app{"Generate a TEMPO1 polyco phase predictor from a .par ephemeris", "psrpredict"};
    cli::GlobalOptions global;
    cli::add_global_options(app, global, "psrpredict");

    std::string archive_path;
    std::string par_path;
    std::string output_path;
    std::string apply_path;
    std::string site_name;
    std::string ephemeris_path;
    int nspan = 120;
    int ncoef = 15;
    double ref_freq = 0.0;
    std::vector<double> xyz;

    app.add_option("archive", archive_path,
                   "Input archive (source of the span, site name and, "
                   "optionally, the PSRPARAM ephemeris)")
        ->required();
    app.add_option("-p,--par", par_path, "tempo .par file (default: archive PSRPARAM)");
    app.add_option("-o,--output", output_path,
                   "Write the TEMPO1 polyco text to this file (default stdout)");
    app.add_option("--apply", apply_path,
                   "Write the generated POLYCO table into this output archive");
    app.add_option("--site", site_name,
                   "Observatory name from the built-in table (default: archive "
                   "telescope)");
    app.add_option("--site-xyz", xyz, "Observatory ITRF coordinates x,y,z in km (overrides --site)")
        ->expected(3);
    app.add_option("--ephemeris", ephemeris_path,
                   "JPL SPK ephemeris (default: vendored de421.bsp or "
                   "$PHASAR_EPHEMERIS)");
    app.add_option("--nspan", nspan, "Polyco block span in minutes (default 120)");
    app.add_option("--ncoef", ncoef, "Coefficients per block, 2..15 (default 15)");
    app.add_option("--freq", ref_freq,
                   "Reference frequency written to the header, MHz "
                   "(default: archive centre frequency)");

    return cli::run_app(app, global, argc, argv, [&]() {
        const auto registry = io::CodecRegistry::create_default();
        Archive archive = registry.load(archive_path);
        archive.validate();

        // ---- ephemeris text --------------------------------------------------
        std::string par_text;
        if (!par_path.empty()) {
            std::ifstream par_in(par_path);
            if (!par_in.is_open()) {
                PHASAR_THROW(IoError, "Cannot open .par file '{}'", par_path);
            }
            std::ostringstream buffer;
            buffer << par_in.rdbuf();
            par_text = buffer.str();
        } else if (archive.meta.ephemeris_par) {
            par_text = *archive.meta.ephemeris_par;
        } else {
            PHASAR_THROW(InvalidState, "No ephemeris text: pass --par or use an archive "
                                       "with PSRPARAM");
        }
        timing::ParFile par = timing::parse_par(par_text);

        // Astrometry may live in the archive header rather than the .par.
        if (par.ra_rad == 0.0 && par.dec_rad == 0.0) {
            par.ra_rad = archive.meta.ra_rad;
            par.dec_rad = archive.meta.dec_rad;
        }
        if (par.ra_rad == 0.0 && par.dec_rad == 0.0) {
            PHASAR_THROW(InvalidState, "No pulsar astrometry: add RAJ/DECJ to the .par");
        }

        // ---- observatory -----------------------------------------------------
        timing::ObservatorySite site;
        if (!xyz.empty()) {
            site = timing::ObservatorySite{"XYZ", xyz[0], xyz[1], xyz[2]};
        } else {
            const std::string name = site_name.empty() ? archive.meta.telescope : site_name;
            site = timing::site_by_name(name);
            if (!site.valid()) {
                PHASAR_THROW(InvalidArgument,
                             "Unknown observatory '{}'; pass --site or "
                             "--site-xyz",
                             name);
            }
        }

        // ---- time span -------------------------------------------------------
        if (archive.nsub() == 0) {
            PHASAR_THROW(InvalidState, "Archive has no subintegrations");
        }
        const MJD start = archive.epochs.front();
        const MJD last = archive.epochs.back();
        const MJD end = last.add_seconds(archive.durations_sec.back());

        // ---- model and predictor ---------------------------------------------
        const std::string ephemeris_file = resolve_ephemeris(ephemeris_path);
        const auto ephemeris = timing::JplEphemeris::from_file(ephemeris_file);
        const timing::TimingModel model(par, site, *ephemeris);

        timing::PolycoOptions options;
        options.ncoef = ncoef;
        options.nspan_minutes = nspan;
        options.ref_freq_mhz =
            ref_freq > 0.0
                ? ref_freq
                : (archive.meta.centre_freq_mhz > 0.0 ? archive.meta.centre_freq_mhz : 1400.0);

        auto rows = timing::generate_polyco(model, start, end, options);
        PHASAR_LOG_INFO("cli",
                        "Generated {} polyco block(s) for {} .. {} "
                        "({} min each, {} coefficients)",
                        rows.size(), start.to_string(6), end.to_string(6), nspan, ncoef);

        const std::string text = timing::format_polyco_text(rows);
        if (output_path.empty()) {
            std::fputs(text.c_str(), stdout);
        } else {
            std::ofstream out(output_path);
            if (!out.is_open()) {
                PHASAR_THROW(IoError, "Cannot open '{}' for writing", output_path);
            }
            out << text;
            PHASAR_LOG_INFO("cli", "Wrote polyco to {}", output_path);
        }

        // ---- optional: attach the POLYCO table to an archive -----------------
        if (!apply_path.empty()) {
            auto& extension = archive.extensions.emplace<PolycoExtension>();
            extension.rows = rows;
            archive.record_history("psrpredict",
                                   "{\"op\":\"predict\",\"blocks\":" + std::to_string(rows.size()) +
                                       ",\"nspan_min\":" + std::to_string(nspan) + "}");
            io::WriteOptions write_options;
            write_options.overwrite = true;
            io::save_archive(archive, apply_path, write_options);
            PHASAR_LOG_INFO("cli", "Wrote archive with POLYCO table to {}", apply_path);
        }
    });
}
