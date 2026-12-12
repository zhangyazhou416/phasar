#include "commands.hpp"

#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"
#include "phasar/io/codec.hpp"
#include "phasar/ops/combine.hpp"

namespace phasar::cli {

void register_merge_split_commands(CLI::App& app, const GlobalOptions& global) {
    // ---- phasar merge ----
    {
        auto* sub = app.add_subcommand(
            "merge", "Concatenate archives along time or frequency (replaces psradd)");

        auto files     = std::make_shared<std::vector<std::string>>();
        auto output    = std::make_shared<std::string>();
        auto by_freq   = std::make_shared<bool>(false);
        auto no_sort   = std::make_shared<bool>(false);
        auto overwrite = std::make_shared<bool>(false);
        auto use_f32   = std::make_shared<bool>(false);

        sub->add_option("files", *files, "Input archive files")->required();
        sub->add_option("-o,--output", *output, "Output archive path")->required();
        sub->add_flag("--freq", *by_freq, "Merge along frequency axis instead of time");
        sub->add_flag("--no-sort", *no_sort, "Preserve input order without sorting by epoch");
        sub->add_flag("-f,--force", *overwrite, "Overwrite output if it exists");
        sub->add_flag("--float32", *use_f32, "Write amplitudes as IEEE float32");

        sub->callback([&global, files, output, by_freq, no_sort, overwrite, use_f32]() {
            apply_logging(global);
            const auto           registry = io::CodecRegistry::create_default();
            std::vector<Archive> loaded;
            loaded.reserve(files->size());
            for (const auto& f : *files) {
                loaded.push_back(registry.load(f));
            }
            std::vector<const Archive*> ptrs;
            ptrs.reserve(loaded.size());
            for (const auto& a : loaded) {
                ptrs.push_back(&a);
            }

            Archive merged = *by_freq ? ops::merge_freq(ptrs) : ops::merge_time(ptrs, !*no_sort);

            io::WriteOptions wopt;
            wopt.overwrite = *overwrite;
            wopt.storage   = *use_f32 ? io::WriteOptions::StorageType::Float32
                                      : io::WriteOptions::StorageType::Int16Scaled;
            registry.save(merged, *output, "psrfits", wopt);
            PHASAR_LOG_INFO("cli", "Merged {} files -> {}", files->size(), *output);
        });
    }

    // ---- phasar split ----
    {
        auto* sub = app.add_subcommand(
            "split", "Split an archive along time or frequency (replaces psrsplit)");

        auto input     = std::make_shared<std::string>();
        auto prefix    = std::make_shared<std::string>();
        auto nsub      = std::make_shared<std::size_t>(0);
        auto nchan     = std::make_shared<std::size_t>(0);
        auto overwrite = std::make_shared<bool>(false);
        auto use_f32   = std::make_shared<bool>(false);

        sub->add_option("file", *input, "Input archive file")->required();
        sub->add_option("-o,--prefix", *prefix, "Output filename prefix")->required();
        sub->add_option("--nsub", *nsub, "Subintegrations per output chunk");
        sub->add_option("--nchan", *nchan, "Frequency channels per output chunk");
        sub->add_flag("-f,--force", *overwrite, "Overwrite existing files");
        sub->add_flag("--float32", *use_f32, "Write amplitudes as IEEE float32");

        sub->callback([&global, input, prefix, nsub, nchan, overwrite, use_f32]() {
            apply_logging(global);
            if ((*nsub == 0 && *nchan == 0) || (*nsub > 0 && *nchan > 0)) {
                throw Error(ErrorCode::InvalidArgument,
                            "Specify exactly one of --nsub <N> or --nchan <N>");
            }

            const auto registry = io::CodecRegistry::create_default();
            Archive    arch     = registry.load(*input);
            auto       chunks =
                (*nsub > 0) ? ops::split_time(arch, *nsub) : ops::split_freq(arch, *nchan);

            io::WriteOptions wopt;
            wopt.overwrite = *overwrite;
            wopt.storage   = *use_f32 ? io::WriteOptions::StorageType::Float32
                                      : io::WriteOptions::StorageType::Int16Scaled;

            for (std::size_t i = 0; i < chunks.size(); ++i) {
                char suffix[32];
                std::snprintf(suffix, sizeof(suffix), "_%04zu.fits", i);
                const std::string out_path = *prefix + suffix;
                registry.save(chunks[i], out_path, "psrfits", wopt);
            }
            PHASAR_LOG_INFO("cli", "Split {} into {} chunk(s)", *input, chunks.size());
        });
    }
}

} // namespace phasar::cli
