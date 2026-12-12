#include "phasar/timing/toa.hpp"

#include <cmath>
#include <cstdio>
#include <sstream>
#include <string>

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"
#include "phasar/ops/scrunch.hpp"
#include "phasar/timing/fourier_shift.hpp"

namespace phasar::timing {

std::vector<float> make_template_profile(const Archive& arch) {
    arch.validate();
    if (!arch.has_data()) {
        throw Error(ErrorCode::InvalidState, "make_template_profile requires a data archive");
    }

    Archive reduced = arch;
    ops::pscrunch(reduced, false);
    ops::FscrunchOptions fscrunch_options;
    fscrunch_options.record_history = false;
    ops::fscrunch(reduced, fscrunch_options);

    const std::size_t nbin = reduced.nbin();
    return std::vector<float>(reduced.profile_ptr(0, 0, 0),
                              reduced.profile_ptr(0, 0, 0) + nbin);
}

std::vector<ToaEntry> compute_toas(const Archive& observation,
                                   const float* template_profile, std::size_t template_nbin,
                                   const ToaOptions& options, const ExecutionContext& /*ctx*/) {
    observation.validate();
    if (!observation.has_data()) {
        throw Error(ErrorCode::InvalidState, "compute_toas requires a data archive");
    }
    if (template_profile == nullptr || template_nbin == 0) {
        throw Error(ErrorCode::InvalidArgument, "compute_toas requires a template profile");
    }

    // Reduce the observation exactly like the template: total intensity,
    // all channels collapsed, one profile per subintegration.
    Archive reduced = observation;
    ops::pscrunch(reduced, false);
    ops::FscrunchOptions fscrunch_options;
    fscrunch_options.record_history = false;
    ops::fscrunch(reduced, fscrunch_options);

    if (reduced.nbin() != template_nbin) {
        throw Error(ErrorCode::InvalidArgument,
                    "compute_toas: observation nbin (" + std::to_string(reduced.nbin()) +
                        ") != template nbin (" + std::to_string(template_nbin) + ")");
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
    fit_options.max_harmonic       = options.max_harmonic;
    fit_options.baseline_duty_cycle = options.baseline_duty_cycle;

    std::vector<ToaEntry> toas;
    toas.reserve(reduced.nsub());

    for (std::size_t isub = 0; isub < reduced.nsub(); ++isub) {
        if (reduced.weight(isub, 0) <= 0.0f) {
            PHASAR_LOG_DEBUG("timing", "Skipping zero-weight subint {}", isub);
            continue;
        }
        if (reduced.folding_periods[isub] <= 0.0) {
            throw Error(ErrorCode::InvalidState,
                        "compute_toas: subint " + std::to_string(isub) +
                            " has no folding period (PERIOD column missing and no predictor)");
        }

        const float* subint_profile = reduced.profile_ptr(isub, 0, 0);
        const FourierShiftEstimate fit =
            fourier_domain_shift(subint_profile, template_profile, reduced.nbin(), fit_options);

        // Arrival time = subint epoch (rise of bin 0) + shift * folding period.
        const double period_sec = reduced.folding_periods[isub];
        MJD arrival = reduced.epochs[isub].add_seconds(fit.shift_turns * period_sec + backend_delay_sec);

        ToaEntry entry;
        entry.pulsar_name      = reduced.meta.source_name;
        entry.arrival          = arrival;
        entry.error_us         = fit.shift_error_turns * period_sec * 1.0e6;
        entry.freq_mhz         = reference_freq_mhz;
        entry.telescope        = reduced.meta.telescope;
        entry.subint_index     = isub;
        entry.phase_shift_turns = fit.shift_turns;
        entry.scale            = fit.scale;
        entry.reduced_chisq    = fit.reduced_chisq;
        toas.push_back(std::move(entry));

        PHASAR_LOG_DEBUG("timing",
                         "TOA subint={}: shift={:.6f} turns, err={:.3f} us, scale={:.4f}, chisq={:.2f}",
                         isub, fit.shift_turns, entry.error_us, fit.scale, fit.reduced_chisq);
    }

    if (toas.empty()) {
        throw Error(ErrorCode::InvalidState, "compute_toas: every subintegration was skipped");
    }

    PHASAR_LOG_INFO("timing", "Measured {} TOA(s) from {} subint(s) at {:.3f} MHz",
                    toas.size(), reduced.nsub(), reference_freq_mhz);
    return toas;
}

std::string format_tim(const std::vector<ToaEntry>& toas, std::string_view format) {
    std::ostringstream out;

    const bool is_tempo2_native = (format == "tempo2");
    const bool is_tempo1_format1 = (format == "format1" || format == "FORMAT 1" ||
                                    format == "tempo1");
    if (!is_tempo2_native && !is_tempo1_format1) {
        throw Error(ErrorCode::InvalidArgument,
                    "format_tim: unknown .tim format '" + std::string(format) +
                        "' (use 'tempo2' or 'format1')");
    }

    if (is_tempo1_format1) {
        out << "FORMAT 1\n";
    }

    for (const ToaEntry& toa : toas) {
        char mjd_text[64];
        std::snprintf(mjd_text, sizeof(mjd_text), "%.13f", toa.arrival.to_double_days());

        if (is_tempo2_native) {
            // tempo2 native column order: name freq MJD error site
            out << toa.pulsar_name << ' ' << toa.freq_mhz << ' ' << mjd_text << ' '
                << toa.error_us << ' ' << toa.telescope << '\n';
        } else {
            // TEMPO1 FORMAT 1 column order: name MJD error freq site
            out << toa.pulsar_name << ' ' << mjd_text << ' ' << toa.error_us << ' '
                << toa.freq_mhz << ' ' << toa.telescope << '\n';
        }
    }
    return out.str();
}

} // namespace phasar::timing
