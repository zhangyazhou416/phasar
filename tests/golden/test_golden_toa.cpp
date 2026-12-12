#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "phasar/core/archive.hpp"
#include "phasar/io/codec.hpp"
#include "phasar/ops/scrunch.hpp"
#include "phasar/timing/fourier_shift.hpp"
#include "phasar/timing/toa.hpp"

namespace fs = std::filesystem;

namespace {

constexpr double kTwoPi = 6.283185307179586476925286766559;

std::string find_psrchive_pat() {
    const char* candidates[] = {
        "/home/zhangyazhou/Pulsar/bin/pat",
        "/usr/local/bin/pat",
        "/usr/bin/pat",
    };
    for (const char* p : candidates) {
        if (fs::exists(p)) {
            return p;
        }
    }
    return {};
}

struct ParsedToa {
    double mjd      = 0.0;
    double error_us = 0.0;
};

/// Parse a pat .tim document. pat's default output is the tempo2-native
/// column order (<name> <freq> <MJD> <error> <site>), but the parser also
/// accepts TEMPO1 FORMAT 1 (<name> <MJD> <error> <freq> <site>) by locating
/// the MJD field (a decimal value in a plausible pulsar-timing range).
std::vector<ParsedToa> parse_tempo2_tim(const std::string& text) {
    std::vector<ParsedToa>   toas;
    std::istringstream       stream(text);
    std::string              line;
    while (std::getline(stream, line)) {
        std::istringstream fields(line);
        std::vector<std::string> tokens;
        std::string token;
        while (fields >> token) {
            tokens.push_back(token);
        }
        if (tokens.size() < 4) {
            continue;  // Header / comment / blank line.
        }
        try {
            ParsedToa toa;
            if (std::stod(tokens[1]) > 40000.0) {
                // FORMAT 1 order: name MJD error freq [site]
                toa.mjd      = std::stod(tokens[1]);
                toa.error_us = std::stod(tokens[2]);
            } else {
                // tempo2 order: name freq MJD error [site]
                toa.mjd      = std::stod(tokens[2]);
                toa.error_us = std::stod(tokens[3]);
            }
            toas.push_back(toa);
        } catch (const std::exception&) {
            // Non-numeric line (e.g. "FORMAT 1") — skip.
        }
    }
    return toas;
}

} // namespace

