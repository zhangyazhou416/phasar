#include "phasar/ops/fft.hpp"

#include <cmath>
#include <complex>
#include <mutex>
#include <vector>

#include "phasar/core/error.hpp"

#ifdef PHASAR_USE_FFTW3
#include <fftw3.h>
#else
#define POCKETFFT_NO_MULTITHREADING
#include <pocketfft_hdronly.h>
#endif

#include "internal/log_macros.hpp"

namespace phasar::ops {

namespace {

constexpr double kTwoPi = 6.283185307179586476925286766559;

#ifdef PHASAR_USE_FFTW3
std::mutex& fftw_plan_mutex() {
    static std::mutex m;
    return m;
}
#endif

} // namespace

std::string_view fft_backend_name() noexcept {
#ifdef PHASAR_USE_FFTW3
    return "fftw3f";
#else
    return "pocketfft";
#endif
}

struct FftWorkspace::Impl {
    std::size_t                       nbin = 0;
    std::vector<std::complex<float>>  spec_scratch;

#ifdef PHASAR_USE_FFTW3
    float*         real_buf = nullptr;
    fftwf_complex* cmplx_buf = nullptr;
    fftwf_plan     plan_r2c = nullptr;
    fftwf_plan     plan_c2r = nullptr;

    explicit Impl(std::size_t n) : nbin(n), spec_scratch(n / 2 + 1) {
        std::lock_guard<std::mutex> lock(fftw_plan_mutex());
        real_buf  = fftwf_alloc_real(nbin);
        cmplx_buf = fftwf_alloc_complex(nbin / 2 + 1);
        plan_r2c  = fftwf_plan_dft_r2c_1d(static_cast<int>(nbin), real_buf, cmplx_buf, FFTW_ESTIMATE);
        plan_c2r  = fftwf_plan_dft_c2r_1d(static_cast<int>(nbin), cmplx_buf, real_buf, FFTW_ESTIMATE);
    }

    ~Impl() {
        std::lock_guard<std::mutex> lock(fftw_plan_mutex());
        if (plan_r2c != nullptr) fftwf_destroy_plan(plan_r2c);
        if (plan_c2r != nullptr) fftwf_destroy_plan(plan_c2r);
        if (real_buf != nullptr) fftwf_free(real_buf);
        if (cmplx_buf != nullptr) fftwf_free(cmplx_buf);
    }
#else
    explicit Impl(std::size_t n) : nbin(n), spec_scratch(n / 2 + 1) {}
#endif
};

FftWorkspace::FftWorkspace(std::size_t nbin) : nbin_(nbin) {
    if (nbin_ == 0) {
        PHASAR_THROW(InvalidArgument, "FftWorkspace nbin must be > 0");
    }
    impl_ = std::make_unique<Impl>(nbin_);
}

FftWorkspace::~FftWorkspace() = default;
FftWorkspace::FftWorkspace(FftWorkspace&&) noexcept = default;
FftWorkspace& FftWorkspace::operator=(FftWorkspace&&) noexcept = default;

void FftWorkspace::forward_r2c(const float* in_real, std::complex<float>* out_spec) {
#ifdef PHASAR_USE_FFTW3
    fftwf_execute_dft_r2c(impl_->plan_r2c, const_cast<float*>(in_real),
                          reinterpret_cast<fftwf_complex*>(out_spec));
#else
    const pocketfft::shape_t  shape{nbin_};
    const pocketfft::stride_t stride_in{static_cast<std::ptrdiff_t>(sizeof(float))};
    const pocketfft::stride_t stride_out{static_cast<std::ptrdiff_t>(sizeof(std::complex<float>))};
    pocketfft::r2c(shape, stride_in, stride_out, /*axis=*/0, /*forward=*/true,
                   in_real, out_spec, 1.0f, /*nthreads=*/1);
#endif
}

void FftWorkspace::inverse_c2r(const std::complex<float>* in_spec, float* out_real) {
    const float inv_n = 1.0f / static_cast<float>(nbin_);
#ifdef PHASAR_USE_FFTW3
    // FFTW c2r may overwrite input buffer, so copy into workspace scratch first
    std::copy_n(in_spec, nbin_ / 2 + 1, reinterpret_cast<std::complex<float>*>(impl_->cmplx_buf));
    fftwf_execute_dft_c2r(impl_->plan_c2r, impl_->cmplx_buf, out_real);
    for (std::size_t i = 0; i < nbin_; ++i) {
        out_real[i] *= inv_n;
    }
#else
    const pocketfft::shape_t  shape{nbin_};
    const pocketfft::stride_t stride_in{static_cast<std::ptrdiff_t>(sizeof(std::complex<float>))};
    const pocketfft::stride_t stride_out{static_cast<std::ptrdiff_t>(sizeof(float))};
    pocketfft::c2r(shape, stride_in, stride_out, /*axis=*/0, /*forward=*/false,
                   in_spec, out_real, inv_n, /*nthreads=*/1);
#endif
}

void FftWorkspace::rotate_phase(float* profile, double phase_turns) {
    if (!std::isfinite(phase_turns)) {
        PHASAR_THROW(NumericalError, "Non-finite phase rotation");
    }
    phase_turns -= std::floor(phase_turns);
    if (phase_turns == 0.0 || nbin_ <= 1) {
        return;
    }

    auto* spec = impl_->spec_scratch.data();
    forward_r2c(profile, spec);

    // Positive phase_turns multiplies harmonic k by exp(+i * 2*pi*k*phase_turns),
    // shifting x[n] -> x[(n + phase_turns * N) mod N] (matching PSRCHIVE shift.C).
    const double      rad_per_k = kTwoPi * phase_turns;
    const std::size_t k_max     = (nbin_ - 1) / 2;
    for (std::size_t k = 1; k <= k_max; ++k) {
        const double angle = static_cast<double>(k) * rad_per_k;
        const double c     = std::cos(angle);
        const double s     = std::sin(angle);
        const double re    = static_cast<double>(spec[k].real());
        const double im    = static_cast<double>(spec[k].imag());
        spec[k]            = std::complex<float>(static_cast<float>(re * c - im * s),
                                                 static_cast<float>(re * s + im * c));
    }

    inverse_c2r(spec, profile);
}

} // namespace phasar::ops
