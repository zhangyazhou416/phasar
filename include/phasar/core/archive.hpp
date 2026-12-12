#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "phasar/core/aligned_buffer.hpp"
#include "phasar/core/extension.hpp"
#include "phasar/core/history.hpp"
#include "phasar/core/metadata.hpp"
#include "phasar/core/mjd.hpp"
#include "phasar/core/state.hpp"
#include "phasar/core/tensor_view.hpp"

namespace phasar {

/// Explicit per-call execution configuration (replaces global mutable state).
struct ExecutionContext {
    int num_threads = 0;  // 0 = runtime default (OpenMP / hardware concurrency)
};

/// Core folded pulsar archive container.
/// Stores profile samples in one 64-byte-aligned contiguous block laid out as
/// [nsub, npol, nchan, nbin], matching PSRFITS SUBINT order with zero transpose.
class Archive {
public:
    Archive() = default;
    Archive(std::size_t nsub, std::size_t npol, std::size_t nchan, std::size_t nbin);

    /// Resize the 4D data cube and associated per-(subint, chan) / per-subint arrays.
    /// Zero-initializes data, sets weights to 1.0, and resets metadata arrays to match shape.
    void resize(std::size_t nsub, std::size_t npol, std::size_t nchan, std::size_t nbin);

    /// Resize metadata arrays while keeping the sample buffer unallocated (header-only inspection).
    void resize_header_only(std::size_t nsub, std::size_t npol,
                            std::size_t nchan, std::size_t nbin);

    std::size_t nsub()  const noexcept { return nsub_; }
    std::size_t npol()  const noexcept { return npol_; }
    std::size_t nchan() const noexcept { return nchan_; }
    std::size_t nbin()  const noexcept { return nbin_; }
    std::size_t total_samples() const noexcept { return data_.size(); }
    bool        has_data() const noexcept {
        return data_.size() == (nsub_ * npol_ * nchan_ * nbin_);
    }
    bool        empty() const noexcept { return data_.empty(); }

    float*       raw_data() noexcept { return data_.data(); }
    const float* raw_data() const noexcept { return data_.data(); }

    TensorView4D<float>       data_view() noexcept {
        return {data_.data(), nsub_, npol_, nchan_, nbin_};
    }
    TensorView4D<const float> data_view() const noexcept {
        return {data_.data(), nsub_, npol_, nchan_, nbin_};
    }

    float* profile_ptr(std::size_t isub, std::size_t ipol, std::size_t ichan) noexcept {
        return data_.data() + (((isub * npol_ + ipol) * nchan_ + ichan) * nbin_);
    }
    const float* profile_ptr(std::size_t isub, std::size_t ipol, std::size_t ichan) const noexcept {
        return data_.data() + (((isub * npol_ + ipol) * nchan_ + ichan) * nbin_);
    }

    Span<float> profile_span(std::size_t isub, std::size_t ipol, std::size_t ichan) noexcept {
        return {profile_ptr(isub, ipol, ichan), nbin_};
    }
    Span<const float> profile_span(std::size_t isub, std::size_t ipol,
                                   std::size_t ichan) const noexcept {
        return {profile_ptr(isub, ipol, ichan), nbin_};
    }

    float&       weight(std::size_t isub, std::size_t ichan) noexcept {
        return weights[isub * nchan_ + ichan];
    }
    float        weight(std::size_t isub, std::size_t ichan) const noexcept {
        return weights[isub * nchan_ + ichan];
    }

    double&      freq_mhz(std::size_t isub, std::size_t ichan) noexcept {
        return freqs_mhz[isub * nchan_ + ichan];
    }
    double       freq_mhz(std::size_t isub, std::size_t ichan) const noexcept {
        return freqs_mhz[isub * nchan_ + ichan];
    }

    /// Total observing duration across all subintegrations (seconds).
    double total_duration_sec() const noexcept;

    /// Weighted mean frequency across all non-zero-weight (subint, chan) cells (MHz).
    /// Falls back to meta.centre_freq_mhz if all weights are zero.
    double weighted_centre_freq_mhz() const noexcept;

    /// Append a processing history entry stamped with current UTC time.
    void record_history(std::string command, std::string params_json = "{}");

    /// Verify internal array dimensions are mutually consistent; throws phasar::Error if not.
    void validate() const;

    // [nsub, nchan]
    std::vector<float>  weights;
    std::vector<double> freqs_mhz;

    // [nsub]
    std::vector<MJD>    epochs;
    std::vector<double> durations_sec;
    std::vector<double> folding_periods;

    ObsMetadata               meta;
    PhysicalState             state;
    std::vector<HistoryEntry> history;
    ExtensionStore            extensions;

private:
    std::size_t              nsub_  = 0;
    std::size_t              npol_  = 0;
    std::size_t              nchan_ = 0;
    std::size_t              nbin_  = 0;
    AlignedBuffer<float, 64> data_;
};

} // namespace phasar
