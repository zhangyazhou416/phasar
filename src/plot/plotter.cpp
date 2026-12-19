#include "phasar/plot/plotter.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"
#include "phasar/ops/baseline.hpp"
#include "phasar/ops/dispersion.hpp"
#include "phasar/ops/scrunch.hpp"
#include "phasar/ops/spectral_power.hpp"
#include "plot/pgplot_canvas.hpp"

namespace phasar::plot {

namespace {

constexpr double kRad2Deg = 180.0 / 3.14159265358979323846;

std::string to_lower_copy(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    for (char c : sv) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    return out;
}

std::string default_banner(const Archive& arch) {
    char buf[256];
    std::snprintf(buf, sizeof(buf),
                  "%s  |  %s  |  f=%.1f MHz  BW=%.1f MHz  DM=%.3f  (%zux%zux%zux%zu)",
                  arch.meta.source_name.empty() ? "Unknown" : arch.meta.source_name.c_str(),
                  arch.meta.telescope.empty() ? "-" : arch.meta.telescope.c_str(),
                  arch.meta.centre_freq_mhz, arch.meta.bandwidth_mhz, arch.state.dm,
                  arch.nsub(), arch.npol(), arch.nchan(), arch.nbin());
    return std::string(buf);
}

std::vector<float> make_phase_axis(std::size_t nbin) {
    std::vector<float> x(nbin);
    for (std::size_t i = 0; i < nbin; ++i) {
        x[i] = (static_cast<float>(i) + 0.5f) / static_cast<float>(nbin);
    }
    return x;
}

void compute_minmax_finite(const std::vector<float>& v, float& vmin, float& vmax) {
    vmin = std::numeric_limits<float>::max();
    vmax = std::numeric_limits<float>::lowest();
    for (float x : v) {
        if (std::isfinite(x)) {
            vmin = std::min(vmin, x);
            vmax = std::max(vmax, x);
        }
    }
    if (vmin > vmax) {
        vmin = 0.0f;
        vmax = 1.0f;
    }
}

void draw_profile_panel(detail::PgplotCanvas& canvas, const Archive& view,
                        float vx1, float vx2, float vy1, float vy2,
                        std::string_view title) {
    Archive flat = view;
    ops::pscrunch(flat, false);
    ops::fscrunch(flat, {0, false, false});
    ops::tscrunch(flat, {0, nullptr, false});

    const std::size_t  nbin = flat.nbin();
    const float*       yptr = flat.profile_ptr(0, 0, 0);
    std::vector<float> x    = make_phase_axis(nbin);
    std::vector<float> y(yptr, yptr + nbin);

    float vmin = 0.0f, vmax = 1.0f;
    compute_minmax_finite(y, vmin, vmax);
    const float pad = 0.08f * std::max(1e-6f, vmax - vmin);

    canvas.set_viewport(vx1, vx2, vy1, vy2);
    canvas.set_window(0.0f, 1.0f, vmin - pad, vmax + pad);
    canvas.draw_box("BCNST", "BCNSTV");
    canvas.draw_line(x.data(), y.data(), nbin, 1, 2, 1);

    const auto stats = ops::compute_profile_stats(y.data(), nbin);
    char       hdr[128];
    if (title.empty()) {
        std::snprintf(hdr, sizeof(hdr), "Integrated Profile (S/N=%.1f)", stats.snr);
    } else {
        std::snprintf(hdr, sizeof(hdr), "%.*s (S/N=%.1f)",
                      static_cast<int>(title.size()), title.data(), stats.snr);
    }
    canvas.draw_labels("Pulse Phase", "Flux / Intensity", hdr);
}

void draw_polarization_plot(detail::PgplotCanvas& canvas, const Archive& view,
                            std::string_view title) {
    Archive flat = view;
    ops::fscrunch(flat, {0, false, false});
    ops::tscrunch(flat, {0, nullptr, false});

    const std::size_t  nbin = flat.nbin();
    std::vector<float> x    = make_phase_axis(nbin);

    if (flat.npol() < 4) {
        draw_profile_panel(canvas, flat, 0.10f, 0.95f, 0.12f, 0.88f, title);
        return;
    }

    // ---- 1. Extract Stokes I, Q, U, V --------------------------------
    std::vector<float> sI(nbin), sQ(nbin), sU(nbin), sV(nbin), sL(nbin);
    const float*       p0 = flat.profile_ptr(0, 0, 0);
    const float*       p1 = flat.profile_ptr(0, 1, 0);
    const float*       p2 = flat.profile_ptr(0, 2, 0);
    const float*       p3 = flat.profile_ptr(0, 3, 0);

    const bool is_stokes = (flat.state.pol_state == PolState::Stokes);
    for (std::size_t i = 0; i < nbin; ++i) {
        if (is_stokes) {
            sI[i] = p0[i]; sQ[i] = p1[i]; sU[i] = p2[i]; sV[i] = p3[i];
        } else {
            sI[i] = p0[i] + p1[i]; sQ[i] = p0[i] - p1[i];
            sU[i] = 2.0f * p2[i]; sV[i] = 2.0f * p3[i];
        }
        sL[i] = std::hypot(sQ[i], sU[i]);
    }

    // ---- 2. Off-pulse noise for PA threshold & error bars ------------
    const auto base_q  = ops::find_baseline(sQ.data(), nbin);
    const auto base_u  = ops::find_baseline(sU.data(), nbin);
    const double var_q = base_q.rms * base_q.rms;
    const double var_u = base_u.rms * base_u.rms;
    const double var_l = 0.5 * (var_q + var_u);
    const double sigma_l = std::sqrt(std::max(1e-30, var_l));
    const double pa_threshold = 3.0;

    // ---- 3. PA values, errors and connected-line segments ------------
    struct PaPoint { float x, y, err; };
    std::vector<PaPoint> pa_points;
    for (std::size_t i = 0; i < nbin; ++i) {
        if (static_cast<double>(sL[i]) > pa_threshold * sigma_l) {
            const double pa_rad = 0.5 * std::atan2(sU[i], sQ[i]);
            const double pa_err = (kRad2Deg / 2.0) * sigma_l / sL[i];
            pa_points.push_back({x[i],
                                 static_cast<float>(pa_rad * kRad2Deg),
                                 static_cast<float>(pa_err)});
        }
    }

    float pa_ymin = -95.0f, pa_ymax = 95.0f;
    if (!pa_points.empty()) {
        float auto_min = pa_points[0].y, auto_max = pa_points[0].y;
        for (const auto& pt : pa_points) {
            auto_min = std::min(auto_min, pt.y);
            auto_max = std::max(auto_max, pt.y);
        }
        const float margin = 0.1f * std::max(10.0f, auto_max - auto_min);
        pa_ymin = auto_min - margin;
        pa_ymax = auto_max + margin;
    }

    // ---- 4. On-pulse window for the cropped-flux panel ---------------
    std::vector<float> sorted_i(sI.begin(), sI.end());
    std::nth_element(sorted_i.begin(), sorted_i.begin() + nbin/2, sorted_i.end());
    const float median_i = sorted_i[nbin/2];
    float crop_ymin = 1e30f, crop_ymax = -1e30f;
    bool have_crop = false;
    for (std::size_t i = 0; i < nbin; ++i) {
        if (sI[i] > median_i) {
            crop_ymin = std::min({crop_ymin, sI[i], sL[i], sV[i]});
            crop_ymax = std::max({crop_ymax, sI[i], sL[i], sV[i]});
            have_crop = true;
        }
    }
    if (!have_crop) { crop_ymin = -1.0f; crop_ymax = 1.0f; }
    const float crop_pad = 0.05f * std::max(1e-6f, crop_ymax - crop_ymin);

    float full_ymin = 0.0f, full_ymax = 1.0f;
    compute_minmax_finite(sI, full_ymin, full_ymax);
    for (std::size_t i = 0; i < nbin; ++i) {
        full_ymin = std::min({full_ymin, sL[i], sV[i]});
        full_ymax = std::max({full_ymax, sL[i], sV[i]});
    }
    const float full_pad = 0.08f * std::max(1e-6f, full_ymax - full_ymin);

    // ======= PSRCHIVE StokesCylindricalPlus three-panel layout =======
    const char* banner = title.empty() ? "Polarization Profile" : title.data();

    // -- Top panel (72%–93%): Position Angle — leave 7% above for
    // the global title banner drawn at y=0.965.
    canvas.set_viewport(0.15f, 0.95f, 0.70f, 0.85f);
    canvas.set_window(0.0f, 1.0f, pa_ymin, pa_ymax);
    canvas.draw_box("BCST", "BCNSTV");
    // Error bars: PSRCHIVE err1-style (terminal ticks + vertical stem).
    for (const auto& pt : pa_points) {
        const float ylo = pt.y - pt.err;
        const float yhi = pt.y + pt.err;
        const float tick = 0.003f;
        std::array<float,2> lox{tick > 0 ? pt.x - tick : pt.x, pt.x + tick};
        std::array<float,2> hiy{ylo, ylo};
        canvas.draw_line(lox.data(), hiy.data(), 2, 1, 2, 1);
        hiy = {yhi, yhi};
        canvas.draw_line(lox.data(), hiy.data(), 2, 1, 2, 1);
        lox = {pt.x, pt.x};
        hiy = {ylo, yhi};
        canvas.draw_line(lox.data(), hiy.data(), 2, 1, 2, 1);
    }
    // Connected PA line, broken at 180deg wraps (>90deg |delta|).
    if (pa_points.size() > 1) {
        std::vector<float> seg_x, seg_y;
        auto flush = [&]() {
            if (seg_x.size() >= 2)
                canvas.draw_line(seg_x.data(), seg_y.data(),
                                 static_cast<int>(seg_x.size()), 1, 1, 1);
            seg_x.clear(); seg_y.clear();
        };
        for (std::size_t i = 0; i < pa_points.size(); ++i) {
            if (i > 0 && std::fabs(pa_points[i].y - pa_points[i-1].y) > 90.0f)
                flush();
            seg_x.push_back(pa_points[i].x);
            seg_y.push_back(pa_points[i].y);
        }
        flush();
    }
    canvas.draw_labels("", "P.A. (deg.)", "Polarization");

    // -- Mid panel (50%–72%): Cropped on-pulse flux -------------------
    canvas.set_viewport(0.15f, 0.95f, 0.48f, 0.64f);
    canvas.set_window(0.0f, 1.0f, crop_ymin - crop_pad, crop_ymax + crop_pad);
    canvas.draw_box("BCST", "BCNSTV");
    canvas.draw_line(x.data(), sI.data(), nbin, 1, 1, 1);
    canvas.draw_line(x.data(), sL.data(), nbin, 2, 1, 2);
    canvas.draw_line(x.data(), sV.data(), nbin, 4, 1, 1);
    canvas.draw_labels("", "Flux Den.", "");

    // -- Bottom panel (10%–50%): Full-range I/L/V ---------------------
    canvas.set_viewport(0.15f, 0.95f, 0.12f, 0.44f);
    canvas.set_window(0.0f, 1.0f, full_ymin - full_pad, full_ymax + full_pad);
    canvas.draw_box("BCNST", "BCNSTV");
    canvas.draw_line(x.data(), sI.data(), nbin, 1, 2, 1);
    canvas.draw_line(x.data(), sL.data(), nbin, 2, 2, 2);
    canvas.draw_line(x.data(), sV.data(), nbin, 4, 2, 1);
    canvas.draw_labels("Pulse Phase", "Flux (I=black, L=red, V=blue)", "");
}

void draw_freq_phase_panel(detail::PgplotCanvas& canvas, const Archive& view,
                           Colormap cmap, float vx1, float vx2, float vy1, float vy2,
                           std::string_view title) {
    Archive flat = view;
    ops::pscrunch(flat, false);
    ops::tscrunch(flat, {0, nullptr, false});

    const std::size_t  nchan = flat.nchan();
    const std::size_t  nbin  = flat.nbin();
    std::vector<float> img(nchan * nbin, 0.0f);

    float vmin = std::numeric_limits<float>::max();
    float vmax = std::numeric_limits<float>::lowest();

    // Sort rows ascending in frequency so y-axis always reads low->high bottom-to-top
    std::vector<std::size_t> order(nchan);
    for (std::size_t c = 0; c < nchan; ++c) order[c] = c;
    std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        return flat.freq_mhz(0, a) < flat.freq_mhz(0, b);
    });

