// psrpazi — a pazi-compatible interactive zapper covering the full pazi
// command set in a single PGPLOT window. All PGPLOT calls live in the thin
// phasar::plot::Pg wrapper; this file is application logic only.
//
//   modes:   f = phase vs frequency (one subint, all with 'a')
//            t = phase vs time      (one channel, all with 'a')
//            b = binzap             (channel-scrunched subint profile)
//   mouse:   left click, then left click  = zoom to the selected rows
//            left click, then right click = zap the range in between
//            right click alone            = zap the item under the cursor
//   keys:    a integrate all (freq: all subints, time: all channels),
//            r reset zoom, c centre pulse, d toggle dedispersion,
//            m mow the lawn (binzap mode), x prune the hedge (binzap mode,
//            press twice to mark the phase/flux box), u undo last change,
//            s save, p print the equivalent paz command, h help, q quit,
//            n / N next / previous subint (f, b) or channel (t)
//
// Zapping semantics follow pazi.C:
//   - channel zap clears the weight for ALL subintegrations;
//   - subint zap clears the weight for ALL channels;
//   - bin zap replaces the phase range with each profile's off-pulse
//     baseline mean, measured on the channel-scrunched profile;
//   - mow/prune substitute impulsive samples with the median-smoothed
//     profile plus a residual drawn from an unaffected baseline bin.

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"
#include "phasar/core/log.hpp"
#include "phasar/io/codec.hpp"
#include "phasar/ops/baseline.hpp"
#include "phasar/ops/dispersion.hpp"
#include "phasar/ops/rotate.hpp"
#include "phasar/plot/pg.hpp"

#include <CLI/CLI.hpp>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <vector>

#ifndef PHASAR_VERSION_STRING
#define PHASAR_VERSION_STRING "0.1.0"
#endif

namespace {

using namespace phasar;

constexpr double kBaselineDutyCycle = 0.15;
constexpr double kMowSigma = 4.0;        // pazi/Mower cutoff_threshold
constexpr double kMowSmoothTurns = 0.02; // pazi/Mower median smoothing

// Main panel (page fractions), the strip below it for the total profile, and
// the narrow right margin that carries the frequency scale.
constexpr float kMainVpX0 = 0.08f, kMainVpX1 = 0.92f;
constexpr float kMainVpY0 = 0.28f, kMainVpY1 = 0.90f;
constexpr float kTotalVpY0 = 0.10f, kTotalVpY1 = 0.23f;
constexpr float kHeaderVpY0 = 0.915f, kHeaderVpY1 = 0.998f;
constexpr float kAxisVpX0 = kMainVpX1, kAxisVpX1 = 0.99f;

enum class Mode { Freq, Time, BinZap };

/// One undoable operation: exact old weights and old bin values, the phase
/// shift applied by "centre pulse", and the zap-list entries the operation
/// added (removed again by undo, as in pazi).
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
    std::vector<int> added_mows;
    std::optional<double> phase_shift_turns;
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

/// Append value to list unless already present (pazi's add_zapped_value).
void add_unique(std::vector<int>& values, int value) {
    if (std::find(values.begin(), values.end(), value) == values.end()) {
        values.push_back(value);
    }
}

/// Circular running-median smoothing with a window of 2*half_window+1 bins.
/// This is phasar's equivalent of PSRCHIVE SmoothMedian with a window of
/// median_smoothing_turns * nbin bins.
std::vector<float> median_smooth(const float* profile, std::size_t nbin, std::size_t half_window) {
    std::vector<float> smoothed(nbin);
    const std::size_t width = 2 * half_window + 1;
    std::vector<float> window(width);
    for (std::size_t ibin = 0; ibin < nbin; ++ibin) {
        for (std::size_t k = 0; k < width; ++k) {
            const std::size_t offset = (ibin + nbin + k - half_window) % nbin;
            window[k] = profile[offset];
        }
        auto middle = window.begin() + static_cast<std::ptrdiff_t>(half_window);
        std::nth_element(window.begin(), middle, window.end());
        smoothed[ibin] = *middle;
    }
    return smoothed;
}

/// Robust location/scale of a difference profile, ignoring exact zeros.
/// pazi/LawnMower uses GaussianBaseline for the same purpose: the median and
/// MAD are robust against the very outliers the mower is looking for.
struct RobustStats {
    double median = 0.0;
    double sigma = 0.0;
    std::size_t count = 0;
};

RobustStats robust_stats(const std::vector<float>& values) {
    RobustStats stats;
    std::vector<float> nonzero;
    nonzero.reserve(values.size());
    for (float value : values) {
        if (value != 0.0f) {
            nonzero.push_back(value);
        }
    }
    stats.count = nonzero.size();
    if (nonzero.empty()) {
        return stats;
    }
    const auto median_of = [](std::vector<float> copy) {
        const std::size_t middle = copy.size() / 2;
        std::nth_element(copy.begin(), copy.begin() + static_cast<std::ptrdiff_t>(middle),
                         copy.end());
        return static_cast<double>(copy[middle]);
    };
    stats.median = median_of(nonzero);
    std::vector<float> deviations(nonzero.size());
    for (std::size_t i = 0; i < nonzero.size(); ++i) {
        deviations[i] = static_cast<float>(std::fabs(nonzero[i] - stats.median));
    }
    stats.sigma = 1.4826 * median_of(std::move(deviations));
    if (stats.sigma <= 0.0) {
        // Degenerate MAD (mostly identical samples): fall back to the RMS.
        double sum_sq = 0.0;
        for (float value : nonzero) {
            const double delta = value - stats.median;
            sum_sq += delta * delta;
        }
        stats.sigma = std::sqrt(sum_sq / static_cast<double>(nonzero.size()));
    }
    return stats;
}

/// Choose a "nice" tick interval (1/2/5 x 10^k) giving roughly four labels.
double nice_step(double span) {
    if (!(span > 0.0)) {
        return 1.0;
    }
    const double raw = span / 4.0;
    const double mag = std::pow(10.0, std::floor(std::log10(raw)));
    const double norm = raw / mag;
    double mult = 10.0;
    if (norm <= 1.0) {
        mult = 1.0;
    } else if (norm <= 2.0) {
        mult = 2.0;
    } else if (norm <= 5.0) {
        mult = 5.0;
    }
    return mult * mag;
}

/// SI-prefix scale for an axis whose largest magnitude is max_abs. Dividing
/// the plotted values by factor keeps the tick labels short and avoids the
/// crowded PGPLOT "5000 x10^4"-style exponent labels.
struct AxisScale {
    double factor = 1.0;
    const char* suffix = "";
};

AxisScale choose_axis_scale(double max_abs) {
    if (!(max_abs > 0.0) || !std::isfinite(max_abs)) {
        return {};
    }
    const double exponent = std::floor(std::log10(max_abs));
    if (exponent >= 9.0) {
        return {1e9, "G"};
    }
    if (exponent >= 6.0) {
        return {1e6, "M"};
    }
    if (exponent >= 3.0) {
        return {1e3, "k"};
    }
    return {};
}

/// Basename of a path, for the header line.
std::string basename_of(const std::string& path) {
    const std::size_t slash = path.find_last_of('/');
    return (slash == std::string::npos) ? path : path.substr(slash + 1);
}

class PaziApp {
  public:
    PaziApp(Archive archive, std::string input_path, std::string output_path);
    ~PaziApp() = default;

