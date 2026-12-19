// psrpca — principal component analysis of a pulse stack: eigenprofiles,
// eigenvalues and per-sub-integration coefficients (replaces PSRCHIVE psrpca).

#include "common.hpp"

#include <cstdio>
#include <fstream>
#include <string>

#include "phasar/core/error.hpp"
#include "phasar/io/codec.hpp"
#include "phasar/ops/single_pulse.hpp"

int main(int argc, char** argv) {
    using namespace phasar;

    CLI::App app{"Principal component analysis of a pulse stack "
                 "(replaces psrpca)",
                 "psrpca"};
    cli::GlobalOptions global;
    cli::add_global_options(app, global, "psrpca");

    std::string file;
    std::string output_path;
    std::string coefficients_path;
    std::size_t components = 5;
    std::size_t max_iterations = 200;
    double      tolerance = 1e-9;
    bool        no_mean = false;

    app.add_option("file", file, "Input archive")->required();
    app.add_option("-k,--components", components,
                   "Number of eigenprofiles/components (default 5)");
    app.add_option("--max-iterations", max_iterations,
                   "Subspace iteration limit (default 200)");
    app.add_option("--tolerance", tolerance,
                   "Relative eigenvalue convergence tolerance (default 1e-9)");
    app.add_flag("--no-mean", no_mean,
                 "Do not subtract the mean profile before the decomposition");
    app.add_option("-o,--output", output_path,
                   "Write the eigenprofile table (bin phase mean eig1..eigK) to this file");
    app.add_option("-c,--coefficients", coefficients_path,
                   "Write the per-sub-integration coefficients to this file");

    return cli::run_app(app, global, argc, argv, [&]() {
        const auto registry = io::CodecRegistry::create_default();
        const Archive arch = registry.load(file);

        ops::PcaOptions options;
        options.components = components;
        options.max_iterations = max_iterations;
        options.tolerance = tolerance;
        options.subtract_mean = !no_mean;
        const ops::PrincipalComponents pca = ops::profile_pca(arch, options);

        const std::size_t nbin = pca.mean_profile.size();
        const std::size_t k = pca.eigenprofiles.size();
        std::printf("# file: %s nbin: %zu components: %zu total_variance: %.6g\n",
                    file.c_str(), nbin, k, pca.total_variance);
        std::printf("# component eigenvalue variance_fraction\n");
        for (std::size_t c = 0; c < k; ++c) {
            const double fraction = pca.total_variance > 0.0
                                        ? pca.eigenvalues[c] / pca.total_variance
                                        : 0.0;
            std::printf("%zu %.9g %.6g\n", c, pca.eigenvalues[c], fraction);
        }

        if (!output_path.empty()) {
            std::ofstream out(output_path);
            if (!out.is_open()) {
                PHASAR_THROW(IoError, "Cannot open '{}' for writing", output_path);
            }
            out.precision(10);
            out << "# bin phase mean";
            for (std::size_t c = 0; c < k; ++c) {
                out << " eig" << (c + 1);
            }
            out << "\n";
            for (std::size_t bin = 0; bin < nbin; ++bin) {
                const double phase =
                    (static_cast<double>(bin) + 0.5) / static_cast<double>(nbin);
                out << bin << " " << phase << " " << pca.mean_profile[bin];
                for (std::size_t c = 0; c < k; ++c) {
                    out << " " << pca.eigenprofiles[c][bin];
                }
                out << "\n";
            }
            PHASAR_LOG_INFO("cli", "Wrote {} eigenprofile(s) to {}", k, output_path);
        }

        if (!coefficients_path.empty()) {
            std::ofstream out(coefficients_path);
            if (!out.is_open()) {
                PHASAR_THROW(IoError, "Cannot open '{}' for writing",
                             coefficients_path);
            }
            out.precision(10);
            out << "# subint";
            for (std::size_t c = 0; c < k; ++c) {
                out << " c" << (c + 1);
            }
            out << "\n";
            for (std::size_t row = 0; row < pca.coefficients.size(); ++row) {
                out << row;
                for (std::size_t c = 0; c < k; ++c) {
                    out << " " << pca.coefficients[row][c];
                }
                out << "\n";
            }
            PHASAR_LOG_INFO("cli", "Wrote {} pulse coefficients to {}",
                            pca.coefficients.size(), coefficients_path);
        }
    });
}