// psrsh — command-language interpreter for processing pulsar archives
// (replaces PSRCHIVE psrsh).  Reads a script file (or stdin) and executes
// each command line against a current Archive using the Phasar ops / rfi /
// pol libraries.
//
// Script syntax:
//   # comments start with '#'
//   load <file>                 Load an archive
//   save <file>                 Save the current archive as PSRFITS
//   dedisperse [dm [ref]]      Dedisperse
//   rm <value>                  Faraday-rotate Stokes Q,U by RM
//   fscrunch [factor]           Frequency scrunch (default: all→1)
//   tscrunch [factor]           Time scrunch (default: all→1)
//   pscrunch                    Polarisation scrunch→I
//   bscrunch <factor>           Phase scrunch (int factor)
//   bscrunch to <nbin>         Phase scrunch to target nbin
//   rotate <turns>              Phase rotation
//   baseline [duty]            Remove off-pulse baseline
//   zap median [thresh]         Median-filter RFI zapping
//   zap iqr [thresh]            IQR RFI zapping
//   zap edge <frac>             Edge-channel zapping
//   zap freq <lo> <hi>          Frequency-range zapping
//   edit <key> <value>          Edit metadata field
//   state <pol>                 Convert Stokes/Coherence/Intensity
//   inspect                     Print archive summary
//   stats                       Print integrated S/N, widths
//   echo <text>                 Print a message

#include "common.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "phasar/core/error.hpp"
#include "phasar/io/codec.hpp"
#include "phasar/ops/baseline.hpp"
#include "phasar/ops/dispersion.hpp"
#include "phasar/ops/profile_stats.hpp"
#include "phasar/ops/rotate.hpp"
#include "phasar/ops/scrunch.hpp"
#include "phasar/pol/faraday.hpp"
#include "phasar/pol/stokes.hpp"
#include "phasar/rfi/median_iqr.hpp"
#include "phasar/rfi/mask.hpp"

namespace {

using namespace phasar;

// ---- Tokeniser -----------------------------------------------------------
std::vector<std::string> split_tokens(const std::string& line) {
    std::vector<std::string> tokens;
    std::istringstream stream(line);
    std::string token;
    while (stream >> token) { tokens.push_back(token); }
    return tokens;
}

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// ---- Command dispatcher --------------------------------------------------
struct Interpreter {
    io::CodecRegistry registry;
    Archive archive;    // current working archive
    std::string current_file; // path of the loaded archive
    bool have_archive = false;
    int  line_number = 0;

    void run_line(const std::string& line) {
        ++line_number;
        // Strip comments and trim
        std::size_t comment = line.find('#');
        std::string trimmed = (comment != std::string::npos)
                                  ? line.substr(0, comment) : line;
        // Trim leading/trailing whitespace
        const auto start = trimmed.find_first_not_of(" \t");
        if (start == std::string::npos) return; // blank
        const auto end = trimmed.find_last_not_of(" \t");
        trimmed = trimmed.substr(start, end - start + 1);
        if (trimmed.empty()) return;

        const auto tokens = split_tokens(trimmed);
        if (tokens.empty()) return;
        const std::string cmd = lower(tokens[0]);

        try {
            if (cmd == "load")             exec_load(tokens);
            else if (cmd == "save")        exec_save(tokens);
            else if (cmd == "dedisperse")  exec_dedisperse(tokens);
            else if (cmd == "rm")          exec_rm(tokens);
            else if (cmd == "fscrunch")    exec_fscrunch(tokens);
            else if (cmd == "tscrunch")    exec_tscrunch(tokens);
            else if (cmd == "pscrunch")    exec_pscrunch(tokens);
            else if (cmd == "bscrunch")    exec_bscrunch(tokens);
            else if (cmd == "rotate")      exec_rotate(tokens);
            else if (cmd == "baseline")    exec_baseline(tokens);
            else if (cmd == "zap")         exec_zap(tokens);
            else if (cmd == "edit")        exec_edit(tokens);
            else if (cmd == "state")       exec_state(tokens);
            else if (cmd == "inspect")     exec_inspect();
            else if (cmd == "stats")       exec_stats();
            else if (cmd == "echo")        exec_echo(tokens);
            else {
                std::cerr << "psrsh:" << line_number
                          << ": unknown command '" << cmd << "'\n";
            }
        } catch (const std::exception& e) {
            std::cerr << "psrsh:" << line_number << ": " << e.what() << "\n";
        }
    }

private:
    void require_archive() {
        if (!have_archive) {
            PHASAR_THROW(InvalidState, "no archive loaded (use 'load <file>' first)");
        }
    }