    /// Event loop; returns when the user quits.
    void run(plot::Pg& pg);

  private:
    // ---- drawing -----------------------------------------------------
    void draw();
    void draw_header();
    void draw_freq_image();
    void draw_frequency_axis(double vis_lo, double vis_hi);
    void draw_time_image();
    void draw_binzap_profile();
    void draw_total_profile();
    void draw_pending_row_marker();
    void select_main_panel();
    std::string status_text() const;

    // ---- input -------------------------------------------------------
    void handle_key(char key, double x, double y);
    void handle_cursor(double x, double y, char button);
    void print_usage() const;
    void print_paz_command() const;

    // ---- operations --------------------------------------------------
    void zap_channels(unsigned first, unsigned last);
    void zap_subints(unsigned first, unsigned last);
    void zap_bins(unsigned subint, unsigned first_bin, unsigned last_bin);
    void mow_lawn();
    void prune_hedge(double x, double y);
    void apply_mask_replacement(unsigned subint, const std::vector<char>& mask,
                                const std::string& label);
    void center_pulse();
    void undo_last();
    void save();
    void toggle_dedispersion();

    // ---- helpers -----------------------------------------------------
    void rebuild_total();
    void rebuild_integrated_image();
    void invalidate_total() {
        total_dirty_ = true;
        integrated_dirty_ = true;
    }
    void reset_zoom();
    std::size_t median_half_window() const;
    std::vector<float> scrunched_profile(unsigned subint) const;
    void set_message(std::string message);
    unsigned current_index_from_y(double y) const;
    unsigned current_bin_from_x(double x) const;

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

    /// Cursor selection: left click records a value; a second left click
    /// zooms to the range, a right click zaps it (pazi's mouse model).
    bool pending_valid_ = false;
    std::size_t pending_value_ = 0;

    /// Zoom bounds in the current mode's world units (y for f/t, x for b).
    bool zoomed_ = false;
    double zoom_lo_ = 0.0;
    double zoom_hi_ = 1.0;

    /// World y bounds of the last binzap profile frame; select_main_panel()
    /// reuses them so a key press reports its flux coordinate (needed by the
    /// prune-the-hedge box).
    double binzap_world_y0_ = 0.0;
    double binzap_world_y1_ = 1.0;

    /// Prune-the-hedge box: first 'x' stores one corner in world (phase,
    /// flux) coordinates, the second 'x' applies the box.
    bool prune_pending_ = false;
    double prune_x0_ = 0.0;
    double prune_y0_ = 0.0;

    /// Dedispersion toggle (applied in place) and the archive's own DM.
    double original_dm_ = 0.0;
    bool dedispersed_applied_ = false;

    std::vector<UndoGroup> undo_stack_;

    /// Zap bookkeeping for the 'p' paz command (pazi's zap lists).
    std::vector<int> zap_channels_;
    std::vector<int> zap_subints_;
    std::vector<int> zap_bins_;
    std::vector<int> mowed_subints_;

    /// Cached channel/time-scrunched total profile (rebuilt after edits).
    std::vector<float> total_profile_;
    double total_snr_ = 0.0;
    bool total_dirty_ = true;

    /// "Integrate all" view: freq mode shows the weighted mean over all
    /// subints (channels x phase); time mode the mean over all channels
    /// (subints x phase). Cached because it touches every cell.
    bool integrate_all_ = false;
    std::vector<float> integrated_image_;
    bool integrated_dirty_ = true;
    Mode integrated_mode_ = Mode::Freq;

    /// Last action, shown in the status line (so undo/save/mow are visible).
    std::string message_;

