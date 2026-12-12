#pragma once

/// Internal, source-tree-only logging & error macros for Phasar.
///
/// Design (mirroring the logging ergonomics of the Uranus project, adapted to
/// Phasar's module-based spdlog setup):
///
///  1. Every log line carries a `[file:function@line] ` prefix so the exact
///     call site is visible in the message text itself.
///  2. `PHASAR_THROW(code, ...)` is the one-stop failure primitive: it logs
///     the message once at error level (with the location prefix) and then
///     throws `phasar::Error` carrying the *same* message. Never use it for
///     recoverable conditions — use PHASAR_LOG_WARN for those.
///  3. Levels are compile-time guarded: `should_log()` is checked before any
///     formatting work, so disabled log statements are near-free.
///
/// This header is deliberately NOT installed: it pulls in spdlog, and public
/// Phasar headers must stay dependency-free. Library and CLI sources include
/// it through the BUILD_INTERFACE `src/` include path.

#include <chrono>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>

#include <spdlog/spdlog.h>

#include "phasar/core/log.hpp"

#define __FILENAME__ (strrchr(__FILE__, '/') ? strrchr(__FILE__, '/') + 1 : __FILE__)

namespace phasar::log::detail {

/// Fetch (or lazily create) the named spdlog logger owned by Phasar's private registry.
std::shared_ptr<spdlog::logger> get_logger(std::string_view module);

/// Prepend the "[file:function@line] " location tag to a formatted message.
std::string augment_location(const char* file, const char* function, int line);

/// Simple RAII timer for uniform operation timing logs.
class ScopedTimer {
public:
    explicit ScopedTimer(std::string module, std::string label)
        : module_(std::move(module)),
          label_(std::move(label)),
          start_(std::chrono::steady_clock::now()) {}

    double elapsed_ms() const noexcept {
        const auto now = std::chrono::steady_clock::now();
        return std::chrono::duration<double, std::milli>(now - start_).count();
    }

    ~ScopedTimer() {
        if (!dismissed_) {
            auto logger = get_logger(module_);
            SPDLOG_LOGGER_DEBUG(logger, "{} completed ({:.2f} ms)", label_, elapsed_ms());
        }
    }

    void dismiss() noexcept { dismissed_ = true; }

private:
    std::string                           module_;
    std::string                           label_;
    std::chrono::steady_clock::time_point start_;
    bool                                  dismissed_ = false;
};

} // namespace phasar::log::detail

// ---------------------------------------------------------------------------
// Level-guarded, location-augmented log macros.
//
// Usage:  PHASAR_LOG_INFO("io.psrfits", "Loaded {}: shape=({},{},{},{})",
//                         path, nsub, npol, nchan, nbin);
//
// The should_log() guard runs before fmt::format so disabled statements pay
// only a registry lookup; trace/debug statements in hot loops stay cheap.
// ---------------------------------------------------------------------------
#define PHASAR_LOG_TRACE(module, ...)                                              \
    do {                                                                           \
        if (::phasar::log::should_log(module, ::phasar::log::Level::Trace)) {      \
            ::phasar::log::write(module, ::phasar::log::Level::Trace,              \
                ::phasar::log::detail::augment_location(__FILENAME__, __FUNCTION__, \
                                                        __LINE__)               \
                    + fmt::format(__VA_ARGS__));                               \
        }                                                                          \
    } while (0)

#define PHASAR_LOG_DEBUG(module, ...)                                              \
    do {                                                                           \
        if (::phasar::log::should_log(module, ::phasar::log::Level::Debug)) {      \
            ::phasar::log::write(module, ::phasar::log::Level::Debug,              \
                ::phasar::log::detail::augment_location(__FILENAME__, __FUNCTION__, \
                                                        __LINE__)               \
                    + fmt::format(__VA_ARGS__));                               \
        }                                                                          \
    } while (0)

#define PHASAR_LOG_INFO(module, ...)                                               \
    do {                                                                           \
        if (::phasar::log::should_log(module, ::phasar::log::Level::Info)) {       \
            ::phasar::log::write(module, ::phasar::log::Level::Info,               \
                ::phasar::log::detail::augment_location(__FILENAME__, __FUNCTION__, \
                                                        __LINE__)               \
                    + fmt::format(__VA_ARGS__));                               \
        }                                                                          \
    } while (0)

#define PHASAR_LOG_WARN(module, ...)                                               \
    do {                                                                           \
        if (::phasar::log::should_log(module, ::phasar::log::Level::Warn)) {       \
            ::phasar::log::write(module, ::phasar::log::Level::Warn,               \
                ::phasar::log::detail::augment_location(__FILENAME__, __FUNCTION__, \
                                                        __LINE__)               \
                    + fmt::format(__VA_ARGS__));                               \
        }                                                                          \
    } while (0)

#define PHASAR_LOG_ERROR(module, ...)                                              \
    do {                                                                           \
        if (::phasar::log::should_log(module, ::phasar::log::Level::Error)) {      \
            ::phasar::log::write(module, ::phasar::log::Level::Error,              \
                ::phasar::log::detail::augment_location(__FILENAME__, __FUNCTION__, \
                                                        __LINE__)               \
                    + fmt::format(__VA_ARGS__));                               \
        }                                                                          \
    } while (0)

#define PHASAR_LOG_CRITICAL(module, ...)                                            \
    do {                                                                            \
        if (::phasar::log::should_log(module, ::phasar::log::Level::Critical)) {    \
            ::phasar::log::write(module, ::phasar::log::Level::Critical,            \
                ::phasar::log::detail::augment_location(__FILENAME__, __FUNCTION__, \
                                                        __LINE__)               \
                    + fmt::format(__VA_ARGS__));                               \
        }                                                                           \
    } while (0)

// ---------------------------------------------------------------------------
// PHASAR_THROW — the unified "log once, throw once" failure primitive.
//
// Logs the message at error level on the "error" module logger (with the
// [file:function@line] location tag) and throws phasar::Error carrying the
// identical message. The CLI top level therefore never re-logs a phasar::Error.
//
// Usage:  PHASAR_THROW(FitsError, "cannot read column {}: {}", name, status);
// ---------------------------------------------------------------------------
#define PHASAR_THROW(error_code, ...)                                              \
    do {                                                                           \
        const std::string phasar_throw_message =                                   \
            ::phasar::log::detail::augment_location(__FILENAME__, __FUNCTION__,    \
                                                    __LINE__)                      \
            + fmt::format(__VA_ARGS__);                                           \
        ::phasar::log::write("error", ::phasar::log::Level::Error,                 \
                             phasar_throw_message);                                \
        throw ::phasar::Error(::phasar::ErrorCode::error_code,                     \
                              phasar_throw_message);                               \
    } while (0)
