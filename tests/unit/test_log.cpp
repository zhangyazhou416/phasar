#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include <catch2/catch_test_macros.hpp>

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"
#include "phasar/core/log.hpp"

namespace fs = std::filesystem;

TEST_CASE("Log level parsing handles aliases and case-insensitivity", "[core][log]") {
    using phasar::log::Level;

    REQUIRE(phasar::log::parse_level("trace") == Level::Trace);
    REQUIRE(phasar::log::parse_level("DEBUG") == Level::Debug);
    REQUIRE(phasar::log::parse_level("Info") == Level::Info);
    REQUIRE(phasar::log::parse_level("warning") == Level::Warn);
    REQUIRE(phasar::log::parse_level("err") == Level::Error);
    REQUIRE(phasar::log::parse_level("critical") == Level::Critical);
    REQUIRE(phasar::log::parse_level("FATAL") == Level::Critical);
    REQUIRE(phasar::log::parse_level("off") == Level::Off);
    REQUIRE(!phasar::log::parse_level("bogus").has_value());
}

TEST_CASE("PHASAR_THROW logs at error level and throws a located phasar::Error",
          "[core][log][error]") {
    try {
        PHASAR_THROW(InvalidArgument, "synthetic failure value={}", 42);
        FAIL("PHASAR_THROW must throw");
    } catch (const phasar::Error& e) {
        REQUIRE(e.code() == phasar::ErrorCode::InvalidArgument);
        const std::string message = e.what();
        // Message carries the source location tag (uranus-style augmentation).
        REQUIRE(message.find("test_log.cpp") != std::string::npos);
        REQUIRE(message.find("synthetic failure value=42") != std::string::npos);
        REQUIRE(message.find("[test_log.cpp:") != std::string::npos);
        REQUIRE(message.find("@") != std::string::npos);
    }
}

TEST_CASE("Per-module log filtering and file sink work cleanly", "[core][log]") {
    const fs::path log_path = fs::temp_directory_path() / "phasar_unit_test.log";
    std::error_code ec;
    fs::remove(log_path, ec);

    phasar::log::Config cfg;
    cfg.default_level = phasar::log::Level::Warn;
    cfg.color         = false;
    cfg.log_file      = log_path.string();
    phasar::log::init(cfg);

    phasar::log::configure_levels("warn,io.psrfits:debug");

    phasar::log::write("ops", phasar::log::Level::Info, "SHOULD_NOT_APPEAR");
    phasar::log::write("io.psrfits", phasar::log::Level::Debug, "PSRFITS_DEBUG_OK");
    phasar::log::write("ops", phasar::log::Level::Warn, "OPS_WARN_OK");
    phasar::log::flush();

    std::ifstream ifs(log_path);
    REQUIRE(ifs.is_open());
    std::ostringstream oss;
    oss << ifs.rdbuf();
    const std::string content = oss.str();

    REQUIRE(content.find("SHOULD_NOT_APPEAR") == std::string::npos);
    REQUIRE(content.find("PSRFITS_DEBUG_OK") != std::string::npos);
    REQUIRE(content.find("[io.psrfits]") != std::string::npos);
    REQUIRE(content.find("OPS_WARN_OK") != std::string::npos);

    REQUIRE_THROWS_AS(phasar::log::configure_levels("not_a_level"), phasar::Error);
    REQUIRE_THROWS_AS(phasar::log::configure_levels(":debug"), phasar::Error);

    // Reset back to quiet stderr-only before deleting temp file.
    phasar::log::Config reset_cfg;
    reset_cfg.default_level = phasar::log::Level::Off;
    phasar::log::init(reset_cfg);
    fs::remove(log_path, ec);
}
