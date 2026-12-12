// psrpazi — a pazi-compatible interactive zapper.
//
// Replicates the classic PSRCHIVE pazi workflow in a single PGPLOT window.
// All PGPLOT calls go through the thin phasar::plot::Pg wrapper, so this file
// contains only application logic.
//
//   modes:  f = phase vs frequency (one subint), t = phase vs time (one
//           channel), b = binzap (channel-scrunched single-subint profile)
//   mouse:  right click                  = zap the item under the cursor
//           left click, then right click = zap the range in between
//   keys:   n / N = next / previous subint (f, b) or channel (t)
//           d = toggle dedispersion, u = undo, s = save, p = print paz
//           command, h = help, q = quit
//
// Zapping semantics follow pazi.C:
//   - channel zap clears the weight for ALL subintegrations;
//   - subint zap clears the weight for ALL channels;
//   - bin zap replaces the phase range with each profile's off-pulse
//     baseline mean (not zero), using the baseline window measured on the
//     channel-scrunched profile (pazi's zap_bins).

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"
#include "phasar/core/log.hpp"
#include "phasar/io/codec.hpp"
#include "phasar/ops/baseline.hpp"
#include "phasar/ops/dispersion.hpp"
#include "phasar/plot/pg.hpp"

#include <CLI/CLI.hpp>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#ifndef PHASAR_VERSION_STRING
#define PHASAR_VERSION_STRING "0.1.0"
#endif

namespace {

using namespace phasar;

constexpr double kBaselineDutyCycle = 0.15;

// Main panel (page fractions) and the strip below it for the total profile.
constexpr float kMainVpX0 = 0.13f, kMainVpX1 = 0.95f;
constexpr float kMainVpY0 = 0.28f, kMainVpY1 = 0.90f;
constexpr float kTotalVpY0 = 0.08f, kTotalVpY1 = 0.22f;

enum class Mode { Freq, Time, BinZap };

/// One undoable operation: exact old weights and old bin values, plus the
/// zap-list entries the operation added (removed again by undo, as in pazi).
struct UndoGroup {
    std::string label;
    struct WeightChange {
        std::size_t isub = 0;
        std::size_t ichan = 0;
        float old_weight = 0.0f;
    };
    struct BinChange {
        std::size_t isub = 0, ichan = 0, pol = 0, bin0 = 0;
        std::vector<float> old_values;
    };
    std::vector<WeightChange> weight_changes;
    std::vector<BinChange> bin_changes;
    std::vector<int> added_channels;
    std::vector<int> added_subints;
    std::vector<int> added_bins;
};

/// Total-intensity sample of one profile bin (AA+BB for Coherence/PPQQ).
inline float total_intensity_at(const Archive& arch, std::size_t isub, std::size_t ichan,
                                std::size_t ibin) {
    const float* p0 = arch.profile_ptr(isub, 0, ichan);
    if (arch.npol() >= 2 &&
        (arch.state.pol_state == PolState::Coherence || arch.state.pol_state == PolState::PPQQ)) {
        return p0[ibin] + arch.profile_ptr(isub, 1, ichan)[ibin];
    }
    return p0[ibin];
}

/// Remove value from list (pazi's remove_channel).
void remove_value(std::vector<int>& values, int value) {
    values.erase(std::remove(values.begin(), values.end(), value), values.end());
}

class PaziApp {
  public:
    PaziApp(Archive archive, std::string input_path, std::string output_path)
        : archive_(std::move(archive)), input_path_(std::move(input_path)),
          output_path_(std::move(output_path)), original_dm_(archive_.state.dm),
          dedispersed_applied_(archive_.state.dedispersed) {}

    /// Event loop; returns when the user quits.
    void run(plot::Pg& pg);

  private:
    // ---- drawing -----------------------------------------------------
    void draw();
    void draw_freq_image();
    void draw_time_image();
    void draw_binzap_profile();
    void draw_total_profile();
    void draw_status(float y_top);
    void select_main_panel();

    // ---- input -------------------------------------------------------
    void handle_key(char key);
    void handle_cursor(float x, float y, char button);
    void print_usage() const;
    void print_paz_command() const;

    // ---- operations --------------------------------------------------
    void zap_channels(unsigned first, unsigned last);
    void zap_subints(unsigned first, unsigned last);
    void zap_bins(unsigned subint, unsigned first_bin, unsigned last_bin);
    void undo_last();
    void save();
    void toggle_dedispersion();

