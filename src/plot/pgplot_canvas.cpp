#include "plot/pgplot_canvas.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>

#include <cpgplot.h>

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"

namespace phasar::plot::detail {

namespace {

std::mutex& pgplot_global_mutex() {
    static std::mutex m;
    return m;
}

void install_palette(Colormap cmap) {
    // 5-stop palettes for cpgctab; stop positions may differ per map.
    std::array<float, 5> l = {0.0f, 0.25f, 0.50f, 0.75f, 1.0f};
    std::array<float, 5> r{};
    std::array<float, 5> g{};
    std::array<float, 5> b{};

    switch (cmap) {
        case Colormap::Viridis:
            r = {0.267f, 0.230f, 0.128f, 0.369f, 0.993f};
            g = {0.005f, 0.322f, 0.566f, 0.789f, 0.906f};
            b = {0.329f, 0.546f, 0.551f, 0.383f, 0.144f};
            break;
        case Colormap::Inferno:
            r = {0.001f, 0.341f, 0.735f, 0.978f, 0.988f};
            g = {0.000f, 0.062f, 0.216f, 0.558f, 0.998f};
            b = {0.014f, 0.429f, 0.330f, 0.035f, 0.645f};
            break;
        case Colormap::Heat:
            // PSRCHIVE pgplot::ColourMap::Heat, the pazi default
            // (ColourMap.C): l = {0, .2, .4, .6, 1}
            l = {0.0f, 0.2f, 0.4f, 0.6f, 1.0f};
            r = {0.0f, 0.5f, 1.0f, 1.0f, 1.0f};
            g = {0.0f, 0.0f, 0.5f, 1.0f, 1.0f};
            b = {0.0f, 0.0f, 0.0f, 0.3f, 1.0f};
            break;
        case Colormap::Grayscale:
            r = {0.05f, 0.28f, 0.52f, 0.76f, 0.98f};
            g = {0.05f, 0.28f, 0.52f, 0.76f, 0.98f};
            b = {0.05f, 0.28f, 0.52f, 0.76f, 0.98f};
            break;
    }

    int cmin = 0;
    int cmax = 0;
    cpgqcol(&cmin, &cmax);
    if (cmax >= 32) {
        cpgscir(16, std::min(cmax, 255));
    }
    cpgctab(l.data(), r.data(), g.data(), b.data(), 5, 1.0f, 0.5f);
}

} // namespace

PgplotCanvas::PgplotCanvas(const std::string& device, float width_inches, float aspect,
                           bool dark_theme)
    : lock_(pgplot_global_mutex()), dark_theme_(dark_theme) {
    dev_id_ = cpgopen(device.c_str());
    if (dev_id_ <= 0) {
        PHASAR_THROW(IoError, "Failed to open PGPLOT device: '{}'", device);
    }

    cpgask(0);
    cpgpap(width_inches, aspect);
    cpgscf(1);
    cpgsch(1.0f);

    // Clean publication theme (light background) vs dark screen theme
    if (dark_theme_) {
        cpgscr(0, 0.09f, 0.10f, 0.13f);  // Charcoal background
        cpgscr(1, 0.92f, 0.94f, 0.96f);  // Foreground text / axes / Stokes I
        cpgscr(2, 0.95f, 0.36f, 0.36f);  // Red (Linear pol L)
        cpgscr(4, 0.35f, 0.70f, 1.00f);  // Blue (Circular pol V)
        cpgscr(15, 0.25f, 0.28f, 0.33f); // Subtle grid/border
    } else {
        cpgscr(0, 1.00f, 1.00f, 1.00f);  // White paper background
        cpgscr(1, 0.10f, 0.12f, 0.15f);  // Crisp dark charcoal ink
        cpgscr(2, 0.82f, 0.18f, 0.18f);  // Publication crimson (L)
        cpgscr(4, 0.12f, 0.42f, 0.78f);  // Publication steel blue (V)
        cpgscr(15, 0.82f, 0.84f, 0.87f); // Light gray accent
    }

    cpgpage();
    cpgbbuf();

    PHASAR_LOG_DEBUG("plot", "Opened PGPLOT device '{}' (id={}, {:.1f}x{:.2f}, dark={})",
                     device, dev_id_, width_inches, width_inches * aspect, dark_theme_);
}

PgplotCanvas::~PgplotCanvas() noexcept {
    if (dev_id_ > 0) {
        cpgebuf();
        cpgclos();
        dev_id_ = 0;
    }
}

void PgplotCanvas::set_viewport(float x1, float x2, float y1, float y2) {
    cpgsvp(x1, x2, y1, y2);
}

void PgplotCanvas::set_window(float xmin, float xmax, float ymin, float ymax) {
    if (std::fabs(xmax - xmin) < 1e-12f) {
        xmin -= 0.5f;
        xmax += 0.5f;
    }
    if (std::fabs(ymax - ymin) < 1e-12f) {
        ymin -= 0.5f;
        ymax += 0.5f;
    }
    cpgswin(xmin, xmax, ymin, ymax);
}

void PgplotCanvas::set_colormap(Colormap cmap) {
    install_palette(cmap);
}

void PgplotCanvas::draw_box(const char* xopt, const char* yopt) {
    cpgsci(1);
    cpgslw(2);
    cpgsch(0.80f);
    cpgbox(xopt, 0.0f, 0, yopt, 0.0f, 0);
}

void PgplotCanvas::draw_labels(std::string_view xlabel, std::string_view ylabel,
                               std::string_view title) {
    cpgsci(1);
    cpgslw(2);
    cpgsch(0.85f);
    if (!xlabel.empty()) {
        std::string xl(xlabel);
        cpgmtxt("B", 2.5f, 0.5f, 0.5f, xl.c_str());
    }
    if (!ylabel.empty()) {
        std::string yl(ylabel);
        cpgmtxt("L", 4.6f, 0.5f, 0.5f, yl.c_str());
    }
    if (!title.empty()) {
        std::string tl(title);
        cpgmtxt("T", 0.9f, 0.5f, 0.5f, tl.c_str());
    }
}

void PgplotCanvas::draw_title_banner(std::string_view banner) {
    cpgsave();
    cpgsvp(0.0f, 1.0f, 0.0f, 1.0f);
    cpgswin(0.0f, 1.0f, 0.0f, 1.0f);
    cpgsci(1);
    cpgslw(2);
    cpgsch(1.05f);
    std::string text(banner);
    cpgptxt(0.5f, 0.965f, 0.0f, 0.5f, text.c_str());
    cpgunsa();
}

void PgplotCanvas::draw_line(const float* x, const float* y, std::size_t n,
                             int color_index, int line_width, int line_style) {
    if (n < 2 || x == nullptr || y == nullptr) {
        return;
    }
    cpgsave();
    cpgsci(color_index);
    cpgslw(line_width);
    cpgsls(line_style);
    cpgline(static_cast<int>(n), x, y);
    cpgunsa();
}

void PgplotCanvas::draw_points(const float* x, const float* y, std::size_t n,
                               int color_index, int symbol) {
    if (n == 0 || x == nullptr || y == nullptr) {
        return;
    }
    cpgsave();
    cpgsci(color_index);
    cpgsch(0.75f);
    cpgpt(static_cast<int>(n), x, y, symbol);
    cpgunsa();
}

void PgplotCanvas::draw_heatmap(const float* row_major_data, std::size_t nrows, std::size_t ncols,
                                float x_min, float x_max, float y_min, float y_max,
                                float vmin, float vmax, Colormap cmap) {
    if (nrows == 0 || ncols == 0 || row_major_data == nullptr) {
        return;
    }
    install_palette(cmap);

    if (std::fabs(vmax - vmin) < 1e-12f) {
        vmax = vmin + 1.0f;
    }

    // PGPLOT Fortran-order mapping: element (ix, iy) at index (iy-1)*ncols + (ix-1)
    // matches our C row-major [nrows, ncols] directly!
    const float dx = (x_max - x_min) / static_cast<float>(ncols);
    const float dy = (y_max - y_min) / static_cast<float>(nrows);
    const float tr[6] = {
        x_min - 0.5f * dx, dx,   0.0f,
        y_min - 0.5f * dy, 0.0f, dy,
    };

    cpgimag(row_major_data, static_cast<int>(ncols), static_cast<int>(nrows),
            1, static_cast<int>(ncols), 1, static_cast<int>(nrows),
            vmin, vmax, tr);
}

} // namespace phasar::plot::detail