    for (std::size_t r = 0; r < nchan; ++r) {
        const std::size_t ic = order[r];
        if (flat.weight(0, ic) <= 0.0f) {
            continue;
        }
        const float* src = flat.profile_ptr(0, 0, ic);
        // pazi-style display baseline removal (RemoveBaseline::Each).
        const auto base = ops::find_baseline(src, nbin, 0.15);
        float* row = &img[r * nbin];
        for (std::size_t b = 0; b < nbin; ++b) {
            row[b] = src[b] - static_cast<float>(base.mean);
            vmin   = std::min(vmin, row[b]);
            vmax   = std::max(vmax, row[b]);
        }
    }
    if (vmin > vmax) {
        vmin = 0.0f;
        vmax = 1.0f;
    }

    float f_lo = static_cast<float>(flat.freq_mhz(0, order.front()));
    float f_hi = static_cast<float>(flat.freq_mhz(0, order.back()));
    if (std::fabs(f_hi - f_lo) < 1e-6f) {
        f_lo -= 0.5f;
        f_hi += 0.5f;
    }

    canvas.set_viewport(vx1, vx2, vy1, vy2);
    canvas.set_window(0.0f, 1.0f, f_lo, f_hi);
    canvas.draw_heatmap(img.data(), nchan, nbin, 0.0f, 1.0f, f_lo, f_hi, vmin, vmax, cmap);
    canvas.draw_box("BCNST", "BCNSTV");
    canvas.draw_labels("Pulse Phase", "Frequency (MHz)",
                       title.empty() ? "Frequency vs Phase" : title);
}

