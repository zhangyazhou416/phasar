#pragma once

#include <cstddef>
#include <mutex>
#include <string>
#include <string_view>

#include "phasar/plot/plotter.hpp"

namespace phasar::plot::detail {

/// Thin RAII adapter isolating all C11 PGPLOT (cpg*) calls in a single translation unit.
/// Holds an internal global mutex for the lifetime of an open device because PGPLOT's
/// C state machine is process-global.
class PgplotCanvas {
public:
    PgplotCanvas(const std::string& device, float width_inches, float aspect, bool dark_theme);
    ~PgplotCanvas() noexcept;

    PgplotCanvas(const PgplotCanvas&)            = delete;
    PgplotCanvas& operator=(const PgplotCanvas&) = delete;

    void set_viewport(float x1, float x2, float y1, float y2);
    void set_window(float xmin, float xmax, float ymin, float ymax);
    void set_colormap(Colormap cmap);

    void draw_box(const char* xopt, const char* yopt);
    void draw_labels(std::string_view xlabel, std::string_view ylabel, std::string_view title);
    void draw_title_banner(std::string_view banner);

    void draw_line(const float* x, const float* y, std::size_t n,
                   int color_index = 1, int line_width = 2, int line_style = 1);
    void draw_points(const float* x, const float* y, std::size_t n,
                     int color_index = 1, int symbol = 17);

    /// Draw a row-major [nrows, ncols] 2D image mapped to [x_min, x_max] x [y_min, y_max].
    void draw_heatmap(const float* row_major_data, std::size_t nrows, std::size_t ncols,
                      float x_min, float x_max, float y_min, float y_max,
                      float vmin, float vmax, Colormap cmap);

private:
    std::unique_lock<std::mutex> lock_;
    int                          dev_id_     = 0;
    bool                         dark_theme_ = false;
};

} // namespace phasar::plot::detail
