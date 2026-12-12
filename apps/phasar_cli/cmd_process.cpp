#include "commands.hpp"

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"
#include "phasar/io/codec.hpp"
#include "phasar/ops/baseline.hpp"
#include "phasar/ops/dispersion.hpp"
#include "phasar/ops/pipeline.hpp"
#include "phasar/ops/rotate.hpp"
#include "phasar/ops/scrunch.hpp"

namespace phasar::cli {

void register_process_command(CLI::App& app, const GlobalOptions& global) {
    auto* sub = app.add_subcommand(
        "process", "Preprocess archive(s): dedisperse, scrunch, baseline, pipeline (replaces pam)");

    auto files           = std::make_shared<std::vector<std::string>>();
    auto output          = std::make_shared<std::string>();
    auto ext             = std::make_shared<std::string>();
    auto in_place        = std::make_shared<bool>(false);
    auto overwrite       = std::make_shared<bool>(false);
    auto use_f32         = std::make_shared<bool>(false);
    auto threads         = std::make_shared<int>(0);
    auto do_dedisp       = std::make_shared<bool>(false);
    auto opt_dm          = std::make_shared<double>(0.0);
    auto opt_ref_freq    = std::make_shared<double>(0.0);
    auto do_fscrunch     = std::make_shared<bool>(false);
    auto f_factor        = std::make_shared<std::size_t>(0);
    auto do_tscrunch     = std::make_shared<bool>(false);
    auto t_factor        = std::make_shared<std::size_t>(0);
    auto do_pscrunch     = std::make_shared<bool>(false);
    auto b_factor        = std::make_shared<std::size_t>(0);
    auto b_target        = std::make_shared<std::size_t>(0);
    auto rotate_turns    = std::make_shared<double>(0.0);
    auto do_baseline     = std::make_shared<bool>(false);
    auto duty_cycle      = std::make_shared<double>(0.15);
    auto pipeline_file   = std::make_shared<std::string>();

    sub->add_option("files", *files, "Input archive file(s)")->required();
    sub->add_option("-o,--output", *output, "Output file path (single input)");
    sub->add_option("-e,--ext", *ext, "Output filename extension (e.g. -e DFTp)");
    sub->add_flag("-m,--in-place", *in_place, "Modify input file(s) in place");
    sub->add_flag("-f,--force", *overwrite, "Overwrite existing output file(s)");
    sub->add_flag("--float32", *use_f32, "Write profile amplitudes as IEEE float32");
    sub->add_option("-j,--threads", *threads, "Number of OpenMP threads (0 = auto)");

    auto* opt_dm_cli  = sub->add_option("--dm", *opt_dm, "Override DM for dedispersion (pc cm^-3)");
    auto* opt_ref_cli = sub->add_option("--ref-freq", *opt_ref_freq, "Dedispersion reference freq (MHz)");
    auto* opt_rot_cli = sub->add_option("--rotate", *rotate_turns, "Rotate profile phase (turns)");

    sub->add_flag("-D,--dedisperse", *do_dedisp, "Apply cold-plasma dedispersion");
    sub->add_flag("-F,--fscrunch-all", *do_fscrunch, "Scrunch all frequency channels to 1");
    auto* opt_ffac = sub->add_option("--fscrunch", *f_factor, "Frequency scrunch factor");
    sub->add_flag("-T,--tscrunch-all", *do_tscrunch, "Scrunch all subintegrations to 1");
    auto* opt_tfac = sub->add_option("--tscrunch", *t_factor, "Time scrunch factor");
    sub->add_flag("-p,--pscrunch", *do_pscrunch, "Scrunch polarizations to total intensity");
    sub->add_option("-b,--bscrunch", *b_factor, "Bin scrunch integer factor");
    sub->add_option("--nbin", *b_target, "Scrunch phase bins to exact target nbin");
    sub->add_flag("--remove-baseline", *do_baseline, "Subtract off-pulse baseline mean");
    sub->add_option("--duty-cycle", *duty_cycle, "Off-pulse window fraction for baseline (default 0.15)");
    sub->add_option("--pipeline", *pipeline_file, "Run declarative JSON pipeline recipe file");

    sub->callback([&global, files, output, ext, in_place, overwrite, use_f32, threads, do_dedisp,
                   opt_dm, opt_dm_cli, opt_ref_freq, opt_ref_cli, do_fscrunch, f_factor, opt_ffac,
                   do_tscrunch, t_factor, opt_tfac, do_pscrunch, b_factor, b_target, rotate_turns,
                   opt_rot_cli, do_baseline, duty_cycle, pipeline_file]() {
        apply_logging(global);

        if (!output->empty() && files->size() > 1) {
            throw Error(ErrorCode::InvalidArgument,
                        "-o/--output can only be used with a single input file (use -e or -m for batch)");
        }
        if (output->empty() && ext->empty() && !*in_place) {
            throw Error(ErrorCode::InvalidArgument,
                        "Specify -o/--output, -e/--ext, or -m/--in-place");
        }

        const auto       registry = io::CodecRegistry::create_default();
        ExecutionContext ctx{*threads};

        io::WriteOptions wopt;
        wopt.storage   = *use_f32 ? io::WriteOptions::StorageType::Float32
                                  : io::WriteOptions::StorageType::Int16Scaled;
        wopt.overwrite = *in_place || *overwrite;

        for (const auto& input_path : *files) {
            Archive arch = registry.load(input_path);

            if (!pipeline_file->empty()) {
                ops::run_pipeline_file(arch, *pipeline_file, ctx);
            }

            if (*do_dedisp || opt_dm_cli->count() > 0 || opt_ref_cli->count() > 0) {
                ops::DedisperseOptions dopt;
                if (opt_dm_cli->count() > 0)  dopt.dm = *opt_dm;
                if (opt_ref_cli->count() > 0) dopt.ref_freq_mhz = *opt_ref_freq;
                ops::dedisperse(arch, dopt, ctx);
            }
            if (opt_rot_cli->count() > 0) {
                ops::rotate_phase(arch, *rotate_turns, ctx);
            }
            if (*do_pscrunch) {
                ops::pscrunch(arch);
            }
            if (*do_fscrunch || opt_ffac->count() > 0) {
                ops::FscrunchOptions fopt;
                fopt.factor = *do_fscrunch ? 0 : *f_factor;
                ops::fscrunch(arch, fopt, ctx);
            }
            if (*do_tscrunch || opt_tfac->count() > 0) {
                ops::TscrunchOptions topt;
                topt.factor = *do_tscrunch ? 0 : *t_factor;
                ops::tscrunch(arch, topt, ctx);
            }
            if (*b_target > 0) {
                ops::bscrunch_to_nbin(arch, *b_target);
            } else if (*b_factor > 1) {
                ops::bscrunch(arch, *b_factor);
            }
            if (*do_baseline) {
                ops::BaselineOptions bopt;
                bopt.duty_cycle = *duty_cycle;
                ops::remove_baseline(arch, bopt, ctx);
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
            PHASAR_LOG_INFO("cli", "Processed {} -> {}", input_path, dst.string());
        }
    });
}

} // namespace phasar::cli
