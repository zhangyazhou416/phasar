#include <cmath>
#include <filesystem>
#include <string>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <fitsio.h>

#include "phasar/core/archive.hpp"
#include "phasar/core/error.hpp"
#include "phasar/core/predictor.hpp"
#include "phasar/io/codec.hpp"
#include "phasar/io/fits_hdu_handler.hpp"
#include "phasar/io/psrfits_codec.hpp"

namespace fs = std::filesystem;

namespace {

phasar::Archive make_synthetic_archive() {
    constexpr std::size_t kSub  = 3;
    constexpr std::size_t kPol  = 4;
    constexpr std::size_t kChan = 8;
    constexpr std::size_t kBin  = 64;

    phasar::Archive arch(kSub, kPol, kChan, kBin);
    arch.meta.source_name       = "J0437-4715";
    arch.meta.telescope         = "FAST";
    arch.meta.observer          = "PhasarTest";
    arch.meta.project_id        = "PT2026";
    arch.meta.obs_mode          = "PSR";
    arch.meta.epochs_convention = "VALID";
    arch.meta.start_epoch       = phasar::MJD(60500, 12345, 0.678901234);
    arch.meta.ra_rad            = 1.21024;
    arch.meta.dec_rad           = -0.82471;
    arch.meta.centre_freq_mhz   = 1250.0;
    arch.meta.bandwidth_mhz     = -400.0; // Negative bandwidth (descending frequencies)

    phasar::ReceiverInfo rcvr;
    rcvr.name          = "19BEAM";
    rcvr.basis         = phasar::ReceiverInfo::Basis::Linear;
    rcvr.hand          = -1;
    rcvr.symm_angle    = 0.25;
    rcvr.xy_phase      = -0.5;
    rcvr.feed_angle    = 0.1;
    rcvr.tracking_mode = "FA";
    arch.meta.receiver = rcvr;

    phasar::BackendInfo be;
    be.name           = "ROACH2";
    be.config_file    = "fast_19beam.cfg";
    be.phase          = 1;
    be.dcc            = 1;
    be.delay          = 1.25e-6;
    arch.meta.backend = be;

    phasar::SubintPointing pt;
    pt.resize(kSub);
    for (std::size_t isub = 0; isub < kSub; ++isub) {
        pt.lst_sec[isub]     = 1000.0 + 30.0 * static_cast<double>(isub);
        pt.ra_deg[isub]      = 69.34;
        pt.dec_deg[isub]     = -47.25;
        pt.par_ang_deg[isub] = 12.5f + static_cast<float>(isub);
        pt.tel_az_deg[isub]  = 180.0f;
        pt.tel_zen_deg[isub] = 22.0f;
        pt.aux_dm[isub]      = 0.001 * static_cast<double>(isub);
        pt.aux_rm[isub]      = -0.05 * static_cast<double>(isub);
    }
    arch.meta.pointing = std::move(pt);

    arch.meta.ephemeris_par = "PSRJ J0437-4715\nDM 2.64476\nF0 173.6879458\n";
    arch.meta.predictor_raw = "ChebyModelSet 1 segments\nChebyModel BEGIN\nChebyModel END\n";

    auto& polyco = arch.extensions.emplace<phasar::PolycoExtension>();
    phasar::PolycoRow prow;
    prow.date_pro = "2026-12-12T00:00:00";
    prow.polyver  = "TEMPO1";
    prow.nspan    = 60;
    prow.ncoef    = 6;
    prow.npblk    = 1;
    prow.nsite    = "fast";
    prow.ref_freq = 1250.0;
    prow.ref_mjd  = 60500.5;
    prow.ref_f0   = 173.6879;
    prow.coeff[0] = 0.12345;
    prow.coeff[1] = -2.5e-6;
    polyco.rows.push_back(prow);

    arch.state.pol_state         = phasar::PolState::Stokes;
    arch.state.flux_scale        = phasar::FluxScale::Jansky;
    arch.state.dedispersed       = true;
    arch.state.faraday_corrected = true;
    arch.state.dm                = 2.64476;
    arch.state.rm                = 1.5;
    arch.state.applied_dm        = 2.64476;
    arch.state.applied_dm_ref_mhz = 1250.0;

    arch.record_history("phasar synthetic_test");

    for (std::size_t isub = 0; isub < kSub; ++isub) {
        arch.durations_sec[isub]   = 10.0;
        arch.epochs[isub]          = arch.meta.start_epoch.add_seconds(10.0 * static_cast<double>(isub) + 5.0);
        arch.folding_periods[isub] = 0.00575745;

        for (std::size_t ichan = 0; ichan < kChan; ++ichan) {
            arch.freq_mhz(isub, ichan) = 1425.0 - 50.0 * static_cast<double>(ichan);
            arch.weight(isub, ichan)   = (ichan == 3) ? 0.0f : 1.0f; // Channel 3 zapped

            for (std::size_t ipol = 0; ipol < kPol; ++ipol) {
                float* prof = arch.profile_ptr(isub, ipol, ichan);
                for (std::size_t ibin = 0; ibin < kBin; ++ibin) {
                    const double phase = static_cast<double>(ibin) / static_cast<double>(kBin);
                    const double pulse =
                        std::exp(-0.5 * std::pow((phase - 0.5) / 0.04, 2.0)) *
                        (10.0 + static_cast<double>(ichan)) *
                        (ipol == 0 ? 1.0 : (ipol == 1 ? 0.3 : -0.15));
                    prof[ibin] = static_cast<float>(pulse + 0.01 * static_cast<double>(isub));
                }
            }
        }
    }
    return arch;
}

class MockFormatCodec final : public phasar::io::ArchiveCodec {
public:
    std::string_view format_name() const noexcept override { return "mockfmt"; }
    bool can_read(const fs::path& p) const override { return p.extension() == ".mock"; }
    phasar::Archive read(const fs::path&, const phasar::io::ReadOptions&) const override {
        phasar::Archive a(1, 1, 2, 4);
        a.meta.source_name = "MOCK_PSR";
        return a;
    }
    void write(const phasar::Archive&, const fs::path&, const phasar::io::WriteOptions&) const override {}
};

} // namespace