    // ---- file I/O ----
    void exec_load(const std::vector<std::string>& args) {
        if (args.size() < 2) {
            PHASAR_THROW(InvalidArgument, "usage: load <file>");
        }
        archive = registry.load(args[1]);
        archive.validate();
        current_file = args[1];
        have_archive = true;
        PHASAR_LOG_INFO("psrsh", "loaded {} ({}×{}×{}×{})",
                        current_file,
                        archive.nsub(), archive.npol(),
                        archive.nchan(), archive.nbin());
    }

    void exec_save(const std::vector<std::string>& args) {
        require_archive();
        std::string output;
        bool overwrite = false;
        for (std::size_t i = 1; i < args.size(); ++i) {
            if (args[i] == "-f") overwrite = true;
            else output = args[i];
        }
        if (output.empty()) {
            PHASAR_THROW(InvalidArgument, "usage: save <file> [-f]");
        }
        io::WriteOptions wopt;
        wopt.overwrite = overwrite;
        registry.save(archive, output, "psrfits", wopt);
        PHASAR_LOG_INFO("psrsh", "saved to {}", output);
    }

    // ---- dedispersion ----
    void exec_dedisperse(const std::vector<std::string>& args) {
        require_archive();
        ops::DedisperseOptions opt;
        if (args.size() >= 2) { opt.dm = std::stod(args[1]); }
        if (args.size() >= 3) { opt.ref_freq_mhz = std::stod(args[2]); }
        ops::dedisperse(archive, opt);
        PHASAR_LOG_INFO("psrsh", "dedispersed (dm={})\n",
                        archive.state.applied_dm);
    }

    // ---- Faraday ----
    void exec_rm(const std::vector<std::string>& args) {
        require_archive();
        if (args.size() < 2) {
            PHASAR_THROW(InvalidArgument, "usage: rm <value>");
        }
        const double rm = std::stod(args[1]);
        pol::DefaradayOptions opt;
        opt.rm = rm;
        pol::defaraday(archive, opt);
        PHASAR_LOG_INFO("psrsh", "defaraday RM={:.3f}", rm);
    }

    // ---- scrunch ----
    void exec_fscrunch(const std::vector<std::string>& args) {
        require_archive();
        std::size_t factor = 0;
        if (args.size() >= 2) factor = static_cast<std::size_t>(std::stoul(args[1]));
        ops::fscrunch(archive, factor);
        PHASAR_LOG_INFO("psrsh", "fscrunch → {} channels", archive.nchan());
    }

    void exec_tscrunch(const std::vector<std::string>& args) {
        require_archive();
        std::size_t factor = 0;
        if (args.size() >= 2) factor = static_cast<std::size_t>(std::stoul(args[1]));
        ops::tscrunch(archive, factor);
        PHASAR_LOG_INFO("psrsh", "tscrunch → {} sub-ints", archive.nsub());
    }

    void exec_pscrunch(const std::vector<std::string>&) {
        require_archive();
        ops::pscrunch(archive);
        PHASAR_LOG_INFO("psrsh", "pscrunch → {} pols", archive.npol());
    }

    void exec_bscrunch(const std::vector<std::string>& args) {
        require_archive();
        if (args.size() < 2) {
            PHASAR_THROW(InvalidArgument,
                         "usage: bscrunch <factor> | bscrunch to <nbin>");
        }
        if (args.size() >= 3 && lower(args[1]) == "to") {
            ops::bscrunch_to_nbin(archive,
                                  static_cast<std::size_t>(std::stoul(args[2])));
        } else {
            ops::bscrunch(archive,
                          static_cast<std::size_t>(std::stoul(args[1])));
        }
        PHASAR_LOG_INFO("psrsh", "bscrunch → {} bins", archive.nbin());
    }

