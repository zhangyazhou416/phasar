#include "common.hpp"

#include <string>

#include "phasar/core/error.hpp"
#include "phasar/io/codec.hpp"
#include "phasar/plot/plotter.hpp"

int main(int argc, char** argv) {
    using namespace phasar;

    CLI::App app{"Plot pulse profile, polarization, freq/time-phase, or dynamic spectrum (replaces pav)",
                 "psrplot"};
    cli::GlobalOptions global;
    cli::add_global_options(app, global, "psrplot");

    std::string file;
    std::string kind_str        = "summary";
    std::string cmap_str        = "viridis";
    std::string output_path;
    std::string device;
    std::string title;
    bool        do_dedisp       = false;
    bool        do_baseline     = false;
    bool        dark_theme      = false;
    float       width_in        = 10.0f;
    float       aspect          = 0.72f;

    app.add_option("file", file, "Input archive file")->required();
    app.add_option("-k,--kind", kind_str,
                   "Plot type: summary, profile, pol, freq, time, dynspec (default: summary)");
    app.add_option("--cmap", cmap_str,
                   "2D colormap: viridis, inferno, gray, heat (default: viridis)");
    app.add_option("-o,--output", output_path,
                   "Output file (.pdf, .png, .ps, .tex, .ppm, .gif)");
    app.add_option("-d,--device", device,
                   "Explicit PGPLOT device (e.g. /SDL, /XWINDOW, /NULL, fig.pdf/PDF)");
    app.add_option("--title", title, "Custom banner title");
    app.add_flag("-D,--dedisperse", do_dedisp, "Dedisperse before plotting");
    app.add_flag("--remove-baseline", do_baseline, "Subtract off-pulse baseline before plotting");
    app.add_flag("--dark", dark_theme, "Use dark background theme");
    app.add_option("--width", width_in, "Canvas width in inches (default 10.0)");
    app.add_option("--aspect", aspect, "Height/width aspect ratio (default 0.72)");

    return cli::run_app(app, global, argc, argv, [&]() {
        const auto kind = plot::parse_plot_kind(kind_str);
        if (!kind) {
            throw Error(ErrorCode::InvalidArgument, "Unknown plot kind: '" + kind_str + "'");
        }
        const auto cmap = plot::parse_colormap(cmap_str);
        if (!cmap) {
            throw Error(ErrorCode::InvalidArgument, "Unknown colormap: '" + cmap_str + "'");
        }

        const auto    registry = io::CodecRegistry::create_default();
        const Archive arch     = registry.load(file);

        plot::PlotOptions opt;
        opt.kind            = *kind;
        opt.colormap        = *cmap;
        opt.output_path     = output_path;
        opt.device          = device;
        opt.title           = title;
        opt.dedisperse      = do_dedisp;
        opt.remove_baseline = do_baseline;
        opt.dark_theme      = dark_theme;
        opt.width_inches    = width_in;
        opt.aspect          = aspect;

        plot::render_archive(arch, opt);
    });
}