    std::size_t nchan() const { return archive_.nchan(); }
    std::size_t nsub() const { return archive_.nsub(); }
    std::size_t nbin() const { return archive_.nbin(); }

    Archive archive_;
    std::string input_path_;
    std::string output_path_;
    plot::Pg* pg_ = nullptr;

    Mode mode_ = Mode::Freq;
    bool running_ = true;

    /// Per-mode view index: subint in freq/binzap mode, channel in time mode.
    std::size_t view_index_ = 0;

    /// Left-click anchor for multi zap (pazi: left click, then right click).
    bool pending_valid_ = false;
    std::size_t pending_value_ = 0;

    /// Dedispersion toggle (display state) and the archive's own DM.
    double original_dm_ = 0.0;
    bool dedispersed_applied_ = false;

    std::vector<UndoGroup> undo_stack_;

    /// Zap bookkeeping for the 'p' paz command (pazi's zap lists).
    std::vector<int> zap_channels_;
    std::vector<int> zap_subints_;
    std::vector<int> zap_bins_;
};

// ---------------------------------------------------------------------------
// Drawing
// ---------------------------------------------------------------------------

void PaziApp::draw() {
    plot::Pg& pg = *pg_;
    pg.heat_colormap();
    pg.erase();

    switch (mode_) {
    case Mode::Freq:
        draw_freq_image();
        break;
    case Mode::Time:
        draw_time_image();
        break;
    case Mode::BinZap:
        draw_binzap_profile();
        break;
    }
    draw_total_profile();
    select_main_panel(); // cursor coordinates are read in panel space
    pg.flush();
}

void PaziApp::draw_freq_image() {
    // One subint: channels x phase. Zapped channels draw as flat zero rows
    // (pazi's get_weighted_amps convention).
    const std::size_t nch = nchan();
    const std::size_t nb = nbin();
    std::vector<float> image(nch * nb, 0.0f);
    float vmin = 0.0f, vmax = 1.0f;
    bool have_range = false;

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
    if (vmax <= vmin)
        vmax = vmin + 1.0f;

    plot::Pg& pg = *pg_;
    pg.panel(kMainVpX0, kMainVpX1, kMainVpY0, kMainVpY1, 0.0, 1.0, -0.5,
             static_cast<double>(nch) - 0.5);
    pg.frame("BCNST", "BCNSTV");
    pg.image(image.data(), static_cast<int>(nb), static_cast<int>(nch), 0.0, 1.0, -0.5,
             static_cast<double>(nch) - 0.5, vmin, vmax);
    pg.frame("BCNST", "BCNSTV");
    pg.labels("Pulse Phase", "Channel");
    draw_status(static_cast<float>(nch) - 1.5f);
}

void PaziApp::draw_time_image() {
    // One channel: subints x phase.
    const std::size_t ns = nsub();
    const std::size_t nb = nbin();
    std::vector<float> image(ns * nb, 0.0f);
    float vmin = 0.0f, vmax = 1.0f;
    bool have_range = false;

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
    if (vmax <= vmin)
        vmax = vmin + 1.0f;

    plot::Pg& pg = *pg_;
    pg.panel(kMainVpX0, kMainVpX1, kMainVpY0, kMainVpY1, 0.0, 1.0, -0.5,
             static_cast<double>(ns) - 0.5);
    pg.frame("BCNST", "BCNSTV");
    pg.image(image.data(), static_cast<int>(nb), static_cast<int>(ns), 0.0, 1.0, -0.5,
             static_cast<double>(ns) - 0.5, vmin, vmax);
    pg.frame("BCNST", "BCNSTV");
    pg.labels("Pulse Phase", "Subint");
    draw_status(static_cast<float>(ns) - 1.5f);
}

void PaziApp::draw_binzap_profile() {
    // Weighted-mean profile over the good channels of the displayed subint,
    // baseline-subtracted (pazi's fscrunched subint view).
    const std::size_t nb = nbin();
    std::vector<float> profile(nb, 0.0f);
    double weight_sum = 0.0;
    for (std::size_t ic = 0; ic < nchan(); ++ic) {
        const float w = archive_.weight(view_index_, ic);
        if (w <= 0.0f)
            continue;
        for (std::size_t ib = 0; ib < nb; ++ib) {
            profile[ib] += w * total_intensity_at(archive_, view_index_, ic, ib);
        }
        weight_sum += static_cast<double>(w);
    }
    if (weight_sum > 0.0) {
        for (auto& v : profile)
            v = static_cast<float>(v / weight_sum);
    }
    const auto base = ops::find_baseline(profile.data(), nb, kBaselineDutyCycle);
    for (auto& v : profile)
        v -= static_cast<float>(base.mean);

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

    plot::Pg& pg = *pg_;
    pg.panel(kMainVpX0, kMainVpX1, kMainVpY0, kMainVpY1, 0.0, 1.0, vmin - pad, vmax + pad);
    pg.frame("BCNST", "BCNST");
    pg.line(phase.data(), profile.data(), static_cast<int>(nb));
    if (pending_valid_) {
        pg.vline(static_cast<double>(pending_value_) / static_cast<double>(nb), vmin - pad,
                 vmax + pad);
    }
    pg.labels("Pulse Phase", "Flux");
    draw_status(vmin - pad + 0.92f * (vmax - vmin + 2.0f * pad));
}

void PaziApp::draw_total_profile() {
    // Integrated profile strip below the main panel (pazi's total plot).
    const std::size_t nb = nbin();
    std::vector<float> profile(nb, 0.0f);
    double weight_sum = 0.0;
    for (std::size_t is = 0; is < nsub(); ++is) {
        for (std::size_t ic = 0; ic < nchan(); ++ic) {
            const float w = archive_.weight(is, ic);
            if (w <= 0.0f)
                continue;
            for (std::size_t ib = 0; ib < nb; ++ib) {
                profile[ib] += w * total_intensity_at(archive_, is, ic, ib);
            }
            weight_sum += static_cast<double>(w);
        }
    }
    if (weight_sum > 0.0) {
        for (auto& v : profile)
            v = static_cast<float>(v / weight_sum);
    }
    const auto base = ops::find_baseline(profile.data(), nb, kBaselineDutyCycle);
    for (auto& v : profile)
        v -= static_cast<float>(base.mean);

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

    plot::Pg& pg = *pg_;
    pg.panel(kMainVpX0, kMainVpX1, kTotalVpY0, kTotalVpY1, 0.0, 1.0, vmin - pad, vmax + pad);
    pg.frame("BCNST", "BCNST");
    pg.line(phase.data(), profile.data(), static_cast<int>(nb));
    pg.labels("Pulse Phase", "Total");
}

void PaziApp::draw_status(float y_top) {
    // Status text is drawn in the panel's world coordinates so it survives
    // the driver's retained-frame restore after a cursor read.
    const char* dedisp = dedispersed_applied_ ? " dedispersed" : "";
    char text[256];
    if (mode_ == Mode::Freq) {
        std::snprintf(text, sizeof(text),
                      "mode=freq subint %zu/%zu%s | f/t/b, n/N step, "
                      "LMB anchor, RMB zap, d dedisp, u undo, s save, p paz, q quit",
                      view_index_, nsub() - 1, dedisp);
    } else if (mode_ == Mode::Time) {
        std::snprintf(text, sizeof(text),
                      "mode=time chan %zu/%zu%s | f/t/b, n/N step, "
                      "LMB anchor, RMB zap, d dedisp, u undo, s save, p paz, q quit",
                      view_index_, nchan() - 1, dedisp);
    } else {
        std::snprintf(text, sizeof(text),
                      "mode=binzap subint %zu/%zu%s | f/t/b, n/N step, "
                      "LMB+RMB zap phase, d dedisp, u undo, s save, p paz, q quit",
                      view_index_, nsub() - 1, dedisp);
    }
    pg_->text(0.01, y_top, text, 1, 0.65f);
}

void PaziApp::select_main_panel() {
    plot::Pg& pg = *pg_;
    pg.panel(kMainVpX0, kMainVpX1, kMainVpY0, kMainVpY1, 0.0, 1.0,
             (mode_ == Mode::Freq)   ? -0.5
             : (mode_ == Mode::Time) ? -0.5
                                     : 0.0,
             (mode_ == Mode::Freq)   ? static_cast<double>(nchan()) - 0.5
             : (mode_ == Mode::Time) ? static_cast<double>(nsub()) - 0.5
                                     : 1.0);
}

// ---------------------------------------------------------------------------
// Input
// ---------------------------------------------------------------------------

void PaziApp::handle_key(char key) {
    switch (key) {
    case 'f':
    case 'F':
        mode_ = Mode::Freq;
        view_index_ = std::min(view_index_, nsub() - 1);
        pending_valid_ = false;
        break;
    case 't':
    case 'T':
        mode_ = Mode::Time;
        view_index_ = std::min(view_index_, nchan() - 1);
        pending_valid_ = false;
        break;
    case 'b':
    case 'B':
        mode_ = Mode::BinZap;
        view_index_ = std::min(view_index_, nsub() - 1);
        pending_valid_ = false;
        break;
    case 'n':
    case 'N': {
        const std::size_t limit = (mode_ == Mode::Time) ? nchan() : nsub();
        if (limit > 0) {
            view_index_ =
                (key == 'n') ? (view_index_ + 1) % limit : (view_index_ + limit - 1) % limit;
        }
        pending_valid_ = false;
        break;
    }
    case 'd':
    case 'D':
        toggle_dedispersion();
        break;
    case 'u':
    case 'U':
        undo_last();
        break;
    case 's':
    case 'S':
        save();
        break;
    case 'p':
    case 'P':
        print_paz_command();
        break;
    case 'h':
    case 'H':
        print_usage();
        break;
    case 'q':
    case 'Q':
        running_ = false;
        break;
    default:
        break;
    }
}

void PaziApp::handle_cursor(float x, float y, char button) {
    // PGPLOT button codes: 'A' = left, 'D' = middle (X11 right), 'X' = other
    // (SDL right). Both 'D' and 'X' act as the zap click.
    const bool is_left = (button == 'A');
    const bool is_right = (button == 'D' || button == 'X');
    if (!is_left && !is_right) {
        handle_key(button);
        return;
    }
    PHASAR_LOG_DEBUG("gui", "psrpazi cursor x={:.4f} y={:.2f} btn='{}' ({})", x, y, button,
                     is_left ? "anchor" : "zap");

    switch (mode_) {
    case Mode::Freq: {
        const int chan = std::clamp(static_cast<int>(y + 0.5f), 0, static_cast<int>(nchan()) - 1);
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
            pending_valid_ = false;
        }
        break;
    }
    case Mode::Time: {
        const int sub = std::clamp(static_cast<int>(y + 0.5f), 0, static_cast<int>(nsub()) - 1);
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
            pending_valid_ = false;
        }
        break;
    }
    case Mode::BinZap: {
        const int bin = std::clamp(static_cast<int>(x * static_cast<float>(nbin())), 0,
                                   static_cast<int>(nbin()) - 1);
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
            zap_bins(static_cast<unsigned>(view_index_), static_cast<unsigned>(first),
                     static_cast<unsigned>(last));
            pending_valid_ = false;
        }
        break;
    }
    }
}

