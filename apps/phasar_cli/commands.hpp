#pragma once

#include <string>

#include <CLI/CLI.hpp>

namespace phasar::cli {

struct GlobalOptions {
    bool        quiet     = false;
    int         verbosity = 0;
    bool        no_color  = false;
    std::string log_level;
    std::string log_file;
};

/// Initialize phasar::log from parsed CLI flags (idempotent).
void apply_logging(const GlobalOptions& opts);

void register_inspect_command(CLI::App& app, const GlobalOptions& global);
void register_edit_command(CLI::App& app, const GlobalOptions& global);
void register_process_command(CLI::App& app, const GlobalOptions& global);
void register_merge_split_commands(CLI::App& app, const GlobalOptions& global);
void register_zap_command(CLI::App& app, const GlobalOptions& global);
#ifdef PHASAR_HAS_PGPLOT
void register_plot_command(CLI::App& app, const GlobalOptions& global);
#endif

} // namespace phasar::cli
