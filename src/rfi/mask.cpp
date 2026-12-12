#include "phasar/rfi/mask.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"

namespace phasar::rfi {

TimeFrequencyMask::TimeFrequencyMask(std::size_t nsub, std::size_t nchan)
    : nsub_(nsub), nchan_(nchan), flags_(nsub * nchan, 0) {}

TimeFrequencyMask TimeFrequencyMask::from_archive(const Archive& arch) {
    TimeFrequencyMask m(arch.nsub(), arch.nchan());
    for (std::size_t is = 0; is < arch.nsub(); ++is) {
        for (std::size_t ic = 0; ic < arch.nchan(); ++ic) {
            if (arch.weight(is, ic) <= 0.0f) {
                m.set_flagged(is, ic, true);
            }
        }
    }
    return m;
}

void TimeFrequencyMask::flag_channel(std::size_t ichan) noexcept {
    if (ichan >= nchan_) return;
    for (std::size_t is = 0; is < nsub_; ++is) {
        flags_[is * nchan_ + ichan] = 1;
    }
}

void TimeFrequencyMask::flag_channel_range(std::size_t begin,
                                           std::size_t end_inclusive) noexcept {
    if (nchan_ == 0 || begin > end_inclusive) return;
    const std::size_t last = std::min(end_inclusive, nchan_ - 1);
    for (std::size_t ic = begin; ic <= last; ++ic) {
        flag_channel(ic);
    }
}

void TimeFrequencyMask::flag_subint(std::size_t isub) noexcept {
    if (isub >= nsub_) return;
    std::fill_n(flags_.data() + isub * nchan_, nchan_, static_cast<std::uint8_t>(1));
}

void TimeFrequencyMask::flag_subint_range(std::size_t begin,
                                          std::size_t end_inclusive) noexcept {
    if (nsub_ == 0 || begin > end_inclusive) return;
    const std::size_t last = std::min(end_inclusive, nsub_ - 1);
    for (std::size_t is = begin; is <= last; ++is) {
        flag_subint(is);
    }
}

void TimeFrequencyMask::flag_freq_range(const Archive& arch, double freq_min_mhz,
                                        double freq_max_mhz) noexcept {
    if (freq_min_mhz > freq_max_mhz) {
        std::swap(freq_min_mhz, freq_max_mhz);
    }
    const std::size_t ns = std::min(nsub_, arch.nsub());
    const std::size_t nc = std::min(nchan_, arch.nchan());
    for (std::size_t is = 0; is < ns; ++is) {
        for (std::size_t ic = 0; ic < nc; ++ic) {
            const double f = arch.freq_mhz(is, ic);
            if (f >= freq_min_mhz && f <= freq_max_mhz) {
                flags_[is * nchan_ + ic] = 1;
            }
        }
    }
}

void TimeFrequencyMask::flag_edge_fraction(double fraction) noexcept {
    if (fraction <= 0.0 || nchan_ == 0) return;
    const std::size_t n_edge =
        std::min<std::size_t>(nchan_, static_cast<std::size_t>(std::floor(fraction * nchan_)));
    if (n_edge == 0) return;
    flag_channel_range(0, n_edge - 1);
    flag_channel_range(nchan_ - n_edge, nchan_ - 1);
}

void TimeFrequencyMask::merge_or(const TimeFrequencyMask& other) {
    if (other.nsub_ != nsub_ || other.nchan_ != nchan_) {
        throw Error(ErrorCode::InvalidArgument, "TimeFrequencyMask dimension mismatch in merge_or");
    }
    for (std::size_t i = 0; i < flags_.size(); ++i) {
        flags_[i] |= other.flags_[i];
    }
}

std::size_t TimeFrequencyMask::flagged_count() const noexcept {
    std::size_t count = 0;
    for (std::uint8_t f : flags_) {
        count += (f != 0) ? 1 : 0;
    }
    return count;
}

double TimeFrequencyMask::flagged_fraction() const noexcept {
    return flags_.empty() ? 0.0
                          : (static_cast<double>(flagged_count()) /
                             static_cast<double>(flags_.size()));
}

std::size_t TimeFrequencyMask::apply(Archive& arch, bool record_history,
                                     const std::string& method_label) const {
    arch.validate();
    if (arch.nsub() != nsub_ || arch.nchan() != nchan_) {
        throw Error(ErrorCode::InvalidArgument,
                    "TimeFrequencyMask shape does not match Archive (nsub, nchan)");
    }

    std::size_t newly_flagged = 0;
    for (std::size_t is = 0; is < nsub_; ++is) {
        for (std::size_t ic = 0; ic < nchan_; ++ic) {
            if (is_flagged(is, ic) && arch.weight(is, ic) > 0.0f) {
                arch.weight(is, ic) = 0.0f;
                ++newly_flagged;
            }
        }
    }

    if (record_history) {
        std::ostringstream oss;
        oss << "{\"method\":\"" << method_label << "\",\"newly_flagged\":" << newly_flagged
            << ",\"total_flagged\":" << flagged_count() << "}";
        arch.record_history("zap", oss.str());
    }

    if (newly_flagged > 0) {
        PHASAR_LOG_INFO("rfi", "{}: newly flagged {}/{} cells ({:.2f}% total zapped)",
                        method_label, newly_flagged, total_cells(), 100.0 * flagged_fraction());
    } else {
        PHASAR_LOG_DEBUG("rfi", "{}: 0 new cells flagged", method_label);
    }
    return newly_flagged;
}

} // namespace phasar::rfi