    // ---- rotate ----
    void exec_rotate(const std::vector<std::string>& args) {
        require_archive();
        if (args.size() < 2) {
            PHASAR_THROW(InvalidArgument, "usage: rotate <turns>");
        }
        ops::rotate_phase(archive, std::stod(args[1]));
        PHASAR_LOG_INFO("psrsh", "rotated by {:.4f} turns", std::stod(args[1]));
    }

    // ---- baseline ----
    void exec_baseline(const std::vector<std::string>& args) {
        require_archive();
        double duty = 0.15;
        if (args.size() >= 2) duty = std::stod(args[1]);
        ops::BaselineOptions opt;
        opt.duty_cycle = duty;
        ops::remove_baseline(archive, opt);
        PHASAR_LOG_INFO("psrsh", "baseline removed (duty={:.2f})", duty);
    }

    // ---- RFI ----
    void exec_zap(const std::vector<std::string>& args) {
        require_archive();
        if (args.size() < 2) {
            PHASAR_THROW(InvalidArgument,
                         "usage: zap median|iqr|edge|freq <args>");
        }
        const std::string sub = lower(args[1]);
        if (sub == "median") {
            rfi::MedianZapOptions opt;
            if (args.size() >= 3) opt.threshold = std::stod(args[2]);
            std::size_t n = rfi::zap_median(archive, opt);
            PHASAR_LOG_INFO("psrsh", "zap median: {} cells flagged", n);
        } else if (sub == "iqr") {
            rfi::IqrZapOptions opt;
            if (args.size() >= 3) opt.threshold = std::stod(args[2]);
            std::size_t n = rfi::zap_iqr(archive, opt);
            PHASAR_LOG_INFO("psrsh", "zap iqr: {} cells flagged", n);
        } else if (sub == "edge") {
            if (args.size() < 3) {
                PHASAR_THROW(InvalidArgument, "usage: zap edge <fraction>");
            }
            const double frac = std::stod(args[2]);
            rfi::TimeFrequencyMask mask(archive.nsub(), archive.nchan());
            mask.flag_edge_fraction(frac);
            mask.apply(archive);
            PHASAR_LOG_INFO("psrsh", "zap edge {:.2f}: {} cells", frac,
                            mask.flagged_count());
        } else if (sub == "freq") {
            if (args.size() < 4) {
                PHASAR_THROW(InvalidArgument,
                             "usage: zap freq <low_mhz> <high_mhz>");
            }
            const double lo = std::stod(args[2]);
            const double hi = std::stod(args[3]);
            rfi::TimeFrequencyMask mask(archive.nsub(), archive.nchan());
            mask.flag_freq_range(archive, lo, hi);
            mask.apply(archive);
            PHASAR_LOG_INFO("psrsh", "zap freq {:.1f}–{:.1f}: {} cells", lo, hi,
                            mask.flagged_count());
        } else {
            PHASAR_THROW(InvalidArgument, "unknown zap method '{}'", sub);
        }
    }

    // ---- edit ----
    void exec_edit(const std::vector<std::string>& args) {
        require_archive();
        if (args.size() < 3) {
            PHASAR_THROW(InvalidArgument, "usage: edit <key> <value>");
        }
        const std::string key   = lower(args[1]);
        const std::string value = args[2];
        if (key == "dm") {
            archive.state.dm = std::stod(value);
        } else if (key == "rm") {
            archive.state.rm = std::stod(value);
        } else if (key == "name") {
            archive.meta.source_name = value;
        } else if (key == "freq") {
            archive.meta.centre_freq_mhz = std::stod(value);
        } else if (key == "bw") {
            archive.meta.bandwidth_mhz = std::stod(value);
        } else if (key == "site") {
            archive.meta.telescope = value;
        } else if (key == "scale") {
            auto s = lower(value);
            if (s == "jansky" || s == "jy")
                archive.state.flux_scale = FluxScale::Jansky;
            else if (s == "uncalibrated" || s == "uncal")
                archive.state.flux_scale = FluxScale::Uncalibrated;
            else
                PHASAR_THROW(InvalidArgument,
                             "unknown flux scale '{}'", value);
        } else {
            PHASAR_THROW(InvalidArgument, "unknown field '{}'", key);
        }
        PHASAR_LOG_INFO("psrsh", "edit {} = {}", key, value);
    }