TEST_CASE("PsrfitsCodec round-trips Int16Scaled and Float32 archives accurately", "[io][psrfits]") {
    const phasar::Archive orig = make_synthetic_archive();
    const auto            reg  = phasar::io::CodecRegistry::create_default();

    const fs::path f_i16 = fs::temp_directory_path() / "phasar_rt_i16.fits";
    const fs::path f_f32 = fs::temp_directory_path() / "phasar_rt_f32.fits";
    std::error_code ec;
    fs::remove(f_i16, ec);
    fs::remove(f_f32, ec);

    SECTION("Int16Scaled round-trip preserves metadata, extensions, and profiles within 1 LSB") {
        phasar::io::WriteOptions wopt;
        wopt.storage   = phasar::io::WriteOptions::StorageType::Int16Scaled;
        wopt.overwrite = true;
        reg.save(orig, f_i16, "psrfits", wopt);

        const phasar::Archive loaded = reg.load(f_i16);
        REQUIRE(loaded.nsub() == orig.nsub());
        REQUIRE(loaded.npol() == orig.npol());
        REQUIRE(loaded.nchan() == orig.nchan());
        REQUIRE(loaded.nbin() == orig.nbin());

        REQUIRE(loaded.meta.source_name == "J0437-4715");
        REQUIRE(loaded.meta.telescope == "FAST");
        REQUIRE(loaded.meta.bandwidth_mhz == Catch::Approx(-400.0).margin(1e-6));
        REQUIRE(loaded.meta.centre_freq_mhz == Catch::Approx(1250.0).margin(1e-6));
        REQUIRE(loaded.meta.start_epoch.diff_seconds(orig.meta.start_epoch) ==
                Catch::Approx(0.0).margin(1e-9));

        REQUIRE(loaded.meta.receiver.has_value());
        REQUIRE(loaded.meta.receiver->name == "19BEAM");
        REQUIRE(loaded.meta.receiver->hand == -1);
        REQUIRE(loaded.meta.backend.has_value());
        REQUIRE(loaded.meta.backend->name == "ROACH2");
        REQUIRE(loaded.meta.pointing.has_value());
        REQUIRE(loaded.meta.pointing->par_ang_deg[2] == Catch::Approx(14.5f).margin(1e-4f));
        REQUIRE(loaded.meta.pointing->aux_dm[2] == Catch::Approx(0.002).margin(1e-9));

        REQUIRE(loaded.state.pol_state == phasar::PolState::Stokes);
        REQUIRE(loaded.state.flux_scale == phasar::FluxScale::Jansky);
        REQUIRE(loaded.state.dedispersed);
        REQUIRE(loaded.state.faraday_corrected);
        REQUIRE(loaded.state.dm == Catch::Approx(2.64476).margin(1e-9));

        REQUIRE(loaded.meta.ephemeris_par.has_value());
        REQUIRE(loaded.meta.ephemeris_par->find("J0437-4715") != std::string::npos);
        REQUIRE(loaded.meta.predictor_raw.has_value());
        REQUIRE(loaded.meta.predictor_raw->find("ChebyModelSet") != std::string::npos);
        REQUIRE(loaded.extensions.has<phasar::PolycoExtension>());
        REQUIRE(loaded.extensions.get<phasar::PolycoExtension>()->rows[0].coeff[0] ==
                Catch::Approx(0.12345).margin(1e-12));

        // Zero weight & descending frequencies preserved
        REQUIRE(loaded.weight(0, 3) == 0.0f);
        REQUIRE(loaded.freq_mhz(0, 0) > loaded.freq_mhz(0, 7));

        // Profile samples accurate to 16-bit quantization (~1e-3 relative to amplitude ~17)
        for (std::size_t i = 0; i < orig.total_samples(); ++i) {
            REQUIRE(loaded.raw_data()[i] == Catch::Approx(orig.raw_data()[i]).margin(5e-4f));
        }

        // Fast header-only read skips sample allocation
        phasar::io::ReadOptions hopt;
        hopt.load_data = false;
        const phasar::Archive hdr = reg.load(f_i16, hopt);
        REQUIRE(hdr.nsub() == orig.nsub());
        REQUIRE(hdr.nbin() == orig.nbin());
        REQUIRE(!hdr.has_data());
        REQUIRE(hdr.total_samples() == 0);
    }

    SECTION("Float32 round-trip is bit-exact for profile amplitudes") {
        phasar::io::WriteOptions wopt;
        wopt.storage   = phasar::io::WriteOptions::StorageType::Float32;
        wopt.overwrite = true;
        reg.save(orig, f_f32, "psrfits", wopt);

        const phasar::Archive loaded = reg.load(f_f32);
        for (std::size_t i = 0; i < orig.total_samples(); ++i) {
            REQUIRE(loaded.raw_data()[i] == orig.raw_data()[i]);
        }
    }

    fs::remove(f_i16, ec);
    fs::remove(f_f32, ec);
}