void draw_time_phase_panel(detail::PgplotCanvas& canvas, const Archive& view,
                           Colormap cmap, float vx1, float vx2, float vy1, float vy2,
                           std::string_view title) {
    Archive flat = view;
    ops::pscrunch(flat, false);
    ops::fscrunch(flat, {0, false, false});

    const std::size_t  nsub = flat.nsub();
    const std::size_t  nbin = flat.nbin();
    std::vector<float> img(nsub * nbin, 0.0f);

    float vmin = std::numeric_limits<float>::max();
    float vmax = std::numeric_limits<float>::lowest();

    for (std::size_t is = 0; is < nsub; ++is) {
        if (flat.weight(is, 0) <= 0.0f) continue;
        const float* src = flat.profile_ptr(is, 0, 0);
        const auto base = ops::find_baseline(src, nbin, 0.15);
        float* row = &img[is * nbin];
        for (std::size_t b = 0; b < nbin; ++b) {
            row[b] = src[b] - static_cast<float>(base.mean);
            vmin   = std::min(vmin, row[b]);
            vmax   = std::max(vmax, row[b]);
        }
    }
    if (vmin > vmax) {
        vmin = 0.0f;
        vmax = 1.0f;
    }

    canvas.set_viewport(vx1, vx2, vy1, vy2);
    canvas.set_window(0.0f, 1.0f, 0.0f, static_cast<float>(nsub));
    canvas.draw_heatmap(img.data(), nsub, nbin, 0.0f, 1.0f, 0.0f, static_cast<float>(nsub),
                        vmin, vmax, cmap);
    canvas.draw_box("BCNST", "BCNSTV");
    canvas.draw_labels("Pulse Phase", "Subintegration",
                       title.empty() ? "Subintegration vs Phase" : title);
}

