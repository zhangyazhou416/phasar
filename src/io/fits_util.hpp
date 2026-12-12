#pragma once

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <fitsio.h>

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"
#include "phasar/io/fits_hdu_handler.hpp"

namespace phasar::io {

struct FitsContext {
    fitsfile* fptr = nullptr;
};

namespace detail {

constexpr double kPi      = 3.1415926535897932384626433832795;
constexpr double kDeg2Rad = kPi / 180.0;
constexpr double kRad2Deg = 180.0 / kPi;

inline std::string fits_error_message(int status, std::string_view context) {
    char status_text[FLEN_STATUS] = {};
    fits_get_errstatus(status, status_text);
    std::string msg = std::string(context) + " (CFITSIO status=" + std::to_string(status) +
                      ": " + status_text + ")";
    char err_line[FLEN_ERRMSG] = {};
    while (fits_read_errmsg(err_line) != 0) {
        msg += "; ";
        msg += err_line;
    }
    return msg;
}

inline void check_fits(int status, std::string_view context) {
    if (status != 0) {
        PHASAR_THROW(FitsError, fits_error_message(status, context));
    }
}

/// RAII wrapper around CFITSIO fitsfile* handle.
class FitsFile {
public:
    FitsFile() = default;
    ~FitsFile() noexcept { close(); }

    FitsFile(const FitsFile&)            = delete;
    FitsFile& operator=(const FitsFile&) = delete;

    FitsFile(FitsFile&& other) noexcept : fptr_(other.fptr_) { other.fptr_ = nullptr; }
    FitsFile& operator=(FitsFile&& other) noexcept {
        if (this != &other) {
            close();
            fptr_       = other.fptr_;
            other.fptr_ = nullptr;
        }
        return *this;
    }

    static FitsFile open_readonly(const std::string& path) {
        FitsFile f;
        int      status = 0;
        fits_open_file(&f.fptr_, path.c_str(), READONLY, &status);
        check_fits(status, "fits_open_file(" + path + ")");
        return f;
    }

    static FitsFile create(const std::string& path, bool overwrite) {
        FitsFile    f;
        int         status   = 0;
        std::string fits_arg = overwrite ? ("!" + path) : path;
        fits_create_file(&f.fptr_, fits_arg.c_str(), &status);
        check_fits(status, "fits_create_file(" + path + ")");
        return f;
    }

    void close() noexcept {
        if (fptr_ != nullptr) {
            int status = 0;
            fits_close_file(fptr_, &status);
            fptr_ = nullptr;
        }
    }