    // ---- polarisation state ----
    void exec_state(const std::vector<std::string>& args) {
        require_archive();
        if (args.size() < 2) {
            PHASAR_THROW(InvalidArgument,
                         "usage: state Stokes|Coherence|Intensity");
        }
        const std::string st = lower(args[1]);
        PolState target = PolState::Stokes;
        if (st == "stokes")       target = PolState::Stokes;
        else if (st == "coherence" || st == "coh") target = PolState::Coherence;
        else if (st == "intensity" || st == "i")   target = PolState::Intensity;
        else PHASAR_THROW(InvalidArgument, "unknown state '{}'", args[1]);
        pol::convert_state(archive, target);
        PHASAR_LOG_INFO("psrsh", "converted to {}", to_string(target));
    }

    // ---- inspect ----
    void exec_inspect() {
        require_archive();
        std::printf("file    = %s\n", current_file.c_str());
        std::printf("name    = %s\n", archive.meta.source_name.c_str());
        std::printf("shape   = %zu sub × %zu pol × %zu chan × %zu bin\n",
                    archive.nsub(), archive.npol(),
                    archive.nchan(), archive.nbin());
        std::printf("freq    = %.3f MHz\n", archive.meta.centre_freq_mhz);
        std::printf("bw      = %.3f MHz\n", archive.meta.bandwidth_mhz);
        std::printf("dm      = %.4f\n", archive.state.dm);
        std::printf("rm      = %.3f\n", archive.state.rm);
        std::printf("state   = %s\n", to_string(archive.state.pol_state));
        std::printf("scale   = %s\n", to_string(archive.state.flux_scale));
        std::printf("site    = %s\n", archive.meta.telescope.c_str());
    }

    // ---- stats ----
    void exec_stats() {
        require_archive();
        const ops::ArchiveSummary summary = ops::summarize_archive(archive);
        std::printf("nsub          = %zu\n", summary.nsub);
        std::printf("nchan         = %zu\n", summary.nchan);
        std::printf("nbin          = %zu\n", summary.nbin);
        std::printf("profiles_used = %zu\n", summary.profiles_used);
        std::printf("snr           = %.4g\n", summary.integrated.snr);
        std::printf("peak          = %.4g\n", summary.integrated.peak);
        std::printf("peak_phase    = %.6f\n", summary.integrated.peak_phase);
        std::printf("mean          = %.4g\n", summary.integrated.mean);
        std::printf("rms           = %.4g\n", summary.integrated.rms);
        std::printf("flux          = %.4g\n", summary.integrated.excess_integral);
        std::printf("offpulse_mean = %.4g\n", summary.integrated.offpulse_mean);
        std::printf("offpulse_rms  = %.4g\n", summary.integrated.offpulse_rms);
        std::printf("w50           = %.6f turns\n",
                    summary.integrated.widths.w50_phase);
        std::printf("w10           = %.6f turns\n",
                    summary.integrated.widths.w10_phase);
        std::printf("weq           = %.6f turns\n",
                    summary.integrated.widths.equivalent_width_phase);
    }

    // ---- echo ----
    void exec_echo(const std::vector<std::string>& args) {
        for (std::size_t i = 1; i < args.size(); ++i) {
            if (i > 1) std::cout << ' ';
            std::cout << args[i];
        }
        std::cout << '\n';
    }
};

} // namespace

int main(int argc, char** argv) {
    using namespace phasar;

    CLI::App app{"Command-language interpreter for archive processing "
                 "(replaces psrsh)",
                 "psrsh"};
    cli::GlobalOptions global;
    cli::add_global_options(app, global, "psrsh");

    std::string script_file;

    app.add_option("script", script_file,
                   "Script file to execute (omit to read from stdin)");

    return cli::run_app(app, global, argc, argv, [&]() {
        Interpreter interp;
        interp.registry = io::CodecRegistry::create_default();

        if (!script_file.empty()) {
            std::ifstream in(script_file);
            if (!in.is_open()) {
                PHASAR_THROW(IoError, "Cannot open script file '{}'",
                             script_file);
            }
            std::string line;
            while (std::getline(in, line)) {
                interp.run_line(line);
            }
            PHASAR_LOG_INFO("psrsh", "script '{}' finished", script_file);
        } else {
            // Read from stdin
            std::string line;
            while (std::getline(std::cin, line)) {
                interp.run_line(line);
            }
        }
    });
}