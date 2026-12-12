#include "phasar/timing/toa.hpp"

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"
#include "phasar/ops/baseline.hpp"
#include "phasar/ops/scrunch.hpp"
#include "phasar/timing/fourier_shift.hpp"

#include <cmath>
#include <cstdio>
#include <sstream>
#include <string>

namespace phasar::timing {

namespace {
/// Off-pulse window fraction used for the baseline subtraction of the
/// template and of every subint profile before the shift fit.
constexpr double kDefaultBaselineDutyCycle = 0.15;
} // namespace

std::vector<float> make_template_profile(const Archive& arch) {
    arch.validate();
    if (!arch.has_data()) {
        PHASAR_THROW(InvalidState, "make_template_profile requires a data archive");
    }

    Archive reduced = arch;
    ops::pscrunch(reduced, false);
    ops::FscrunchOptions fscrunch_options;
    fscrunch_options.record_history = false;
    ops::fscrunch(reduced, fscrunch_options);

    const std::size_t nbin = reduced.nbin();

    // Remove the off-pulse baseline: real data carries a large DC level
    // (receiver offset) that would otherwise dominate the Fourier-domain
    // shift fit the same way it dominates the raw amplitudes.
    float* total = reduced.profile_ptr(0, 0, 0);
    const auto baseline = ops::find_baseline(total, nbin, kDefaultBaselineDutyCycle);
    for (std::size_t ib = 0; ib < nbin; ++ib) {
        total[ib] -= static_cast<float>(baseline.mean);
    }

    return std::vector<float>(total, total + nbin);
}

std::vector<ToaEntry> compute_toas(const Archive& observation, const float* template_profile,
                                   std::size_t template_nbin, const ToaOptions& options,
                                   const ExecutionContext& /*ctx*/) {
    observation.validate();
    if (!observation.has_data()) {
        PHASAR_THROW(InvalidState, "compute_toas requires a data archive");
    }
    if (template_profile == nullptr || template_nbin == 0) {
        PHASAR_THROW(InvalidArgument, "compute_toas requires a template profile");
    }

    // Reduce the observation exactly like the template: total intensity,
    // all channels collapsed, one profile per subintegration.
    Archive reduced = observation;
    ops::pscrunch(reduced, false);
    ops::FscrunchOptions fscrunch_options;
    fscrunch_options.record_history = false;
    ops::fscrunch(reduced, fscrunch_options);

    // Baseline-subtract each subint profile (same duty cycle as the
    // template), so the shift fit sees pulse shape rather than the DC level.
    for (std::size_t isub = 0; isub < reduced.nsub(); ++isub) {
        if (reduced.weight(isub, 0) <= 0.0f) {
            continue;
        }
        float* profile = reduced.profile_ptr(isub, 0, 0);
        const auto baseline =
            ops::find_baseline(profile, reduced.nbin(), options.baseline_duty_cycle);
        for (std::size_t ib = 0; ib < reduced.nbin(); ++ib) {
            profile[ib] -= static_cast<float>(baseline.mean);
        }
    }

    if (reduced.nbin() != template_nbin) {
        PHASAR_THROW(InvalidArgument, "compute_toas: observation nbin ({}) != template nbin ({})",
                     reduced.nbin(), template_nbin);
    }

    // Reference frequency for the .tim file: the (weighted) band centre of
    // the frequency-scrunched observation.
    const double reference_freq_mhz = reduced.weighted_centre_freq_mhz();

    // Optional backend timestamp correction (PSRFITS BE_DELAY): a positive
    // delay means the file timestamps are early relative to sampler arrival.
    const double backend_delay_sec =
        (options.apply_backend_delay && reduced.meta.backend.has_value())
            ? reduced.meta.backend->delay
            : 0.0;

    FourierShiftOptions fit_options;
    fit_options.max_harmonic = options.max_harmonic;
    fit_options.baseline_duty_cycle = options.baseline_duty_cycle;

    std::vector<ToaEntry> toas;
    toas.reserve(reduced.nsub());

    for (std::size_t isub = 0; isub < reduced.nsub(); ++isub) {
        if (reduced.weight(isub, 0) <= 0.0f) {
            PHASAR_LOG_DEBUG("timing", "Skipping zero-weight subint {}", isub);
            continue;
        }
        if (reduced.folding_periods[isub] <= 0.0) {
            PHASAR_THROW(InvalidState,
                         "compute_toas: subint {} has no folding period (PERIOD column "
                         "missing and no predictor)",
                         isub);
        }

        const float* subint_profile = reduced.profile_ptr(isub, 0, 0);
        FourierShiftEstimate fit;
        try {
            fit =
                fourier_domain_shift(subint_profile, template_profile, reduced.nbin(), fit_options);
        } catch (const Error& e) {
            // Low-S/N subintegrations (or RFI-ruined ones) share no
            // significant signal with the template. Skip them rather than
            // failing the whole measurement, exactly like PSRCHIVE's pat
            // drops unmeasurable subints.
            PHASAR_LOG_WARN("timing",
                            "compute_toas: skipping subint {} — no measurable "
                            "pulse ({})",
                            isub, e.what());
            continue;
        }

        // Arrival time = subint epoch (rise of bin 0) + shift * folding period.
        const double period_sec = reduced.folding_periods[isub];
        MJD arrival =
            reduced.epochs[isub].add_seconds(fit.shift_turns * period_sec + backend_delay_sec);

        ToaEntry entry;
        entry.pulsar_name = reduced.meta.source_name;
        entry.arrival = arrival;
        entry.error_us = fit.shift_error_turns * period_sec * 1.0e6;
        entry.freq_mhz = reference_freq_mhz;
        entry.telescope = reduced.meta.telescope;
        entry.subint_index = isub;
        entry.phase_shift_turns = fit.shift_turns;
        entry.scale = fit.scale;
        entry.reduced_chisq = fit.reduced_chisq;
        toas.push_back(std::move(entry));

        PHASAR_LOG_DEBUG(
            "timing",
            "TOA subint={}: shift={:.6f} turns, err={:.3f} us, scale={:.4f}, chisq={:.2f}", isub,
            fit.shift_turns, entry.error_us, fit.scale, fit.reduced_chisq);
    }

    if (toas.empty()) {
        PHASAR_THROW(InvalidState, "compute_toas: every subintegration was skipped");
    }

    PHASAR_LOG_INFO("timing", "Measured {} TOA(s) from {} subint(s) at {:.3f} MHz", toas.size(),
                    reduced.nsub(), reference_freq_mhz);
    return toas;
}

std::string format_tim(const std::vector<ToaEntry>& toas, std::string_view format) {
    std::ostringstream out;

    const bool is_tempo2_native = (format == "tempo2");
    const bool is_tempo1_format1 =
        (format == "format1" || format == "FORMAT 1" || format == "tempo1");
    if (!is_tempo2_native && !is_tempo1_format1) {
        PHASAR_THROW(InvalidArgument,
                     "format_tim: unknown .tim format '{}' (use 'tempo2' or 'format1')", format);
    }

    if (is_tempo1_format1) {
        out << "FORMAT 1\n";
    }

    for (const ToaEntry& toa : toas) {
        char mjd_text[64];
        std::snprintf(mjd_text, sizeof(mjd_text), "%.13f", toa.arrival.to_double_days());

        if (is_tempo2_native) {
            // tempo2 native column order: name freq MJD error site
            out << toa.pulsar_name << ' ' << toa.freq_mhz << ' ' << mjd_text << ' ' << toa.error_us
                << ' ' << toa.telescope << '\n';
        } else {
            // TEMPO1 FORMAT 1 column order: name MJD error freq site
            out << toa.pulsar_name << ' ' << mjd_text << ' ' << toa.error_us << ' ' << toa.freq_mhz
                << ' ' << toa.telescope << '\n';
        }
    }
    return out.str();
}

} // namespace phasar::timing