void draw_dynspec_panel(detail::PgplotCanvas& canvas, const Archive& view,
                        Colormap cmap, float vx1, float vx2, float vy1, float vy2,
                        std::string_view title) {
    const std::size_t nsub  = view.nsub();
    const std::size_t nchan = view.nchan();
    const std::size_t nbin  = view.nbin();

    std::vector<std::size_t> order(nchan);
    for (std::size_t c = 0; c < nchan; ++c) order[c] = c;
    std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        return view.freq_mhz(0, a) < view.freq_mhz(0, b);
    });

    // Dynamic spectrum: [nchan_rows, nsub_cols] displaying per-cell profile RMS
    std::vector<float> img(nchan * nsub, 0.0f);
    float              vmin = std::numeric_limits<float>::max();
    float              vmax = std::numeric_limits<float>::lowest();

    for (std::size_t r = 0; r < nchan; ++r) {
        const std::size_t ic = order[r];
        for (std::size_t is = 0; is < nsub; ++is) {
            if (view.weight(is, ic) <= 0.0f) continue;
            // Per-cell integrated S/N, matching PSRCHIVE's dspec plot.
            const auto st     = ops::compute_profile_stats(view.profile_ptr(is, 0, ic), nbin);
            const float val   = static_cast<float>(st.snr);
            img[r * nsub + is] = val;
            vmin               = std::min(vmin, val);
            vmax               = std::max(vmax, val);
        }
    }
    if (vmin > vmax) {
        vmin = 0.0f;
        vmax = 1.0f;
    }

    float f_lo = static_cast<float>(view.freq_mhz(0, order.front()));
    float f_hi = static_cast<float>(view.freq_mhz(0, order.back()));
    if (std::fabs(f_hi - f_lo) < 1e-6f) {
        f_lo -= 0.5f;
        f_hi += 0.5f;
    }

    canvas.set_viewport(vx1, vx2, vy1, vy2);
    canvas.set_window(0.0f, static_cast<float>(nsub), f_lo, f_hi);
    canvas.draw_heatmap(img.data(), nchan, nsub, 0.0f, static_cast<float>(nsub), f_lo, f_hi,
                        vmin, vmax, cmap);
    canvas.draw_box("BCNST", "BCNSTV");
    canvas.draw_labels("Subintegration", "Frequency (MHz)",
                       title.empty() ? "Dynamic Spectrum (RMS)" : title);
}