    fitsfile* get() const noexcept { return fptr_; }
    explicit operator bool() const noexcept { return fptr_ != nullptr; }

private:
    fitsfile* fptr_ = nullptr;
};

inline std::string trim_fits_string(const char* s) {
    if (s == nullptr) {
        return {};
    }
    std::string out(s);
    while (!out.empty() && (out.back() == ' ' || out.back() == '\t' || out.back() == '\r' ||
                            out.back() == '\n')) {
        out.pop_back();
    }
    std::size_t start = 0;
    while (start < out.size() && (out[start] == ' ' || out[start] == '\t')) {
        ++start;
    }
    return (start > 0) ? out.substr(start) : out;
}

inline bool is_psrfits_unset_placeholder(fitsfile* fptr, const char* key) {
    int  st              = 0;
    char raw[FLEN_VALUE] = {};
    fits_read_key_str(fptr, key, raw, nullptr, &st);
    fits_clear_errmsg();
    return (st == 0) && (trim_fits_string(raw) == "*");
}

inline std::optional<std::string> read_key_str(fitsfile* fptr, const char* key) {
    int  status          = 0;
    char val[FLEN_VALUE] = {};
    fits_read_key_str(fptr, key, val, nullptr, &status);
    if (status == KEY_NO_EXIST || status == VALUE_UNDEFINED) {
        fits_clear_errmsg();
        return std::nullopt;
    }
    check_fits(status, std::string("fits_read_key_str(") + key + ")");
    std::string trimmed = trim_fits_string(val);
    if (trimmed == "*") {
        return std::nullopt;
    }
    return trimmed;
}

inline std::optional<double> read_key_dbl(fitsfile* fptr, const char* key) {
    int    status = 0;
    double val    = 0.0;
    fits_read_key_dbl(fptr, key, &val, nullptr, &status);
    if (status == KEY_NO_EXIST || status == VALUE_UNDEFINED) {
        fits_clear_errmsg();
        return std::nullopt;
    }
    if (status == BAD_C2D || status == BAD_C2F) {
        fits_clear_errmsg();
        if (is_psrfits_unset_placeholder(fptr, key)) {
            return std::nullopt;
        }
    }
    check_fits(status, std::string("fits_read_key_dbl(") + key + ")");
    return val;
}

inline std::optional<long long> read_key_lng(fitsfile* fptr, const char* key) {
    int       status = 0;
    long long val    = 0;
    fits_read_key_lnglng(fptr, key, &val, nullptr, &status);
    if (status == KEY_NO_EXIST || status == VALUE_UNDEFINED) {
        fits_clear_errmsg();
        return std::nullopt;
    }
    if (status == BAD_C2I || status == BAD_C2D) {
        fits_clear_errmsg();
        if (is_psrfits_unset_placeholder(fptr, key)) {
            return std::nullopt;
        }
    }
    check_fits(status, std::string("fits_read_key_lnglng(") + key + ")");
    return val;
}

inline void write_key_str(fitsfile* fptr, const char* key, const std::string& val,
                          const char* comment = nullptr) {
    int status = 0;
    fits_update_key_str(fptr, key, val.c_str(), comment, &status);
    check_fits(status, std::string("fits_update_key_str(") + key + ")");
}

inline void write_key_dbl(fitsfile* fptr, const char* key, double val,
                          const char* comment = nullptr) {
    int status = 0;
    fits_update_key_dbl(fptr, key, val, -15, comment, &status);
    check_fits(status, std::string("fits_update_key_dbl(") + key + ")");
}

inline void write_key_flt(fitsfile* fptr, const char* key, float val,
                          const char* comment = nullptr) {
    int status = 0;
    fits_update_key_flt(fptr, key, val, -7, comment, &status);
    check_fits(status, std::string("fits_update_key_flt(") + key + ")");
}

inline void write_key_lng(fitsfile* fptr, const char* key, long long val,
                          const char* comment = nullptr) {
    int      status = 0;
    LONGLONG ll     = static_cast<LONGLONG>(val);
    fits_update_key(fptr, TLONGLONG, key, &ll, comment, &status);
    check_fits(status, std::string("fits_update_key(") + key + ")");
}

inline int find_col_optional(fitsfile* fptr, const char* name) {
    int status = 0;
    int colnum = 0;
    fits_get_colnum(fptr, CASEINSEN, const_cast<char*>(name), &colnum, &status);
    if (status == COL_NOT_FOUND) {
        return 0;
    }
    check_fits(status, std::string("fits_get_colnum(") + name + ")");
    return colnum;
}

inline int find_col_required(fitsfile* fptr, const char* name) {
    int col = find_col_optional(fptr, name);
    if (col <= 0) {
        PHASAR_THROW(FitsError, "Required FITS column missing: {}", name);
    }
    return col;
}

// Parse "hh:mm:ss.ssss" -> radians
inline std::optional<double> parse_hms_to_rad(const std::string& text) {
    int    h = 0, m = 0;
    double s = 0.0;
    if (std::sscanf(text.c_str(), "%d:%d:%lf", &h, &m, &s) == 3) {
        const double hours = static_cast<double>(h) + m / 60.0 + s / 3600.0;
        return hours * (15.0 * kDeg2Rad);
    }
    return std::nullopt;
}

// Parse "[+-]dd:mm:ss.sss" -> radians
inline std::optional<double> parse_dms_to_rad(const std::string& text) {
    const std::string trimmed = trim_fits_string(text.c_str());
    if (trimmed.empty()) {
        return std::nullopt;
    }
    double      sign = 1.0;
    const char* p    = trimmed.c_str();
    if (*p == '-') {
        sign = -1.0;
        ++p;
    } else if (*p == '+') {
        ++p;
    }
    int    d = 0, m = 0;
    double s = 0.0;
    if (std::sscanf(p, "%d:%d:%lf", &d, &m, &s) == 3) {
        const double deg = static_cast<double>(d) + m / 60.0 + s / 3600.0;
        return sign * deg * kDeg2Rad;
    }
    return std::nullopt;
}

inline std::string format_rad_to_hms(double rad) {
    double hours = std::fmod(rad * kRad2Deg / 15.0, 24.0);
    if (hours < 0.0) {
        hours += 24.0;
    }
    int    h = static_cast<int>(hours);
    double r = (hours - h) * 60.0;
    int    m = static_cast<int>(r);
    double s = (r - m) * 60.0;
    if (s >= 59.99995) {
        s = 0.0;
        if (++m == 60) {
            m = 0;
            h = (h + 1) % 24;
        }
    }
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%02d:%02d:%07.4f", h, m, s);
    return std::string(buf);
}

inline std::string format_rad_to_dms(double rad) {
    const char sign = (rad < 0.0) ? '-' : '+';
    double     deg  = std::fabs(rad * kRad2Deg);
    int        d    = static_cast<int>(deg);
    double     r    = (deg - d) * 60.0;
    int        m    = static_cast<int>(r);
    double     s    = (r - m) * 60.0;
    if (s >= 59.9995) {
        s = 0.0;
        if (++m == 60) {
            m = 0;
            ++d;
        }
    }
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%c%02d:%02d:%06.3f", sign, d, m, s);
    return std::string(buf);
}

// Built-in PSRFITS extension handlers (defined in psrfits_hdu_handlers.cpp)
std::vector<std::unique_ptr<FitsHduHandler>> create_builtin_psrfits_handlers();

// Lossless copy of current HDU into/from RawFitsHdu via CFITSIO memfile
RawFitsHdu copy_current_hdu_to_raw(fitsfile* src, const std::string& extname);
void       append_raw_hdu(fitsfile* dst, const RawFitsHdu& raw);

} // namespace detail
} // namespace phasar::io
