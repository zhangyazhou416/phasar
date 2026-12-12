// psrfit — fit timing-model corrections (offset, F0, F1, DM) to measured
// TOAs and update a tempo .par ephemeris (replaces the "fit" step of the
// tempo workflow).
//
// Two input modes:
//   1. archives + template (like psrtoa): TOAs are measured internally with
//      Fourier-domain template matching;
//   2. --tim <file.tim>: TOAs are read from a tempo2 / FORMAT 1 .tim file.
//
// The fit minimises the post-fit residuals against a phase predictor taken
// from the observation archive (POLYCO or T2PREDICT). Use --par to supply
// the .par text when it should come from a file instead of the archive.

#include "common.hpp"
#include "phasar/core/error.hpp"
#include "phasar/core/mjd.hpp"
#include "phasar/io/codec.hpp"
#include "phasar/timing/fit.hpp"
#include "phasar/timing/predictor.hpp"
#include "phasar/timing/toa.hpp"

#include <cmath>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace {

using namespace phasar;

/// Parses a tempo .tim document into ToaEntry values. Both supported column
/// orders are handled:
///   FORMAT 1:  <name> <mjd> <error_us> <freq_mhz> <site>
///   tempo2:    <name> <freq_mhz> <mjd> <error_us> [flags] <site>
std::vector<timing::ToaEntry> parse_tim(std::istream& in) {
    std::vector<timing::ToaEntry> toas;
    bool format1 = false; // false = tempo2 column order (default)
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        // Trim leading whitespace.
        const auto pos = line.find_first_not_of(" \t");
        if (pos == std::string::npos) {
            continue;
        }
        if (line[pos] == '#') {
            continue;
        }
        std::istringstream fields(line.substr(pos));
        std::string first;
        fields >> first;
        // Uppercase compare for the optional FORMAT header line.
        std::string first_upper = first;
        for (char& ch : first_upper) {
            ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
        }
        if (first_upper == "FORMAT") {
            std::string version;
            fields >> version;
            format1 = (version == "1");
            continue;
        }
        if (first_upper == "MODE" || first_upper == "TIME") {
            continue; // other tempo2 headers are ignored
        }

        timing::ToaEntry entry;
        entry.pulsar_name = first;
        double mjd_days = 0.0;
        std::string site = "-";
        if (format1) {
            double error_us = 0.0;
            fields >> mjd_days >> error_us >> entry.freq_mhz >> site;
            entry.error_us = error_us;
        } else {
            double error_us = 0.0;
            fields >> entry.freq_mhz >> mjd_days >> error_us;
            entry.error_us = error_us;
            // tempo2 rows may carry flag pairs before the observatory code;
            // the observatory is the final whitespace-separated token.
            std::vector<std::string> rest;
            std::string token;
            while (fields >> token) {
                rest.push_back(token);
            }
            if (!rest.empty()) {
                site = rest.back();
            }
        }
        entry.arrival = MJD::from_double_days(mjd_days);
        entry.telescope = site;
        if (entry.error_us <= 0.0) {
            PHASAR_THROW(InvalidArgument, ".tim line with non-positive error bar: '{}'", line);
        }
        toas.push_back(std::move(entry));
    }
    return toas;
}

/// Renders the human-readable fit report written to stdout.
std::string format_report(const timing::TimingFitOptions& options,
                          const timing::TimingFitResult& fit) {
    std::ostringstream out;
    out << "Timing model fit\n"
        << "================\n"
        << "TOAs: " << fit.n_used << " used of " << fit.n_toas << " (" << fit.n_rejected
        << " rejected by " << options.sigma_clip << "-sigma clipping)\n"
        << std::fixed << std::setprecision(6) << "Reference epoch  MJD " << fit.ref_epoch_mjd
        << "\n"
        << "Reference freq   " << std::setprecision(2) << fit.ref_freq_mhz << " MHz\n"
        << std::setprecision(3) << "Prefit residual RMS    " << std::setw(10) << fit.prefit_rms_us
        << " us\n"
        << "Postfit residual RMS   " << std::setw(10) << fit.postfit_rms_us << " us\n"
        << "Reduced chi^2          " << std::setw(10) << fit.reduced_chisq << "\n"
        << std::scientific << std::setprecision(6);
    if (options.fit_offset) {
        out << "dOffset  " << std::setw(14) << fit.delta_offset_sec << " +/- "
            << fit.sigma_offset_sec << " s\n";
    }
    if (options.fit_f0) {
        out << "dF0      " << std::setw(14) << fit.delta_f0_hz << " +/- " << fit.sigma_f0_hz
            << " Hz\n";
    }
    if (options.fit_f1) {
        out << "dF1      " << std::setw(14) << fit.delta_f1_hz << " +/- " << fit.sigma_f1_hz
            << " Hz/s\n";
    }
    if (options.fit_dm) {
        out << "dDM      " << std::setw(14) << fit.delta_dm << " +/- " << fit.sigma_dm
            << " pc/cm^3\n";
    }
    return out.str();
}

} // namespace

