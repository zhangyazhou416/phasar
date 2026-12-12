#include "common.hpp"

#include <cctype>
#include <filesystem>
#include <sstream>
#include <string>
#include <vector>

#include "phasar/core/error.hpp"
#include "phasar/io/codec.hpp"

namespace {

using namespace phasar;

std::string to_lower_copy(const std::string& s) {
    std::string out = s;
    for (char& c : out) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

bool parse_bool_val(const std::string& val) {
    const std::string v = to_lower_copy(val);
    if (v == "1" || v == "true" || v == "yes" || v == "on")  return true;
    if (v == "0" || v == "false" || v == "no" || v == "off") return false;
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

int main(int argc, char** argv) {
    CLI::App app{"Edit pulsar archive metadata fields (replaces psredit)", "psredit"};
    phasar::cli::GlobalOptions global;
    phasar::cli::add_global_options(app, global, "psredit");

    std::string              input_file;
    std::string              output;
    bool                     in_place  = false;
    bool                     overwrite = false;
    bool                     use_f32   = false;
    std::vector<std::string> edits;

    app.add_option("file", input_file, "Input archive file")->required();
    app.add_option("-c,--set", edits,
                   "Comma-separated key=value edits (e.g. -c dm=26.76,name=J0437-4715)")
        ->required();
    app.add_option("-o,--output", output, "Output archive path");
    app.add_flag("-m,--in-place", in_place, "Modify input file in place");
    app.add_flag("-f,--force", overwrite, "Overwrite output file if it exists");
    app.add_flag("--float32", use_f32, "Store profile amplitudes as IEEE float32");

    return phasar::cli::run_app(app, global, argc, argv, [&]() {
        if (!in_place && output.empty()) {
            throw Error(ErrorCode::InvalidArgument,
                        "Specify either -o/--output <path> or -m/--in-place");
        }

        const auto registry = io::CodecRegistry::create_default();
        Archive    arch     = registry.load(input_file);

        std::string cmd_summary = "psredit";
        for (const auto& group : edits) {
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
        wopt.storage   = use_f32 ? io::WriteOptions::StorageType::Float32
                                 : io::WriteOptions::StorageType::Int16Scaled;
        wopt.overwrite = in_place || overwrite;

        const std::filesystem::path dst =
            in_place ? std::filesystem::path(input_file) : std::filesystem::path(output);
        if (in_place) {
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
