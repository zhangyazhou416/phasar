#include "commands.hpp"

#include <memory>
#include <string>

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"
#include "phasar/io/codec.hpp"
#include "phasar/plot/plotter.hpp"

namespace phasar::cli {

void register_plot_command(CLI::App& app, const GlobalOptions& global) {
    auto* sub = app.add_subcommand(
        "plot", "Plot pulse profile, polarization, freq/time-phase, or dynamic spectrum (replaces pav)");

    auto file            = std::make_shared<std::string>();
    auto kind_str        = std::make_shared<std::string>("summary");
    auto cmap_str        = std::make_shared<std::string>("viridis");
    auto output_path     = std::make_shared<std::string>();
    auto device          = std::make_shared<std::string>();
    auto title           = std::make_shared<std::string>();
    auto do_dedisp       = std::make_shared<bool>(false);
    auto do_baseline     = std::make_shared<bool>(false);
    auto dark_theme      = std::make_shared<bool>(false);
    auto width_in        = std::make_shared<float>(10.0f);
    auto aspect          = std::make_shared<float>(0.72f);

    sub->add_option("file", *file, "Input archive file")->required();
    sub->add_option("-k,--kind", *kind_str,
                    "Plot type: summary, profile, pol, freq, time, dynspec (default: summary)");
    sub->add_option("--cmap", *cmap_str,
                    "2D colormap: viridis, inferno, gray, heat (default: viridis)");
    sub->add_option("-o,--output", *output_path,
                    "Output file (.pdf, .png, .ps, .tex, .ppm, .gif)");
    sub->add_option("-d,--device", *device,
                    "Explicit PGPLOT device (e.g. /SDL, /XWINDOW, /NULL, fig.pdf/PDF)");
    sub->add_option("--title", *title, "Custom banner title");
    sub->add_flag("-D,--dedisperse", *do_dedisp, "Dedisperse before plotting");
    sub->add_flag("--remove-baseline", *do_baseline, "Subtract off-pulse baseline before plotting");
    sub->add_flag("--dark", *dark_theme, "Use dark background theme");
    sub->add_option("--width", *width_in, "Canvas width in inches (default 10.0)");
    sub->add_option("--aspect", *aspect, "Height/width aspect ratio (default 0.72)");

    sub->callback([&global, file, kind_str, cmap_str, output_path, device, title, do_dedisp,
                   do_baseline, dark_theme, width_in, aspect]() {
        apply_logging(global);

        const auto kind = plot::parse_plot_kind(*kind_str);
        if (!kind) {
            throw Error(ErrorCode::InvalidArgument, "Unknown plot kind: '" + *kind_str + "'");
        }
        const auto cmap = plot::parse_colormap(*cmap_str);
        if (!cmap) {
            throw Error(ErrorCode::InvalidArgument, "Unknown colormap: '" + *cmap_str + "'");
        }

        const auto    registry = io::CodecRegistry::create_default();
        const Archive arch     = registry.load(*file);

        plot::PlotOptions opt;
        opt.kind            = *kind;
        opt.colormap        = *cmap;
        opt.output_path     = *output_path;
        opt.device          = *device;
        opt.title           = *title;
        opt.dedisperse      = *do_dedisp;
        opt.remove_baseline = *do_baseline;
        opt.dark_theme      = *dark_theme;
        opt.width_inches    = *width_in;
        opt.aspect          = *aspect;

        plot::render_archive(arch, opt);
    });
}

} // namespace phasar::cli