TEST_CASE("PsrfitsCodec losslessly preserves unknown FITS extension HDUs", "[io][psrfits][ext]") {
    const fs::path f_in  = fs::temp_directory_path() / "phasar_unknown_in.fits";
    const fs::path f_out = fs::temp_directory_path() / "phasar_unknown_out.fits";
    std::error_code ec;
    fs::remove(f_in, ec);
    fs::remove(f_out, ec);

    const auto reg = phasar::io::CodecRegistry::create_default();
    phasar::io::WriteOptions wopt;
    wopt.overwrite = true;
    reg.save(make_synthetic_archive(), f_in, "psrfits", wopt);

    // Append an arbitrary custom FITS binary table ("MYCUSTOM") directly with CFITSIO
    {
        fitsfile* fptr   = nullptr;
        int       status = 0;
        fits_open_file(&fptr, f_in.c_str(), READWRITE, &status);
        REQUIRE(status == 0);

        char* ttype[] = {const_cast<char*>("TAG"), const_cast<char*>("VAL")};
        char* tform[] = {const_cast<char*>("16A"), const_cast<char*>("1D")};
        char* tunit[] = {const_cast<char*>(""), const_cast<char*>("Jy")};
        fits_create_tbl(fptr, BINARY_TBL, 1, 2, ttype, tform, tunit, "MYCUSTOM", &status);
        REQUIRE(status == 0);

        char*  tag = const_cast<char*>("CALIB_NOTE");
        double val = 3.1415926535;
        fits_write_col_str(fptr, 1, 1, 1, 1, &tag, &status);
        fits_write_col(fptr, TDOUBLE, 2, 1, 1, 1, &val, &status);
        fits_close_file(fptr, &status);
        REQUIRE(status == 0);
    }

    // Read -> Write via Phasar without knowing MYCUSTOM schema
    const phasar::Archive arch = reg.load(f_in);
    const auto*           raw  = arch.extensions.get<phasar::io::RawFitsHduExtension>();
    REQUIRE(raw != nullptr);
    REQUIRE(raw->hdus.size() == 1);
    REQUIRE(raw->hdus[0].extname == "MYCUSTOM");

    reg.save(arch, f_out, "psrfits", wopt);

    // Verify MYCUSTOM table survived intact in f_out
    {
        fitsfile* fptr   = nullptr;
        int       status = 0;
        fits_open_file(&fptr, f_out.c_str(), READONLY, &status);
        REQUIRE(status == 0);
        fits_movnam_hdu(fptr, BINARY_TBL, const_cast<char*>("MYCUSTOM"), 0, &status);
        REQUIRE(status == 0);

        double val    = 0.0;
        int    anynul = 0;
        fits_read_col(fptr, TDOUBLE, 2, 1, 1, 1, nullptr, &val, &anynul, &status);
        fits_close_file(fptr, &status);
        REQUIRE(status == 0);
        REQUIRE(val == Catch::Approx(3.1415926535).margin(1e-12));
    }

    fs::remove(f_in, ec);
    fs::remove(f_out, ec);
}

