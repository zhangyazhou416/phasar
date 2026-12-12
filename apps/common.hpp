#pragma once

#include <cstdlib>
#include <exception>
#include <string>

#include <CLI/CLI.hpp>

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"
#include "phasar/core/log.hpp"

#ifndef PHASAR_VERSION_STRING
#define PHASAR_VERSION_STRING "0.1.0"
#endif

namespace phasar::cli {

struct GlobalOptions {
    bool        quiet     = false;
    int         verbosity = 0;
    bool        no_color  = false;
    std::string log_level;
    std::string log_file;
};

inline void add_global_options(CLI::App& app, GlobalOptions& opts, const std::string& prog_name) {
    app.set_version_flag("-V,--version", prog_name + " (phasar " + PHASAR_VERSION_STRING + ")");
    app.add_flag("-q,--quiet", opts.quiet, "Only print errors to stderr");
    app.add_flag("-v,--verbose", opts.verbosity, "Increase verbosity (-v debug, -vv trace)");
    app.add_option("--log-level", opts.log_level,
                   "Log level: trace|debug|info|warn|error|critical|off, or per-module "
                   "overrides like 'io.psrfits:debug,ops:warn'");
    app.add_option("--log-file", opts.log_file, "Also write logs to a rotating file");
    app.add_flag("--no-color", opts.no_color, "Disable colored stderr logs");
}

inline void apply_logging(const GlobalOptions& opts) {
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

template <typename Fn>
int run_app(CLI::App& app, const GlobalOptions& opts, int argc, char** argv, Fn&& fn) {
    try {
        app.parse(argc, argv);
        apply_logging(opts);
        fn();
        phasar::log::flush();
        return 0;
    } catch (const CLI::ParseError& e) {
        return app.exit(e);
    } catch (const phasar::Error& e) {
        // PHASAR_THROW already logged this failure at error level (with the
        // throwing location) before unwinding — do not log it twice here.
        phasar::log::flush();
        return 1;
    } catch (const std::exception& e) {
        // Non-phasar exceptions carry no built-in logging; surface them here.
        PHASAR_LOG_ERROR("cli", "Unexpected error: {}", e.what());
        phasar::log::flush();
        return 2;
    }
}

} // namespace phasar::cli
