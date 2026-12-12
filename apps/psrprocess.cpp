#include "common.hpp"

#include <filesystem>
#include <string>
#include <vector>

#include "phasar/core/error.hpp"
#include "phasar/io/codec.hpp"
#include "phasar/ops/baseline.hpp"
#include "phasar/ops/dispersion.hpp"
#include "phasar/ops/pipeline.hpp"
#include "phasar/ops/rotate.hpp"
#include "phasar/ops/scrunch.hpp"

int main(int argc, char** argv) {
    using namespace phasar;

    CLI::App app{"Preprocess archive(s): dedisperse, scrunch, baseline, pipeline (replaces pam)",
                 "psrprocess"};
    cli::GlobalOptions global;
    cli::add_global_options(app, global, "psrprocess");

    std::vector<std::string> files;
    std::string              output;
    std::string              ext;
    bool                     in_place      = false;
    bool                     overwrite     = false;
    bool                     use_f32       = false;
    int                      threads       = 0;
    bool                     do_dedisp     = false;
    double                   opt_dm        = 0.0;
    double                   opt_ref_freq  = 0.0;
    bool                     do_fscrunch   = false;
    std::size_t              f_factor      = 0;
    bool                     do_tscrunch   = false;
    std::size_t              t_factor      = 0;
    bool                     do_pscrunch   = false;
    std::size_t              b_factor      = 0;
    std::size_t              b_target      = 0;
    double                   rotate_turns  = 0.0;
    bool                     do_baseline   = false;
    double                   duty_cycle    = 0.15;
    std::string              pipeline_file;

    app.add_option("files", files, "Input archive file(s)")->required();
    app.add_option("-o,--output", output, "Output file path (single input)");
    app.add_option("-e,--ext", ext, "Output filename extension (e.g. -e DFTp)");
    app.add_flag("-m,--in-place", in_place, "Modify input file(s) in place");
    app.add_flag("-f,--force", overwrite, "Overwrite existing output file(s)");
    app.add_flag("--float32", use_f32, "Write profile amplitudes as IEEE float32");
    app.add_option("-j,--threads", threads, "Number of OpenMP threads (0 = auto)");

    auto* opt_dm_cli  = app.add_option("--dm", opt_dm, "Override DM for dedispersion (pc cm^-3)");
    auto* opt_ref_cli = app.add_option("--ref-freq", opt_ref_freq, "Dedispersion reference freq (MHz)");
    auto* opt_rot_cli = app.add_option("--rotate", rotate_turns, "Rotate profile phase (turns)");

    app.add_flag("-D,--dedisperse", do_dedisp, "Apply cold-plasma dedispersion");
    app.add_flag("-F,--fscrunch-all", do_fscrunch, "Scrunch all frequency channels to 1");
    auto* opt_ffac = app.add_option("--fscrunch", f_factor, "Frequency scrunch factor");
    app.add_flag("-T,--tscrunch-all", do_tscrunch, "Scrunch all subintegrations to 1");
    auto* opt_tfac = app.add_option("--tscrunch", t_factor, "Time scrunch factor");
    app.add_flag("-p,--pscrunch", do_pscrunch, "Scrunch polarizations to total intensity");
    app.add_option("-b,--bscrunch", b_factor, "Bin scrunch integer factor");
    app.add_option("--nbin", b_target, "Scrunch phase bins to exact target nbin");
    app.add_flag("--remove-baseline", do_baseline, "Subtract off-pulse baseline mean");
    app.add_option("--duty-cycle", duty_cycle, "Off-pulse window fraction (default 0.15)");
    app.add_option("--pipeline", pipeline_file, "Run declarative JSON pipeline recipe file");

    return cli::run_app(app, global, argc, argv, [&]() {
        if (!output.empty() && files.size() > 1) {
            throw Error(ErrorCode::InvalidArgument,
                        "-o/--output can only be used with a single input file (use -e or -m)");
        }
        if (output.empty() && ext.empty() && !in_place) {
            throw Error(ErrorCode::InvalidArgument,
                        "Specify -o/--output, -e/--ext, or -m/--in-place");
        }

        const auto       registry = io::CodecRegistry::create_default();
        ExecutionContext ctx{threads};

        io::WriteOptions wopt;
        wopt.storage   = use_f32 ? io::WriteOptions::StorageType::Float32
                                 : io::WriteOptions::StorageType::Int16Scaled;
        wopt.overwrite = in_place || overwrite;

        for (const auto& input_path : files) {
            Archive arch = registry.load(input_path);

            if (!pipeline_file.empty()) {
                ops::run_pipeline_file(arch, pipeline_file, ctx);
            }
            if (do_dedisp || opt_dm_cli->count() > 0 || opt_ref_cli->count() > 0) {
                ops::DedisperseOptions dopt;
                if (opt_dm_cli->count() > 0)  dopt.dm = opt_dm;
                if (opt_ref_cli->count() > 0) dopt.ref_freq_mhz = opt_ref_freq;
                ops::dedisperse(arch, dopt, ctx);
            }
            if (opt_rot_cli->count() > 0) {
                ops::rotate_phase(arch, rotate_turns, ctx);
            }
            if (do_pscrunch) {
                ops::pscrunch(arch);
            }
            if (do_fscrunch || opt_ffac->count() > 0) {
                ops::FscrunchOptions fopt;
                fopt.factor = do_fscrunch ? 0 : f_factor;
                ops::fscrunch(arch, fopt, ctx);
            }
            if (do_tscrunch || opt_tfac->count() > 0) {
                ops::TscrunchOptions topt;
                topt.factor = do_tscrunch ? 0 : t_factor;
                ops::tscrunch(arch, topt, ctx);
            }
            if (b_target > 0) {
                ops::bscrunch_to_nbin(arch, b_target);
            } else if (b_factor > 1) {
                ops::bscrunch(arch, b_factor);
            }
            if (do_baseline) {
                ops::BaselineOptions bopt;
                bopt.duty_cycle = duty_cycle;
                ops::remove_baseline(arch, bopt, ctx);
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
            PHASAR_LOG_INFO("cli", "Processed {} -> {}", input_path, dst.string());
        }
    });
}
