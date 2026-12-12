#pragma once

#include <algorithm>
#include <cstddef>
#include <memory>
#include <new>
#include <type_traits>
#include <utility>

namespace phasar {

/// Owning contiguous buffer with guaranteed cache-line / SIMD alignment.
/// Uses standard C++17 aligned operator new/delete so Linux and macOS behave
/// identically without platform aligned_alloc size-multiple quirks.
template <typename T, std::size_t Alignment = 64>
class AlignedBuffer {
    static_assert(std::is_trivially_copyable_v<T>,
                  "AlignedBuffer is intended for numeric / trivially copyable types");
    static_assert(Alignment >= alignof(T) && (Alignment & (Alignment - 1)) == 0,
                  "Alignment must be a power of two >= alignof(T)");

public:
    AlignedBuffer() noexcept = default;

    explicit AlignedBuffer(std::size_t count, const T& value = T{}) {
        assign(count, value);
    }

    ~AlignedBuffer() noexcept { deallocate(); }

    AlignedBuffer(const AlignedBuffer& other) {
        if (other.size_ > 0) {
            data_ = allocate_raw(other.size_);
            std::uninitialized_copy_n(other.data_, other.size_, data_);
            size_ = other.size_;
        }
    }

    AlignedBuffer& operator=(const AlignedBuffer& other) {
        if (this != &other) {
            AlignedBuffer tmp(other);
            swap(tmp);
        }
        return *this;
    }

    AlignedBuffer(AlignedBuffer&& other) noexcept
        : data_(std::exchange(other.data_, nullptr)),
          size_(std::exchange(other.size_, 0)) {}

    AlignedBuffer& operator=(AlignedBuffer&& other) noexcept {
        if (this != &other) {
            deallocate();
            data_ = std::exchange(other.data_, nullptr);
            size_ = std::exchange(other.size_, 0);
        }
        return *this;
    }

    void assign(std::size_t count, const T& value = T{}) {
        if (count == 0) {
            clear();
            return;
        }
        if (count != size_) {
            T* fresh = allocate_raw(count);
            std::uninitialized_fill_n(fresh, count, value);
            deallocate();
            data_ = fresh;
            size_ = count;
        } else {
            std::fill_n(data_, size_, value);
        }
    }

    void resize(std::size_t count, const T& value = T{}) {
        if (count == size_) {
            return;
        }
        if (count == 0) {
            clear();
            return;
        }
        T* fresh = allocate_raw(count);
        const std::size_t to_copy = std::min(size_, count);
        if (to_copy > 0) {
            std::uninitialized_copy_n(data_, to_copy, fresh);
        }
        if (count > to_copy) {
            std::uninitialized_fill_n(fresh + to_copy, count - to_copy, value);
        }
        deallocate();
        data_ = fresh;
        size_ = count;
    }

    void clear() noexcept { deallocate(); }

    void swap(AlignedBuffer& other) noexcept {
        std::swap(data_, other.data_);
        std::swap(size_, other.size_);
    }

    T*          data() noexcept { return data_; }
    const T*    data() const noexcept { return data_; }
    std::size_t size() const noexcept { return size_; }
    bool        empty() const noexcept { return size_ == 0; }

    T&       operator[](std::size_t i) noexcept { return data_[i]; }
    const T& operator[](std::size_t i) const noexcept { return data_[i]; }

    T*       begin() noexcept { return data_; }
    T*       end() noexcept { return data_ + size_; }
    const T* begin() const noexcept { return data_; }
    const T* end() const noexcept { return data_ + size_; }

private:
    static T* allocate_raw(std::size_t count) {
        return static_cast<T*>(::operator new(count * sizeof(T), std::align_val_t{Alignment}));
    }

    void deallocate() noexcept {
        if (data_ != nullptr) {
            ::operator delete(data_, std::align_val_t{Alignment});
            data_ = nullptr;
            size_ = 0;
        }
    }

    T*          data_ = nullptr;
    std::size_t size_ = 0;
};

} // namespace phasar