TEST_CASE("Golden regression: psrtoa TOAs agree with PSRCHIVE pat -A PGS",
          "[golden][toa][pat]") {
    const std::string pat_bin = find_psrchive_pat();
    if (pat_bin.empty()) {
        SKIP("PSRCHIVE 'pat' binary not installed; skipping golden TOA check");
    }

    constexpr std::size_t kSub  = 4;
    constexpr std::size_t kPol  = 4;
    constexpr std::size_t kChan = 8;
    constexpr std::size_t kBin  = 256;
    constexpr double      kPeriod = 0.714520;  // seconds (J0332-like)
    constexpr double      kCenterPhase = 0.5;

    // ------------------------------------------------------------------
    // Build an ALREADY DEDISPERSED multi-subint archive with each channel's
    // pulse aligned at the same phase (dispersion already corrected), plus a
    // mild per-channel scale variation and noise-free band-limited pulses so
    // the only free parameter of the fit is the injected shift.
    // ------------------------------------------------------------------
    phasar::Archive input(kSub, kPol, kChan, kBin);
    input.meta.source_name       = "J0437-4715";
    input.meta.telescope         = "TEST";
    input.meta.epochs_convention = "VALID";
    input.meta.start_epoch       = phasar::MJD(60500, 3600, 0.0);
    input.meta.centre_freq_mhz   = 1400.0;
    input.meta.bandwidth_mhz     = 320.0;
    input.state.pol_state        = phasar::PolState::Coherence;
    input.state.flux_scale       = phasar::FluxScale::Jansky;
    input.state.dedispersed      = true;
    input.state.dm               = 2.64476;

    // Each subint is delayed by a distinct, known fraction of a turn.
    const double true_shift_turns[kSub] = {0.0, 0.004, -0.003, 0.0015};

    for (std::size_t isub = 0; isub < kSub; ++isub) {
        input.durations_sec[isub]   = 10.0;
        input.epochs[isub]          = input.meta.start_epoch.add_seconds(10.0 * isub + 5.0);
        input.folding_periods[isub] = kPeriod;
        for (std::size_t ichan = 0; ichan < kChan; ++ichan) {
            input.freq_mhz(isub, ichan) = 1250.0 + 40.0 * static_cast<double>(ichan);
            input.weight(isub, ichan)   = 1.0f;
            const double channel_gain   = 1.0 + 0.03 * static_cast<double>(ichan);
            for (std::size_t ipol = 0; ipol < kPol; ++ipol) {
                const double pol_scale = (ipol == 0) ? 1.0 : (ipol == 1 ? 0.9 : 0.1);
                float* profile = input.profile_ptr(isub, ipol, ichan);
                for (std::size_t ibin = 0; ibin < kBin; ++ibin) {
                    const double phase = static_cast<double>(ibin) / static_cast<double>(kBin);
                    double value = 0.5;
                    for (int k = 1; k <= 12; ++k) {
                        value += 2.0 * std::exp(-0.08 * k * k) *
                                 std::cos(kTwoPi * k * (phase - kCenterPhase - true_shift_turns[isub]));
                    }
                    profile[ibin] = static_cast<float>(pol_scale * channel_gain * value);
                }
            }
        }
    }

    const fs::path tmp_dir  = fs::temp_directory_path();
    const fs::path obs_path = tmp_dir / "phasar_golden_toa_obs.ar";
    const fs::path tmpl_path = tmp_dir / "phasar_golden_toa_tmpl.ar";
    const fs::path pat_tim  = tmp_dir / "phasar_golden_toa_pat.tim";
    std::error_code ec;
    fs::remove(obs_path, ec);
    fs::remove(tmpl_path, ec);
    fs::remove(pat_tim, ec);

    phasar::io::WriteOptions write_options;
    write_options.storage   = phasar::io::WriteOptions::StorageType::Float32;
    write_options.overwrite = true;
    phasar::io::save_archive(input, obs_path, write_options);

    // Template: the same archive time+frequency+pol scrunched (all subints
    // collapsed) — its profile sits at zero shift by construction.
    phasar::Archive tmpl = phasar::io::load_archive(obs_path);
    {
        phasar::ops::TscrunchOptions topt;
        topt.record_history = false;
        phasar::ops::tscrunch(tmpl, topt);
    }
    phasar::io::save_archive(tmpl, tmpl_path, write_options);

    // ------------------------------------------------------------------
    // Run PSRCHIVE pat with the phase-gradient estimator (PGS). The -F flag
    // frequency-scrunches the observation to one channel (pat's preprocess
    // only pscrunches), and pat always writes TOAs to stdout.
    // ------------------------------------------------------------------
    const std::string pat_cmd =
        pat_bin + " -A PGS -F -s \"" + tmpl_path.string() + "\" \"" + obs_path.string() +
        "\" > \"" + pat_tim.string() + "\" 2>/dev/null";
    const int rc = std::system(pat_cmd.c_str());
    REQUIRE(rc == 0);

    std::ifstream pat_stream(pat_tim);
    REQUIRE(pat_stream.is_open());
    std::ostringstream pat_text;
    pat_text << pat_stream.rdbuf();
    const std::vector<ParsedToa> pat_toas = parse_tempo2_tim(pat_text.str());
    REQUIRE(pat_toas.size() == kSub);

    // ------------------------------------------------------------------
    // Our TOAs, using the identical template profile.
    // ------------------------------------------------------------------
    const phasar::Archive ours_obs = phasar::io::load_archive(obs_path);
    const phasar::Archive ours_tmpl = phasar::io::load_archive(tmpl_path);
    const std::vector<float> template_profile = phasar::timing::make_template_profile(ours_tmpl);

    phasar::timing::ToaOptions toa_options;
    const std::vector<phasar::timing::ToaEntry> ours_toas =
        phasar::timing::compute_toas(ours_obs, template_profile.data(),
                                     template_profile.size(), toa_options);
    REQUIRE(ours_toas.size() == kSub);

    // Compare per-subint TOAs. Both estimators minimize the same Taylor
    // (1992) chi-square over the same harmonics, so agreement should be at
    // the sub-microsecond level for these high-SNR, noise-free profiles.
    for (std::size_t i = 0; i < kSub; ++i) {
        const double delta_us = (ours_toas[i].arrival.to_double_days() - pat_toas[i].mjd) * 86400.0e6;
        INFO("subint " << i << ": ours=" << ours_toas[i].arrival.to_double_days()
                       << " pat=" << pat_toas[i].mjd << " delta_us=" << delta_us);
        REQUIRE(std::fabs(delta_us) < 1.0);

        // Verify the injected shift was measured. The template is the mean of
        // all subints, so each measurement is relative to the ensemble-mean
        // shift — subtract it from the injected value.
        const double mean_shift_turns =
            (true_shift_turns[0] + true_shift_turns[1] + true_shift_turns[2] + true_shift_turns[3]) /
            static_cast<double>(kSub);
        const double measured_turns = ours_toas[i].arrival.diff_seconds(ours_obs.epochs[i]) / kPeriod;
        // Margin 1e-5 turns: the mean-of-shifts argument is exact in principle,
        // but the scrunched template is only approximately a shifted copy of
        // any single subint (harmonic phases of a shifted ensemble mix), so a
        // tiny residual bias remains. Agreement with pat is checked exactly
        // above; this assertion only guards the injected-shift sign/scale.
        REQUIRE(measured_turns ==
                Catch::Approx(true_shift_turns[i] - mean_shift_turns).margin(1e-5));
    }

    fs::remove(obs_path, ec);
    fs::remove(tmpl_path, ec);
    fs::remove(pat_tim, ec);
}
