#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <string>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "phasar/core/archive.hpp"
#include "phasar/io/codec.hpp"
#include "phasar/ops/dispersion.hpp"
#include "phasar/ops/scrunch.hpp"

namespace fs = std::filesystem;

namespace {

constexpr double kTwoPi = 6.283185307179586476925286766559;

std::string find_psrchive_pam() {
    const char* candidates[] = {
        "/home/zhangyazhou/Pulsar/bin/pam",
        "/usr/local/bin/pam",
        "/usr/bin/pam",
    };
    for (const char* p : candidates) {
        if (fs::exists(p)) {
            return p;
        }
    }
    return {};
}

} // namespace

TEST_CASE("Golden regression: Phasar dedisperse+fscrunch+tscrunch+pscrunch matches PSRCHIVE pam -DFTp",
          "[golden][pam]") {
    const std::string pam_bin = find_psrchive_pam();
    if (pam_bin.empty()) {
        SKIP("PSRCHIVE 'pam' binary not installed; skipping golden oracle check");
    }

    constexpr std::size_t kSub  = 4;
    constexpr std::size_t kPol  = 4;
    constexpr std::size_t kChan = 16;
    constexpr std::size_t kBin  = 128;
    constexpr double      kDm   = 15.25;
    constexpr double      kRef  = 1400.0;
    constexpr double      kP0   = 0.20;

    // Build a realistic dispersed multi-subint, multi-pol, negative-BW PSRFITS archive
    phasar::Archive input(kSub, kPol, kChan, kBin);
    input.meta.source_name       = "J0437-4715";
    input.meta.telescope         = "Parkes";
    input.meta.epochs_convention = "VALID";
    input.meta.start_epoch       = phasar::MJD(60500, 1000, 0.0);
    input.meta.centre_freq_mhz   = kRef;
    input.meta.bandwidth_mhz     = -320.0;
    input.state.pol_state        = phasar::PolState::Coherence;
    input.state.flux_scale       = phasar::FluxScale::Jansky;
    input.state.dm               = kDm;
    input.state.dedispersed      = false;
    input.record_history("phasar golden input");

    for (std::size_t is = 0; is < kSub; ++is) {
        input.durations_sec[is]   = 10.0;
        input.epochs[is]          = input.meta.start_epoch.add_seconds(10.0 * is + 5.0);
        input.folding_periods[is] = kP0;
        for (std::size_t ic = 0; ic < kChan; ++ic) {
            const double freq = 1550.0 - 20.0 * static_cast<double>(ic);
            input.freq_mhz(is, ic) = freq;
            input.weight(is, ic)   = (ic == 4) ? 0.0f : (1.0f + 0.1f * static_cast<float>(ic));

            const double dt = phasar::ops::dispersion_delay_sec(kDm, freq, kRef);
            const double center_ph = 0.50 + dt / kP0;

            for (std::size_t ip = 0; ip < kPol; ++ip) {
                const double pol_scale = (ip == 0) ? 1.2 : (ip == 1 ? 0.8 : 0.1);
                float*       prof      = input.profile_ptr(is, ip, ic);
                for (std::size_t ib = 0; ib < kBin; ++ib) {
                    const double ph = static_cast<double>(ib) / static_cast<double>(kBin);
                    double       v  = 0.5;
                    for (int k = 1; k <= 6; ++k) {
                        v += 2.0 * std::exp(-0.12 * k * k) *
                             std::cos(kTwoPi * k * (ph - center_ph));
                    }
                    prof[ib] = static_cast<float>(pol_scale * v * (1.0 + 0.05 * is));
                }
            }
        }
    }

    const fs::path tmp_in  = fs::temp_directory_path() / "phasar_golden_in.fits";
    const fs::path tmp_pam = fs::temp_directory_path() / "phasar_golden_in.DFTp";
    std::error_code ec;
    fs::remove(tmp_in, ec);
    fs::remove(tmp_pam, ec);

    // Save input as Float32 so int16 input quantization doesn't mask numerical precision
    phasar::io::WriteOptions wopt;
    wopt.storage   = phasar::io::WriteOptions::StorageType::Float32;
    wopt.overwrite = true;
    phasar::io::save_archive(input, tmp_in, wopt);

    // Run real PSRCHIVE pam -DFTp
    const std::string cmd =
        pam_bin + " -DFTp -e DFTp \"" + tmp_in.string() + "\" >/dev/null 2>&1";
    const int rc = std::system(cmd.c_str());
    REQUIRE(rc == 0);
    REQUIRE(fs::exists(tmp_pam));

    // Load PSRCHIVE's golden output
    const phasar::Archive golden = phasar::io::load_archive(tmp_pam);

    // Run Phasar's equivalent pipeline on the same input
    phasar::Archive ours = phasar::io::load_archive(tmp_in);
    phasar::ops::dedisperse(ours);
    phasar::ops::pscrunch(ours);
    phasar::ops::fscrunch(ours, 0);
    phasar::ops::tscrunch(ours, 0);

    REQUIRE(ours.nsub() == golden.nsub());
    REQUIRE(ours.npol() == golden.npol());
    REQUIRE(ours.nchan() == golden.nchan());
    REQUIRE(ours.nbin() == golden.nbin());
    REQUIRE(ours.state.dedispersed == golden.state.dedispersed);
    REQUIRE(ours.freq_mhz(0, 0) == Catch::Approx(golden.freq_mhz(0, 0)).margin(1e-4));

    // Compare profile samples (pam writes int16 by default, so max diff <= ~2e-4 relative to peak)
    const float* p_ours = ours.profile_ptr(0, 0, 0);
    const float* p_gold = golden.profile_ptr(0, 0, 0);
    double       max_abs_err = 0.0;
    double       peak_val    = 0.0;
    for (std::size_t i = 0; i < kBin; ++i) {
        max_abs_err = std::max(max_abs_err, std::fabs(static_cast<double>(p_ours[i] - p_gold[i])));
        peak_val    = std::max(peak_val, std::fabs(static_cast<double>(p_gold[i])));
    }
    const double rel_err = max_abs_err / peak_val;
    INFO("Max abs diff vs PSRCHIVE pam -DFTp = " << max_abs_err << ", rel_err = " << rel_err);
    REQUIRE(rel_err < 1e-4);

    fs::remove(tmp_in, ec);
    fs::remove(tmp_pam, ec);
}
