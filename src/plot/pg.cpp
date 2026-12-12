// Implements phasar::plot::Pg — the single translation unit that talks to
// the C11 PGPLOT C API. Everything else uses the wrapper.

#include "phasar/plot/pg.hpp"

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"

#include <algorithm>
#include <cmath>
#include <cpgplot.h>

namespace phasar::plot {

Pg::Pg(const std::string& device) {
    device_id_ = cpgopen(device.c_str());
    if (device_id_ <= 0) {
        PHASAR_THROW(IoError, "cannot open PGPLOT device '{}'", device);
    }
    cpgask(0);
    cpgpap(9.0f, 0.75f); // 9 inch wide, 3:4 aspect (pazi's default paper)
    cpgscf(1);           // Hershey font 1 (normal)
    cpgsch(1.0f);
}

Pg::~Pg() {
    if (device_id_ > 0) {
        cpgebuf();
        cpgclos();
        device_id_ = 0;
    }
}

void Pg::erase() {
    // cpgeras only clears the CURRENT viewport, so reset to the full page first.
    cpgsvp(0.0f, 1.0f, 0.0f, 1.0f);
    cpgswin(0.0f, 1.0f, 0.0f, 1.0f);
    cpgeras();
}

void Pg::panel(float vp_x0, float vp_x1, float vp_y0, float vp_y1, double wx0, double wx1,
               double wy0, double wy1) {
    cpgsvp(vp_x0, vp_x1, vp_y0, vp_y1);
    cpgswin(wx0, wx1, wy0, wy1);
}

void Pg::frame(const char* x_options, const char* y_options, float text_scale) {
    cpgsci(1);
    cpgslw(2);
    cpgsch(text_scale);
    cpgbox(x_options, 0.0f, 0, y_options, 0.0f, 0);
    cpgsch(1.0f);
}

void Pg::labels(std::string_view x_label, std::string_view y_label, std::string_view title) {
    std::string x(x_label), y(y_label), t(title);
    cpglab(x.c_str(), y.c_str(), t.c_str());
}

void Pg::image(const float* data, int ncols, int nrows, double wx0, double wx1, double wy0,
               double wy1, double vmin, double vmax) {
    // PGPLOT images are indexed Fortran style: element (i, j) with i running
    // fastest. A row-major [nrows][ncols] buffer therefore maps directly.
    const float x_res = static_cast<float>((wx1 - wx0) / ncols);
    const float y_res = static_cast<float>((wy1 - wy0) / nrows);
    const float tr[6] = {
        static_cast<float>(wx0) - 0.5f * x_res, x_res, 0.0f,
        static_cast<float>(wy0) - 0.5f * y_res, 0.0f,  y_res,
    };
    cpgimag(data, ncols, nrows, 1, ncols, 1, nrows, static_cast<float>(vmin),
            static_cast<float>(vmax), tr);
}

void Pg::line(const float* x, const float* y, int n, int color, int line_width, int line_style) {
    cpgsci(color);
    cpgslw(line_width);
    cpgsls(line_style);
    cpgline(n, x, y);
    cpgsci(1);
    cpgsls(1);
}

void Pg::vline(double x, double wy0, double wy1, int color, int line_width, int line_style) {
    cpgsci(color);
    cpgslw(line_width);
    cpgsls(line_style);
    cpgmove(static_cast<float>(x), static_cast<float>(wy0));
    cpgdraw(static_cast<float>(x), static_cast<float>(wy1));
    cpgsci(1);
    cpgsls(1);
}

void Pg::text(double x, double y, std::string_view text, int color, float text_scale) {
    std::string copy(text);
    cpgsci(color);
    cpgsch(text_scale);
    cpgtext(static_cast<float>(x), static_cast<float>(y), copy.c_str());
    cpgsch(1.0f);
    cpgsci(1);
}

void Pg::text_centered(double x_center, double y, std::string_view text, int color,
                       float text_scale) {
    std::string copy(text);
    cpgsci(color);
    cpgsch(text_scale);
    // Measure the string's horizontal extent, then shift the left-justified
    // draw so that its middle sits at x_center.
    float xbox[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    float ybox[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    cpgqtxt(static_cast<float>(x_center), static_cast<float>(y), 0.0f, 0.0f, copy.c_str(), xbox,
            ybox);
    float width = 0.0f;
    for (int i = 0; i < 4; ++i) {
        for (int j = i + 1; j < 4; ++j) {
            width = std::max(width, std::fabs(xbox[i] - xbox[j]));
        }
    }
    cpgtext(static_cast<float>(x_center - 0.5 * static_cast<double>(width)), static_cast<float>(y),
            copy.c_str());
    cpgsch(1.0f);
    cpgsci(1);
}

void Pg::text_rotated(double x, double y, double angle, double fjust, std::string_view text,
                      int color, float text_scale) {
    std::string copy(text);
    cpgsci(color);
    cpgsch(text_scale);
    cpgptxt(static_cast<float>(x), static_cast<float>(y), static_cast<float>(angle),
            static_cast<float>(fjust), copy.c_str());
    cpgsch(1.0f);
    cpgsci(1);
}

void Pg::text_right(double x_right, double y, std::string_view text, int color, float text_scale) {
    std::string copy(text);
    cpgsci(color);
    cpgsch(text_scale);
    cpgptxt(static_cast<float>(x_right), static_cast<float>(y), 0.0f, 1.0f, copy.c_str());
    cpgsch(1.0f);
    cpgsci(1);
}

void Pg::heat_colormap() {
    // PSRCHIVE pgplot::ColourMap::Heat — pazi's default image palette.
    static constexpr float l[] = {0.0f, 0.2f, 0.4f, 0.6f, 1.0f};
    static constexpr float r[] = {0.0f, 0.5f, 1.0f, 1.0f, 1.0f};
    static constexpr float g[] = {0.0f, 0.0f, 0.5f, 1.0f, 1.0f};
    static constexpr float b[] = {0.0f, 0.0f, 0.0f, 0.3f, 1.0f};
    cpgctab(l, r, g, b, 5, 1.0f, 0.5f);
}

Pg::Cursor Pg::read_cursor(int band_mode, int posn, float x_ref, float y_ref) {
    Cursor cursor;
    cursor.x = x_ref;
    cursor.y = y_ref;
    // cpgband (not cpgcurs): cpgcurs is PGBAND with POSN=1, which warps the
    // mouse pointer to the reference position on every read.
    cpgband(band_mode, posn, x_ref, y_ref, &cursor.x, &cursor.y, &cursor.key);
    return cursor;
}

void Pg::world_window(double& wx0, double& wx1, double& wy0, double& wy1) const {
    float x1 = 0.0f, x2 = 0.0f, y1 = 0.0f, y2 = 0.0f;
    cpgqwin(&x1, &x2, &y1, &y2);
    wx0 = x1;
    wx1 = x2;
    wy0 = y1;
    wy1 = y2;
}

void Pg::flush() {
    cpgupdt();
}

} // namespace phasar::plot
