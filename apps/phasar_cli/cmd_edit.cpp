#include "commands.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"
#include "phasar/io/codec.hpp"

namespace phasar::cli {

namespace {

std::string to_lower_copy(const std::string& s) {
    std::string out = s;
    for (char& c : out) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

bool parse_bool_val(const std::string& val) {
    const std::string v = to_lower_copy(val);
    if (v == "1" || v == "true" || v == "yes" || v == "on")   return true;
    if (v == "0" || v == "false" || v == "no" || v == "off")  return false;
    throw Error(ErrorCode::InvalidArgument, "Invalid boolean value: '" + val + "'");
}

void apply_assignment(Archive& arch, const std::string& expr) {
    const std::size_t eq = expr.find('=');
    if (eq == std::string::npos || eq == 0) {
        throw Error(ErrorCode::InvalidArgument,
                    "Expected 'key=value' assignment, got: '" + expr + "'");
    }
    const std::string key = to_lower_copy(expr.substr(0, eq));
    const std::string val = expr.substr(eq + 1);

    if (key == "name") {
        arch.meta.source_name = val;
    } else if (key == "site" || key == "telescope") {
        arch.meta.telescope = val;
    } else if (key == "observer") {
        arch.meta.observer = val;
    } else if (key == "projid") {
        arch.meta.project_id = val;
    } else if (key == "mode") {
        arch.meta.obs_mode = val;
    } else if (key == "dm") {
        arch.state.dm = std::stod(val);
    } else if (key == "rm") {
        arch.state.rm = std::stod(val);
    } else if (key == "freq") {
        arch.meta.centre_freq_mhz = std::stod(val);
    } else if (key == "bw") {
        arch.meta.bandwidth_mhz = std::stod(val);
    } else if (key == "dedisp") {
        arch.state.dedispersed = parse_bool_val(val);
    } else if (key == "rmcorr") {
        arch.state.faraday_corrected = parse_bool_val(val);
    } else if (key == "rcvr") {
        if (!arch.meta.receiver) arch.meta.receiver = ReceiverInfo{};
        arch.meta.receiver->name = val;
    } else if (key == "be") {
        if (!arch.meta.backend) arch.meta.backend = BackendInfo{};
        arch.meta.backend->name = val;
    } else if (key == "scale") {
        const std::string lv = to_lower_copy(val);
        if (lv == "jansky")       arch.state.flux_scale = FluxScale::Jansky;
        else if (lv == "refflux") arch.state.flux_scale = FluxScale::ReferenceFluxDensity;
        else if (lv == "fluxden") arch.state.flux_scale = FluxScale::Uncalibrated;
        else throw Error(ErrorCode::InvalidArgument, "Unknown flux scale: '" + val + "'");
    } else if (key == "state") {
        const std::string lv = to_lower_copy(val);
        if (lv == "coherence")      arch.state.pol_state = PolState::Coherence;
        else if (lv == "stokes")    arch.state.pol_state = PolState::Stokes;
        else if (lv == "intensity") arch.state.pol_state = PolState::Intensity;
        else if (lv == "ppqq")      arch.state.pol_state = PolState::PPQQ;
        else if (lv == "invariant") arch.state.pol_state = PolState::Invariant;
        else throw Error(ErrorCode::InvalidArgument, "Unknown pol state: '" + val + "'");
    } else {
        throw Error(ErrorCode::InvalidArgument, "Unsupported editable field: '" + key + "'");
    }
}

} // namespace

void register_edit_command(CLI::App& app, const GlobalOptions& global) {
    auto* sub = app.add_subcommand(
        "edit", "Edit archive metadata fields (replaces psredit)");

    auto input_file = std::make_shared<std::string>();
    auto output     = std::make_shared<std::string>();
    auto in_place   = std::make_shared<bool>(false);
    auto overwrite  = std::make_shared<bool>(false);
    auto use_f32    = std::make_shared<bool>(false);
    auto edits      = std::make_shared<std::vector<std::string>>();

    sub->add_option("file", *input_file, "Input archive file")->required();
    sub->add_option("-c,--set", *edits,
                    "Comma-separated key=value edits (e.g. -c dm=26.76,name=J0437-4715)")
        ->required();
    sub->add_option("-o,--output", *output, "Output archive path");
    sub->add_flag("-m,--in-place", *in_place, "Modify input file in place");
    sub->add_flag("-f,--force", *overwrite, "Overwrite output file if it exists");
    sub->add_flag("--float32", *use_f32, "Store profile amplitudes as IEEE float32");

    sub->callback([&global, input_file, output, in_place, overwrite, use_f32, edits]() {
        apply_logging(global);
        if (!*in_place && output->empty()) {
            throw Error(ErrorCode::InvalidArgument,
                        "Specify either -o/--output <path> or -m/--in-place");
        }

        const auto registry = io::CodecRegistry::create_default();
        Archive    arch     = registry.load(*input_file);

        std::string cmd_summary = "phasar edit";
        for (const auto& group : *edits) {
            std::stringstream ss(group);
            std::string       token;
            while (std::getline(ss, token, ',')) {
                if (!token.empty()) {
                    apply_assignment(arch, token);
                    cmd_summary += " " + token;
                }
            }
        }
        arch.record_history(cmd_summary);

        io::WriteOptions wopt;
        wopt.storage   = *use_f32 ? io::WriteOptions::StorageType::Float32
                                  : io::WriteOptions::StorageType::Int16Scaled;
        wopt.overwrite = *in_place || *overwrite;

        const std::filesystem::path dst = *in_place ? std::filesystem::path(*input_file)
                                                    : std::filesystem::path(*output);
        if (*in_place) {
            // Write atomically via sibling temp file before replacing input
            const std::filesystem::path tmp = dst.string() + ".phasar_tmp";
            wopt.overwrite                  = true;
            registry.save(arch, tmp, "psrfits", wopt);
            std::filesystem::rename(tmp, dst);
        } else {
            registry.save(arch, dst, "psrfits", wopt);
        }

        PHASAR_LOG_INFO("cli", "Updated archive written to {}", dst.string());
    });
}

} // namespace phasar::cli