void PaziApp::print_usage() const {
    std::printf("\nA pazi-compatible program for zapping subints, channels and bins.\n"
                "Usage: psrpazi [options] filename\n\n"
                "Mouse and keyboard commands.\n"
                "  modes:                     'f' phase-vs-frequency, "
                "'t' phase-vs-time, 'b' binzap\n"
                "  next / previous view:      'n' / 'N'\n"
                "  zap:                       right click\n"
                "  zap (multiple):            left click, then right click\n"
                "  undo last:                 'u'\n"
                "  toggle dedispersion:       'd'\n"
                "  save (<filename>.pazi):    's'\n"
                "  print paz command:         'p'\n"
                "  quit:                      'q'\n\n");
    std::fflush(stdout);
}

void PaziApp::print_paz_command() const {
    // Mirror pazi's print_command output. pazi only prints when something was
    // zapped; do the same.
    if (zap_channels_.empty() && zap_subints_.empty() && zap_bins_.empty()) {
        std::fprintf(stderr, "psrpazi: nothing zapped yet\n");
        return;
    }
    std::printf("paz ");
    auto print_list = [](const char* option, const std::vector<int>& values) {
        if (values.empty())
            return;
        std::printf("%s \"", option);
        for (std::size_t i = 0; i < values.size(); ++i) {
            std::printf("%s%d", (i == 0) ? "" : " ", values[i]);
        }
        std::printf("\" ");
    };
    print_list("-z", zap_channels_);
    print_list("-w", zap_subints_);
    print_list("-B", zap_bins_);
    std::printf("-e pazi %s\n", input_path_.c_str());
    std::fflush(stdout);
}

