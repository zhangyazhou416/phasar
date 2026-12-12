// psrpazi — a pazi-compatible interactive zapper built on Phasar + C11 PGPLOT.
//
// Mirrors the classic PSRCHIVE pazi workflow in a single keyboard/cursor
// driven PGPLOT window:
//
//   modes:      f = phase vs frequency (one subint), t = phase vs time
//               (one channel), b = binzap (single-subint total profile)
//   cursor:     left click  = start a selection
//               right click = zap single item, or the range from the
//                             pending left click
//   keys:       n / p = next / previous subint (f) or channel (t)
//               u     = undo,  s = save,  q = quit,  h = help
//
// Zapping semantics follow pazi's source:
//   - frequency mode: zero the weight of the selected channels for ALL
//     subintegrations (pazi freq_zap_chan)
//   - time mode:      zero the weight of the selected subints for ALL
//     channels (pazi time_zap_subint)
//   - binzap mode:    replace the selected phase bins with each profile's
//     own off-pulse baseline mean (pazi zap_bins)

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include <CLI/CLI.hpp>
#include <cpgplot.h>

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"
#include "phasar/core/log.hpp"
#include "phasar/io/codec.hpp"
#include "phasar/ops/baseline.hpp"

#ifndef PHASAR_VERSION_STRING
#define PHASAR_VERSION_STRING "0.1.0"
#endif

namespace {

using namespace phasar;

constexpr double kBaselineDutyCycle = 0.15;

enum class Mode { Freq, Time, BinZap };

/// One undoable modification. Weight changes are tiny; bin edits copy the
/// affected bin values so the undo restores them exactly.
struct UndoGroup {
    std::string label;
    struct WeightChange {
        std::size_t isub = 0;
        std::size_t ichan = 0;
        float       old_weight = 0.0f;
    };
    struct BinChange {
        std::size_t         isub = 0;
        std::size_t         ichan = 0;
        std::size_t         pol = 0;
        std::size_t         bin0 = 0;
        std::size_t         bin1 = 0;
        std::vector<float>  old_values;
    };
    std::vector<WeightChange> weight_changes;
    std::vector<BinChange>    bin_changes;
};

/// Total intensity sample of one profile bin (AA+BB for Coherence/PPQQ).
inline float total_intensity_at(const Archive& arch, std::size_t isub,
                                std::size_t ichan, std::size_t ibin) {
    const float* p0 = arch.profile_ptr(isub, 0, ichan);
    if (arch.npol() >= 2 &&
        (arch.state.pol_state == PolState::Coherence ||
         arch.state.pol_state == PolState::PPQQ)) {
        return p0[ibin] + arch.profile_ptr(isub, 1, ichan)[ibin];
    }
    return p0[ibin];
}

/// PSRCHIVE pgplot::ColourMap::Heat — pazi's default image palette.
void install_heat_colormap() {
    static constexpr float l[] = {0.0f, 0.2f, 0.4f, 0.6f, 1.0f};
    static constexpr float r[] = {0.0f, 0.5f, 1.0f, 1.0f, 1.0f};
    static constexpr float g[] = {0.0f, 0.0f, 0.5f, 1.0f, 1.0f};
    static constexpr float b[] = {0.0f, 0.0f, 0.0f, 0.3f, 1.0f};
    cpgctab(l, r, g, b, 5, 1.0f, 0.5f);
}

/// Interactive application state around one archive.
class PaziApp {
public:
    PaziApp(Archive archive, std::string output_path)
        : archive_(std::move(archive)), output_path_(std::move(output_path)) {}

    void run();

private:
    // ---- drawing -----------------------------------------------------
    void draw();
    void draw_freq_image();
    void draw_time_image();
    void draw_binzap_profile();
    void draw_total_profile();
    void draw_status(float y_top);
    /// Restore the main panel's viewport/window after drawing the status
    /// text, so cpgcurs returns coordinates in image space.
    void select_main_panel();

    // ---- input -------------------------------------------------------
    void handle_key(char key);
    void handle_cursor(float x, float y, char button);

    // ---- zapping -----------------------------------------------------
    void zap_channels(unsigned first, unsigned last);
    void zap_subints(unsigned first, unsigned last);
    void zap_bins(unsigned subint, unsigned first_bin, unsigned last_bin);
    void undo_last();
    void save();

