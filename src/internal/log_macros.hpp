#pragma once

#include <chrono>
#include <memory>
#include <string>
#include <string_view>

#include <spdlog/spdlog.h>

namespace phasar::log::detail {

/// Fetch (or lazily create) the named spdlog logger owned by Phasar's private registry.
std::shared_ptr<spdlog::logger> get_logger(std::string_view module);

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

#define PHASAR_LOG_TRACE(module, ...) \
    SPDLOG_LOGGER_TRACE(::phasar::log::detail::get_logger(module), __VA_ARGS__)

#define PHASAR_LOG_DEBUG(module, ...) \
    SPDLOG_LOGGER_DEBUG(::phasar::log::detail::get_logger(module), __VA_ARGS__)

#define PHASAR_LOG_INFO(module, ...) \
    SPDLOG_LOGGER_INFO(::phasar::log::detail::get_logger(module), __VA_ARGS__)

#define PHASAR_LOG_WARN(module, ...) \
    SPDLOG_LOGGER_WARN(::phasar::log::detail::get_logger(module), __VA_ARGS__)

#define PHASAR_LOG_ERROR(module, ...) \
    SPDLOG_LOGGER_ERROR(::phasar::log::detail::get_logger(module), __VA_ARGS__)