// ---------------------------------------------------------------------------
// Operations (pazi semantics)
// ---------------------------------------------------------------------------

void PaziApp::zap_channels(unsigned first, unsigned last) {
    UndoGroup group;
    group.label = "zap channels " + std::to_string(first) + "-" + std::to_string(last);
    for (unsigned ic = first; ic <= last && ic < nchan(); ++ic) {
        for (std::size_t is = 0; is < nsub(); ++is) {
            const float old_weight = archive_.weight(is, ic);
            if (old_weight > 0.0f) {
                group.weight_changes.push_back({is, ic, old_weight});
                archive_.weight(is, ic) = 0.0f;
            }
        }
        if (std::find(zap_channels_.begin(), zap_channels_.end(), static_cast<int>(ic)) ==
            zap_channels_.end()) {
            zap_channels_.push_back(static_cast<int>(ic));
            group.added_channels.push_back(static_cast<int>(ic));
        }
    }
    archive_.record_history("psrpazi",
                            "{\"op\":\"zap_channels\",\"first\":" + std::to_string(first) +
                                ",\"last\":" + std::to_string(last) + "}");
    PHASAR_LOG_INFO("gui", "psrpazi: zapped channels {}..{} ({} weight changes)", first, last,
                    group.weight_changes.size());
    undo_stack_.push_back(std::move(group));
    if (undo_stack_.size() > 64)
        undo_stack_.erase(undo_stack_.begin());
}

