// psrsmooth — denoise pulsar profiles with adaptive Fourier-domain (sinc)
// smoothing or Gaussian/boxcar kernels (replaces PSRCHIVE psrsmooth).

#include "common.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

#include "phasar/core/error.hpp"
#include "phasar/io/codec.hpp"
#include "phasar/ops/smooth.hpp"
#include "phasar/pol/stokes.hpp"

namespace {

using namespace phasar;

std::string lower(std::string value) {
    for (char& ch : value) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return value;
}

} // namespace

int main(int argc, char** argv) {
    CLI::App app{"Denoise pulsar profiles using adaptive smoothing "
                 "(replaces psrsmooth)",
                 "psrsmooth"};
    cli::GlobalOptions global;
    cli::add_global_options(app, global, "psrsmooth");

    std::string file;
    std::string output;
    std::string method = "sinc";
    std::string ext    = "sm";
    double      sigma  = 1.0;
    std::size_t width  = 3;
    std::size_t min_harmonics = 2;
    double      noise_band = 0.3;
    bool        normalize = false;
    bool        print_harmonics = false;
    bool        overwrite = false;

    app.add_option("file", file, "Input archive")->required();
    app.add_option("-o,--output", output,
                   "Output archive path (default: <input>.<ext>)");
    app.add_option("-e,--ext", ext,
                   "Extension appended to the input filename (default sm)");
    app.add_option("--method", method,
                   "Smoothing method: sinc (adaptive Fourier, default), gaussian, boxcar");
    app.add_option("--sigma", sigma,
                   "Gaussian kernel standard deviation in phase bins (default 1.0)");
    app.add_option("--width", width,
                   "Boxcar window width in phase bins (default 3)");
    app.add_option("--min-harmonics", min_harmonics,
                   "Minimum harmonics kept by the adaptive sinc filter (default 2)");
    app.add_option("--noise-band", noise_band,
                   "Fraction of highest harmonics used to estimate the noise power "
                   "(default 0.3)");
    app.add_flag("-n,--normalize", normalize,
                 "Normalize each smoothed profile (sum of squares about DC = 1)");
    app.add_flag("-H,--print-harmonics", print_harmonics,
                 "Print the smoothed number of harmonics per subint/channel and exit "
                 "(sinc method)");
    app.add_flag("-f,--force", overwrite, "Overwrite output file if it exists");

    return cli::run_app(app, global, argc, argv, [&]() {
        const auto registry = io::CodecRegistry::create_default();
        Archive arch = registry.load(file);
        arch.validate();

        const std::string method_lower = lower(method);
        ops::SmoothOptions options;
        if (method_lower == "sinc") {
            options.method = ops::SmoothMethod::Sinc;
        } else if (method_lower == "gaussian") {
            options.method = ops::SmoothMethod::Gaussian;
        } else if (method_lower == "boxcar") {
            options.method = ops::SmoothMethod::Boxcar;
        } else {
            PHASAR_THROW(InvalidArgument,
                         "Unknown smoothing method '{}' (use sinc, gaussian or boxcar)",
                         method);
        }
        options.gaussian_sigma_bins = sigma;
        options.boxcar_width_bins   = width;
        options.min_harmonics       = min_harmonics;
        options.noise_band          = noise_band;
        options.normalize           = normalize;

        // PSRCHIVE converts 4-pol data to Stokes before smoothing so that
        // polarization 0 is total intensity.
        if (arch.npol() == 4) {
            pol::convert_state(arch, PolState::Stokes);
        }

        if (print_harmonics) {
            // Only the adaptive sinc filter has a harmonic cutoff to report.
            const std::size_t nbin = arch.nbin();
            std::vector<float> copy(nbin);
            for (std::size_t isub = 0; isub < arch.nsub(); ++isub) {
                for (std::size_t ichan = 0; ichan < arch.nchan(); ++ichan) {
                    if (arch.weight(isub, ichan) <= 0.0f) {
                        continue;
                    }
                    const float* profile = arch.profile_ptr(isub, 0, ichan);
                    std::copy(profile, profile + nbin, copy.begin());
                    const std::size_t cutoff =
                        ops::smooth_profile_sinc(copy.data(), nbin, min_harmonics, noise_band);
                    std::printf("%s %zu %zu %zu\n", file.c_str(), isub, ichan, cutoff);
                }
            }
            return;
        }

        ops::smooth_archive(arch, options);

        const std::filesystem::path dst =
            output.empty() ? std::filesystem::path(file + "." + ext)
                           : std::filesystem::path(output);
        io::WriteOptions write_options;
        write_options.overwrite = overwrite;
        registry.save(arch, dst, "psrfits", write_options);
        PHASAR_LOG_INFO("cli", "Smoothed archive written to {}", dst.string());
    });
}