    void  clear_pending() { pending_valid_ = false; }
    std::size_t nchan() const { return archive_.nchan(); }
    std::size_t nsub() const { return archive_.nsub(); }
    std::size_t nbin() const { return archive_.nbin(); }

    Archive     archive_;
    std::string output_path_;
    Mode        mode_ = Mode::Freq;

    /// Per-mode view index: subint shown in freq mode, channel in time mode,
    /// subint in binzap mode.
    std::size_t view_index_ = 0;

    /// Cursor selection: left click records a value, right click zaps the
    /// range [pending..current].
    bool        pending_valid_ = false;
    std::size_t pending_value_ = 0;

    std::vector<UndoGroup> undo_stack_;
};

// ---------------------------------------------------------------------------
// Drawing
// ---------------------------------------------------------------------------

void PaziApp::draw() {
    install_heat_colormap();
    // Erase the whole page: cpgeras only clears the CURRENT viewport, which
    // would otherwise be the main panel left selected by the previous frame.
    cpgsvp(0.0f, 1.0f, 0.0f, 1.0f);
    cpgswin(0.0f, 1.0f, 0.0f, 1.0f);
    cpgeras();

    switch (mode_) {
        case Mode::Freq:   draw_freq_image();      break;
        case Mode::Time:   draw_time_image();      break;
        case Mode::BinZap: draw_binzap_profile();  break;
    }
    draw_total_profile();
    select_main_panel();
    cpgupdt();
}

void PaziApp::draw_freq_image() {
    // One subint, channels x phase. Zapped channels draw as flat rows of
    // zero (pazi's get_weighted_amps convention).
    const std::size_t nch = nchan();
    const std::size_t nb  = nbin();
    std::vector<float> image(nch * nb, 0.0f);
    float vmin = 0.0f, vmax = 1.0f;
    bool  have_range = false;

    for (std::size_t ic = 0; ic < nch; ++ic) {
        float* row = &image[ic * nb];
        if (archive_.weight(view_index_, ic) > 0.0f) {
            for (std::size_t ib = 0; ib < nb; ++ib) {
                row[ib] = total_intensity_at(archive_, view_index_, ic, ib);
            }
            const auto base = ops::find_baseline(row, nb, kBaselineDutyCycle);
            for (std::size_t ib = 0; ib < nb; ++ib) {
                row[ib] -= static_cast<float>(base.mean);
            }
        }
        for (std::size_t ib = 0; ib < nb; ++ib) {
            if (!have_range) {
                vmin = vmax = row[ib];
                have_range = true;
            } else {
                vmin = std::min(vmin, row[ib]);
                vmax = std::max(vmax, row[ib]);
            }
        }
    }
    if (vmax <= vmin) vmax = vmin + 1.0f;

    cpgsvp(0.13, 0.95, 0.28, 0.90);
    cpgswin(0.0f, 1.0f, -0.5f, static_cast<float>(nch) - 0.5f);
    const float xres = 1.0f / static_cast<float>(nb);
    const float tr[6] = { -0.5f * xres, xres, 0.0f,
                          -0.5f,        0.0f, 1.0f };
    cpgsci(1);
    cpgslw(2);
    cpgbox("BCNST", 0.0f, 0, "BCNSTV", 0.0f, 0);
    cpgimag(image.data(), static_cast<int>(nb), static_cast<int>(nch),
            1, static_cast<int>(nb), 1, static_cast<int>(nch), vmin, vmax, tr);
    cpgsci(1);
    cpgbox("BCNST", 0.0f, 0, "BCNSTV", 0.0f, 0);
    cpglab("Pulse Phase", "Channel", "");
    cpgsvp(0.13f, 0.95f, 0.28f, 0.90f);
    cpgswin(0.0f, 1.0f, -0.5f, static_cast<float>(nch) - 0.5f);
    draw_status(static_cast<float>(nch) - 4.0f);
}

void PaziApp::draw_time_image() {
    // One channel, subints x phase.
    const std::size_t ns = nsub();
    const std::size_t nb = nbin();
    std::vector<float> image(ns * nb, 0.0f);
    float vmin = 0.0f, vmax = 1.0f;
    bool  have_range = false;

    for (std::size_t is = 0; is < ns; ++is) {
        float* row = &image[is * nb];
        if (archive_.weight(is, view_index_) > 0.0f) {
            for (std::size_t ib = 0; ib < nb; ++ib) {
                row[ib] = total_intensity_at(archive_, is, view_index_, ib);
            }
            const auto base = ops::find_baseline(row, nb, kBaselineDutyCycle);
            for (std::size_t ib = 0; ib < nb; ++ib) {
                row[ib] -= static_cast<float>(base.mean);
            }
        }
        for (std::size_t ib = 0; ib < nb; ++ib) {
            if (!have_range) {
                vmin = vmax = row[ib];
                have_range = true;
            } else {
                vmin = std::min(vmin, row[ib]);
                vmax = std::max(vmax, row[ib]);
            }
        }
    }
    if (vmax <= vmin) vmax = vmin + 1.0f;

    cpgsvp(0.13, 0.95, 0.28, 0.90);
    cpgswin(0.0f, 1.0f, -0.5f, static_cast<float>(ns) - 0.5f);
    const float xres = 1.0f / static_cast<float>(nb);
    const float tr[6] = { -0.5f * xres, xres, 0.0f,
                          -0.5f,        0.0f, 1.0f };
    cpgsci(1);
    cpgslw(2);
    cpgbox("BCNST", 0.0f, 0, "BCNSTV", 0.0f, 0);
    cpgimag(image.data(), static_cast<int>(nb), static_cast<int>(ns),
            1, static_cast<int>(nb), 1, static_cast<int>(ns), vmin, vmax, tr);
    cpgsci(1);
    cpgbox("BCNST", 0.0f, 0, "BCNSTV", 0.0f, 0);
    cpglab("Pulse Phase", "Subint", "");
    cpgsvp(0.13f, 0.95f, 0.28f, 0.90f);
    cpgswin(0.0f, 1.0f, -0.5f, static_cast<float>(ns) - 0.5f);
    draw_status(static_cast<float>(ns) - 4.0f);
}

void PaziApp::draw_binzap_profile() {
    // Weighted-mean profile over channels of the displayed subint,
    // baseline-subtracted (pazi's fscrunched subint view).
    const std::size_t ns = nsub();
    const std::size_t nb = nbin();
    std::vector<float> profile(nb, 0.0f);
    double weight_sum = 0.0;
    for (std::size_t ic = 0; ic < nchan(); ++ic) {
        const float w = archive_.weight(view_index_, ic);
        if (w <= 0.0f) continue;
        for (std::size_t ib = 0; ib < nb; ++ib) {
            profile[ib] += w * total_intensity_at(archive_, view_index_, ic, ib);
        }
        weight_sum += static_cast<double>(w);
    }
    if (weight_sum > 0.0) {
        for (auto& v : profile) v = static_cast<float>(v / weight_sum);
    }
    const auto base = ops::find_baseline(profile.data(), nb, kBaselineDutyCycle);
    for (auto& v : profile) v -= static_cast<float>(base.mean);

    float vmin = profile[0], vmax = profile[0];
    for (float v : profile) {
        vmin = std::min(vmin, v);
        vmax = std::max(vmax, v);
    }
    const float pad = 0.05f * std::max(1e-6f, vmax - vmin);

    std::vector<float> phase(nb);
    for (std::size_t ib = 0; ib < nb; ++ib) {
        phase[ib] = static_cast<float>(ib) / static_cast<float>(nb);
    }

    cpgsvp(0.13, 0.95, 0.28, 0.90);
    cpgswin(0.0f, 1.0f, vmin - pad, vmax + pad);
    cpgsci(1);
    cpgslw(2);
    cpgbox("BCNST", 0.0f, 0, "BCNST", 0.0f, 0);
    cpgline(static_cast<int>(nb), phase.data(), profile.data());

    // Highlight the pending bin selection.
    if (pending_valid_) {
        const float x0 = static_cast<float>(pending_value_) / static_cast<float>(nb);
        cpgsci(2);
        cpgsls(2);
        cpgmove(x0, vmin - pad);
        cpgdraw(x0, vmax + pad);
        cpgsci(1);
        cpgsls(1);
    }
    cpglab("Pulse Phase", "Flux", "");
    draw_status(vmin - pad + 0.92f * (vmax - vmin + 2.0f * pad));
    (void)ns;
}

void PaziApp::draw_total_profile() {
    // Integrated profile strip below the main panel (pazi's total plot).
    const std::size_t nb = nbin();
    std::vector<float> profile(nb, 0.0f);
    double weight_sum = 0.0;
    for (std::size_t is = 0; is < nsub(); ++is) {
        for (std::size_t ic = 0; ic < nchan(); ++ic) {
            const float w = archive_.weight(is, ic);
            if (w <= 0.0f) continue;
            for (std::size_t ib = 0; ib < nb; ++ib) {
                profile[ib] += w * total_intensity_at(archive_, is, ic, ib);
            }
            weight_sum += static_cast<double>(w);
        }
    }
    if (weight_sum > 0.0) {
        for (auto& v : profile) v = static_cast<float>(v / weight_sum);
    }
    const auto base = ops::find_baseline(profile.data(), nb, kBaselineDutyCycle);
    for (auto& v : profile) v -= static_cast<float>(base.mean);

    float vmin = profile[0], vmax = profile[0];
    for (float v : profile) {
        vmin = std::min(vmin, v);
        vmax = std::max(vmax, v);
    }
    const float pad = 0.05f * std::max(1e-6f, vmax - vmin);
    std::vector<float> phase(nb);
    for (std::size_t ib = 0; ib < nb; ++ib) {
        phase[ib] = static_cast<float>(ib) / static_cast<float>(nb);
    }

    cpgsvp(0.13, 0.95, 0.08, 0.22);
    cpgswin(0.0f, 1.0f, vmin - pad, vmax + pad);
    cpgsci(1);
    cpgslw(2);
    cpgbox("BCNST", 0.0f, 0, "BCNST", 0.0f, 0);
    cpgline(static_cast<int>(nb), phase.data(), profile.data());
    cpglab("Pulse Phase", "Total", "");
}

void PaziApp::select_main_panel() {
    // cpgcurs returns coordinates in the CURRENT world coordinate system;
    // re-select the main panel so clicks map directly to (phase, index).
    cpgsvp(0.13f, 0.95f, 0.28f, 0.90f);
    switch (mode_) {
        case Mode::Freq:
            cpgswin(0.0f, 1.0f, -0.5f, static_cast<float>(nchan()) - 0.5f);
            break;
        case Mode::Time:
            cpgswin(0.0f, 1.0f, -0.5f, static_cast<float>(nsub()) - 0.5f);
            break;
        case Mode::BinZap:
            cpgswin(0.0f, 1.0f, 0.0f, 1.0f);
            break;
    }
}

void PaziApp::draw_status(float y_top) {
    // Draw the status text INSIDE the main panel (world coordinates) so it
    // is re-rendered together with the panel; drawing at the page top is
    // lost when the driver restores its retained frame after a cursor read.
    char text[256];
    if (mode_ == Mode::Freq) {
        std::snprintf(text, sizeof(text),
                      "mode=freq subint %zu/%zu | f/t/b mode, n/p step, "
                      "LMB start, RMB zap, u undo, s save, q quit",
                      view_index_, nsub() - 1);
    } else if (mode_ == Mode::Time) {
        std::snprintf(text, sizeof(text),
                      "mode=time channel %zu/%zu | f/t/b mode, n/p step, "
                      "LMB start, RMB zap, u undo, s save, q quit",
                      view_index_, nchan() - 1);
    } else {
        std::snprintf(text, sizeof(text),
                      "mode=binzap subint %zu/%zu | f/t/b mode, n/p step, "
                      "LMB start, RMB zap phase, u undo, s save, q quit",
                      view_index_, nsub() - 1);
    }
    cpgsci(1);
    cpgsch(0.65f);
    cpgtext(0.01f, y_top, text);
    cpgsch(1.0f);
}

// ---------------------------------------------------------------------------
// Input handling
// ---------------------------------------------------------------------------

void PaziApp::handle_key(char key) {
    switch (key) {
        case 'f':
        case 'F':
            mode_ = Mode::Freq;
            view_index_ = std::min(view_index_, nsub() - 1);
            clear_pending();
            break;
        case 't':
        case 'T':
            mode_ = Mode::Time;
            view_index_ = std::min(view_index_, nchan() - 1);
            clear_pending();
            break;
        case 'b':
        case 'B':
            mode_ = Mode::BinZap;
            view_index_ = std::min(view_index_, nsub() - 1);
            clear_pending();
            break;
        case 'n':
        case 'N': {
            const std::size_t limit =
                (mode_ == Mode::Time) ? nchan() : nsub();
            if (limit > 0) view_index_ = (view_index_ + 1) % limit;
            clear_pending();
            break;
        }
        case 'p':
        case 'P': {
            const std::size_t limit =
                (mode_ == Mode::Time) ? nchan() : nsub();
            if (limit > 0) view_index_ = (view_index_ + limit - 1) % limit;
            clear_pending();
            break;
        }
        case 'u':
        case 'U':
            undo_last();
            break;
        case 's':
        case 'S':
            save();
            break;
        case 'q':
        case 'Q':
            std::exit(0);
            break;
        default:
            break;
    }
}

void PaziApp::handle_cursor(float x, float y, char button) {
    // PGPLOT button codes: 'A' = left button, 'D' = middle button (and the
    // X11 right button), 'X' = other button (the SDL right button). Treat
    // both 'D' and 'X' as the zap action; typed keys arrive through the
    // same call.
    const bool is_left  = (button == 'A');
    const bool is_right = (button == 'D' || button == 'X');
    if (!is_left && !is_right) {
        handle_key(button);
        return;
    }
    PHASAR_LOG_DEBUG("gui", "psrpazi cursor x={:.4f} y={:.2f} btn='{}' ({})",
                     x, y, button, is_left ? "anchor" : "zap");

    switch (mode_) {
        case Mode::Freq: {
            const int chan = std::clamp(static_cast<int>(y + 0.5f), 0,
                                        static_cast<int>(nchan()) - 1);
            if (is_left) {
                pending_valid_ = true;
                pending_value_ = static_cast<std::size_t>(chan);
            } else {
                const std::size_t first = pending_valid_
                    ? std::min(pending_value_, static_cast<std::size_t>(chan))
                    : static_cast<std::size_t>(chan);
                const std::size_t last = pending_valid_
                    ? std::max(pending_value_, static_cast<std::size_t>(chan))
                    : static_cast<std::size_t>(chan);
                zap_channels(static_cast<unsigned>(first), static_cast<unsigned>(last));
                clear_pending();
            }
            break;
        }
        case Mode::Time: {
            const int sub = std::clamp(static_cast<int>(y + 0.5f), 0,
                                       static_cast<int>(nsub()) - 1);
            if (is_left) {
                pending_valid_ = true;
                pending_value_ = static_cast<std::size_t>(sub);
            } else {
                const std::size_t first = pending_valid_
                    ? std::min(pending_value_, static_cast<std::size_t>(sub))
                    : static_cast<std::size_t>(sub);
                const std::size_t last = pending_valid_
                    ? std::max(pending_value_, static_cast<std::size_t>(sub))
                    : static_cast<std::size_t>(sub);
                zap_subints(static_cast<unsigned>(first), static_cast<unsigned>(last));
                clear_pending();
            }
            break;
        }
        case Mode::BinZap: {
            const int bin = std::clamp(static_cast<int>(x * static_cast<float>(nbin())),
                                       0, static_cast<int>(nbin()) - 1);
            if (is_left) {
                pending_valid_ = true;
                pending_value_ = static_cast<std::size_t>(bin);
            } else {
                const std::size_t first = pending_valid_
                    ? std::min(pending_value_, static_cast<std::size_t>(bin))
                    : static_cast<std::size_t>(bin);
                const std::size_t last = pending_valid_
                    ? std::max(pending_value_, static_cast<std::size_t>(bin))
                    : static_cast<std::size_t>(bin);
                zap_bins(static_cast<unsigned>(view_index_),
                         static_cast<unsigned>(first),
                         static_cast<unsigned>(last));
                clear_pending();
            }
            break;
        }
    }
}

// ---------------------------------------------------------------------------
// Zapping (pazi semantics)
// ---------------------------------------------------------------------------

void PaziApp::zap_channels(unsigned first, unsigned last) {
    UndoGroup group;
    group.label = "zap channels " + std::to_string(first) + "-" +
                  std::to_string(last);
    for (unsigned ic = first; ic <= last && ic < nchan(); ++ic) {
        for (std::size_t is = 0; is < nsub(); ++is) {
            const float old_weight = archive_.weight(is, ic);
            if (old_weight > 0.0f) {
                group.weight_changes.push_back({is, ic, old_weight});
                archive_.weight(is, ic) = 0.0f;
            }
        }
    }
    archive_.record_history("psrpazi", "{\"op\":\"zap_channels\",\"first\":" +
                                           std::to_string(first) + ",\"last\":" +
                                           std::to_string(last) + "}");
    PHASAR_LOG_INFO("gui", "psrpazi: zapped channels {}..{} ({} weight changes)",
                    first, last, group.weight_changes.size());
    undo_stack_.push_back(std::move(group));
    if (undo_stack_.size() > 64) undo_stack_.erase(undo_stack_.begin());
}

void PaziApp::zap_subints(unsigned first, unsigned last) {
    UndoGroup group;
    group.label = "zap subints " + std::to_string(first) + "-" +
                  std::to_string(last);
    for (unsigned is = first; is <= last && is < nsub(); ++is) {
        for (std::size_t ic = 0; ic < nchan(); ++ic) {
            const float old_weight = archive_.weight(is, ic);
            if (old_weight > 0.0f) {
                group.weight_changes.push_back({is, ic, old_weight});
                archive_.weight(is, ic) = 0.0f;
            }
        }
    }
    archive_.record_history("psrpazi", "{\"op\":\"zap_subints\",\"first\":" +
                                           std::to_string(first) + ",\"last\":" +
                                           std::to_string(last) + "}");
    PHASAR_LOG_INFO("gui", "psrpazi: zapped subints {}..{} ({} weight changes)",
                    first, last, group.weight_changes.size());
    undo_stack_.push_back(std::move(group));
    if (undo_stack_.size() > 64) undo_stack_.erase(undo_stack_.begin());
}

void PaziApp::zap_bins(unsigned subint, unsigned first_bin, unsigned last_bin) {
    // pazi zap_bins: replace the phase range with each profile's off-pulse
    // baseline mean (not zero) across all polarizations and channels.
    UndoGroup group;
    group.label = "zap bins " + std::to_string(first_bin) + "-" +
                  std::to_string(last_bin);
    const std::size_t bin_lo = std::min<std::size_t>(first_bin, last_bin);
    const std::size_t bin_hi = std::min<std::size_t>(
        std::max<std::size_t>(first_bin, last_bin), nbin() - 1);

    for (std::size_t ic = 0; ic < nchan(); ++ic) {
        if (archive_.weight(subint, ic) <= 0.0f) continue;
        for (std::size_t ip = 0; ip < archive_.npol(); ++ip) {
            float* prof = archive_.profile_ptr(subint, ip, ic);
            const auto  base = ops::find_baseline(prof, nbin(), kBaselineDutyCycle);
            const float fill = static_cast<float>(base.mean);
            UndoGroup::BinChange change{subint, ic, ip, bin_lo, bin_hi, {}};
            change.old_values.resize(bin_hi - bin_lo + 1);
            for (std::size_t ib = bin_lo; ib <= bin_hi; ++ib) {
                change.old_values[ib - bin_lo] = prof[ib];
                prof[ib] = fill;
            }
            group.bin_changes.push_back(std::move(change));
        }
    }
    archive_.record_history("psrpazi", "{\"op\":\"zap_bins\",\"subint\":" +
                                           std::to_string(subint) + ",\"first_bin\":" +
                                           std::to_string(bin_lo) + ",\"last_bin\":" +
                                           std::to_string(bin_hi) + "}");
    PHASAR_LOG_INFO("gui", "psrpazi: zapped bins {}..{} of subint {} ({} profiles)",
                    bin_lo, bin_hi, subint, group.bin_changes.size());
    undo_stack_.push_back(std::move(group));
    if (undo_stack_.size() > 64) undo_stack_.erase(undo_stack_.begin());
}

void PaziApp::undo_last() {
    if (undo_stack_.empty()) {
        std::fprintf(stderr, "psrpazi: nothing to undo\n");
        return;
    }
    const UndoGroup& group = undo_stack_.back();
    for (const auto& change : group.bin_changes) {
        float* prof = archive_.profile_ptr(change.isub, change.pol, change.ichan);
        for (std::size_t ib = 0; ib < change.old_values.size(); ++ib) {
            prof[change.bin0 + ib] = change.old_values[ib];
        }
    }
    for (const auto& change : group.weight_changes) {
        archive_.weight(change.isub, change.ichan) = change.old_weight;
    }
    PHASAR_LOG_INFO("gui", "psrpazi: undid '{}'", group.label);
    undo_stack_.pop_back();
}

void PaziApp::save() {
    io::WriteOptions options;
    options.overwrite = true;
    io::save_archive(archive_, output_path_, options);
    PHASAR_LOG_INFO("gui", "psrpazi: saved {}", output_path_);
}

// ---------------------------------------------------------------------------
// Main loop
// ---------------------------------------------------------------------------

void PaziApp::run() {
    while (true) {
        draw();
        char  key = 0;
        float x = 0.0f;
        float y = 0.0f;
        cpgcurs(&x, &y, &key);
        handle_cursor(x, y, key);
    }
}

void apply_logging(bool quiet, int verbosity, const std::string& level_spec) {
    phasar::log::Config config;
    if (quiet) {
        config.default_level = phasar::log::Level::Error;
    } else if (verbosity >= 2) {
        config.default_level = phasar::log::Level::Trace;
    } else if (verbosity == 1) {
        config.default_level = phasar::log::Level::Debug;
    } else {
        config.default_level = phasar::log::Level::Info;
    }
    phasar::log::init(config);
    if (!level_spec.empty()) {
        phasar::log::configure_levels(level_spec);
    }
}

} // namespace

