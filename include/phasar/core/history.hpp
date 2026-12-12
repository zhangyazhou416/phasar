#pragma once

#include <string>

namespace phasar {

struct HistoryEntry {
    std::string timestamp_utc;  // ISO-8601 UTC, e.g. "2026-12-12T12:34:56Z"
    std::string command;        // Operator or CLI command name
    std::string params_json;    // Structured parameter summary
};

/// Return current UTC time formatted as YYYY-MM-DDTHH:MM:SSZ.
std::string utc_timestamp_now();

} // namespace phasar