// ----- Spectrum: total flux vs frequency (psrsp total_flux_spectrum) -----
void draw_spectrum_panel(detail::PgplotCanvas& canvas, const Archive& view,
                         float vx1, float vx2, float vy1, float vy2,
                         std::string_view title) {
    Archive flat = view;
    ops::tscrunch(flat, {0, nullptr, false});
    ops::pscrunch(flat, false);
    if (!flat.state.dedispersed && flat.state.dm != 0.0)
        ops::dedisperse(flat, {false, false});

    const auto spectrum = ops::total_flux_spectrum(flat);
    if (spectrum.empty()) return;

    std::vector<float> freq, flux;
    for (const auto& s : spectrum) {
        freq.push_back(static_cast<float>(s.frequency_mhz));
        flux.push_back(static_cast<float>(s.flux));
    }

    float fmin = 0, fmax = 1, vmin = 0, vmax = 1;
    compute_minmax_finite(freq, fmin, fmax);
    compute_minmax_finite(flux, vmin, vmax);
    const float fpad = 0.02f * (fmax - fmin);
    const float ypad = 0.08f * std::max(1e-6f, vmax - vmin);
    canvas.set_viewport(vx1, vx2, vy1, vy2);
    canvas.set_window(fmin - fpad, fmax + fpad, vmin - ypad, vmax + ypad);
    canvas.draw_box("BCNST", "BCNSTV");
    canvas.draw_line(freq.data(), flux.data(), static_cast<int>(freq.size()), 1, 2, 1);
    // Also mark the data points for readability.
    canvas.draw_points(freq.data(), flux.data(), static_cast<int>(freq.size()), 2, 17);

    char hdr[128];
    std::snprintf(hdr, sizeof(hdr), "%.*s", static_cast<int>(title.size()),
                  title.data());
    canvas.draw_labels("Frequency (MHz)", "Flux", hdr);
}