int main(int argc, char** argv) {
    using namespace phasar;

    CLI::App app{"Fit timing-model corrections (offset/F0/F1/DM) to TOAs "
                 "(the tempo 'fit' step)",
                 "psrfit"};
    cli::GlobalOptions global;
    cli::add_global_options(app, global, "psrfit");

    std::vector<std::string> files;
    std::string template_file;
    std::string tim_file;
    std::string par_file;
    std::string output_par;
    std::size_t max_harmonic = 0;
    double baseline_duty_cycle = 0.15;
    bool no_backend_delay = false;
    bool no_offset = false;
    bool fit_f1 = false;
    bool fit_dm = false;
    double sigma_clip = 4.0;

    // Declare the mutually exclusive TOA sources first: CLI11 requires
    // ->excludes() targets to already exist.
    app.add_option("--tim", tim_file, "Read TOAs from this .tim file instead of archives");
    app.add_option("files", files,
                   "Input archive file(s); with --template the TOAs are "
                   "measured internally, with --tim the first archive "
                   "provides the phase model / PSRPARAM");
    app.add_option("-s,--template", template_file,
                   "Standard/template archive (required with archive input)")
        ->excludes("--tim");
    app.add_option("--par", par_file,
                   "tempo .par file (default: PSRPARAM text of the first "
                   "archive; required with --tim for --output-par)");
    app.add_option("--output-par", output_par, "Write the updated ephemeris to this .par file");
    app.add_flag("--no-offset", no_offset, "Do not fit the constant TOA offset");
    app.add_flag("--fit-f1", fit_f1, "Also fit the spin-down correction F1");
    app.add_flag("--fit-dm", fit_dm, "Also fit DM (needs TOAs at >= 2 frequencies)");
    app.add_option("--sigma-clip", sigma_clip,
                   "Outlier clipping threshold in sigma (0 disables, default 4)");
    app.add_option("-n,--harmonics", max_harmonic,
                   "TOA measurement: use up to N Fourier harmonics (0 = all)");
    app.add_option("--duty-cycle", baseline_duty_cycle,
                   "TOA measurement: off-pulse fraction for error bars");
    app.add_flag("--no-be-delay", no_backend_delay, "TOA measurement: do not add PSRFITS BE_DELAY");

    return cli::run_app(app, global, argc, argv, [&]() {
        const auto registry = io::CodecRegistry::create_default();

        // ---- gather the TOAs -------------------------------------------------
        std::vector<timing::ToaEntry> toas;
        Archive first_archive; // predictor / PSRPARAM source

        if (!tim_file.empty()) {
            std::ifstream tim_in(tim_file);
            if (!tim_in.is_open()) {
                PHASAR_THROW(IoError, "Cannot open .tim file '{}'", tim_file);
            }
            toas = parse_tim(tim_in);
            PHASAR_LOG_INFO("cli", "Read {} TOA(s) from {}", toas.size(), tim_file);
            // An optional positional archive supplies the phase model and
            // the PSRPARAM text for --output-par.
            if (!files.empty()) {
                first_archive = registry.load(files.front());
            }
        } else {
            if (template_file.empty()) {
                PHASAR_THROW(InvalidArgument, "psrfit needs either --tim or archives with "
                                              "--template");
            }
            const Archive template_archive = registry.load(template_file);
            const std::vector<float> template_profile =
                timing::make_template_profile(template_archive);

            timing::ToaOptions toa_options;
            toa_options.max_harmonic = max_harmonic;
            toa_options.baseline_duty_cycle = baseline_duty_cycle;
            toa_options.apply_backend_delay = !no_backend_delay;

            for (const auto& file : files) {
                Archive observation = registry.load(file);
                if (first_archive.nsub() == 0) {
                    first_archive = observation; // predictor / PSRPARAM source
                }
                auto file_toas = timing::compute_toas(observation, template_profile.data(),
                                                      template_profile.size(), toa_options);
                toas.insert(toas.end(), file_toas.begin(), file_toas.end());
            }
        }

        // ---- load the phase predictor ---------------------------------------
        // Archive mode: the first input archive carries the model. Tim mode:
        // optionally the first positional archive provides it.
        if (files.empty() && tim_file.empty()) {
            PHASAR_THROW(InvalidArgument, "psrfit needs TOAs: pass archives or --tim <file>");
        }
        std::unique_ptr<PhasePredictor> predictor;
        if (!files.empty()) {
            predictor = load_predictor(first_archive);
        } else {
            PHASAR_THROW(InvalidArgument, "--tim mode needs a phase model: also pass the "
                                          "archive carrying its POLYCO/T2PREDICT as a "
                                          "positional file");
        }

        // ---- fit -------------------------------------------------------------
        timing::TimingFitOptions fit_options;
        fit_options.fit_offset = !no_offset;
        fit_options.fit_f0 = true;
        fit_options.fit_f1 = fit_f1;
        fit_options.fit_dm = fit_dm;
        fit_options.sigma_clip = sigma_clip;

        const timing::TimingFitResult fit = timing::fit_timing(toas, *predictor, fit_options);

        // ---- report ----------------------------------------------------------
        std::fputs(format_report(fit_options, fit).c_str(), stdout);
        std::fflush(stdout);

        // ---- updated ephemeris ----------------------------------------------
        if (!output_par.empty()) {
            std::string par_text;
            if (!par_file.empty()) {
                std::ifstream par_in(par_file);
                if (!par_in.is_open()) {
                    PHASAR_THROW(IoError, "Cannot open .par file '{}'", par_file);
                }
                std::ostringstream buffer;
                buffer << par_in.rdbuf();
                par_text = buffer.str();
            } else if (first_archive.meta.ephemeris_par) {
                par_text = *first_archive.meta.ephemeris_par;
            } else {
                PHASAR_THROW(InvalidState, "no ephemeris text available: pass --par or use "
                                           "an archive with PSRPARAM");
            }

            timing::ParUpdates updates;
            if (fit_options.fit_f0) {
                // apply_par_updates REPLACES values, so reconstruct the base
                // model values first. F0 comes from the predictor evaluated
                // at the fit reference epoch.
                const double base_f0 = predictor->spin_freq_hz(
                    MJD::from_double_days(fit.ref_epoch_mjd), fit.ref_freq_mhz);
                updates.f0_hz = base_f0 + fit.delta_f0_hz;
            }
            if (fit_options.fit_f1) {
                // F1 is not exposed by the predictor interface; parse the
                // base value from the par text and add the fit delta.
                double base_f1 = 0.0;
                std::istringstream lines(par_text);
                std::string line;
                while (std::getline(lines, line)) {
                    std::istringstream fields(line);
                    std::string key;
                    double value = 0.0;
                    if ((fields >> key >> value) && (key == "F1" || key == "f1")) {
                        base_f1 = value;
                    }
                }
                updates.f1 = base_f1 + fit.delta_f1_hz;
            }
            if (fit_options.fit_dm) {
                updates.dm = first_archive.state.dm + fit.delta_dm;
            }

            const std::string updated = timing::apply_par_updates(par_text, updates);
            std::ofstream par_out(output_par);
            if (!par_out.is_open()) {
                PHASAR_THROW(IoError, "Cannot open .par output file '{}'", output_par);
            }
            par_out << updated;
            PHASAR_LOG_INFO("cli", "Wrote updated ephemeris to {}", output_par);
        }
    });
}
