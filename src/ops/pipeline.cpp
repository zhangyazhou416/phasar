#include "phasar/ops/pipeline.hpp"

#include <fstream>
#include <sstream>
#include <string>

#include <nlohmann/json.hpp>

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"
#include "phasar/ops/baseline.hpp"
#include "phasar/ops/dispersion.hpp"
#include "phasar/ops/rotate.hpp"
#include "phasar/ops/scrunch.hpp"

namespace phasar::ops {

void run_pipeline_json(Archive& arch, std::string_view json_text, const ExecutionContext& ctx) {
    nlohmann::json doc;
    try {
        doc = nlohmann::json::parse(json_text);
    } catch (const nlohmann::json::parse_error& e) {
        throw Error(ErrorCode::InvalidArgument,
                    std::string("Failed to parse pipeline JSON: ") + e.what());
    }

    if (!doc.contains("steps") || !doc["steps"].is_array()) {
        throw Error(ErrorCode::InvalidArgument, "Pipeline JSON must contain a 'steps' array");
    }

    const auto& steps = doc["steps"];
    PHASAR_LOG_INFO("ops", "Running pipeline with {} step(s)", steps.size());

    for (std::size_t i = 0; i < steps.size(); ++i) {
        const auto& step = steps[i];
        if (!step.is_object() || !step.contains("op") || !step["op"].is_string()) {
            throw Error(ErrorCode::InvalidArgument,
                        "Pipeline step " + std::to_string(i) + " missing string field 'op'");
        }
        const std::string op = step["op"].get<std::string>();

        if (op == "dedisperse") {
            DedisperseOptions opt;
            if (step.contains("dm"))           opt.dm = step["dm"].get<double>();
            if (step.contains("ref_freq_mhz")) opt.ref_freq_mhz = step["ref_freq_mhz"].get<double>();
            dedisperse(arch, opt, ctx);
        } else if (op == "rotate") {
            if (!step.contains("phase_turns")) {
                throw Error(ErrorCode::InvalidArgument, "rotate step requires 'phase_turns'");
            }
            rotate_phase(arch, step["phase_turns"].get<double>(), ctx);
        } else if (op == "fscrunch") {
            FscrunchOptions opt;
            if (step.contains("factor"))          opt.factor = step["factor"].get<std::size_t>();
            if (step.contains("auto_dedisperse")) opt.auto_dedisperse = step["auto_dedisperse"].get<bool>();
            fscrunch(arch, opt, ctx);
        } else if (op == "tscrunch") {
            TscrunchOptions opt;
            if (step.contains("factor")) opt.factor = step["factor"].get<std::size_t>();
            tscrunch(arch, opt, ctx);
        } else if (op == "pscrunch") {
            pscrunch(arch);
        } else if (op == "bscrunch") {
            if (step.contains("target_nbin")) {
                bscrunch_to_nbin(arch, step["target_nbin"].get<std::size_t>());
            } else if (step.contains("factor")) {
                bscrunch(arch, step["factor"].get<std::size_t>());
            } else {
                throw Error(ErrorCode::InvalidArgument,
                            "bscrunch step requires 'factor' or 'target_nbin'");
            }
        } else if (op == "remove_baseline") {
            BaselineOptions opt;
            if (step.contains("duty_cycle")) opt.duty_cycle = step["duty_cycle"].get<double>();
            remove_baseline(arch, opt, ctx);
        } else {
            throw Error(ErrorCode::InvalidArgument, "Unknown pipeline operator: '" + op + "'");
        }
    }
}

void run_pipeline_file(Archive& arch, const std::filesystem::path& recipe_path,
                       const ExecutionContext& ctx) {
    std::ifstream ifs(recipe_path);
    if (!ifs.is_open()) {
        throw Error(ErrorCode::FileNotFound,
                    "Cannot open pipeline recipe file: " + recipe_path.string());
    }
    std::ostringstream oss;
    oss << ifs.rdbuf();
    run_pipeline_json(arch, oss.str(), ctx);
}

} // namespace phasar::ops