TEST_CASE("PsrfitsCodec gracefully handles '*' unset template placeholder keywords",
          "[io][psrfits]") {
    const fs::path f_path = fs::temp_directory_path() / "phasar_star_placeholders.fits";
    std::error_code ec;
    fs::remove(f_path, ec);

    const auto reg = phasar::io::CodecRegistry::create_default();
    phasar::io::WriteOptions wopt;
    wopt.overwrite = true;
    reg.save(make_synthetic_archive(), f_path, "psrfits", wopt);

    // Overwrite CHAN_DM in PRIMARY and TBIN in SUBINT with PSRFITS '*' unset placeholders
    {
        fitsfile* fptr   = nullptr;
        int       status = 0;
        fits_open_file(&fptr, f_path.c_str(), READWRITE, &status);
        REQUIRE(status == 0);
        fits_update_key_str(fptr, "CHAN_DM", "*", "unset placeholder", &status);
        fits_update_key_str(fptr, "FD_HAND", "*", "unset placeholder", &status);
        fits_movnam_hdu(fptr, BINARY_TBL, const_cast<char*>("SUBINT"), 0, &status);
        fits_update_key_str(fptr, "TBIN", "*", "unset placeholder", &status);
        fits_close_file(fptr, &status);
        REQUIRE(status == 0);
    }

    const phasar::Archive loaded = reg.load(f_path);
    REQUIRE(loaded.meta.source_name == "J0437-4715");
    REQUIRE(loaded.state.dm == Catch::Approx(2.64476).margin(1e-9));
    REQUIRE(loaded.folding_periods[0] > 0.0); // Recovered from HISTORY.TBIN fallback

    fs::remove(f_path, ec);
}

TEST_CASE("CodecRegistry supports plugging in additional archive formats", "[io][ext]") {
    auto reg = phasar::io::CodecRegistry::create_default();
    REQUIRE(reg.registered_formats().size() == 1);
    REQUIRE(reg.registered_formats()[0] == "psrfits");

    reg.register_codec(std::make_unique<MockFormatCodec>());
    REQUIRE(reg.registered_formats().size() == 2);
    REQUIRE(reg.find_by_name("mockfmt").format_name() == "mockfmt");
}
