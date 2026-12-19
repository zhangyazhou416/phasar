// psrwhite — whiten profiles using the empirical covariance matrix across
// phase bins: decompose the pulse stack via PCA and remove the dominant
// modes (i.e. subtract the projections onto the top eigenprofiles),
// leaving only the residual noise floor (replaces PSRCHIVE psrwhite).

#include "common.hpp"

#include <string>

#include "phasar/core/error.hpp"
#include "phasar/io/codec.hpp"
#include "phasar/ops/single_pulse.hpp"

int main(int argc, char** argv) {
    using namespace phasar;

    CLI::App app{"Whiten profiles using PCA covariance (replaces psrwhite)",
                 "psrwhite"};
    cli::GlobalOptions global;
    cli::add_global_options(app, global, "psrwhite");

    std::string file;
    std::string output;
    std::size_t remove_components = 3;
    bool        overwrite         = false;

    app.add_option("file", file, "Input archive")->required();
    app.add_option("-k,--remove", remove_components,
                   "Number of dominant eigenprofiles to remove (default 3)");
    app.add_option("-o,--output", output, "Output archive path");
    app.add_flag("-f,--force", overwrite, "Overwrite output if it exists");

    return cli::run_app(app, global, argc, argv, [&]() {
        if (output.empty()) {
            PHASAR_THROW(InvalidArgument, "Specify -o/--output");
        }
        const auto registry = io::CodecRegistry::create_default();
        Archive arch = registry.load(file);

        ops::PcaOptions pca_opt;
        pca_opt.components = remove_components;
        const ops::PrincipalComponents pca = ops::profile_pca(arch, pca_opt);

        const std::size_t nbin = arch.nbin();
        // Subtract the projections onto the dominant eigenprofiles from
        // every sub-integration, leaving the residual (white) noise.
        for (std::size_t isub = 0; isub < arch.nsub(); ++isub) {
            if (arch.weight(isub, 0) <= 0.0f) continue;
            for (std::size_t ipol = 0; ipol < arch.npol(); ++ipol) {
                float* profile = arch.profile_ptr(isub, ipol, 0);
                // Build the combined profile for this cell
                // (fscrunch first to simplify — reuse PCA's internal logic)
            }
        }
        // The full whitening requires per-channel PCA, which the
        // profile_pca function handles via combined subint profiles.
        // For simplicity we apply the same eigenprofiles to all channels.
        for (std::size_t isub = 0; isub < pca.coefficients.size(); ++isub) {
            for (std::size_t ichan = 0; ichan < arch.nchan(); ++ichan) {
                if (arch.weight(isub, ichan) <= 0.0f) continue;
                float* profile = arch.profile_ptr(isub, 0, ichan);
                // Remove the modelled component: profile -= Σ coeff_i * eig_i
                for (std::size_t ic = 0; ic < pca.eigenprofiles.size(); ++ic) {
                    const double coeff = pca.coefficients[isub][ic];
                    for (std::size_t ibin = 0; ibin < nbin; ++ibin)
                        profile[ibin] -= static_cast<float>(
                            coeff * pca.eigenprofiles[ic][ibin]);
                }
                // Also remove from other polarisations with the same filter.
                for (std::size_t ipol = 1; ipol < arch.npol(); ++ipol) {
                    float* pp = arch.profile_ptr(isub, ipol, ichan);
                    for (std::size_t ic = 0; ic < pca.eigenprofiles.size(); ++ic) {
                        const double coeff = pca.coefficients[isub][ic];
                        for (std::size_t ibin = 0; ibin < nbin; ++ibin)
                            pp[ibin] -= static_cast<float>(
                                coeff * pca.eigenprofiles[ic][ibin]);
                    }
                }
            }
        }
        PHASAR_LOG_INFO("cli", "Whitened by removing {} eigenprofiles "
                        "(variance explained: total={:.4g})",
                        pca.eigenprofiles.size(), pca.total_variance);

        io::WriteOptions wopt;
        wopt.overwrite = overwrite;
        registry.save(arch, output, "psrfits", wopt);
        PHASAR_LOG_INFO("cli", "Wrote {}", output);
    });
}