// ----- BinSlope: spectral slope vs phase (psrsp bin_flux_spectrum) ------
void draw_binslope_panel(detail::PgplotCanvas& canvas, const Archive& view,
                         float vx1, float vx2, float vy1, float vy2,
                         std::string_view title) {
    Archive flat = view;
    ops::tscrunch(flat, {0, nullptr, false});
    ops::pscrunch(flat, false);
    if (!flat.state.dedispersed && flat.state.dm != 0.0)
        ops::dedisperse(flat, {false, false});

    const auto slopes = ops::bin_flux_spectrum(flat);
    if (slopes.empty()) return;

    std::vector<float> phase, slope;
    for (const auto& s : slopes) {
        phase.push_back(static_cast<float>(s.phase));
        slope.push_back(static_cast<float>(s.slope));
    }

    float vmin = 0, vmax = 1;
    compute_minmax_finite(slope, vmin, vmax);
    const float pad = 0.08f * std::max(1e-6f, vmax - vmin);
    canvas.set_viewport(vx1, vx2, vy1, vy2);
    canvas.set_window(0.0f, 1.0f, vmin - pad, vmax + pad);
    canvas.draw_box("BCNST", "BCNSTV");
    canvas.draw_line(phase.data(), slope.data(), static_cast<int>(phase.size()), 1, 2, 1);

    char hdr[128];
    std::snprintf(hdr, sizeof(hdr), "%.*s", static_cast<int>(title.size()),
                  title.data());
    canvas.draw_labels("Pulse Phase", "Spectral slope (flux / MHz)", hdr);
}

// ----- Waterfall: time × frequency flux heatmap ---------------------------
void draw_waterfall_panel(detail::PgplotCanvas& canvas, const Archive& view,
                          Colormap cmap, float vx1, float vx2, float vy1, float vy2,
                          std::string_view title) {
    const std::size_t nsub  = view.nsub();
    const std::size_t nchan = view.nchan();
    const std::size_t nbin  = view.nbin();

    // Sort channels by frequency for a proper y-axis.
    std::vector<std::size_t> order(nchan);
    for (std::size_t c = 0; c < nchan; ++c) order[c] = c;
    std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        return view.freq_mhz(0, a) < view.freq_mhz(0, b);
    });

    // [nchan_rows, nsub_cols] showing per-cell integrated flux excess.
    std::vector<float> img(nchan * nsub, 0.0f);
    float              vmin = std::numeric_limits<float>::max();
    float              vmax = std::numeric_limits<float>::lowest();

    for (std::size_t r = 0; r < nchan; ++r) {
        const std::size_t ic = order[r];
        for (std::size_t is = 0; is < nsub; ++is) {
            if (view.weight(is, ic) <= 0.0f) continue;
            const float* p = view.profile_ptr(is, 0, ic);
            const auto base = ops::find_baseline(p, nbin, 0.15);
            double excess = 0.0;
            for (std::size_t b = 0; b < nbin; ++b)
                excess += p[b] - base.mean;
            const float val = static_cast<float>(excess / nbin);
            img[r * nsub + is] = val;
            vmin = std::min(vmin, val);
            vmax = std::max(vmax, val);
        }
    }
    if (vmin > vmax) { vmin = 0.0f; vmax = 1.0f; }

    float f_lo = static_cast<float>(view.freq_mhz(0, order.front()));
    float f_hi = static_cast<float>(view.freq_mhz(0, order.back()));
    if (std::fabs(f_hi - f_lo) < 1e-6f) { f_lo -= 0.5f; f_hi += 0.5f; }

    canvas.set_viewport(vx1, vx2, vy1, vy2);
    canvas.set_window(0.0f, static_cast<float>(nsub), f_lo, f_hi);
    canvas.draw_heatmap(img.data(), nchan, nsub, 0.0f, static_cast<float>(nsub),
                        f_lo, f_hi, vmin, vmax, cmap);
    canvas.draw_box("BCNST", "BCNSTV");
    canvas.draw_labels("Subintegration", "Frequency (MHz)",
                       title.empty() ? "Waterfall (Flux)" : title);
}