    std::mt19937 rng_{std::random_device{}()};
};

// ---------------------------------------------------------------------------
// Construction and cached products
// ---------------------------------------------------------------------------

PaziApp::PaziApp(Archive archive, std::string input_path, std::string output_path)
    : archive_(std::move(archive)), input_path_(std::move(input_path)),
      output_path_(std::move(output_path)), original_dm_(archive_.state.dm),
      dedispersed_applied_(archive_.state.dedispersed) {
    // pazi displays dedispersed data by default and toggles with 'd'.
    bool can_dedisperse = false;
    for (double period : archive_.folding_periods) {
        if (period > 0.0) {
            can_dedisperse = true;
            break;
        }
    }
    if (!dedispersed_applied_ && can_dedisperse && original_dm_ > 0.0) {
        ops::DedisperseOptions options;
        options.dm = original_dm_;
        options.record_history = false;
        ops::dedisperse(archive_, options);
        dedispersed_applied_ = true;
        PHASAR_LOG_INFO("gui", "psrpazi: display dedispersed at DM={:.6f}", original_dm_);
    }
}

std::size_t PaziApp::median_half_window() const {
    // Mower uses 2% of a turn; SmoothMedian forces an odd window >= 3 bins.
    const auto half = static_cast<std::size_t>(kMowSmoothTurns * 0.5 * static_cast<double>(nbin()));
    return std::max<std::size_t>(1, std::min(half, (nbin() - 1) / 2));
}

std::vector<float> PaziApp::scrunched_profile(unsigned subint) const {
    // Weighted mean over the good channels of one subint, baseline removed
    // (the profile pazi displays in binzap mode).
    std::vector<float> profile(nbin(), 0.0f);
    double weight_sum = 0.0;
    for (std::size_t ic = 0; ic < nchan(); ++ic) {
        const float w = archive_.weight(subint, ic);
        if (w <= 0.0f)
            continue;
        for (std::size_t ib = 0; ib < nbin(); ++ib) {
            profile[ib] += w * total_intensity_at(archive_, subint, ic, ib);
        }
        weight_sum += static_cast<double>(w);
    }
    if (weight_sum > 0.0) {
        for (auto& value : profile) {
            value = static_cast<float>(value / weight_sum);
        }
    }
    const auto base = ops::find_baseline(profile.data(), nbin(), kBaselineDutyCycle);
    for (auto& value : profile) {
        value -= static_cast<float>(base.mean);
    }
    return profile;
}

void PaziApp::rebuild_total() {
    // The total profile is the expensive product (all cells); cache it so a
    // key press does not spend seconds recomputing and lose input events.
    const std::size_t nb = nbin();
    total_profile_.assign(nb, 0.0f);
    double weight_sum = 0.0;
    for (std::size_t is = 0; is < nsub(); ++is) {
        for (std::size_t ic = 0; ic < nchan(); ++ic) {
            const float w = archive_.weight(is, ic);
            if (w <= 0.0f)
                continue;
            for (std::size_t ib = 0; ib < nb; ++ib) {
                total_profile_[ib] += w * total_intensity_at(archive_, is, ic, ib);
            }
            weight_sum += static_cast<double>(w);
        }
    }
    if (weight_sum > 0.0) {
        for (auto& value : total_profile_) {
            value = static_cast<float>(value / weight_sum);
        }
    }
    const auto base = ops::find_baseline(total_profile_.data(), nb, kBaselineDutyCycle);
    for (auto& value : total_profile_) {
        value -= static_cast<float>(base.mean);
    }
    total_snr_ = ops::compute_profile_stats(total_profile_.data(), nb, kBaselineDutyCycle).snr;
    total_dirty_ = false;
}

void PaziApp::rebuild_integrated_image() {
    // Weighted mean over the non-displayed axis of the current view: all
    // subints in freq mode, all channels in time mode. Each row is baseline
    // subtracted exactly like the single-row views.
    if (!integrated_dirty_ && integrated_mode_ == mode_) {
        return;
    }
    const std::size_t nb = nbin();

    if (mode_ == Mode::Freq) {
        const std::size_t nch = nchan();
        std::vector<double> sums(nch * nb, 0.0);
        std::vector<double> weight_sum(nch, 0.0);
        for (std::size_t is = 0; is < nsub(); ++is) {
            for (std::size_t ic = 0; ic < nch; ++ic) {
                const float w = archive_.weight(is, ic);
                if (w <= 0.0f)
                    continue;
                double* row = &sums[ic * nb];
                for (std::size_t ib = 0; ib < nb; ++ib) {
                    row[ib] += static_cast<double>(w) * total_intensity_at(archive_, is, ic, ib);
                }
                weight_sum[ic] += static_cast<double>(w);
            }
        }
        integrated_image_.assign(nch * nb, 0.0f);
        for (std::size_t ic = 0; ic < nch; ++ic) {
            float* row = &integrated_image_[ic * nb];
            if (weight_sum[ic] > 0.0) {
                for (std::size_t ib = 0; ib < nb; ++ib) {
                    row[ib] = static_cast<float>(sums[ic * nb + ib] / weight_sum[ic]);
                }
            }
            const auto base = ops::find_baseline(row, nb, kBaselineDutyCycle);
            for (std::size_t ib = 0; ib < nb; ++ib) {
                row[ib] -= static_cast<float>(base.mean);
            }
        }
    } else if (mode_ == Mode::Time) {
        const std::size_t ns = nsub();
        std::vector<double> sums(ns * nb, 0.0);
        std::vector<double> weight_sum(ns, 0.0);
        for (std::size_t is = 0; is < ns; ++is) {
            for (std::size_t ic = 0; ic < nchan(); ++ic) {
                const float w = archive_.weight(is, ic);
                if (w <= 0.0f)
                    continue;
                double* row = &sums[is * nb];
                for (std::size_t ib = 0; ib < nb; ++ib) {
                    row[ib] += static_cast<double>(w) * total_intensity_at(archive_, is, ic, ib);
                }
                weight_sum[is] += static_cast<double>(w);
            }
        }
        integrated_image_.assign(ns * nb, 0.0f);
        for (std::size_t is = 0; is < ns; ++is) {
            float* row = &integrated_image_[is * nb];
            if (weight_sum[is] > 0.0) {
                for (std::size_t ib = 0; ib < nb; ++ib) {
                    row[ib] = static_cast<float>(sums[is * nb + ib] / weight_sum[is]);
                }
            }
            const auto base = ops::find_baseline(row, nb, kBaselineDutyCycle);
            for (std::size_t ib = 0; ib < nb; ++ib) {
                row[ib] -= static_cast<float>(base.mean);
            }
        }
    }

    integrated_mode_ = mode_;
    integrated_dirty_ = false;
}

// ---------------------------------------------------------------------------
// Drawing
// ---------------------------------------------------------------------------

void PaziApp::draw() {
    if (total_dirty_) {
        rebuild_total();
    }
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
    draw_header();
    select_main_panel(); // cursor coordinates are read in panel space
    pg.flush();
}

void PaziApp::draw_header() {
    // Basic information at the top of the page; the mode/status line sits in
    // the top-right corner, above the image.
    char line1[512];
    char line2[512];

    const std::string source = archive_.meta.source_name.empty() ? "-" : archive_.meta.source_name;
    const std::string telescope = archive_.meta.telescope.empty() ? "-" : archive_.meta.telescope;

    std::snprintf(line1, sizeof(line1), "%s | %s | %s | MJD %s | %.1f MHz | BW %.1f MHz | DM %.4f",
                  basename_of(input_path_).c_str(), source.c_str(), telescope.c_str(),
                  archive_.meta.start_epoch.to_string(5).c_str(), archive_.meta.centre_freq_mhz,
                  archive_.meta.bandwidth_mhz, archive_.state.dm);

    const std::string pol_state = std::string(to_string(archive_.state.pol_state));
    std::snprintf(line2, sizeof(line2), "%zu sub x %zu chan x %zu bin | pol=%s | S/N %.1f%s",
                  nsub(), nchan(), nbin(), pol_state.c_str(), total_snr_,
                  zoomed_ ? " | zoomed (r resets)" : "");

    pg_->panel(0.02f, 0.98f, kHeaderVpY0, kHeaderVpY1, 0.0, 1.0, 0.0, 1.0);
    pg_->text_centered(0.5, 0.78, line1, 1, 0.75f);
    pg_->text_centered(0.5, 0.46, line2, 1, 0.75f);
    pg_->text_right(1.0, 0.12, status_text(), 1, 0.7f);
}

void PaziApp::draw_freq_image() {
    // Channels x phase for one subint, or the weighted mean over all subints
    // in the integrate-all view. Zapped channels draw as flat zero rows.
    const std::size_t nch = nchan();
    const std::size_t nb = nbin();
    std::vector<float> image;
    if (integrate_all_) {
        rebuild_integrated_image();
        image = integrated_image_;
    } else {
        image.assign(nch * nb, 0.0f);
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
        }
    }

