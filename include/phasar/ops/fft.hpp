#pragma once

#include <complex>
#include <cstddef>
#include <memory>
#include <string_view>

namespace phasar::ops {

/// Active compile-time FFT backend name ("pocketfft" or "fftw3f").
std::string_view fft_backend_name() noexcept;

/// Thread-local reusable 1D real-to-complex / complex-to-real FFT workspace.
/// Allocate one per worker thread to achieve zero heap allocations inside hot loops.
class FftWorkspace {
public:
    explicit FftWorkspace(std::size_t nbin);
    ~FftWorkspace();

    FftWorkspace(const FftWorkspace&)            = delete;
    FftWorkspace& operator=(const FftWorkspace&) = delete;
    FftWorkspace(FftWorkspace&&) noexcept;
    FftWorkspace& operator=(FftWorkspace&&) noexcept;

    std::size_t nbin() const noexcept { return nbin_; }
    std::size_t complex_size() const noexcept { return nbin_ / 2 + 1; }

    /// Forward unnormalized 1D R2C DFT: real[nbin] -> spec[nbin/2 + 1].
    void forward_r2c(const float* in_real, std::complex<float>* out_spec);

    /// Backward normalized (1/N) 1D C2R IDFT: spec[nbin/2 + 1] -> real[nbin].
    void inverse_c2r(const std::complex<float>* in_spec, float* out_real);

    /// In-place Fourier-domain phase shift matching PSRCHIVE convention:
    /// positive phase_turns shifts the pulse LEFT (earlier in bin index).
    void rotate_phase(float* profile, double phase_turns);

private:
    struct Impl;
    std::size_t           nbin_ = 0;
    std::unique_ptr<Impl> impl_;
};

} // namespace phasar::ops