// ----- Stack: single-pulse profiles offset vertically --------------------
void draw_stack_panel(detail::PgplotCanvas& canvas, const Archive& view,
                      float vx1, float vx2, float vy1, float vy2,
                      std::string_view title) {
    Archive flat = view;
    ops::pscrunch(flat, false);
    ops::fscrunch(flat, {0, false, false});

    const std::size_t nsub = flat.nsub();
    const std::size_t nbin = flat.nbin();
    if (nsub == 0 || nbin == 0) return;

    // Determine the max profile amplitude for scaling the vertical offset.
    double max_amp = 1e-30;
    for (std::size_t is = 0; is < nsub; ++is) {
        if (flat.weight(is, 0) <= 0.0f) continue;
        const float* p = flat.profile_ptr(is, 0, 0);
        for (std::size_t b = 0; b < nbin; ++b)
            max_amp = std::max(max_amp, static_cast<double>(p[b]));
    }
    const double offset_scale = max_amp * 1.5; // vertical separation

    canvas.set_viewport(vx1, vx2, vy1, vy2);
    canvas.set_window(0.0f, 1.0f, 0.0f,
                      static_cast<float>(nsub * offset_scale));
    canvas.draw_box("BCNST", "BCNST");

    for (std::size_t is = 0; is < nsub; ++is) {
        if (flat.weight(is, 0) <= 0.0f) continue;
        const float* p = flat.profile_ptr(is, 0, 0);
        const float y0 = static_cast<float>(is * offset_scale);
        // Draw the profile as a line offset by the subint index.
        for (std::size_t b = 1; b < nbin; ++b) {
            const float x0 = static_cast<float>(b - 1) / nbin;
            const float x1 = static_cast<float>(b) / nbin;
            const float arr[] = {x0, x1};
            const float y[]   = {y0 + p[b-1], y0 + p[b]};
            canvas.draw_line(arr, y, 2, 1, 1, 1);
        }
    }
    canvas.draw_labels("Pulse Phase", "Sub-integration",
                       title.empty() ? "Single-Pulse Stack" : title);
}

} // namespace

std::optional<PlotKind> parse_plot_kind(std::string_view name) noexcept {
    const std::string k = to_lower_copy(name);
    if (k == "summary" || k == "overview")              return PlotKind::Summary;
    if (k == "profile" || k == "prof" || k == "d")      return PlotKind::Profile;
    if (k == "pol" || k == "polarization" || k == "s")  return PlotKind::Polarization;
    if (k == "freq" || k == "freqphase" || k == "g")    return PlotKind::FreqPhase;
    if (k == "time" || k == "timephase" || k == "y")    return PlotKind::TimePhase;
    if (k == "dynspec" || k == "dynamic" || k == "rfi") return PlotKind::DynamicSpectrum;
    if (k == "spectrum" || k == "flux" || k == "spec")  return PlotKind::Spectrum;
    if (k == "binslope" || k == "slope")                return PlotKind::BinSlope;
    if (k == "waterfall" || k == "wf")                  return PlotKind::Waterfall;
    if (k == "stack" || k == "pulses")                 return PlotKind::Stack;
    return std::nullopt;
}

std::optional<Colormap> parse_colormap(std::string_view name) noexcept {
    const std::string c = to_lower_copy(name);
    if (c == "viridis")                 return Colormap::Viridis;
    if (c == "inferno")                 return Colormap::Inferno;
    if (c == "gray" || c == "grey" || c == "grayscale") return Colormap::Grayscale;
    if (c == "heat")                    return Colormap::Heat;
    return std::nullopt;
}

std::string resolve_device(const PlotOptions& opt) {
    if (!opt.device.empty()) {
        return opt.device;
    }
    if (!opt.output_path.empty()) {
        const std::string ext =
            to_lower_copy(std::filesystem::path(opt.output_path).extension().string());
        if (ext == ".pdf")                  return opt.output_path + "/PDF";
        if (ext == ".png")                  return opt.output_path + "/PNG";
        if (ext == ".ps" || ext == ".eps")  return opt.output_path + "/CPS";
        if (ext == ".tex")                  return opt.output_path + "/LATEX";
        if (ext == ".ppm")                  return opt.output_path + "/PPM";
        if (ext == ".gif")                  return opt.output_path + "/GIF";
        PHASAR_THROW(UnsupportedFormat, "Unsupported plot output extension '{}", ext +
                        "' (supported: .pdf, .png, .ps, .eps, .tex, .ppm, .gif, or pass --device)");
    }
    return "/SDL";
}