    float vmin = image[0], vmax = image[0];
    for (float value : image) {
        vmin = std::min(vmin, value);
        vmax = std::max(vmax, value);
    }
    if (vmax <= vmin)
        vmax = vmin + 1.0f;

    const double full_lo = -0.5;
    const double full_hi = static_cast<double>(nch) - 0.5;
    const double vis_lo = zoomed_ ? zoom_lo_ : full_lo;
    const double vis_hi = zoomed_ ? zoom_hi_ : full_hi;

    plot::Pg& pg = *pg_;
    pg.panel(kMainVpX0, kMainVpX1, kMainVpY0, kMainVpY1, 0.0, 1.0, vis_lo, vis_hi);
    pg.frame("BCNST", "BCNSTV");
    pg.image(image.data(), static_cast<int>(nb), static_cast<int>(nch), 0.0, 1.0, full_lo, full_hi,
             vmin, vmax);
    pg.frame("BCNST", "BCNSTV");
    draw_pending_row_marker();
    pg.labels("", "Channel");
    draw_frequency_axis(vis_lo, vis_hi);
}

void PaziApp::draw_pending_row_marker() {
    // After the first left click, keep a white dashed line at the anchored
    // row so the user can see where the range selection starts.
    if (!pending_valid_) {
        return;
    }
    const float y = static_cast<float>(pending_value_);
    const float xs[2] = {0.0f, 1.0f};
    const float ys[2] = {y, y};
    pg_->line(xs, ys, 2, 1, 3, 2);
}

void PaziApp::draw_frequency_axis(double vis_lo, double vis_hi) {
    // The right-hand frequency scale is drawn in its own narrow viewport so
    // the labels stay inside a viewport (PGPLOT clips text to the viewport)
    // while sitting beside the image. Ticks follow the (linear) mapping
    // between the visible channel range and its end frequencies.
    const long ch_lo = std::lround(vis_lo + 0.5);
    const long ch_hi = std::lround(vis_hi - 0.5);
    if (ch_hi <= ch_lo) {
        return;
    }
    const double f_bottom = archive_.freq_mhz(view_index_, static_cast<std::size_t>(ch_lo));
    const double f_top = archive_.freq_mhz(view_index_, static_cast<std::size_t>(ch_hi));
    if (!std::isfinite(f_bottom) || !std::isfinite(f_top) || f_bottom == f_top) {
        return;
    }
    double step = nice_step(std::fabs(f_top - f_bottom));
    if (step < 1.0) {
        step = 1.0; // label whole MHz; sub-MHz zooms are not useful here
    }
    const double f_min = std::min(f_bottom, f_top);
    const double f_max = std::max(f_bottom, f_top);

    plot::Pg& pg = *pg_;
    pg.panel(kAxisVpX0, kAxisVpX1, kMainVpY0, kMainVpY1, 0.0, 1.0, vis_lo, vis_hi);
    char label[16];
    for (double frequency = std::ceil(f_min / step) * step; frequency <= f_max + 1e-9;
         frequency += step) {
        const double fraction = (frequency - f_bottom) / (f_top - f_bottom);
        const double y = static_cast<double>(ch_lo) + fraction * static_cast<double>(ch_hi - ch_lo);
        const float tick_x[2] = {0.0f, 0.08f};
        const float tick_y[2] = {static_cast<float>(y), static_cast<float>(y)};
        pg.line(tick_x, tick_y, 2, 1, 1);
        std::snprintf(label, sizeof(label), "%.0f", frequency);
        // Match the font size of the left-hand Channel tick labels (default
        // scale 1.0).
        pg.text(0.12, y, label, 1, 1.0f);
    }
    // Rotated 270 degrees so the title reads top-to-bottom (rotating the
    // 90-degree version by 180 degrees).
    pg.text_rotated(0.86, 0.5 * (vis_lo + vis_hi), 270.0, 0.5, "Frequency (MHz)", 1, 1.0f);
}

void PaziApp::draw_time_image() {
    // Subints x phase for one channel, or the weighted mean over all
    // channels in the integrate-all view.
    const std::size_t ns = nsub();
    const std::size_t nb = nbin();
    std::vector<float> image;
    if (integrate_all_) {
        rebuild_integrated_image();
        image = integrated_image_;
    } else {
        image.assign(ns * nb, 0.0f);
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
        }
    }

    float vmin = image[0], vmax = image[0];
    for (float value : image) {
        vmin = std::min(vmin, value);
        vmax = std::max(vmax, value);
    }
    if (vmax <= vmin)
        vmax = vmin + 1.0f;

    const double full_lo = -0.5;
    const double full_hi = static_cast<double>(ns) - 0.5;
    const double vis_lo = zoomed_ ? zoom_lo_ : full_lo;
    const double vis_hi = zoomed_ ? zoom_hi_ : full_hi;

    plot::Pg& pg = *pg_;
    pg.panel(kMainVpX0, kMainVpX1, kMainVpY0, kMainVpY1, 0.0, 1.0, vis_lo, vis_hi);
    pg.frame("BCNST", "BCNSTV");
    pg.image(image.data(), static_cast<int>(nb), static_cast<int>(ns), 0.0, 1.0, full_lo, full_hi,
             vmin, vmax);
    pg.frame("BCNST", "BCNSTV");
    draw_pending_row_marker();
    pg.labels("", "Subint");
}

