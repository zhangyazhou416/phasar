#pragma once

#include <cstddef>

namespace phasar {

/// Minimal C++17 non-owning 1D view (replaces C++20 std::span without overhead).
template <typename T>
class Span {
public:
    constexpr Span() noexcept = default;
    constexpr Span(T* ptr, std::size_t count) noexcept : data_(ptr), size_(count) {}

    constexpr T*          data() const noexcept { return data_; }
    constexpr std::size_t size() const noexcept { return size_; }
    constexpr bool        empty() const noexcept { return size_ == 0; }

    constexpr T& operator[](std::size_t i) const noexcept { return data_[i]; }

    constexpr T* begin() const noexcept { return data_; }
    constexpr T* end() const noexcept { return data_ + size_; }

    constexpr Span<const T> as_const() const noexcept { return {data_, size_}; }

private:
    T*          data_ = nullptr;
    std::size_t size_ = 0;
};

/// Non-owning 4D row-major view over [nsub, npol, nchan, nbin].
template <typename T>
class TensorView4D {
public:
    constexpr TensorView4D() noexcept = default;
    constexpr TensorView4D(T* ptr, std::size_t nsub, std::size_t npol,
                           std::size_t nchan, std::size_t nbin) noexcept
        : data_(ptr), nsub_(nsub), npol_(npol), nchan_(nchan), nbin_(nbin) {}

    constexpr std::size_t nsub()  const noexcept { return nsub_; }
    constexpr std::size_t npol()  const noexcept { return npol_; }
    constexpr std::size_t nchan() const noexcept { return nchan_; }
    constexpr std::size_t nbin()  const noexcept { return nbin_; }
    constexpr std::size_t size()  const noexcept { return nsub_ * npol_ * nchan_ * nbin_; }
    constexpr bool        empty() const noexcept { return size() == 0; }
    constexpr T*          data()  const noexcept { return data_; }

    constexpr std::size_t offset(std::size_t isub, std::size_t ipol,
                                 std::size_t ichan, std::size_t ibin = 0) const noexcept {
        return (((isub * npol_ + ipol) * nchan_ + ichan) * nbin_) + ibin;
    }

    constexpr T& operator()(std::size_t isub, std::size_t ipol,
                            std::size_t ichan, std::size_t ibin) const noexcept {
        return data_[offset(isub, ipol, ichan, ibin)];
    }

    constexpr Span<T> profile(std::size_t isub, std::size_t ipol,
                              std::size_t ichan) const noexcept {
        return {data_ + offset(isub, ipol, ichan, 0), nbin_};
    }

private:
    T*          data_  = nullptr;
    std::size_t nsub_  = 0;
    std::size_t npol_  = 0;
    std::size_t nchan_ = 0;
    std::size_t nbin_  = 0;
};

} // namespace phasar
