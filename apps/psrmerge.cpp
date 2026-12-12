#include "common.hpp"

#include <string>
#include <vector>

#include "phasar/io/codec.hpp"
#include "phasar/ops/combine.hpp"

int main(int argc, char** argv) {
    using namespace phasar;

    CLI::App app{"Concatenate archives along time or frequency (replaces psradd)", "psrmerge"};
    cli::GlobalOptions global;
    cli::add_global_options(app, global, "psrmerge");

    std::vector<std::string> files;
    std::string              output;
    bool                     by_freq   = false;
    bool                     no_sort   = false;
    bool                     overwrite = false;
    bool                     use_f32   = false;

    app.add_option("files", files, "Input archive files")->required();
    app.add_option("-o,--output", output, "Output archive path")->required();
    app.add_flag("--freq", by_freq, "Merge along frequency axis instead of time");
    app.add_flag("--no-sort", no_sort, "Preserve input order without sorting by epoch");
    app.add_flag("-f,--force", overwrite, "Overwrite output if it exists");
    app.add_flag("--float32", use_f32, "Write amplitudes as IEEE float32");

    return cli::run_app(app, global, argc, argv, [&]() {
        const auto           registry = io::CodecRegistry::create_default();
        std::vector<Archive> loaded;
        loaded.reserve(files.size());
        for (const auto& f : files) {
            loaded.push_back(registry.load(f));
        }
        std::vector<const Archive*> ptrs;
        ptrs.reserve(loaded.size());
        for (const auto& a : loaded) {
            ptrs.push_back(&a);
        }

        Archive merged = by_freq ? ops::merge_freq(ptrs) : ops::merge_time(ptrs, !no_sort);

        io::WriteOptions wopt;
        wopt.overwrite = overwrite;
        wopt.storage   = use_f32 ? io::WriteOptions::StorageType::Float32
                                 : io::WriteOptions::StorageType::Int16Scaled;
        registry.save(merged, output, "psrfits", wopt);
        PHASAR_LOG_INFO("cli", "Merged {} files -> {}", files.size(), output);
    });
}