void PaziApp::zap_subints(unsigned first, unsigned last) {
    UndoGroup group;
    group.label = "zap subints " + std::to_string(first) + "-" + std::to_string(last);
    for (unsigned is = first; is <= last && is < nsub(); ++is) {
        for (std::size_t ic = 0; ic < nchan(); ++ic) {
            const float old_weight = archive_.weight(is, ic);
            if (old_weight > 0.0f) {
                group.weight_changes.push_back({is, ic, old_weight});
                archive_.weight(is, ic) = 0.0f;
            }
        }
        if (std::find(zap_subints_.begin(), zap_subints_.end(), static_cast<int>(is)) ==
            zap_subints_.end()) {
            zap_subints_.push_back(static_cast<int>(is));
            group.added_subints.push_back(static_cast<int>(is));
        }
    }
    archive_.record_history("psrpazi",
                            "{\"op\":\"zap_subints\",\"first\":" + std::to_string(first) +
                                ",\"last\":" + std::to_string(last) + "}");
    PHASAR_LOG_INFO("gui", "psrpazi: zapped subints {}..{} ({} weight changes)", first, last,
                    group.weight_changes.size());
    undo_stack_.push_back(std::move(group));
    if (undo_stack_.size() > 64)
        undo_stack_.erase(undo_stack_.begin());
}

void PaziApp::zap_bins(unsigned subint, unsigned first_bin, unsigned last_bin) {
    // pazi zap_bins: measure the baseline window on the channel-scrunched
    // profile, then replace the selected bins of every profile (all pols and
    // channels) with that profile's mean over the window.
    const std::size_t nb = nbin();
    const std::size_t bin_lo = std::min<std::size_t>(first_bin, last_bin);
    const std::size_t bin_hi =
        std::min<std::size_t>(std::max<std::size_t>(first_bin, last_bin), nb - 1);

    std::vector<float> scrunched(nb, 0.0f);
    double weight_sum = 0.0;
    for (std::size_t ic = 0; ic < nchan(); ++ic) {
        const float w = archive_.weight(subint, ic);
        if (w <= 0.0f)
            continue;
        for (std::size_t ib = 0; ib < nb; ++ib) {
            scrunched[ib] += w * total_intensity_at(archive_, subint, ic, ib);
        }
        weight_sum += static_cast<double>(w);
    }
    if (weight_sum > 0.0) {
        for (auto& v : scrunched)
            v = static_cast<float>(v / weight_sum);
    }
    const auto baseline = ops::find_baseline(scrunched.data(), nb, kBaselineDutyCycle);

    auto window_mean = [&](const float* profile) {
        double sum = 0.0;
        for (std::size_t k = 0; k < baseline.width; ++k) {
            sum += profile[(baseline.start_bin + k) % nb];
        }
        return baseline.width > 0 ? sum / static_cast<double>(baseline.width) : 0.0;
    };

    UndoGroup group;
    group.label = "zap bins " + std::to_string(bin_lo) + "-" + std::to_string(bin_hi);
    for (std::size_t ic = 0; ic < nchan(); ++ic) {
        for (std::size_t ip = 0; ip < archive_.npol(); ++ip) {
            float* prof = archive_.profile_ptr(subint, ip, ic);
            const float fill = static_cast<float>(window_mean(prof));
            UndoGroup::BinChange change;
            change.isub = subint;
            change.ichan = ic;
            change.pol = ip;
            change.bin0 = bin_lo;
            change.old_values.resize(bin_hi - bin_lo + 1);
            for (std::size_t ib = bin_lo; ib <= bin_hi; ++ib) {
                change.old_values[ib - bin_lo] = prof[ib];
                prof[ib] = fill;
            }
            group.bin_changes.push_back(std::move(change));
        }
    }
    for (std::size_t ib = bin_lo; ib <= bin_hi; ++ib) {
        if (std::find(zap_bins_.begin(), zap_bins_.end(), static_cast<int>(ib)) ==
            zap_bins_.end()) {
            zap_bins_.push_back(static_cast<int>(ib));
            group.added_bins.push_back(static_cast<int>(ib));
        }
    }
    archive_.record_history("psrpazi", "{\"op\":\"zap_bins\",\"subint\":" + std::to_string(subint) +
                                           ",\"first_bin\":" + std::to_string(bin_lo) +
                                           ",\"last_bin\":" + std::to_string(bin_hi) + "}");
    PHASAR_LOG_INFO("gui", "psrpazi: zapped bins {}..{} of subint {} ({} profiles)", bin_lo, bin_hi,
                    subint, group.bin_changes.size());
    undo_stack_.push_back(std::move(group));
    if (undo_stack_.size() > 64)
        undo_stack_.erase(undo_stack_.begin());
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
    for (int value : group.added_channels)
        remove_value(zap_channels_, value);
    for (int value : group.added_subints)
        remove_value(zap_subints_, value);
    for (int value : group.added_bins)
        remove_value(zap_bins_, value);

    PHASAR_LOG_INFO("gui", "psrpazi: undid '{}'", group.label);
    undo_stack_.pop_back();
}