int main(int argc, char** argv) {
    CLI::App app{"psrpazi — pazi-compatible interactive zapper (C11 PGPLOT)", "psrpazi"};
    app.set_version_flag("-V,--version",
                         std::string("psrpazi (phasar ") + PHASAR_VERSION_STRING + ")");

    bool        quiet = false;
    int         verbosity = 0;
    std::string log_level;
    std::string device = "/xwindow";
    std::string output;

    app.add_flag("-q,--quiet", quiet, "Only print errors to stderr");
    app.add_flag("-v,--verbose", verbosity, "Increase verbosity");
    app.add_option("--log-level", log_level, "Log level spec");
    app.add_option("-D,--device", device,
                   "PGPLOT device (default /xwindow; use /sdl for SDL2)");
    app.add_option("-o,--output", output,
                   "Output archive path (default <input>.pazi)");

    std::string file;
    app.add_option("file", file, "Input archive")->required();

    try {
        app.parse(argc, argv);
        apply_logging(quiet, verbosity, log_level);

        const auto registry = io::CodecRegistry::create_default();
        Archive    archive = registry.load(file);
        archive.validate();
        if (output.empty()) {
            output = file + ".pazi";
        }

        const int device_id = cpgopen(device.c_str());
        if (device_id <= 0) {
            PHASAR_THROW(IoError, "cannot open PGPLOT device '{}'", device);
        }
        cpgask(0);
        cpgpap(9.0f, 0.75f);
        cpgscf(1);
        cpgsch(1.0f);

        PaziApp application(std::move(archive), output);
        application.run();

        cpgclos();
        phasar::log::flush();
        return 0;
    } catch (const CLI::ParseError& e) {
        return app.exit(e);
    } catch (const Error& e) {
        PHASAR_LOG_ERROR("cli", "[{}] {}", to_string(e.code()), e.what());
        phasar::log::flush();
        return 1;
    } catch (const std::exception& e) {
        PHASAR_LOG_ERROR("cli", "Unexpected error: {}", e.what());
        phasar::log::flush();
        return 2;
    }
}
