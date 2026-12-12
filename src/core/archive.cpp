#include "phasar/core/archive.hpp"

#include <ctime>
#include <limits>
#include <string>

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"

namespace phasar {

std::string utc_timestamp_now() {
    const std::time_t now = std::time(nullptr);
    std::tm utc_tm{};
#if defined(_WIN32)
    gmtime_s(&utc_tm, &now);
#else
    gmtime_r(&now, &utc_tm);
#endif
    char buf[32];
    const std::size_t n = std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &utc_tm);
    return std::string(buf, n);
}

Archive::Archive(std::size_t nsub, std::size_t npol, std::size_t nchan, std::size_t nbin) {
    resize(nsub, npol, nchan, nbin);
}

void Archive::resize(std::size_t nsub, std::size_t npol, std::size_t nchan, std::size_t nbin) {
    // Check multiplication overflow before allocating.
    const auto safe_mul = [](std::size_t a, std::size_t b) -> std::size_t {
        if (a != 0 && b > std::numeric_limits<std::size_t>::max() / a) {
            throw Error(ErrorCode::InvalidArgument, "Archive dimension product overflows size_t");
        }
        return a * b;
    };

    const std::size_t nsub_nchan = safe_mul(nsub, nchan);
    const std::size_t total = safe_mul(safe_mul(safe_mul(nsub, npol), nchan), nbin);

    data_.assign(total, 0.0f);
    weights.assign(nsub_nchan, 1.0f);
    freqs_mhz.assign(nsub_nchan, 0.0);
    epochs.assign(nsub, MJD{});
    durations_sec.assign(nsub, 0.0);
    folding_periods.assign(nsub, 0.0);
    if (meta.pointing.has_value()) {
        meta.pointing->resize(nsub);
    }

    nsub_  = nsub;
    npol_  = npol;
    nchan_ = nchan;
    nbin_  = nbin;

    PHASAR_LOG_TRACE("core", "Archive resized to shape=({}, {}, {}, {}) ({} samples)",
                     nsub_, npol_, nchan_, nbin_, total);
}

void Archive::resize_header_only(std::size_t nsub, std::size_t npol,
                                 std::size_t nchan, std::size_t nbin) {
    if (nsub != 0 && nchan > std::numeric_limits<std::size_t>::max() / nsub) {
        throw Error(ErrorCode::InvalidArgument, "Archive nsub * nchan overflows size_t");
    }
    const std::size_t nsub_nchan = nsub * nchan;

    data_.clear();
    weights.assign(nsub_nchan, 1.0f);
    freqs_mhz.assign(nsub_nchan, 0.0);
    epochs.assign(nsub, MJD{});
    durations_sec.assign(nsub, 0.0);
    folding_periods.assign(nsub, 0.0);
    if (meta.pointing.has_value()) {
        meta.pointing->resize(nsub);
    }

    nsub_  = nsub;
    npol_  = npol;
    nchan_ = nchan;
    nbin_  = nbin;

    PHASAR_LOG_TRACE("core", "Archive resized header-only to shape=({}, {}, {}, {})",
                     nsub_, npol_, nchan_, nbin_);
}

double Archive::total_duration_sec() const noexcept {
    double sum = 0.0;
    for (double d : durations_sec) {
        sum += d;
    }
    return sum;
}

double Archive::weighted_centre_freq_mhz() const noexcept {
    double w_sum  = 0.0;
    double wf_sum = 0.0;
    const std::size_t n = weights.size();
    for (std::size_t i = 0; i < n && i < freqs_mhz.size(); ++i) {
        if (weights[i] > 0.0f) {
            const double w = static_cast<double>(weights[i]);
            w_sum  += w;
            wf_sum += w * freqs_mhz[i];
        }
    }
    return (w_sum > 0.0) ? (wf_sum / w_sum) : meta.centre_freq_mhz;
}

void Archive::record_history(std::string command, std::string params_json) {
    history.push_back(HistoryEntry{
        utc_timestamp_now(),
        std::move(command),
        std::move(params_json),
    });
}

void Archive::validate() const {
    const std::size_t expected_samples = nsub_ * npol_ * nchan_ * nbin_;
    if (data_.size() != expected_samples) {
        throw Error(ErrorCode::InvalidState, "Archive data buffer size does not match shape");
    }
    if (weights.size() != nsub_ * nchan_) {
        throw Error(ErrorCode::InvalidState, "Archive weights size does not match nsub * nchan");
    }
    if (freqs_mhz.size() != nsub_ * nchan_) {
        throw Error(ErrorCode::InvalidState, "Archive freqs_mhz size does not match nsub * nchan");
    }
    if (epochs.size() != nsub_) {
        throw Error(ErrorCode::InvalidState, "Archive epochs size does not match nsub");
    }
    if (durations_sec.size() != nsub_) {
        throw Error(ErrorCode::InvalidState, "Archive durations_sec size does not match nsub");
    }
    if (folding_periods.size() != nsub_) {
        throw Error(ErrorCode::InvalidState, "Archive folding_periods size does not match nsub");
    }
    if (meta.pointing.has_value() && meta.pointing->size() != nsub_) {
        throw Error(ErrorCode::InvalidState, "Archive pointing table size does not match nsub");
    }
}

} // namespace phasar
