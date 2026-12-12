#include "commands.hpp"

#include <cstdlib>
#include <exception>
#include <iostream>

#include <CLI/CLI.hpp>

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"
#include "phasar/core/log.hpp"

#ifndef PHASAR_VERSION_STRING
#define PHASAR_VERSION_STRING "0.1.0"
#endif

namespace phasar::cli {

void apply_logging(const GlobalOptions& opts) {
    phasar::log::Config cfg;
    cfg.color    = !opts.no_color;
    cfg.log_file = opts.log_file;

    if (opts.quiet) {
        cfg.default_level = phasar::log::Level::Error;
    } else if (opts.verbosity >= 2) {
        cfg.default_level = phasar::log::Level::Trace;
    } else if (opts.verbosity == 1) {
        cfg.default_level = phasar::log::Level::Debug;
    } else {
        cfg.default_level = phasar::log::Level::Info;
    }

    phasar::log::init(cfg);

    if (!opts.log_level.empty()) {
        phasar::log::configure_levels(opts.log_level);
    } else if (const char* env = std::getenv("PHASAR_LOG_LEVEL");
               env != nullptr && env[0] != '\0' && !opts.quiet && opts.verbosity == 0) {
        phasar::log::configure_levels(env);
    }
}

} // namespace phasar::cli

int main(int argc, char** argv) {
    CLI::App app{"Phasar — Modern C++17 Pulsar Archive Toolkit", "phasar"};
    app.require_subcommand(1);
    app.set_version_flag("-V,--version", std::string("phasar ") + PHASAR_VERSION_STRING);

    phasar::cli::GlobalOptions global;
    app.add_flag("-q,--quiet", global.quiet, "Only print errors to stderr");
    app.add_flag("-v,--verbose", global.verbosity,
                 "Increase verbosity (-v debug, -vv trace)");
    app.add_option("--log-level", global.log_level,
                   "Set log level(s), e.g. 'debug' or 'io.psrfits:debug,ops:warn'");
    app.add_option("--log-file", global.log_file, "Also write logs to a rotating file");
    app.add_flag("--no-color", global.no_color, "Disable colored stderr logs");

    phasar::cli::register_inspect_command(app, global);
    phasar::cli::register_edit_command(app, global);
    phasar::cli::register_process_command(app, global);
    phasar::cli::register_merge_split_commands(app, global);
    phasar::cli::register_zap_command(app, global);
#ifdef PHASAR_HAS_PGPLOT
    phasar::cli::register_plot_command(app, global);
#endif

    try {
        app.parse(argc, argv);
        phasar::log::flush();
        return 0;
    } catch (const CLI::ParseError& e) {
        return app.exit(e);
    } catch (const phasar::Error& e) {
        PHASAR_LOG_ERROR("cli", "[{}] {}", phasar::to_string(e.code()), e.what());
        phasar::log::flush();
        return 1;
    } catch (const std::exception& e) {
        PHASAR_LOG_ERROR("cli", "Unexpected error: {}", e.what());
        phasar::log::flush();
        return 2;
    }
}
