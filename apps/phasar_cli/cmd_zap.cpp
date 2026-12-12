#include "commands.hpp"

#include <filesystem>
#include <memory>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"
#include "phasar/io/codec.hpp"
#include "phasar/rfi/mask.hpp"
#include "phasar/rfi/median_iqr.hpp"
#include "phasar/rfi/sum_threshold.hpp"

namespace phasar::cli {

namespace {

// Parse "0,5-8,12" into inclusive (begin, end) pairs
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
            const std::size_t a = std::stoull(tok.substr(0, dash));
            const std::size_t b = std::stoull(tok.substr(dash + 1));
            out.emplace_back(a, b);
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

void register_zap_command(CLI::App& app, const GlobalOptions& global) {
    auto* sub = app.add_subcommand(
        "zap", "Excise RFI automatically (median/IQR/SumThreshold) or manually (replaces paz)");

    auto files          = std::make_shared<std::vector<std::string>>();
    auto output         = std::make_shared<std::string>();
    auto ext            = std::make_shared<std::string>();
    auto in_place       = std::make_shared<bool>(false);
    auto overwrite      = std::make_shared<bool>(false);
    auto use_f32        = std::make_shared<bool>(false);

    auto do_median      = std::make_shared<bool>(false);
    auto do_iqr         = std::make_shared<bool>(false);
    auto do_sumthr      = std::make_shared<bool>(false);
    auto med_window     = std::make_shared<std::size_t>(11);
    auto med_thr        = std::make_shared<double>(4.0);
    auto iqr_thr        = std::make_shared<double>(3.0);
    auto st_thr         = std::make_shared<double>(6.0);
    auto st_max_win     = std::make_shared<std::size_t>(16);

    auto chan_specs     = std::make_shared<std::vector<std::string>>();
    auto subint_specs   = std::make_shared<std::vector<std::string>>();
    auto freq_specs     = std::make_shared<std::vector<std::string>>();
    auto edge_frac      = std::make_shared<double>(0.0);

    sub->add_option("files", *files, "Input archive file(s)")->required();
    sub->add_option("-o,--output", *output, "Output file path (single input)");
    sub->add_option("-e,--ext", *ext, "Output filename extension (e.g. -e zap)");
    sub->add_flag("-m,--in-place", *in_place, "Modify input file(s) in place");
    sub->add_flag("-f,--force", *overwrite, "Overwrite existing output file(s)");
    sub->add_flag("--float32", *use_f32, "Write profile amplitudes as IEEE float32");

    sub->add_flag("--median", *do_median, "Run rolling median channel RFI detector");
    sub->add_option("--median-window", *med_window, "Median window in channels (default 11)");
    sub->add_option("--median-threshold", *med_thr, "Median MAD-sigma threshold (default 4.0)");

    sub->add_flag("--iqr", *do_iqr, "Run per-subint IQR channel RFI detector");
    sub->add_option("--iqr-threshold", *iqr_thr, "IQR multiplier threshold (default 3.0)");

    sub->add_flag("--sum-threshold", *do_sumthr, "Run 2D SumThreshold dynamic spectrum detector");
    sub->add_option("--st-threshold", *st_thr, "SumThreshold initial sigma (default 6.0)");
    sub->add_option("--st-max-window", *st_max_win, "SumThreshold max window (default 16)");

    sub->add_option("--chan", *chan_specs, "Manual channel index/range(s), e.g. 0-10,512");
    sub->add_option("--subint", *subint_specs, "Manual subint index/range(s), e.g. 0,3-5");
    sub->add_option("--freq", *freq_specs, "Manual frequency interval(s) MHz, e.g. 1200:1220");
    sub->add_option("--edge", *edge_frac, "Flag fractional band edges on each side (e.g. 0.05)");

    sub->callback([&global, files, output, ext, in_place, overwrite, use_f32, do_median, do_iqr,
                   do_sumthr, med_window, med_thr, iqr_thr, st_thr, st_max_win, chan_specs,
                   subint_specs, freq_specs, edge_frac]() {
        apply_logging(global);

        if (!output->empty() && files->size() > 1) {
            throw Error(ErrorCode::InvalidArgument,
                        "-o/--output can only be used with a single input file");
        }
        if (output->empty() && ext->empty() && !*in_place) {
            throw Error(ErrorCode::InvalidArgument,
                        "Specify -o/--output, -e/--ext, or -m/--in-place");
        }

        const auto registry = io::CodecRegistry::create_default();
        io::WriteOptions wopt;
        wopt.storage   = *use_f32 ? io::WriteOptions::StorageType::Float32
                                  : io::WriteOptions::StorageType::Int16Scaled;
        wopt.overwrite = *in_place || *overwrite;

        for (const auto& input_path : *files) {
            Archive arch = registry.load(input_path);

            // Apply manual flags first so auto-detectors skip known bad regions
            const bool has_manual = !chan_specs->empty() || !subint_specs->empty() ||
                                    !freq_specs->empty() || *edge_frac > 0.0;
            if (has_manual) {
                rfi::TimeFrequencyMask manual = rfi::TimeFrequencyMask::from_archive(arch);
                for (const auto& s : *chan_specs) {
                    for (const auto& [a, b] : parse_index_ranges(s)) {
                        manual.flag_channel_range(a, b);
                    }
                }
                for (const auto& s : *subint_specs) {
                    for (const auto& [a, b] : parse_index_ranges(s)) {
                        manual.flag_subint_range(a, b);
                    }
                }
                for (const auto& s : *freq_specs) {
                    const auto [flo, fhi] = parse_freq_pair(s);
                    manual.flag_freq_range(arch, flo, fhi);
                }
                if (*edge_frac > 0.0) {
                    manual.flag_edge_fraction(*edge_frac);
                }
                manual.apply(arch, true, "manual");
            }

            if (*do_median) {
                rfi::MedianZapOptions mopt;
                mopt.window    = *med_window;
                mopt.threshold = *med_thr;
                rfi::zap_median(arch, mopt);
            }
            if (*do_iqr) {
                rfi::IqrZapOptions iopt;
                iopt.threshold = *iqr_thr;
                rfi::zap_iqr(arch, iopt);
            }
            if (*do_sumthr) {
                rfi::SumThresholdOptions sopt;
                sopt.first_threshold = *st_thr;
                sopt.max_window      = *st_max_win;
                rfi::zap_sum_threshold(arch, sopt);
            }

            std::filesystem::path dst;
            if (*in_place) {
                dst = input_path;
            } else if (!output->empty()) {
                dst = *output;
            } else {
                std::filesystem::path p(input_path);
                std::string           e = (*ext)[0] == '.' ? *ext : ("." + *ext);
                p.replace_extension(e);
                dst = p;
            }

            if (*in_place) {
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

} // namespace phasar::cli
