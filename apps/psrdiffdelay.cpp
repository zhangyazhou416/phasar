// psrdiffdelay — measure the differential pulse arrival-time delay between
// the lower and upper halves of the observing band by cross-correlating
// their integrated profiles (replaces PSRCHIVE diffdelay).

#include "common.hpp"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "phasar/core/error.hpp"
#include "phasar/io/codec.hpp"
#include "phasar/ops/baseline.hpp"
#include "phasar/ops/dynamic_spectrum.hpp"
#include "phasar/ops/scrunch.hpp"
#include "phasar/pol/stokes.hpp"

int main(int argc, char** argv) {
    using namespace phasar;

    CLI::App app{"Measure differential delay between band halves "
                 "(replaces diffdelay)",
                 "psrdiffdelay"};
    cli::GlobalOptions global;
    cli::add_global_options(app, global, "psrdiffdelay");

    std::string file;
    double      duty_cycle = 0.15;

    app.add_option("file", file, "Input archive")->required();
    app.add_option("--duty-cycle", duty_cycle,
                   "Off-pulse baseline fraction (default 0.15)");

    return cli::run_app(app, global, argc, argv, [&]() {
        const auto registry = io::CodecRegistry::create_default();
        Archive arch = registry.load(file);

        pol::convert_state(arch, PolState::Intensity);
        ops::tscrunch(arch);

        const std::size_t nchan = arch.nchan();
        const std::size_t nbin  = arch.nbin();
        if (nchan < 2) {
            PHASAR_THROW(InvalidState, "Need at least 2 channels");
        }

        // Integrated profiles for the lower and upper halves of the band.
        std::vector<float> lower(nbin, 0.0f), upper(nbin, 0.0f);
        std::size_t mid = nchan / 2;
        for (std::size_t ichan = 0; ichan < mid; ++ichan) {
            if (arch.weight(0, ichan) <= 0.0f) continue;
            const float* p = arch.profile_ptr(0, 0, ichan);
            for (std::size_t ibin = 0; ibin < nbin; ++ibin)
                lower[ibin] += p[ibin];
        }
        for (std::size_t ichan = mid; ichan < nchan; ++ichan) {
            if (arch.weight(0, ichan) <= 0.0f) continue;
            const float* p = arch.profile_ptr(0, 0, ichan);
            for (std::size_t ibin = 0; ibin < nbin; ++ibin)
                upper[ibin] += p[ibin];
        }

        // Cross-correlation lag estimate.
        const double shift =
            ops::estimate_profile_shift_turns(lower.data(), upper.data(), nbin);

        // Frequency centres of the two halves.
        double f_low = 0.0, w_low = 0.0, f_high = 0.0, w_high = 0.0;
        for (std::size_t ichan = 0; ichan < mid; ++ichan) {
            const float w = arch.weight(0, ichan);
            if (w <= 0.0f) continue;
            f_low += w * arch.freq_mhz(0, ichan);
            w_low += w;
        }
        for (std::size_t ichan = mid; ichan < nchan; ++ichan) {
            const float w = arch.weight(0, ichan);
            if (w <= 0.0f) continue;
            f_high += w * arch.freq_mhz(0, ichan);
            w_high += w;
        }
        f_low  /= w_low;
        f_high /= w_high;

        // Convert phase shift to time using the archive folding period.
        const double period = arch.folding_periods[0];
        const double delay_us = shift * period * 1e6;

        std::printf("# diffdelay: lower half centre %.1f MHz, "
                    "upper half centre %.1f MHz\n",
                    f_low, f_high);
        std::printf("# phase shift = %.6f turns, delay = %.3f us\n",
                    shift, delay_us);
    });
}