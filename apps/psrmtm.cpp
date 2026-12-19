// psrmtm — full-Stokes Matrix Template Matching TOA measurement
// (replaces PSRCHIVE MatrixTemplateMatching / mtm).

#include "common.hpp"

#include <cstdio>
#include <string>
#include <vector>

#include "phasar/core/error.hpp"
#include "phasar/io/codec.hpp"
#include "phasar/ops/scrunch.hpp"
#include "phasar/pol/stokes.hpp"
#include "phasar/timing/mtm.hpp"

int main(int argc, char** argv) {
    using namespace phasar;

    CLI::App app{"Full-Stokes Matrix Template Matching TOA (replaces mtm)",
                 "psrmtm"};
    cli::GlobalOptions global;
    cli::add_global_options(app, global, "psrmtm");

    std::string obs_file;
    std::string tmpl_file;
    std::size_t max_harmonic = 0;
    double      duty_cycle   = 0.15;

    app.add_option("obs", obs_file, "Observation archive")->required();
    app.add_option("-s,--standard", tmpl_file,
                   "Template (standard) archive")->required();
    app.add_option("-n,--harmonics", max_harmonic,
                   "Maximum Fourier harmonic (0 = all)");
    app.add_option("--duty-cycle", duty_cycle,
                   "Off-pulse baseline fraction (default 0.15)");

    return cli::run_app(app, global, argc, argv, [&]() {
        const auto registry = io::CodecRegistry::create_default();
        Archive obs  = registry.load(obs_file);
        Archive tmpl = registry.load(tmpl_file);

        // Convert both to Stokes, scrunch to single total-intensity
        // profile per archive, retaining full Stokes.
        for (auto* a : {&obs, &tmpl}) {
            pol::convert_state(*a, PolState::Stokes);
            ops::fscrunch(*a);
            ops::tscrunch(*a);
        }
        const std::size_t nbin = obs.nbin();
        if (tmpl.nbin() != nbin)
            PHASAR_THROW(InvalidArgument, "Template nbin differs from observation");

        timing::MtmOptions opt;
        opt.max_harmonic = max_harmonic;
        opt.baseline_duty_cycle = duty_cycle;

        const timing::MtmResult res = timing::mtm_fit(
            obs.profile_ptr(0,0,0), obs.profile_ptr(0,1,0),
            obs.profile_ptr(0,2,0), obs.profile_ptr(0,3,0),
            tmpl.profile_ptr(0,0,0), tmpl.profile_ptr(0,1,0),
            tmpl.profile_ptr(0,2,0), tmpl.profile_ptr(0,3,0),
            nbin, opt);

        std::printf("shift         = %+.6f turns\n", res.shift_turns);
        std::printf("shift_error   = %.3e turns\n", res.shift_error_turns);
        std::printf("scale_I       = %.6f ± %.3e\n", res.scale_i, res.scale_i_error);
        std::printf("scale_L       = %.6f ± %.3e\n", res.scale_l, res.scale_l_error);
        std::printf("diff_phase    = %+.2f deg\n", res.diff_phase_deg);
        std::printf("reduced_chisq = %.4g\n", res.reduced_chisq);
        std::printf("harmonics     = %zu\n", res.harmonics_used);
    });
}