void PaziApp::toggle_dedispersion() {
    // pazi's set_dedispersion toggles the display between dedispersed and
    // undispersed data. We apply the differential rotation in place: with
    // dm = 0 the operation inverts the previously applied rotation, which
    // also keeps all zaps/edits made in between.
    ops::DedisperseOptions options;
    options.record_history = false;
    if (!dedispersed_applied_) {
        options.dm = original_dm_; // archive's own DM
        ops::dedisperse(archive_, options);
        dedispersed_applied_ = true;
        PHASAR_LOG_INFO("gui", "psrpazi: dedispersed (DM={:.6f})", original_dm_);
    } else {
        options.dm = 0.0;
        ops::dedisperse(archive_, options);
        // dedisperse() stores the target DM; restore the archive's real DM.
        archive_.state.dm = original_dm_;
        archive_.state.dedispersed = false;
        dedispersed_applied_ = false;
        PHASAR_LOG_INFO("gui",
                        "psrpazi: dedispersion undone (DM restored to "
                        "{:.6f})",
                        original_dm_);
    }
    archive_.record_history("psrpazi", dedispersed_applied_ ? "{\"op\":\"dedisperse\"}"
                                                            : "{\"op\":\"dededisperse\"}");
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

void PaziApp::run(plot::Pg& pg) {
    pg_ = &pg;
    while (running_) {
        draw();
        // posn = 0 keeps the mouse pointer where the user placed it (posn = 1,
        // as used by cpgcurs, warps it to the reference position on each read).
        const plot::Pg::Cursor cursor = pg.read_cursor(0, 0);
        handle_cursor(cursor.x, cursor.y, cursor.key);
    }
    pg_ = nullptr;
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

    bool quiet = false;
    int verbosity = 0;
    std::string log_level;
    std::string device = "/xwindow";
    std::string output;

    app.add_flag("-q,--quiet", quiet, "Only print errors to stderr");
    app.add_flag("-v,--verbose", verbosity, "Increase verbosity");
    app.add_option("--log-level", log_level, "Log level spec");
    app.add_option("-D,--device", device, "PGPLOT device (default /xwindow; use /sdl for SDL2)");
    app.add_option("-o,--output", output, "Output archive path (default <input>.pazi)");

    std::string file;
    app.add_option("file", file, "Input archive")->required();

    try {
        app.parse(argc, argv);
        apply_logging(quiet, verbosity, log_level);

        const auto registry = io::CodecRegistry::create_default();
        Archive archive = registry.load(file);
        archive.validate();
        if (output.empty()) {
            output = file + ".pazi";
        }

        PaziApp application(std::move(archive), file, output);
        plot::Pg pg(device);
        application.run(pg);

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
