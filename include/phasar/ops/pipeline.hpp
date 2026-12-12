#pragma once

#include <filesystem>
#include <string_view>

#include "phasar/core/archive.hpp"

namespace phasar::ops {

/// Execute a JSON-encoded declarative processing pipeline on arch.
/// Example:
///   {"steps": [{"op": "dedisperse", "dm": 26.76}, {"op": "fscrunch", "factor": 0},
///              {"op": "tscrunch"}, {"op": "pscrunch"}]}
void run_pipeline_json(Archive& arch, std::string_view json_text,
                       const ExecutionContext& ctx = {});

/// Load a JSON recipe file from disk and execute it on arch.
void run_pipeline_file(Archive& arch, const std::filesystem::path& recipe_path,
                       const ExecutionContext& ctx = {});

} // namespace phasar::ops
