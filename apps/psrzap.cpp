#include "common.hpp"

#include <filesystem>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "phasar/core/error.hpp"
#include "phasar/io/codec.hpp"
#include "phasar/rfi/mask.hpp"
#include "phasar/rfi/median_iqr.hpp"
#include "phasar/rfi/sum_threshold.hpp"

namespace {

using namespace phasar;

std::vector<std::pair<std::size_t, std::size_t>> parse_index_ranges(const std::string& spec) {
    std::vector<std::pair<std::size_t, std::size_t>> out;
    std::stringstream                                ss(spec);
    std::string                                      tok;
    while (std::getline(ss, tok, ',')) {
        if (tok.empty()) continue;
        const std::size_t dash = tok.find('-');
        if (dash == std::string::npos) {
            const std::size_t idx = std::stoull(tok);
            out.emplace_back(idx, idx);
        } else {
            out.emplace_back(std::stoull(tok.substr(0, dash)),
                             std::stoull(tok.substr(dash + 1)));
        }
    }
    return out;
}

std::pair<double, double> parse_freq_pair(const std::string& spec) {
    const std::size_t sep = spec.find(':');
    if (sep == std::string::npos || sep == 0 || sep + 1 >= spec.size()) {
        throw Error(ErrorCode::InvalidArgument,
                    "Expected frequency range 'fmin:fmax' (MHz), got: '" + spec + "'");
    }
    return {std::stod(spec.substr(0, sep)), std::stod(spec.substr(sep + 1))};
}

} // namespace

int main(int argc, char** argv) {
    using namespace phasar;

    CLI::App app{"Excise RFI automatically (median/IQR/SumThreshold) or manually (replaces paz)",
                 "psrzap"};
    cli::GlobalOptions global;
    cli::add_global_options(app, global, "psrzap");

    std::vector<std::string> files;
    std::string              output;
    std::string              ext;
    bool                     in_place   = false;
    bool                     overwrite  = false;
    bool                     use_f32    = false;

    bool                     do_median  = false;
    bool                     do_iqr     = false;
    bool                     do_sumthr  = false;
    std::size_t              med_window = 11;
    double                   med_thr    = 4.0;
    double                   iqr_thr    = 3.0;
    double                   st_thr     = 6.0;
    std::size_t              st_max_win = 16;

    std::vector<std::string> chan_specs;
    std::vector<std::string> subint_specs;
    std::vector<std::string> freq_specs;
    double                   edge_frac  = 0.0;

    app.add_option("files", files, "Input archive file(s)")->required();
    app.add_option("-o,--output", output, "Output file path (single input)");
    app.add_option("-e,--ext", ext, "Output filename extension (e.g. -e zap)");
    app.add_flag("-m,--in-place", in_place, "Modify input file(s) in place");
    app.add_flag("-f,--force", overwrite, "Overwrite existing output file(s)");
    app.add_flag("--float32", use_f32, "Write profile amplitudes as IEEE float32");

    app.add_flag("--median", do_median, "Run rolling median channel RFI detector");
    app.add_option("--median-window", med_window, "Median window in channels (default 11)");
    app.add_option("--median-threshold", med_thr, "Median MAD-sigma threshold (default 4.0)");

    app.add_flag("--iqr", do_iqr, "Run per-subint IQR channel RFI detector");
    app.add_option("--iqr-threshold", iqr_thr, "IQR multiplier threshold (default 3.0)");

    app.add_flag("--sum-threshold", do_sumthr, "Run 2D SumThreshold dynamic spectrum detector");
    app.add_option("--st-threshold", st_thr, "SumThreshold initial sigma (default 6.0)");
    app.add_option("--st-max-window", st_max_win, "SumThreshold max window (default 16)");

    app.add_option("--chan", chan_specs, "Manual channel index/range(s), e.g. 0-10,512");
    app.add_option("--subint", subint_specs, "Manual subint index/range(s), e.g. 0,3-5");
    app.add_option("--freq", freq_specs, "Manual frequency interval(s) MHz, e.g. 1200:1220");
    app.add_option("--edge", edge_frac, "Flag fractional band edges on each side (e.g. 0.05)");

    return cli::run_app(app, global, argc, argv, [&]() {
        if (!output.empty() && files.size() > 1) {
            throw Error(ErrorCode::InvalidArgument,
                        "-o/--output can only be used with a single input file");
        }
        if (output.empty() && ext.empty() && !in_place) {
            throw Error(ErrorCode::InvalidArgument,
                        "Specify -o/--output, -e/--ext, or -m/--in-place");
        }

        const auto registry = io::CodecRegistry::create_default();
        io::WriteOptions wopt;
        wopt.storage   = use_f32 ? io::WriteOptions::StorageType::Float32
                                 : io::WriteOptions::StorageType::Int16Scaled;
        wopt.overwrite = in_place || overwrite;

        for (const auto& input_path : files) {
            Archive arch = registry.load(input_path);

            const bool has_manual = !chan_specs.empty() || !subint_specs.empty() ||
                                    !freq_specs.empty() || edge_frac > 0.0;
            if (has_manual) {
                rfi::TimeFrequencyMask manual = rfi::TimeFrequencyMask::from_archive(arch);
                for (const auto& s : chan_specs) {
                    for (const auto& [a, b] : parse_index_ranges(s)) {
                        manual.flag_channel_range(a, b);
                    }
                }
                for (const auto& s : subint_specs) {
                    for (const auto& [a, b] : parse_index_ranges(s)) {
                        manual.flag_subint_range(a, b);
                    }
                }
                for (const auto& s : freq_specs) {
                    const auto [flo, fhi] = parse_freq_pair(s);
                    manual.flag_freq_range(arch, flo, fhi);
                }
                if (edge_frac > 0.0) {
                    manual.flag_edge_fraction(edge_frac);
                }
                manual.apply(arch, true, "manual");
            }

            if (do_median) {
                rfi::MedianZapOptions mopt;
                mopt.window    = med_window;
                mopt.threshold = med_thr;
                rfi::zap_median(arch, mopt);
            }
            if (do_iqr) {
                rfi::IqrZapOptions iopt;
                iopt.threshold = iqr_thr;
                rfi::zap_iqr(arch, iopt);
            }
            if (do_sumthr) {
                rfi::SumThresholdOptions sopt;
                sopt.first_threshold = st_thr;
                sopt.max_window      = st_max_win;
                rfi::zap_sum_threshold(arch, sopt);
            }

            std::filesystem::path dst;
            if (in_place) {
                dst = input_path;
            } else if (!output.empty()) {
                dst = output;
            } else {
                std::filesystem::path p(input_path);
                std::string           e = ext[0] == '.' ? ext : ("." + ext);
                p.replace_extension(e);
                dst = p;
            }

            if (in_place) {
                const std::filesystem::path tmp = dst.string() + ".phasar_tmp";
                wopt.overwrite                  = true;
                registry.save(arch, tmp, "psrfits", wopt);
                std::filesystem::rename(tmp, dst);
            } else {
                registry.save(arch, dst, "psrfits", wopt);
            }
            PHASAR_LOG_INFO("cli", "Zapped {} -> {}", input_path, dst.string());
        }
    });
}