void render_archive(const Archive& arch, const PlotOptions& opt) {
    arch.validate();
    if (!arch.has_data() || arch.empty()) {
        PHASAR_THROW(InvalidState, "Cannot plot empty or header-only Archive");
    }

    log::detail::ScopedTimer timer("plot", "render_archive");
    timer.dismiss();

    // Prepare temporary display view without mutating caller's Archive
    Archive view = arch;
    if (opt.dedisperse && !view.state.dedispersed && view.state.dm != 0.0) {
        ops::DedisperseOptions dopt;
        dopt.record_history = false;
        ops::dedisperse(view, dopt);
    }
    if (opt.remove_baseline && !view.state.baseline_removed) {
        ops::BaselineOptions bopt;
        bopt.record_history = false;
        ops::remove_baseline(view, bopt);
    }

    const std::string device = resolve_device(opt);
    const std::string banner = opt.title.empty() ? default_banner(view) : opt.title;

    detail::PgplotCanvas canvas(device, opt.width_inches, opt.aspect, opt.dark_theme);
    // Tiny metadata line at the very top of the canvas so it never
    // overlaps with the plot panels.
    if (!banner.empty()) {
        canvas.draw_title_banner(banner);
    }
    switch (opt.kind) {
        case PlotKind::Profile:
            draw_profile_panel(canvas, view, 0.12f, 0.95f, 0.12f, 0.88f, "");
            break;
        case PlotKind::Polarization:
            draw_polarization_plot(canvas, view, "");
            break;
        case PlotKind::FreqPhase:
            draw_freq_phase_panel(canvas, view, opt.colormap, 0.12f, 0.95f, 0.12f, 0.88f, "");
            break;
        case PlotKind::TimePhase:
            draw_time_phase_panel(canvas, view, opt.colormap, 0.12f, 0.95f, 0.12f, 0.88f, "");
            break;
        case PlotKind::DynamicSpectrum:
            draw_dynspec_panel(canvas, view, opt.colormap, 0.12f, 0.95f, 0.12f, 0.88f, "");
            break;
        case PlotKind::Summary:
            draw_profile_panel(canvas, view, 0.12f, 0.46f, 0.58f, 0.88f, "Integrated Profile");
            draw_freq_phase_panel(canvas, view, opt.colormap, 0.60f, 0.96f, 0.58f, 0.88f,
                                  "Freq vs Phase");
            draw_time_phase_panel(canvas, view, opt.colormap, 0.12f, 0.46f, 0.09f, 0.39f,
                                  "Time vs Phase");
            draw_dynspec_panel(canvas, view, opt.colormap, 0.60f, 0.96f, 0.09f, 0.39f,
                               "Dynamic Spectrum (RMS)");
            break;
        case PlotKind::Spectrum:
            draw_spectrum_panel(canvas, view, 0.12f, 0.95f, 0.12f, 0.88f,
                                "Total Flux Spectrum");
            break;
        case PlotKind::BinSlope:
            draw_binslope_panel(canvas, view, 0.12f, 0.95f, 0.12f, 0.88f,
                                "Spectral Slope vs Phase");
            break;
        case PlotKind::Waterfall:
            draw_waterfall_panel(canvas, view, opt.colormap, 0.12f, 0.95f,
                                 0.12f, 0.88f, "Waterfall (Flux)");
            break;
        case PlotKind::Stack:
            draw_stack_panel(canvas, view, 0.12f, 0.95f, 0.12f, 0.88f,
                             "Single-Pulse Stack");
            break;
    }

    PHASAR_LOG_INFO("plot", "Rendered plot to '{}' ({:.1f} ms)", device, timer.elapsed_ms());
}

} // namespace phasar::plot