void PaziApp::draw_binzap_profile() {
    // The channel-scrunched profile of the displayed subint, baseline
    // subtracted (pazi's fscrunched subint view).
    const std::size_t nb = nbin();
    std::vector<float> profile = scrunched_profile(static_cast<unsigned>(view_index_));

    float vmin = profile[0], vmax = profile[0];
    for (float value : profile) {
        vmin = std::min(vmin, value);
        vmax = std::max(vmax, value);
    }
    const float pad = 0.05f * std::max(1e-6f, vmax - vmin);

    std::vector<float> phase(nb);
    for (std::size_t ib = 0; ib < nb; ++ib) {
        phase[ib] = static_cast<float>(ib) / static_cast<float>(nb);
    }

    const double vis_x0 = zoomed_ ? zoom_lo_ : 0.0;
    const double vis_x1 = zoomed_ ? zoom_hi_ : 1.0;
    const double world_y0 = static_cast<double>(vmin - pad);
    const double world_y1 = static_cast<double>(vmax + pad);
    binzap_world_y0_ = world_y0;
    binzap_world_y1_ = world_y1;

    plot::Pg& pg = *pg_;
    pg.panel(kMainVpX0, kMainVpX1, kMainVpY0, kMainVpY1, vis_x0, vis_x1, world_y0, world_y1);
    pg.frame("BCNST", "BCNST");
    pg.line(phase.data(), profile.data(), static_cast<int>(nb));
    if (pending_valid_) {
        // White dashed line at the anchored phase (matches the row marker in
        // the phase-vs-frequency/time views).
        pg.vline(static_cast<double>(pending_value_) / static_cast<double>(nb), world_y0, world_y1,
                 1, 3, 2);
    }
    if (prune_pending_) {
        // Show the first corner of the prune box.
        pg.vline(prune_x0_, world_y0, world_y1);
        const float y0 = static_cast<float>(prune_y0_);
        const float xs[2] = {0.0f, 1.0f};
        const float ys[2] = {y0, y0};
        pg.line(xs, ys, 2, 2, 2);
    }
    pg.labels("", "Flux");
}

void PaziApp::draw_total_profile() {
    // Integrated profile strip below the main panel (pazi's total window).
    const std::size_t nb = nbin();
    float vmin = total_profile_[0], vmax = total_profile_[0];
    for (float value : total_profile_) {
        vmin = std::min(vmin, value);
        vmax = std::max(vmax, value);
    }
    const float pad = 0.05f * std::max(1e-6f, vmax - vmin);

    std::vector<float> phase(nb);
    for (std::size_t ib = 0; ib < nb; ++ib) {
        phase[ib] = static_cast<float>(ib) / static_cast<float>(nb);
    }

    // Scale the total flux to a readable SI prefix (k/M/G) so the y tick
    // labels stay short instead of overlapping large exponent labels.
    const AxisScale scale = choose_axis_scale(std::max(std::fabs(vmin), std::fabs(vmax)));
    std::vector<float> scaled(nb);
    for (std::size_t ib = 0; ib < nb; ++ib) {
        scaled[ib] = total_profile_[ib] / static_cast<float>(scale.factor);
    }
    std::string y_label = "Total";
    if (scale.suffix[0] != '\0') {
        y_label += " (";
        y_label += scale.suffix;
        y_label += ")";
    }

    plot::Pg& pg = *pg_;
    pg.panel(kMainVpX0, kMainVpX1, kTotalVpY0, kTotalVpY1, 0.0, 1.0,
             static_cast<double>(vmin - pad) / scale.factor,
             static_cast<double>(vmax + pad) / scale.factor);
    pg.frame("BCNST", "BCNST");
    pg.line(phase.data(), scaled.data(), static_cast<int>(nb));
    pg.labels("", y_label);

    // The single shared phase-axis title is placed at the bottom of the page
    // (below the total strip's tick labels) so it is not clipped by the
    // window edge.
    pg.panel(0.0f, 1.0f, 0.005f, 0.055f, 0.0, 1.0, 0.0, 1.0);
    pg.text_centered(0.5, 0.5, "Pulse Phase", 1, 1.0f);
}

std::string PaziApp::status_text() const {
    const char* dedisp = dedispersed_applied_ ? " [dedisp]" : "";
    char buffer[256];
    if (mode_ == Mode::Freq) {
        // Freq mode normally shows ONE subintegration (Y axis = channel);
        // 'a' switches to the mean over all subints.
        if (integrate_all_) {
            std::snprintf(buffer, sizeof(buffer), "mode=freq all subints%s", dedisp);
        } else {
            std::snprintf(buffer, sizeof(buffer), "mode=freq subint %zu/%zu%s", view_index_,
                          nsub() - 1, dedisp);
        }
    } else if (mode_ == Mode::Time) {
        // Time mode normally shows ONE frequency channel (Y axis = subint);
        // 'a' switches to the mean over all channels.
        if (integrate_all_) {
            std::snprintf(buffer, sizeof(buffer), "mode=time all chans%s", dedisp);
        } else {
            std::snprintf(buffer, sizeof(buffer), "mode=time chan %zu/%zu%s", view_index_,
                          nchan() - 1, dedisp);
        }
    } else {
        std::snprintf(buffer, sizeof(buffer), "mode=binzap subint %zu/%zu%s", view_index_,
                      nsub() - 1, dedisp);
    }
    std::string line = buffer;
    if (!message_.empty()) {
        line += " | ";
        line += message_;
    }
    return line;
}

void PaziApp::select_main_panel() {
    plot::Pg& pg = *pg_;
    const double full_lo = -0.5;
    const double full_hi = (mode_ == Mode::Freq) ? static_cast<double>(nchan()) - 0.5
                                                 : static_cast<double>(nsub()) - 0.5;
    if (mode_ == Mode::BinZap) {
        pg.panel(kMainVpX0, kMainVpX1, kMainVpY0, kMainVpY1, zoomed_ ? zoom_lo_ : 0.0,
                 zoomed_ ? zoom_hi_ : 1.0, binzap_world_y0_, binzap_world_y1_);
    } else {
        pg.panel(kMainVpX0, kMainVpX1, kMainVpY0, kMainVpY1, 0.0, 1.0, zoomed_ ? zoom_lo_ : full_lo,
                 zoomed_ ? zoom_hi_ : full_hi);
    }
}

// ---------------------------------------------------------------------------
// Input
// ---------------------------------------------------------------------------

unsigned PaziApp::current_index_from_y(double y) const {
    const int last =
        (mode_ == Mode::Time) ? static_cast<int>(nsub()) - 1 : static_cast<int>(nchan()) - 1;
    return static_cast<unsigned>(std::clamp(static_cast<int>(std::lround(y)), 0, last));
}

