// psrwt — re-weight sub-integration and channel weights based on
// integrated S/N: set weights to zero for cells below the threshold
// and optionally scrunch the archive afterwards (replaces PSRCHIVE
// psrwt, which despite its name is a profile-weighting tool, not a
// wavelet transform).

#include "common.hpp"

#include <algorithm>
#include <string>
#include <vector>

#include "phasar/core/error.hpp"
#include "phasar/io/codec.hpp"
#include "phasar/ops/baseline.hpp"
#include "phasar/ops/scrunch.hpp"
#include "phasar/pol/stokes.hpp"

int main(int argc, char** argv) {
    using namespace phasar;

    CLI::App app{"Re-weight sub-integrations and channels by S/N "
                 "(replaces psrwt)",
                 "psrwt"};
    cli::GlobalOptions global;
    cli::add_global_options(app, global, "psrwt");

    std::string file;
    std::string output;
    double      snr_threshold   = 10.0;
    double      duty_cycle      = 0.15;
    bool        fscrunch_out    = false;
    bool        tscrunch_out    = false;
    bool        pscrunch_out    = false;
    bool        normalize_rms   = false;
    bool        reset_weights   = false;
    bool        overwrite       = false;

    app.add_option("file", file, "Input archive")->required();
    app.add_option("-s,--snr", snr_threshold,
                   "S/N threshold for zeroing weights (default 10)");
    app.add_option("--duty-cycle", duty_cycle,
                   "Off-pulse baseline fraction (default 0.15)");
    app.add_flag("-F", fscrunch_out, "Frequency-scrunch after weighting");
    app.add_flag("-T", tscrunch_out, "Time-scrunch after weighting");
    app.add_flag("-P", pscrunch_out, "Polarisation-scrunch after weighting");
    app.add_flag("-n", normalize_rms,
                 "Normalise profiles by off-pulse RMS after weighting");
    app.add_flag("-r", reset_weights,
                 "Reset all weights to 1 before computing S/N");
    app.add_option("-o,--output", output, "Output archive path");
    app.add_flag("-f,--force", overwrite, "Overwrite output if it exists");

    return cli::run_app(app, global, argc, argv, [&]() {
        if (output.empty()) {
            PHASAR_THROW(InvalidArgument, "Specify -o/--output");
        }
        const auto registry = io::CodecRegistry::create_default();
        Archive arch = registry.load(file);

        pol::convert_state(arch, PolState::Intensity);
        if (reset_weights) {
            for (std::size_t isub = 0; isub < arch.nsub(); ++isub)
                for (std::size_t ichan = 0; ichan < arch.nchan(); ++ichan)
                    arch.weight(isub, ichan) = 1.0f;
            PHASAR_LOG_INFO("cli", "Reset all weights to 1");
        }

        // Compute integrated S/N per (subint, channel) and zero low-S/N
        // cells.  Channels with all zero weight are left as-is.
        const std::size_t nbin = arch.nbin();
        std::size_t zeroed = 0;
        for (std::size_t isub = 0; isub < arch.nsub(); ++isub)
            for (std::size_t ichan = 0; ichan < arch.nchan(); ++ichan) {
                if (arch.weight(isub, ichan) <= 0.0f) continue;
                const float* p = arch.profile_ptr(isub, 0, ichan);
                const ops::ProfileStats stats =
                    ops::compute_profile_stats(p, nbin, duty_cycle);
                if (stats.snr < snr_threshold) {
                    arch.weight(isub, ichan) = 0.0f;
                    ++zeroed;
                }
            }
        PHASAR_LOG_INFO("cli", "Zeroed {} of {} cells (S/N < {})",
                        zeroed, arch.nsub() * arch.nchan(), snr_threshold);

        if (normalize_rms) {
            for (std::size_t isub = 0; isub < arch.nsub(); ++isub)
                for (std::size_t ichan = 0; ichan < arch.nchan(); ++ichan) {
                    if (arch.weight(isub, ichan) <= 0.0f) continue;
                    const auto base = ops::find_baseline(
                        arch.profile_ptr(isub, 0, ichan), nbin, duty_cycle);
                    if (base.rms <= 0.0) continue;
                    float* p = arch.profile_ptr(isub, 0, ichan);
                    for (std::size_t ibin = 0; ibin < nbin; ++ibin)
                        p[ibin] /= static_cast<float>(base.rms);
                }
            PHASAR_LOG_INFO("cli", "Normalised profiles by off-pulse RMS");
        }

        if (fscrunch_out) ops::fscrunch(arch);
        if (tscrunch_out) ops::tscrunch(arch);
        if (pscrunch_out) ops::pscrunch(arch);

        io::WriteOptions wopt;
        wopt.overwrite = overwrite;
        registry.save(arch, output, "psrfits", wopt);
        PHASAR_LOG_INFO("cli", "Wrote {}", output);
    });
}