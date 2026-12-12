#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace phasar::plot {

/// Thin RAII wrapper over the vendored C11 PGPLOT, so interactive tools keep
/// their application logic free of cpg* calls. Public headers never include
/// <cpgplot.h>; all PGPLOT state lives in src/plot/pg.cpp.
///
/// PGPLOT is process-global, so at most one Pg object should be alive.
class Pg {
  public:
    /// Open a PGPLOT device (e.g. "/xwindow", "/sdl", "fig.png/png").
    /// Throws phasar::Error when the device cannot be opened.
    explicit Pg(const std::string& device);
    ~Pg();

    Pg(const Pg&) = delete;
    Pg& operator=(const Pg&) = delete;
    Pg(Pg&&) = delete;
    Pg& operator=(Pg&&) = delete;

    /// Erase the whole page (viewport and window reset to unit square first).
    void erase();

    /// Select a viewport (fractions of the page) and its world coordinates.
    void panel(float vp_x0, float vp_x1, float vp_y0, float vp_y1, double wx0, double wx1,
               double wy0, double wy1);

    /// Draw the frame and tick labels of the current panel.
    void frame(const char* x_options = "BCNST", const char* y_options = "BCNST",
               float text_scale = 1.0f);

    void labels(std::string_view x_label, std::string_view y_label, std::string_view title = {});

    /// Draw a row-major [nrows][ncols] image mapped onto the world rectangle
    /// [wx0, wx1] x [wy0, wy1]. vmin == vmax triggers auto scaling inside the
    /// caller; the wrapper passes the values through to PGPLOT unchanged.
    void image(const float* data, int ncols, int nrows, double wx0, double wx1, double wy0,
               double wy1, double vmin, double vmax);

    void line(const float* x, const float* y, int n, int color = 1, int line_width = 2,
              int line_style = 1);

    /// Vertical reference line spanning [wy0, wy1].
    void vline(double x, double wy0, double wy1, int color = 2, int line_width = 1,
               int line_style = 2);

    void text(double x, double y, std::string_view text, int color = 1, float text_scale = 1.0f);

    /// Draw horizontally centred text: x_center is the middle of the string
    /// (measured with PGQTXT in the current world coordinates).
    void text_centered(double x_center, double y, std::string_view text, int color = 1,
                       float text_scale = 1.0f);

    /// Draw text at an arbitrary angle (degrees); fjust 0/0.5/1 selects
    /// left/centre/right justification along the baseline.
    void text_rotated(double x, double y, double angle, double fjust, std::string_view text,
                      int color = 1, float text_scale = 1.0f);

    /// Draw right-justified text: x_right is where the string ends.
    void text_right(double x_right, double y, std::string_view text, int color = 1,
                    float text_scale = 1.0f);

    /// Install PSRCHIVE's "heat" colour map (pazi's default).
    void heat_colormap();

    struct Cursor {
        float x = 0.0f;
        float y = 0.0f;
        char key = '\0'; // typed character, or 'A'/'D'/'X' for buttons
    };

    /// Read the cursor in the current world coordinates. posn = 0 keeps the
    /// mouse pointer where the user placed it (posn = 1 warps it to (x, y)).
    Cursor read_cursor(int band_mode = 0, int posn = 0, float x_ref = 0.0f, float y_ref = 0.0f);

    /// Query the current panel's world window (for debugging input mapping).
    void world_window(double& wx0, double& wx1, double& wy0, double& wy1) const;

    /// Make all buffered drawing visible.
    void flush();

  private:
    int device_id_ = 0;
};

} // namespace phasar::plot