unsigned PaziApp::current_bin_from_x(double x) const {
    return static_cast<unsigned>(std::clamp(static_cast<int>(x * static_cast<double>(nbin())), 0,
                                            static_cast<int>(nbin()) - 1));
}

void PaziApp::reset_zoom() {
    zoomed_ = false;
    zoom_lo_ = 0.0;
    zoom_hi_ = 1.0;
    pending_valid_ = false;
    prune_pending_ = false;
}

void PaziApp::handle_key(char key, double x, double y) {
    switch (key) {
    case 'f':
    case 'F':
        mode_ = Mode::Freq;
        view_index_ = std::min(view_index_, nsub() - 1);
        reset_zoom();
        break;
    case 't':
    case 'T':
        mode_ = Mode::Time;
        view_index_ = std::min(view_index_, nchan() - 1);
        reset_zoom();
        break;
    case 'b':
    case 'B':
        mode_ = Mode::BinZap;
        view_index_ = std::min(view_index_, nsub() - 1);
        reset_zoom();
        break;
    case 'n':
    case 'N': {
        // Stepping implies the single-row view.
        integrate_all_ = false;
        const std::size_t limit = (mode_ == Mode::Time) ? nchan() : nsub();
        if (limit > 0) {
            view_index_ =
                (key == 'n') ? (view_index_ + 1) % limit : (view_index_ + limit - 1) % limit;
        }
        pending_valid_ = false;
        prune_pending_ = false;
        break;
    }
    case 'a':
    case 'A':
        if (mode_ == Mode::BinZap) {
            set_message("integrate-all applies to freq/time modes");
        } else {
            integrate_all_ = !integrate_all_;
            set_message(integrate_all_ ? (mode_ == Mode::Freq ? "freq: all subints integrated"
                                                              : "time: all channels integrated")
                                       : "single-row view");
        }
        break;
    case 'r':
    case 'R':
        reset_zoom();
        set_message("zoom reset");
        break;
    case 'c':
    case 'C':
        center_pulse();
        break;
    case 'd':
    case 'D':
        toggle_dedispersion();
        break;
    case 'm':
    case 'M':
        mow_lawn();
        break;
    case 'x':
    case 'X':
        prune_hedge(x, y);
        break;
    case 'z':
    case 'Z':
        // Keyboard alias for the zap click (the manual says "mark using
        // left click. Move mouse, press 'z'").
        handle_cursor(x, y, 'X');
        break;
    case 'u':
    case 'U':
        if (pending_valid_ || prune_pending_) {
            // pazi: first 'u' cancels the pending selection, the second
            // one actually undoes the last change.
            pending_valid_ = false;
            prune_pending_ = false;
            set_message("selection cancelled (press u again to undo)");
        } else {
            undo_last();
        }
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

void PaziApp::handle_cursor(double x, double y, char button) {
    // PGPLOT button codes: 'A' = left, 'D' = middle (X11 right), 'X' = other
    // (SDL right). Both 'D' and 'X' act as the zap click.
    const bool is_left = (button == 'A');
    const bool is_right = (button == 'D' || button == 'X');
    if (!is_left && !is_right) {
        handle_key(button, x, y);
        return;
    }
    double wx0 = 0.0, wx1 = 0.0, wy0 = 0.0, wy1 = 0.0;
    pg_->world_window(wx0, wx1, wy0, wy1);
    PHASAR_LOG_DEBUG("gui",
                     "psrpazi cursor x={:.4f} y={:.2f} btn='{}' ({}) window=[{:.2f},{:.2f}]"
                     "x[{:.2f},{:.2f}]",
                     x, y, button, is_left ? "left" : "right", wx0, wx1, wy0, wy1);

    if (mode_ == Mode::BinZap) {
        const unsigned bin = current_bin_from_x(x);
        if (is_left) {
            if (pending_valid_) {
                // Second left click: zoom to the selected phase range.
                const unsigned first =
                    std::min<unsigned>(static_cast<unsigned>(pending_value_), bin);
                const unsigned last =
                    std::max<unsigned>(static_cast<unsigned>(pending_value_), bin);
                pending_valid_ = false;
                if (first != last) {
                    zoom_lo_ = static_cast<double>(first) / static_cast<double>(nbin());
                    zoom_hi_ = static_cast<double>(last + 1) / static_cast<double>(nbin());
                    zoomed_ = true;
                    set_message("zoomed to phase range");
                }
            } else {
                pending_valid_ = true;
                pending_value_ = bin;
            }
        } else {
            const unsigned first =
                pending_valid_ ? std::min<unsigned>(static_cast<unsigned>(pending_value_), bin)
                               : bin;
            const unsigned last =
                pending_valid_ ? std::max<unsigned>(static_cast<unsigned>(pending_value_), bin)
                               : bin;
            zap_bins(static_cast<unsigned>(view_index_), first, last);
            pending_valid_ = false;
        }
        return;
    }

    // Phase-vs-frequency and phase-vs-time modes share the row code.
    const unsigned row = current_index_from_y(y);
    if (is_left) {
        if (pending_valid_) {
            const unsigned first = std::min<unsigned>(static_cast<unsigned>(pending_value_), row);
            const unsigned last = std::max<unsigned>(static_cast<unsigned>(pending_value_), row);
            pending_valid_ = false;
            if (first != last) {
                zoom_lo_ = static_cast<double>(first) - 0.5;
                zoom_hi_ = static_cast<double>(last) + 0.5;
                zoomed_ = true;
                set_message("zoomed to the selected rows");
            }
        } else {
            pending_valid_ = true;
            pending_value_ = row;
        }
        return;
    }

    const unsigned first =
        pending_valid_ ? std::min<unsigned>(static_cast<unsigned>(pending_value_), row) : row;
    const unsigned last =
        pending_valid_ ? std::max<unsigned>(static_cast<unsigned>(pending_value_), row) : row;
    if (mode_ == Mode::Freq) {
        zap_channels(first, last);
    } else {
        zap_subints(first, last);
    }
    pending_valid_ = false;
}

void PaziApp::print_usage() const {
    std::printf("\nA pazi-compatible program for zapping subints, channels and bins.\n"
                "Usage: psrpazi [options] filename\n\n"
                "Mouse and keyboard commands.\n"
                "  zoom:                      left click, then left click\n"
                "  reset zoom:                'r'\n"
                "  modes:                     'f' phase-vs-frequency, "
                "'t' phase-vs-time, 'b' binzap\n"
                "  next / previous view:      'n' / 'N'\n"
                "  integrate all:             'a' (freq: all subints; "
                "time: all channels)\n"
                "  centre pulse:              'c'\n"
                "  toggle dedispersion:       'd'\n"
                "  zap:                       right click (or 'z')\n"
                "  zap (multiple):            left click, then right click (or 'z')\n"
                "  undo last:                 'u'\n"
                "  In binzap mode:\n"
                "    mow the lawn:            'm'\n"
                "    prune the hedge:         'x' to start the box, 'x' to finish\n"
                "  save (<filename>.pazi):    's'\n"
                "  print paz command:         'p'\n"
                "  quit:                      'q'\n\n");
    std::fflush(stdout);
}

void PaziApp::print_paz_command() const {
    // Mirror pazi's print_command output. pazi only prints when some zap or
    // mow operation is pending; do the same.
    if (zap_channels_.empty() && zap_subints_.empty() && zap_bins_.empty() &&
        mowed_subints_.empty()) {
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
    for (int subint : mowed_subints_) {
        std::printf("-l %d ", subint);
    }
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
    set_message(group.label);
    undo_stack_.push_back(std::move(group));
    if (undo_stack_.size() > 64)
        undo_stack_.erase(undo_stack_.begin());
    invalidate_total();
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
    set_message(group.label);
    undo_stack_.push_back(std::move(group));
    if (undo_stack_.size() > 64)
        undo_stack_.erase(undo_stack_.begin());
    invalidate_total();
}

void PaziApp::zap_bins(unsigned subint, unsigned first_bin, unsigned last_bin) {
    // pazi zap_bins: measure the baseline window on the channel-scrunched
    // profile, then replace the selected bins of every profile (all pols and
    // channels) with that profile's mean over the window.
    const std::size_t nb = nbin();
    const std::size_t bin_lo = std::min<std::size_t>(first_bin, last_bin);
    const std::size_t bin_hi =
        std::min<std::size_t>(std::max<std::size_t>(first_bin, last_bin), nb - 1);

    std::vector<float> scrunched = scrunched_profile(subint);

    // Recompute the baseline on the scrunched profile as pazi does.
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
    set_message(group.label);
    undo_stack_.push_back(std::move(group));
    if (undo_stack_.size() > 64)
        undo_stack_.erase(undo_stack_.begin());
    invalidate_total();
}

void PaziApp::mow_lawn() {
    // pazi: can only mow lawn in binzap-subint mode.
    if (mode_ != Mode::BinZap) {
        set_message("mow: switch to binzap mode (b) first");
        std::fprintf(stderr, "psrpazi: can only mow lawn in binzap mode\n");
        return;
    }
    const std::size_t nb = nbin();
    const std::size_t half = median_half_window();

    // Find impulsive phase bins in the channel-scrunched profile: compare
    // the profile with its running median and flag |difference| > 4 sigma.
    std::vector<float> scrunched = scrunched_profile(static_cast<unsigned>(view_index_));
    std::vector<float> smoothed = median_smooth(scrunched.data(), nb, half);
    std::vector<float> difference(nb);
    for (std::size_t ib = 0; ib < nb; ++ib) {
        difference[ib] = scrunched[ib] - smoothed[ib];
    }
    const RobustStats stats = robust_stats(difference);
    if (stats.count < 10 || stats.sigma <= 0.0) {
        set_message("mow: no impulsive bins found");
        return;
    }
    std::vector<char> mask(nb, 0);
    std::size_t flagged = 0;
    for (std::size_t ib = 0; ib < nb; ++ib) {
        if (std::fabs(difference[ib] - stats.median) > kMowSigma * stats.sigma) {
            mask[ib] = 1;
            ++flagged;
        }
    }
    if (flagged == 0) {
        set_message("mow: no impulsive bins found");
        return;
    }
    apply_mask_replacement(static_cast<unsigned>(view_index_), mask,
                           "mow subint " + std::to_string(view_index_));
}

void PaziApp::prune_hedge(double x, double y) {
    // pazi: can only prune the hedge in binzap-subint mode. The first 'x'
    // marks one corner of a phase/flux box; the second applies it.
    if (mode_ != Mode::BinZap) {
        set_message("prune: switch to binzap mode (b) first");
        std::fprintf(stderr, "psrpazi: can only prune hedge in binzap mode\n");
        return;
    }
    const double px = std::clamp(x, 0.0, 1.0);
    if (!prune_pending_) {
        prune_pending_ = true;
        prune_x0_ = px;
        prune_y0_ = y;
        set_message("prune: box start set, press x again to finish");
        return;
    }

    const double x_lo = std::min(prune_x0_, px);
    const double x_hi = std::max(prune_x0_, px);
    const double y_lo = std::min(prune_y0_, y);
    const double y_hi = std::max(prune_y0_, y);
    prune_pending_ = false;

    // Select the bins whose displayed (baseline-subtracted) amplitude falls
    // inside the box.
    const std::size_t nb = nbin();
    std::vector<float> scrunched = scrunched_profile(static_cast<unsigned>(view_index_));
    std::vector<char> mask(nb, 0);
    const std::size_t bin_start =
        std::min<std::size_t>(static_cast<std::size_t>(x_lo * static_cast<double>(nb)), nb - 1);
    const std::size_t bin_end =
        std::min<std::size_t>(static_cast<std::size_t>(x_hi * static_cast<double>(nb)), nb - 1);
    std::size_t selected = 0;
    for (std::size_t ib = bin_start; ib <= bin_end; ++ib) {
        if (scrunched[ib] > y_lo && scrunched[ib] < y_hi) {
            mask[ib] = 1;
            ++selected;
        }
    }
    if (selected == 0) {
        set_message("prune: empty box, nothing selected");
        return;
    }
    apply_mask_replacement(static_cast<unsigned>(view_index_), mask,
                           "prune subint " + std::to_string(view_index_));
}

void PaziApp::apply_mask_replacement(unsigned subint, const std::vector<char>& mask,
                                     const std::string& label) {
    // pazi/Mower: for every channel and polarization, replace each masked bin
    // with smooth[bin] + (raw[random] - smooth[random]), where the random bin
    // is an unmasked baseline bin; this preserves the pulse shape while
    // drawing the replacement from the actual noise distribution.
    const std::size_t nb = nbin();
    const std::size_t half = median_half_window();

    std::vector<std::size_t> masked_bins;
    std::vector<std::size_t> baseline_bins;
    for (std::size_t ib = 0; ib < nb; ++ib) {
        if (mask[ib]) {
            masked_bins.push_back(ib);
        } else {
            baseline_bins.push_back(ib);
        }
    }
    if (masked_bins.empty() || baseline_bins.empty()) {
        set_message(label + ": nothing to replace");
        return;
    }

    UndoGroup group;
    group.label = label;
    std::size_t replaced = 0;
    for (std::size_t ic = 0; ic < nchan(); ++ic) {
        if (archive_.weight(subint, ic) <= 0.0f)
            continue;
        for (std::size_t ip = 0; ip < archive_.npol(); ++ip) {
            float* raw = archive_.profile_ptr(subint, ip, ic);
            std::vector<float> smoothed = median_smooth(raw, nb, half);
            for (std::size_t ib : masked_bins) {
                const std::size_t draw = baseline_bins[rng_() % baseline_bins.size()];
                const float replacement = smoothed[ib] + (raw[draw] - smoothed[draw]);
                UndoGroup::BinChange change;
                change.isub = subint;
                change.ichan = ic;
                change.pol = ip;
                change.bin0 = ib;
                change.old_values.push_back(raw[ib]);
                raw[ib] = replacement;
                group.bin_changes.push_back(std::move(change));
                ++replaced;
            }
        }
    }
    if (replaced == 0) {
        set_message(label + ": no valid profiles");
        return;
    }
    if (label.rfind("mow", 0) == 0) {
        add_unique(mowed_subints_, static_cast<int>(subint));
        group.added_mows.push_back(static_cast<int>(subint));
    }
    archive_.record_history("psrpazi", "{\"op\":\"mow\",\"subint\":" + std::to_string(subint) +
                                           ",\"bins\":" + std::to_string(masked_bins.size()) +
                                           ",\"cells\":" + std::to_string(replaced) + "}");
    PHASAR_LOG_INFO("gui", "psrpazi: {} ({} masked bins, {} cells)", label, masked_bins.size(),
                    replaced);
    set_message(label + ": " + std::to_string(masked_bins.size()) + " bins, " +
                std::to_string(replaced) + " cells");
    undo_stack_.push_back(std::move(group));
    if (undo_stack_.size() > 64)
        undo_stack_.erase(undo_stack_.begin());
    invalidate_total();
}

void PaziApp::center_pulse() {
    // pazi's centre_max_bin: rotate every profile so the peak of the total
    // profile sits at phase 0.5 (positive rotate_phase shifts the pulse to
    // earlier phase bins, hence peak/nbin - 0.5).
    if (total_dirty_) {
        rebuild_total();
    }
    const auto peak_it = std::max_element(total_profile_.begin(), total_profile_.end());
    const std::size_t peak = static_cast<std::size_t>(peak_it - total_profile_.begin());
    const double shift = static_cast<double>(peak) / static_cast<double>(nbin()) - 0.5;

    UndoGroup group;
    group.label = "centre pulse";
    group.phase_shift_turns = shift;
    ops::rotate_phase(archive_, shift, {}, false);
    archive_.record_history("psrpazi",
                            "{\"op\":\"centre\",\"shift_turns\":" + std::to_string(shift) + "}");
    PHASAR_LOG_INFO("gui",
                    "psrpazi: centred pulse (peak bin {} -> 0.5, shift "
                    "{:+.4f} turns)",
                    peak, shift);
    set_message("centred pulse (peak bin " + std::to_string(peak) + ")");
    undo_stack_.push_back(std::move(group));
    if (undo_stack_.size() > 64)
        undo_stack_.erase(undo_stack_.begin());
    invalidate_total();
}

void PaziApp::undo_last() {
    if (undo_stack_.empty()) {
        set_message("nothing to undo");
        std::fprintf(stderr, "psrpazi: nothing to undo\n");
        return;
    }
    UndoGroup group = std::move(undo_stack_.back());
    undo_stack_.pop_back();
    for (const auto& change : group.bin_changes) {
        float* prof = archive_.profile_ptr(change.isub, change.pol, change.ichan);
        for (std::size_t ib = 0; ib < change.old_values.size(); ++ib) {
            prof[change.bin0 + ib] = change.old_values[ib];
        }
    }
    for (const auto& change : group.weight_changes) {
        archive_.weight(change.isub, change.ichan) = change.old_weight;
    }
    if (group.phase_shift_turns) {
        ops::rotate_phase(archive_, -*group.phase_shift_turns, {}, false);
    }
    for (int value : group.added_channels)
        remove_value(zap_channels_, value);
    for (int value : group.added_subints)
        remove_value(zap_subints_, value);
    for (int value : group.added_bins)
        remove_value(zap_bins_, value);
    for (int value : group.added_mows)
        remove_value(mowed_subints_, value);

    PHASAR_LOG_INFO("gui", "psrpazi: undid '{}'", group.label);
    set_message("undid " + group.label);
    invalidate_total();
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
        set_message("dedispersed");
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
        set_message("dedispersion undone");
    }
    archive_.record_history("psrpazi", dedispersed_applied_ ? "{\"op\":\"dedisperse\"}"
                                                            : "{\"op\":\"dededisperse\"}");
    invalidate_total();
}

void PaziApp::save() {
    io::WriteOptions options;
    options.overwrite = true;
    io::save_archive(archive_, output_path_, options);
    PHASAR_LOG_INFO("gui", "psrpazi: saved {}", output_path_);
    set_message("saved " + basename_of(output_path_));
}

void PaziApp::set_message(std::string message) {
    message_ = std::move(message);
}

// ---------------------------------------------------------------------------
// Main loop
// ---------------------------------------------------------------------------

void PaziApp::run(plot::Pg& pg) {
    pg_ = &pg;
    while (running_) {
        draw();
        // Horizontal line in cursor mode (pazi's rubber band) so the user
        // sees exactly which row will be zapped; a vertical line indicates
        // the phase in binzap mode. posn = 0 keeps the pointer in place
        // (posn = 1, used by cpgcurs, warps it on every read).
        const int band_mode = (mode_ == Mode::BinZap) ? 6 : 5;
        const plot::Pg::Cursor cursor = pg.read_cursor(band_mode, 0);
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
