#include "phasar/core/mjd.hpp"

#include <cmath>
#include <cstdio>
#include <iomanip>
#include <sstream>

namespace phasar {

void MJD::normalize() noexcept {
    if (!std::isfinite(frac_sec)) {
        frac_sec = 0.0;
    }

    const double whole_from_frac = std::floor(frac_sec);
    int64_t total_sec = static_cast<int64_t>(int_sec) + static_cast<int64_t>(whole_from_frac);
    frac_sec -= whole_from_frac;

    // Guard against IEEE-754 edge case where e.g. -1e-17 - (-1.0) == 1.0
    if (frac_sec >= 1.0) {
        frac_sec -= 1.0;
        ++total_sec;
    } else if (frac_sec < 0.0) {
        frac_sec = 0.0;
    }

    int64_t day_carry = total_sec / kSecondsPerDay;
    int64_t rem_sec   = total_sec % kSecondsPerDay;
    if (rem_sec < 0) {
        rem_sec += kSecondsPerDay;
        --day_carry;
    }

    int_day += day_carry;
    int_sec  = static_cast<int32_t>(rem_sec);
}

MJD MJD::from_double_days(double mjd_days) noexcept {
    const double whole_days = std::floor(mjd_days);
    const double rem_secs   = (mjd_days - whole_days) * static_cast<double>(kSecondsPerDay);
    const double whole_secs = std::floor(rem_secs);
    return MJD(static_cast<int64_t>(whole_days),
               static_cast<int32_t>(whole_secs),
               rem_secs - whole_secs);
}

double MJD::diff_seconds(const MJD& other) const noexcept {
    const int64_t d_days = int_day - other.int_day;
    const int64_t d_secs = static_cast<int64_t>(int_sec) - static_cast<int64_t>(other.int_sec);
    const double  d_frac = frac_sec - other.frac_sec;
    return static_cast<double>(d_days * kSecondsPerDay + d_secs) + d_frac;
}

MJD MJD::add_seconds(double dt_seconds) const noexcept {
    MJD out = *this;
    if (!std::isfinite(dt_seconds)) {
        return out;
    }
    const double whole_dt = std::floor(dt_seconds);
    const double frac_dt  = dt_seconds - whole_dt;

    int64_t total_sec = static_cast<int64_t>(out.int_sec) + static_cast<int64_t>(whole_dt);
    int64_t day_carry = total_sec / kSecondsPerDay;
    int64_t rem_sec   = total_sec % kSecondsPerDay;
    if (rem_sec < 0) {
        rem_sec += kSecondsPerDay;
        --day_carry;
    }

    out.int_day  += day_carry;
    out.int_sec   = static_cast<int32_t>(rem_sec);
    out.frac_sec += frac_dt;
    out.normalize();
    return out;
}

double MJD::to_double_days() const noexcept {
    return static_cast<double>(int_day) +
           (static_cast<double>(int_sec) + frac_sec) / static_cast<double>(kSecondsPerDay);
}

std::string MJD::to_string(int precision) const {
    MJD norm = *this;
    norm.normalize();

    if (precision < 0) {
        precision = 0;
    }
    const double frac_day =
        (static_cast<double>(norm.int_sec) + norm.frac_sec) / static_cast<double>(kSecondsPerDay);

    std::ostringstream oss;
    oss << std::fixed << std::setprecision(precision) << frac_day;
    std::string frac_str = oss.str();

    // Handle rounding of 0.999999... up to 1.000000...
    int64_t display_day = norm.int_day;
    if (!frac_str.empty() && frac_str[0] == '1') {
        ++display_day;
        frac_str[0] = '0';
    }

    if (precision == 0) {
        return std::to_string(display_day);
    }
    const std::size_t dot = frac_str.find('.');
    return std::to_string(display_day) +
           (dot != std::string::npos ? frac_str.substr(dot) : std::string{});
}

bool MJD::operator==(const MJD& rhs) const noexcept {
    MJD a = *this;
    MJD b = rhs;
    a.normalize();
    b.normalize();
    return a.int_day == b.int_day && a.int_sec == b.int_sec && a.frac_sec == b.frac_sec;
}

bool MJD::operator<(const MJD& rhs) const noexcept {
    MJD a = *this;
    MJD b = rhs;
    a.normalize();
    b.normalize();
    if (a.int_day != b.int_day) {
        return a.int_day < b.int_day;
    }
    if (a.int_sec != b.int_sec) {
        return a.int_sec < b.int_sec;
    }
    return a.frac_sec < b.frac_sec;
}

} // namespace phasar
