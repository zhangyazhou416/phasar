// psrgui — Dear ImGui + ImPlot interactive pulsar archive workbench.
//
// Replaces the legacy PGPLOT pazi / paas / pdmp interaction model with a
// modern GPU-accelerated desktop tool: 60fps dynamic-spectrum heatmaps with
// mouse-driven RFI flagging, real-time DM sweep preview, and scrunch
// operators backed by the same phasar::ops / phasar::rfi engine as the CLI.

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include <CLI/CLI.hpp>

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"
#include "phasar/core/log.hpp"
#include "phasar/io/codec.hpp"
#include "phasar/ops/baseline.hpp"
#include "phasar/ops/dispersion.hpp"
#include "phasar/ops/dm_search.hpp"
#include "phasar/ops/scrunch.hpp"
#include "phasar/rfi/mask.hpp"
#include "phasar/rfi/median_iqr.hpp"
#include "phasar/rfi/sum_threshold.hpp"

#include <imgui.h>
#include <implot.h>
#include <imgui_impl_sdl2.h>
#include <imgui_impl_opengl3.h>

#include <SDL.h>
#include <SDL_opengl.h>

#ifndef PHASAR_VERSION_STRING
#define PHASAR_VERSION_STRING "0.1.0"
#endif

namespace {

using namespace phasar;

/// Log configuration mirroring the CLI global options.
struct GuiOptions {
    bool        quiet     = false;
    int         verbosity = 0;
    bool        no_color  = false;
    std::string log_level;
    std::string log_file;
};

void apply_logging(const GuiOptions& opts) {
    phasar::log::Config cfg;
    cfg.color    = !opts.no_color;
    cfg.log_file = opts.log_file;
    if (opts.quiet) {
        cfg.default_level = phasar::log::Level::Error;
    } else if (opts.verbosity >= 2) {
        cfg.default_level = phasar::log::Level::Trace;
    } else if (opts.verbosity == 1) {
        cfg.default_level = phasar::log::Level::Debug;
    } else {
        cfg.default_level = phasar::log::Level::Info;
    }
    phasar::log::init(cfg);
    if (!opts.log_level.empty()) {
        phasar::log::configure_levels(opts.log_level);
    }
}

/// Snapshot of the archive state that the GUI panels render from. Rebuilt
/// after each mutating operation so the views always match the Archive.
struct ViewState {
    // Phase-integrated pulse profile (total intensity), one sample per bin.
    std::vector<float> profile;
    // Dynamic spectrum: [nsub, nchan] of per-cell RMS.
    std::vector<float> dyn_spectrum;
    std::size_t nsub  = 0;
    std::size_t npol  = 0;
    std::size_t nchan = 0;
    std::size_t nbin  = 0;
    double      centre_freq_mhz = 0.0;
    double      bandwidth_mhz   = 0.0;
    std::string source_name;
    bool        valid = false;
};

/// Robust color range for heatmaps: the [p_lo, p_hi] percentiles of the
/// data instead of raw min/max. Real observations often contain extreme
/// outliers (noisy band edges, strong RFI) that would otherwise crush the
/// whole image into one end of the colormap.
void robust_color_range(const std::vector<float>& data, double p_lo, double p_hi,
                        double& lo, double& hi) {
    std::vector<float> sorted;
    sorted.reserve(data.size());
    for (float v : data) {
        if (std::isfinite(v)) sorted.push_back(v);
    }
    if (sorted.empty()) {
        lo = 0.0;
        hi = 1.0;
        return;
    }
    std::sort(sorted.begin(), sorted.end());
    const auto at = [&](double q) {
        const std::size_t idx = static_cast<std::size_t>(
            std::clamp(q, 0.0, 1.0) * static_cast<double>(sorted.size() - 1));
        return static_cast<double>(sorted[idx]);
    };
    lo = at(p_lo);
    hi = at(p_hi);
    if (!(hi > lo)) hi = lo + 1.0;
}

/// Accumulate total intensity per (subint, chan) cell: pol 0 plus pol 1 for
/// Coherence/PPQQ archives (the AA+BB -> Stokes I convention), else pol 0.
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

void refresh_view(const Archive& arch, ViewState& view) {
    view.nsub  = arch.nsub();
    view.npol  = arch.npol();
    view.nchan = arch.nchan();
    view.nbin  = arch.nbin();
    view.centre_freq_mhz = arch.meta.centre_freq_mhz;
    view.bandwidth_mhz   = arch.meta.bandwidth_mhz;
    view.source_name     = arch.meta.source_name;
    view.valid = arch.has_data() && !arch.empty();
    if (!view.valid) return;

    // Phase-integrated total-intensity profile (weighted mean over all
    // non-zero-weight channels and subintegrations).
    if (view.profile.size() != view.nbin) view.profile.resize(view.nbin);
    std::fill(view.profile.begin(), view.profile.end(), 0.0f);
    double wsum = 0.0;
    for (std::size_t is = 0; is < view.nsub; ++is)
        for (std::size_t ic = 0; ic < view.nchan; ++ic) {
            const float w = arch.weight(is, ic);
            if (w <= 0.0f) continue;
            for (std::size_t ib = 0; ib < view.nbin; ++ib)
                view.profile[ib] += w * total_intensity_at(arch, is, ic, ib);
            wsum += static_cast<double>(w);
        }
    if (wsum > 0.0) {
        for (auto& v : view.profile) v = static_cast<float>(v / wsum);
        // Display-only baseline subtraction: the raw profile sits on a large
        // DC plateau that dwarfs the pulse.
        const auto base = ops::find_baseline(view.profile.data(), view.nbin, 0.15);
        for (auto& v : view.profile) v -= static_cast<float>(base.mean);
    }

    // Dynamic spectrum: per-cell profile RMS.
    if (view.dyn_spectrum.size() != view.nsub * view.nchan)
        view.dyn_spectrum.resize(view.nsub * view.nchan);
    for (std::size_t is = 0; is < view.nsub; ++is)
        for (std::size_t ic = 0; ic < view.nchan; ++ic) {
            // Per-cell integrated S/N, matching PSRCHIVE's "Dynamic S/N
            // spectrum" (DynamicSNSpectrumPlot) rather than a raw RMS.
            float cell_snr = 0.0f;
            if (arch.weight(is, ic) > 0.0f) {
                std::vector<float> cell(view.nbin);
                for (std::size_t ib = 0; ib < view.nbin; ++ib)
                    cell[ib] = total_intensity_at(arch, is, ic, ib);
                const auto st = ops::compute_profile_stats(cell.data(), view.nbin);
                cell_snr = static_cast<float>(st.snr);
            }
            // Source layout: [subint][channel]. The display-layer row flip
            // required by ImPlot's hardcoded reverse_y happens only in the
            // dynspec panel when building the transposed heatmap array.
            view.dyn_spectrum[is * view.nchan + ic] = cell_snr;
        }
}

/// Load the per-channel pulse profile for display in the "channel slice"
/// popup. Called when the user clicks a channel in the freq-phase panel.
std::vector<float> load_channel_slice(const Archive& arch, std::size_t ichan) {
    std::vector<float> slice(arch.nbin(), 0.0f);
    if (ichan >= arch.nchan()) return slice;
    double wsum = 0.0;
    for (std::size_t is = 0; is < arch.nsub(); ++is) {
        const float w = arch.weight(is, ichan);
        if (w <= 0.0f) continue;
        const float* p = arch.profile_ptr(is, 0, ichan);
        for (std::size_t ib = 0; ib < arch.nbin(); ++ib)
            slice[ib] += w * p[ib];
        wsum += static_cast<double>(w);
    }
    if (wsum > 0.0)
        for (auto& v : slice) v = static_cast<float>(v / wsum);
    return slice;
}

} // namespace

int main(int argc, char** argv) {
    CLI::App app{"psrgui — Interactive pulsar archive workbench", "psrgui"};
    GuiOptions global;
    app.set_version_flag("-V,--version",
                         std::string("psrgui (phasar ") + PHASAR_VERSION_STRING + ")");
    app.add_flag("-q,--quiet", global.quiet, "Only print errors to stderr");
    app.add_flag("-v,--verbose", global.verbosity, "Increase verbosity");
    app.add_option("--log-level", global.log_level, "Log level spec");
    app.add_option("--log-file", global.log_file, "Also write logs to a file");
    app.add_flag("--no-color", global.no_color, "Disable colored stderr logs");

    std::string file;
    app.add_option("file", file, "Input archive file")->required();

    try {
        app.parse(argc, argv);
        apply_logging(global);

        const auto registry = io::CodecRegistry::create_default();
        auto arch = std::make_shared<Archive>(registry.load(file));
        arch->validate();
        PHASAR_LOG_INFO("gui", "Loaded {}: shape=({}, {}, {}, {})",
                        file, arch->nsub(), arch->npol(), arch->nchan(), arch->nbin());

        ViewState view;
        refresh_view(*arch, view);

        // ---- SDL2 + OpenGL3 window ------------------------------------------
        if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) != 0)
            PHASAR_THROW(IoError, "SDL_Init failed: {}", SDL_GetError());
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
        SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);

        SDL_Window* window = SDL_CreateWindow(
            ("psrgui — " + arch->meta.source_name).c_str(),
            SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
            1280, 800,
            SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
        if (window == nullptr) {
            SDL_Quit();
            PHASAR_THROW(IoError, "SDL_CreateWindow failed: {}", SDL_GetError());
        }
        SDL_GLContext gl_ctx = SDL_GL_CreateContext(window);
        SDL_GL_MakeCurrent(window, gl_ctx);
        SDL_GL_SetSwapInterval(1);

        // ---- Dear ImGui context ---------------------------------------------
        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImPlot::CreateContext();
        ImGui::StyleColorsDark();

        // Register PSRCHIVE's "heat" colormap (pgplot::ColourMap::Heat),
        // the default used by pazi/psrplot image plots. Five anchor stops,
        // linearly interpolated exactly like cpgctab:
        //   l = {0.0, 0.2, 0.4, 0.6, 1.0}
        //   R = {0.0, 0.5, 1.0, 1.0, 1.0}
        //   G = {0.0, 0.0, 0.5, 1.0, 1.0}
        //   B = {0.0, 0.0, 0.0, 0.3, 1.0}
        constexpr int kHeatSize = 256;
        static constexpr float heat_l[] = {0.0f, 0.2f, 0.4f, 0.6f, 1.0f};
        static constexpr float heat_r[] = {0.0f, 0.5f, 1.0f, 1.0f, 1.0f};
        static constexpr float heat_g[] = {0.0f, 0.0f, 0.5f, 1.0f, 1.0f};
        static constexpr float heat_b[] = {0.0f, 0.0f, 0.0f, 0.3f, 1.0f};
        const auto heat_lookup = [](const float table[5], double x) {
            if (x <= heat_l[0]) return table[0];
            for (int k = 1; k < 5; ++k) {
                if (x <= heat_l[k]) {
                    const double t = (x - heat_l[k - 1]) / (heat_l[k] - heat_l[k - 1]);
                    return static_cast<float>(table[k - 1] +
                                              t * (table[k] - table[k - 1]));
                }
            }
            return table[4];
        };
        std::vector<ImVec4> heat_table(static_cast<std::size_t>(kHeatSize));
        for (int i = 0; i < kHeatSize; ++i) {
            const double x = static_cast<double>(i) / static_cast<double>(kHeatSize - 1);
            heat_table[static_cast<std::size_t>(i)] =
                ImVec4(heat_lookup(heat_r, x), heat_lookup(heat_g, x),
                       heat_lookup(heat_b, x), 1.0f);
        }
        const ImPlotColormap afmhot =
            ImPlot::AddColormap("PSRCHIVE heat", heat_table.data(), kHeatSize);
        ImGui::GetIO().IniFilename = nullptr;
        ImGui_ImplSDL2_InitForOpenGL(window, gl_ctx);
        ImGui_ImplOpenGL3_Init("#version 130");

        // ---- Undo stack -------------------------------------------------------
        std::vector<std::vector<float>> undo_weights;
        constexpr std::size_t kMaxUndoDepth = 32;
        auto push_undo = [&]() {
            if (undo_weights.size() >= kMaxUndoDepth)
                undo_weights.erase(undo_weights.begin());
            undo_weights.push_back(arch->weights);
        };
        auto undo = [&]() -> bool {
            if (undo_weights.empty()) return false;
            arch->weights = undo_weights.back();
            undo_weights.pop_back();
            return true;
        };

        // ---- Interaction state ------------------------------------------------
        std::string status      = "Ready";
        std::size_t slice_chan  = 0;     // Channel selected in freq-phase panel
        bool        show_slice  = false;
        // Rectangular drag-selection on the dynamic-spectrum panel:
        // pazi-style rubber-band RFI flagging.
        bool drag_selecting   = false;
        int  drag_start_sub   = 0;
        int  drag_start_chan  = 0;
        int  drag_end_sub     = 0;
        int  drag_end_chan    = 0;
        // Single-subint / single-channel phase views (pazi PhaseVsFrequency
        // and PhaseVsTime each display one slice, not an average).
        std::size_t view_subint = 0;   // freq-phase: subint shown
        std::size_t view_chan   = 0;   // time-phase: channel shown
        // Phase-range (bin) zap selection on the phase panels.
        bool binzap_selecting = false;
        int  bz_panel  = 0;            // 1 = freq-phase, 2 = time-phase
        int  bz_bin0   = 0;
        int  bz_bin1   = 0;
        int  bz_row0   = 0;
        int  bz_row1   = 0;
        double      dm_preview  = 0.0;   // DM slider value for live preview
        bool        dm_dirty    = false;
        std::vector<float> dm_preview_profile;  // Profile at dm_preview

        // pazi zap_bins semantics: replace phase bins [b0..b1] with each
        // profile's own off-pulse baseline mean (NOT zero) over the given
        // (subint, channel) rows and all polarizations.
        auto zap_phase_bins = [&](int sub0, int sub1, int ch0, int ch1,
                                  int bin0, int bin1) {
            const int         npol_i = static_cast<int>(arch->npol());
            const std::size_t nbin   = arch->nbin();
            const int b_lo = std::max(0, bin0);
            const int b_hi = std::min(bin1, static_cast<int>(nbin) - 1);
            for (int is = sub0; is <= sub1; ++is) {
                for (int ic = ch0; ic <= ch1; ++ic) {
                    if (arch->weight(static_cast<std::size_t>(is),
                                     static_cast<std::size_t>(ic)) <= 0.0f) {
                        continue;
                    }
                    for (int ip = 0; ip < npol_i; ++ip) {
                        float* prof = arch->profile_ptr(static_cast<std::size_t>(is),
                                                        static_cast<std::size_t>(ip),
                                                        static_cast<std::size_t>(ic));
                        const auto  base = ops::find_baseline(prof, nbin, 0.15);
                        const float fill = static_cast<float>(base.mean);
                        for (int ib = b_lo; ib <= b_hi; ++ib) {
                            prof[ib] = fill;
                        }
                    }
                }
            }
        };

        // Re-derive the preview profile from the ORIGINAL archive + a trial DM.
        auto update_dm_preview = [&]() {
            // Work on a copy: pscrunch to intensity, dedisperse with trial DM.
            Archive preview = *arch;
            ops::DedisperseOptions dopt;
            dopt.dm = dm_preview;
            dopt.record_history = false;
            ops::dedisperse(preview, dopt);
            ops::FscrunchOptions fopt;
            fopt.record_history = false;
            ops::fscrunch(preview, fopt);
            ops::TscrunchOptions topt;
            topt.record_history = false;
            ops::tscrunch(preview, topt);
            // Total intensity (AA+BB when applicable) with the same
            // display-only baseline subtraction as the archive profile, so the
            // overlay shares identical units and aligns with the curve.
            dm_preview_profile.resize(preview.nbin());
            for (std::size_t ib = 0; ib < preview.nbin(); ++ib)
                dm_preview_profile[ib] = total_intensity_at(preview, 0, 0, ib);
            const auto preview_base =
                ops::find_baseline(dm_preview_profile.data(), preview.nbin(), 0.15);
            for (auto& v : dm_preview_profile) v -= static_cast<float>(preview_base.mean);
        };

        // ==================================================================
        // Main loop
        // ==================================================================
        bool running = true;
        while (running) {
            SDL_Event event;
            while (SDL_PollEvent(&event)) {
                ImGui_ImplSDL2_ProcessEvent(&event);
                if (event.type == SDL_QUIT) running = false;
                if (event.type == SDL_WINDOWEVENT &&
                    event.window.event == SDL_WINDOWEVENT_CLOSE &&
                    event.window.windowID == SDL_GetWindowID(window))
                    running = false;
                // Ctrl+Z undo
                if (event.type == SDL_KEYDOWN &&
                    (event.key.keysym.mod & KMOD_CTRL) &&
                    event.key.keysym.sym == SDLK_z) {
                    if (undo()) {
                        refresh_view(*arch, view);
                        status = "Undo";
                    }
                }
            }

            // ---- New frame ----------------------------------------------------
            ImGui_ImplOpenGL3_NewFrame();
            ImGui_ImplSDL2_NewFrame();
            ImGui::NewFrame();

            const ImGuiViewport* vp = ImGui::GetMainViewport();
            ImGui::SetNextWindowPos(vp->Pos);
            ImGui::SetNextWindowSize(vp->Size);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
            ImGui::Begin("##workbench", nullptr,
                         ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize |
                             ImGuiWindowFlags_NoMove |
                             ImGuiWindowFlags_NoBringToFrontOnFocus |
                             ImGuiWindowFlags_NoSavedSettings |
                             ImGuiWindowFlags_MenuBar);

            // ================================================================
            // Menu bar
            // ================================================================
            if (ImGui::BeginMenuBar()) {
                if (ImGui::BeginMenu("File")) {
                    if (ImGui::MenuItem("Save (int16)", "Ctrl+S")) {
                        io::WriteOptions wopt;
                        wopt.overwrite = true;
                        registry.save(*arch, file, "psrfits", wopt);
                        status = "Saved to " + file;
                    }
                    if (ImGui::MenuItem("Save As float32...", nullptr)) {
                        const std::string f32path = file + ".f32";
                        io::WriteOptions wopt;
                        wopt.overwrite = true;
                        wopt.storage   = io::WriteOptions::StorageType::Float32;
                        registry.save(*arch, f32path, "psrfits", wopt);
                        status = "Saved to " + f32path;
                    }
                    ImGui::Separator();
                    if (ImGui::MenuItem("Quit")) running = false;
                    ImGui::EndMenu();
                }
                if (ImGui::BeginMenu("RFI")) {
                    if (ImGui::MenuItem("IQR zap (thr=3.0)", nullptr, false, view.valid)) {
                        push_undo();
                        rfi::IqrZapOptions opt;
                        opt.threshold = 3.0;
                        rfi::zap_iqr(*arch, opt);
                        refresh_view(*arch, view);
                        status = "IQR zap applied";
                    }
                    if (ImGui::MenuItem("Median zap (win=11, thr=4.0)", nullptr, false, view.valid)) {
                        push_undo();
                        rfi::MedianZapOptions opt;
                        rfi::zap_median(*arch, opt);
                        refresh_view(*arch, view);
                        status = "Median zap applied";
                    }
                    if (ImGui::MenuItem("SumThreshold (thr=6.0)", nullptr, false, view.valid)) {
                        push_undo();
                        rfi::SumThresholdOptions opt;
                        rfi::zap_sum_threshold(*arch, opt);
                        refresh_view(*arch, view);
                        status = "SumThreshold applied";
                    }
                    ImGui::Separator();
                    if (ImGui::MenuItem("Flag ALL channels", nullptr, false, view.valid)) {
                        push_undo();
                        for (std::size_t is = 0; is < arch->nsub(); ++is)
                            for (std::size_t ic = 0; ic < arch->nchan(); ++ic)
                                arch->weight(is, ic) = 0.0f;
                        refresh_view(*arch, view);
                        status = "All channels flagged";
                    }
                    if (ImGui::MenuItem("Unflag ALL channels", nullptr, false, view.valid)) {
                        push_undo();
                        for (std::size_t is = 0; is < arch->nsub(); ++is)
                            for (std::size_t ic = 0; ic < arch->nchan(); ++ic)
                                arch->weight(is, ic) = 1.0f;
                        refresh_view(*arch, view);
                        status = "All channels unflagged";
                    }
                    ImGui::Separator();
                    if (ImGui::MenuItem("Undo (Ctrl+Z)", nullptr, false, !undo_weights.empty())) {
                        if (undo()) {
                            refresh_view(*arch, view);
                            status = "Undo";
                        }
                    }
                    ImGui::EndMenu();
                }
                if (ImGui::BeginMenu("Ops")) {
                    if (ImGui::MenuItem("Dedisperse (state.dm)", nullptr, false, view.valid)) {
                        push_undo();
                        ops::dedisperse(*arch);
                        refresh_view(*arch, view);
                        status = "Dedispersed";
                    }
                    if (ImGui::MenuItem("Fscrunch all", nullptr, false, view.valid)) {
                        push_undo();
                        ops::fscrunch(*arch, 0);
                        refresh_view(*arch, view);
                        status = "Frequency scrunched";
                    }
                    if (ImGui::MenuItem("Tscrunch all", nullptr, false, view.valid)) {
                        push_undo();
                        ops::tscrunch(*arch, 0);
                        refresh_view(*arch, view);
                        status = "Time scrunched";
                    }
                    if (ImGui::MenuItem("Pscrunch", nullptr, false, view.valid)) {
                        push_undo();
                        ops::pscrunch(*arch);
                        refresh_view(*arch, view);
                        status = "Polarization scrunched";
                    }
                    ImGui::EndMenu();
                }
                ImGui::EndMenuBar();
            }

            // ================================================================
            // Status bar
            // ================================================================
            ImGui::TextUnformatted(status.c_str());
            ImGui::SameLine(500);
            if (view.valid) {
                const auto zap_mask = rfi::TimeFrequencyMask::from_archive(*arch);
                ImGui::Text("%s | (%zu,%zu,%zu,%zu) | f=%.1f | zapped=%.1f%%",
                            view.source_name.c_str(), view.nsub, view.npol,
                            view.nchan, view.nbin, view.centre_freq_mhz,
                            100.0 * zap_mask.flagged_fraction());
            }

            // ================================================================
            // DM sweep panel (left sidebar)
            // ================================================================
            if (view.valid && arch->npol() >= 1) {
                ImGui::BeginChild("##sidebar", ImVec2(220, 0), ImGuiChildFlags_Border);

                ImGui::Text("DM Sweep Preview");
                ImGui::Separator();

                ImGui::Text("DM: %.4f pc/cm^3", dm_preview);
                if (ImGui::SliderFloat("##dm_slider",
                                       reinterpret_cast<float*>(&dm_preview),
                                       0.0f, 200.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp)) {
                    dm_dirty = true;
                }
                if (ImGui::Button("Update Preview")) dm_dirty = true;
                ImGui::SameLine();
                if (ImGui::Button("Apply to Archive")) {
                    push_undo();
                    arch->state.dm = dm_preview;
                    ops::DedisperseOptions dopt;
                    dopt.dm = dm_preview;
                    ops::dedisperse(*arch, dopt);
                    refresh_view(*arch, view);
                    status = "Dedispersed with DM=" + std::to_string(dm_preview);
                }

                if (dm_dirty || dm_preview_profile.empty()) {
                    update_dm_preview();
                    dm_dirty = false;
                }

                ImGui::Separator();
                ImGui::Text("RFI Tools");
                ImGui::Text("Selected channel: %zu", slice_chan);
                if (ImGui::Button("Flag This Channel")) {
                    push_undo();
                    for (std::size_t is = 0; is < arch->nsub(); ++is)
                        arch->weight(is, slice_chan) = 0.0f;
                    refresh_view(*arch, view);
                    status = "Flagged channel " + std::to_string(slice_chan);
                }
                if (ImGui::Button("Unflag channel")) {
                    push_undo();
                    for (std::size_t is = 0; is < arch->nsub(); ++is)
                        arch->weight(is, slice_chan) = 1.0f;
                    refresh_view(*arch, view);
                    status = "Unflagged channel " + std::to_string(slice_chan);
                }

                ImGui::Separator();
                ImGui::Text("Phase Views");
                if (view.nsub > 0 && view_subint >= view.nsub)
                    view_subint = view.nsub - 1;
                if (view.nchan > 0 && view_chan >= view.nchan)
                    view_chan = view.nchan - 1;
                {
                    int vs = static_cast<int>(view_subint);
                    if (ImGui::SliderInt("Subint##freq_view", &vs, 0,
                                         static_cast<int>(view.nsub) - 1)) {
                        view_subint = static_cast<std::size_t>(
                            std::clamp(vs, 0, static_cast<int>(view.nsub) - 1));
                    }
                    int vc = static_cast<int>(view_chan);
                    if (ImGui::SliderInt("Channel##time_view", &vc, 0,
                                         static_cast<int>(view.nchan) - 1)) {
                        view_chan = static_cast<std::size_t>(
                            std::clamp(vc, 0, static_cast<int>(view.nchan) - 1));
                    }
                }

                ImGui::Separator();
                ImGui::Text("Controls:");
                ImGui::BulletText("Freq-phase: double-click selects a channel");
                ImGui::BulletText("Dyn spec: click toggles, drag flags a box");
                ImGui::BulletText("Phase panels: drag zaps a phase range");
                ImGui::BulletText("Ctrl+Z undo");
                ImGui::BulletText("Menu bar for RFI/Ops");

                ImGui::EndChild();
                ImGui::SameLine();
            }

            // ================================================================
            // Main panel area: pazi-style heatmap layout
            // ================================================================
            std::vector<float> phases;
            if (view.valid) {
                phases.resize(view.nbin);
                for (std::size_t i = 0; i < view.nbin; ++i)
                    phases[i] = static_cast<float>(i) / static_cast<float>(view.nbin);

                if (ImPlot::BeginSubplots("##panels", 2, 2,
                                          ImGui::GetContentRegionAvail(),
                                          ImPlotSubplotFlags_NoTitle)) {

                    // --- Panel 1: Integrated profile + DM preview overlay ------
                    if (ImPlot::BeginPlot("##profile")) {
                        ImPlot::SetupAxes("Phase", "Flux",
                                          ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_AutoFit);
                        ImPlot::SetupAxisLimits(ImAxis_X1, 0.0, 1.0, ImPlotCond_Always);
                        ImPlot::PlotLine("##arch", phases.data(), view.profile.data(),
                                         static_cast<int>(view.nbin));
                        if (!dm_preview_profile.empty() &&
                            dm_preview_profile.size() == view.nbin) {
                            ImPlot::SetNextLineStyle(ImVec4(1.0f, 0.6f, 0.2f, 0.8f));
                            ImPlot::PlotLine("##dm_preview", phases.data(),
                                             dm_preview_profile.data(),
                                             static_cast<int>(view.nbin));
                        }
                        ImPlot::EndPlot();
                    }

                    // --- Panel 2: Frequency vs Phase (single subint) ------------
                    // pazi's PhaseVsFrequency displays ONE subint (selectable in
                    // the sidebar), so per-bin noise is visible instead of an
                    // average over all subintegrations.
                    if (ImPlot::BeginPlot("##freqphase")) {
                        static std::vector<float> fp_data;
                        fp_data.assign(view.nchan * view.nbin, 0.0f);
                        // ImPlot draws heatmap row 0 at the TOP (reverse_y is
                        // hardcoded), so store channel i in row (nchan-1-i).
                        const std::size_t fp_row_base = view.nchan - 1;
                        for (std::size_t ic = 0; ic < view.nchan; ++ic) {
                            const std::size_t fp_row = fp_row_base - ic;
                            float* row = &fp_data[fp_row * view.nbin];
                            if (arch->weight(view_subint, ic) <= 0.0f) {
                                continue;  // zapped channel -> flat zero row (pazi)
                            }
                            for (std::size_t ib = 0; ib < view.nbin; ++ib)
                                row[ib] = total_intensity_at(*arch, view_subint, ic, ib);
                            // Display-only baseline removal (pazi RemoveBaseline::Each).
                            const auto base = ops::find_baseline(row, view.nbin, 0.15);
                            for (std::size_t ib = 0; ib < view.nbin; ++ib)
                                row[ib] -= static_cast<float>(base.mean);
                        }

                        ImPlot::SetupAxes("Phase", "Channel", 0, 0);
                        ImPlot::SetupAxisLimits(ImAxis_X1, 0.0, 1.0, ImPlotCond_Always);
                        ImPlot::SetupAxisLimits(ImAxis_Y1, -0.5,
                                                static_cast<double>(view.nchan) - 0.5,
                                                ImPlotCond_Always);
                        // pazi scaling: full min/max of the baseline-subtracted
                        // image (zapped rows are zeros and participate too).
                        double fp_lo = 0.0, fp_hi = 1.0;
                        robust_color_range(fp_data, 0.0, 1.0, fp_lo, fp_hi);
                        ImPlot::PushColormap(afmhot);
                        ImPlot::PlotHeatmap("##fp", fp_data.data(),
                                            static_cast<int>(view.nchan),
                                            static_cast<int>(view.nbin),
                                            fp_lo, fp_hi, nullptr,
                                            ImPlotPoint(0.0, -0.5),
                                            ImPlotPoint(1.0,
                                                        static_cast<double>(view.nchan) - 0.5));
                        ImPlot::PopColormap();

                        // Interaction:
                        //   double-click  -> select channel slice popup
                        //   drag          -> zap a phase range (binzap)
                        const int nbin_i  = static_cast<int>(view.nbin);
                        const int nchan_i = static_cast<int>(view.nchan);
                        if (ImPlot::IsPlotHovered() && !drag_selecting) {
                            ImPlotPoint mouse = ImPlot::GetPlotMousePos();
                            const int hb = std::clamp(
                                static_cast<int>(mouse.x * static_cast<double>(nbin_i)),
                                0, nbin_i - 1);
                            const int hc = std::clamp(static_cast<int>(mouse.y + 0.5),
                                                      0, nchan_i - 1);
                            ImGui::SetTooltip("chan=%d bin=%d\n(subint %zu shown)",
                                              hc, hb, view_subint);
                            if (ImGui::IsMouseDoubleClicked(0)) {
                                slice_chan = static_cast<std::size_t>(hc);
                                show_slice = true;
                                status = "Selected channel " + std::to_string(slice_chan);
                            } else if (ImGui::IsMouseClicked(0)) {
                                binzap_selecting = true;
                                bz_panel = 1;
                                bz_bin0 = bz_bin1 = hb;
                                bz_row0 = bz_row1 = hc;
                            }
                            if (binzap_selecting && bz_panel == 1 &&
                                ImGui::IsMouseDown(0)) {
                                bz_bin1 = hb;
                                bz_row1 = hc;
                            }
                        }
                        if (binzap_selecting && bz_panel == 1 &&
                            ImGui::IsMouseReleased(0)) {
                            binzap_selecting = false;
                            const int b0 = std::min(bz_bin0, bz_bin1);
                            const int b1 = std::max(bz_bin0, bz_bin1);
                            const int r0 = std::min(bz_row0, bz_row1);
                            const int r1 = std::max(bz_row0, bz_row1);
                            if (b1 - b0 >= 1) {
                                push_undo();
                                zap_phase_bins(static_cast<int>(view_subint),
                                               static_cast<int>(view_subint),
                                               r0, r1, b0, b1);
                                refresh_view(*arch, view);
                                status = "Zapped bins " + std::to_string(b0) + "-" +
                                         std::to_string(b1) + " (subint " +
                                         std::to_string(view_subint) + ", " +
                                         std::to_string(r1 - r0 + 1) + " chan)";
                            }
                        }
                        if (binzap_selecting && bz_panel == 1) {
                            ImDrawList* draw = ImPlot::GetPlotDrawList();
                            ImPlot::PushPlotClipRect();
                            const ImPlotPoint p0(
                                static_cast<double>(std::min(bz_bin0, bz_bin1)) / nbin_i,
                                std::min(bz_row0, bz_row1) - 0.5);
                            const ImPlotPoint p1(
                                static_cast<double>(std::max(bz_bin0, bz_bin1) + 1) / nbin_i,
                                std::max(bz_row0, bz_row1) + 0.5);
                            draw->AddRect(ImPlot::PlotToPixels(p0), ImPlot::PlotToPixels(p1),
                                          IM_COL32(255, 255, 0, 220), 0.0f, 0, 2.0f);
                            ImPlot::PopPlotClipRect();
                        }
                        ImPlot::EndPlot();
                    }

                    // --- Panel 3: Time vs Phase (single channel) ----------------
                    // pazi's PhaseVsTime displays ONE channel (selectable in the
                    // sidebar).
                    if (ImPlot::BeginPlot("##timephase")) {
                        static std::vector<float> tp_data;
                        tp_data.assign(view.nsub * view.nbin, 0.0f);
                        const std::size_t tp_row_base = view.nsub - 1;
                        for (std::size_t is = 0; is < view.nsub; ++is) {
                            const std::size_t tp_row = tp_row_base - is;
                            float* row = &tp_data[tp_row * view.nbin];
                            if (arch->weight(is, view_chan) <= 0.0f) {
                                continue;  // zapped subint -> flat zero row
                            }
                            for (std::size_t ib = 0; ib < view.nbin; ++ib)
                                row[ib] = total_intensity_at(*arch, is, view_chan, ib);
                            const auto base = ops::find_baseline(row, view.nbin, 0.15);
                            for (std::size_t ib = 0; ib < view.nbin; ++ib)
                                row[ib] -= static_cast<float>(base.mean);
                        }

                        ImPlot::SetupAxes("Phase", "Subint", 0, 0);
                        ImPlot::SetupAxisLimits(ImAxis_X1, 0.0, 1.0, ImPlotCond_Always);
                        ImPlot::SetupAxisLimits(ImAxis_Y1, -0.5,
                                                static_cast<double>(view.nsub) - 0.5,
                                                ImPlotCond_Always);
                        double tp_lo = 0.0, tp_hi = 1.0;
                        robust_color_range(tp_data, 0.0, 1.0, tp_lo, tp_hi);
                        ImPlot::PushColormap(afmhot);
                        ImPlot::PlotHeatmap("##tp", tp_data.data(),
                                            static_cast<int>(view.nsub),
                                            static_cast<int>(view.nbin),
                                            tp_lo, tp_hi, nullptr,
                                            ImPlotPoint(0.0, -0.5),
                                            ImPlotPoint(1.0,
                                                        static_cast<double>(view.nsub) - 0.5));
                        ImPlot::PopColormap();

                        // Drag: zap a phase range for the selected subint rows
                        // (all channels, matching pazi's prune-the-hedge scope).
                        const int nbin_i = static_cast<int>(view.nbin);
                        const int nsub_i = static_cast<int>(view.nsub);
                        if (ImPlot::IsPlotHovered() && !drag_selecting) {
                            ImPlotPoint mouse = ImPlot::GetPlotMousePos();
                            const int hb = std::clamp(
                                static_cast<int>(mouse.x * static_cast<double>(nbin_i)),
                                0, nbin_i - 1);
                            const int hs = std::clamp(static_cast<int>(mouse.y + 0.5),
                                                      0, nsub_i - 1);
                            ImGui::SetTooltip("subint=%d bin=%d\n(channel %zu shown)",
                                              hs, hb, view_chan);
                            if (ImGui::IsMouseClicked(0)) {
                                binzap_selecting = true;
                                bz_panel = 2;
                                bz_bin0 = bz_bin1 = hb;
                                bz_row0 = bz_row1 = hs;
                            }
                            if (binzap_selecting && bz_panel == 2 &&
                                ImGui::IsMouseDown(0)) {
                                bz_bin1 = hb;
                                bz_row1 = hs;
                            }
                        }
                        if (binzap_selecting && bz_panel == 2 &&
                            ImGui::IsMouseReleased(0)) {
                            binzap_selecting = false;
                            const int b0 = std::min(bz_bin0, bz_bin1);
                            const int b1 = std::max(bz_bin0, bz_bin1);
                            const int s0 = std::min(bz_row0, bz_row1);
                            const int s1 = std::max(bz_row0, bz_row1);
                            if (b1 - b0 >= 1) {
                                push_undo();
                                zap_phase_bins(s0, s1, 0,
                                               static_cast<int>(view.nchan) - 1,
                                               b0, b1);
                                refresh_view(*arch, view);
                                status = "Zapped bins " + std::to_string(b0) + "-" +
                                         std::to_string(b1) + " (" +
                                         std::to_string(s1 - s0 + 1) + " subint)";
                            }
                        }
                        if (binzap_selecting && bz_panel == 2) {
                            ImDrawList* draw = ImPlot::GetPlotDrawList();
                            ImPlot::PushPlotClipRect();
                            const ImPlotPoint p0(
                                static_cast<double>(std::min(bz_bin0, bz_bin1)) / nbin_i,
                                std::min(bz_row0, bz_row1) - 0.5);
                            const ImPlotPoint p1(
                                static_cast<double>(std::max(bz_bin0, bz_bin1) + 1) / nbin_i,
                                std::max(bz_row0, bz_row1) + 0.5);
                            draw->AddRect(ImPlot::PlotToPixels(p0), ImPlot::PlotToPixels(p1),
                                          IM_COL32(255, 255, 0, 220), 0.0f, 0, 2.0f);
                            ImPlot::PopPlotClipRect();
                        }
                        ImPlot::EndPlot();
                    }

                    // --- Panel 4: Dynamic spectrum heatmap ----------------------
                    // Axes: X = subint (time), Y = channel (frequency).
                    if (ImPlot::BeginPlot("##dynspec")) {
                        ImPlot::SetupAxes("Subint", "Channel", 0, 0);
                        ImPlot::SetupAxisLimits(ImAxis_X1, -0.5,
                                                static_cast<double>(view.nsub) - 0.5,
                                                ImPlotCond_Always);
                        ImPlot::SetupAxisLimits(ImAxis_Y1, -0.5,
                                                static_cast<double>(view.nchan) - 0.5,
                                                ImPlotCond_Always);
                        // Heatmap layout: rows -> Y (channel), cols -> X (subint).
                        // ImPlot draws data row 0 at the TOP (reverse_y is
                        // hardcoded), so channel i is stored in row
                        // (nchan-1-i) to keep image, axis labels and the
                        // mouse->cell mapping consistent.
                        //
                        // pazi-style zapped rendering: derive the colour range
                        // from VALID cells only (so the remaining data keeps
                        // its contrast) and draw flagged cells as a flat
                        // mid-tone band instead of a black hole.
                        static std::vector<float> ds_display;
                        ds_display.resize(view.nsub * view.nchan);
                        std::vector<float> ds_valid;
                        ds_valid.reserve(ds_display.size());
                        for (std::size_t ic = 0; ic < view.nchan; ++ic) {
                            const std::size_t row = view.nchan - 1 - ic;
                            for (std::size_t is = 0; is < view.nsub; ++is) {
                                // Source layout is [subint][channel]; display
                                // layout is [channel_row][subint_col].
                                const float value =
                                    view.dyn_spectrum[is * view.nchan + ic];
                                const std::size_t idx = row * view.nsub + is;
                                if (arch->weight(is, ic) > 0.0f) {
                                    ds_display[idx] = value;
                                    ds_valid.push_back(value);
                                } else {
                                    ds_display[idx] = 0.0f;  // fixed up below
                                }
                            }
                        }
                        // Robust range: edited profiles can produce extreme
                        // per-cell S/N outliers (near-zero local RMS), which
                        // would otherwise crush the whole image; clip at
                        // p0.5-p99.5 of the valid cells.
                        double ds_lo = 0.0, ds_hi = 1.0;
                        robust_color_range(ds_valid, 0.005, 0.995, ds_lo, ds_hi);
                        const float ds_flat = static_cast<float>(0.5 * (ds_lo + ds_hi));
                        for (std::size_t ic = 0; ic < view.nchan; ++ic) {
                            const std::size_t row = view.nchan - 1 - ic;
                            for (std::size_t is = 0; is < view.nsub; ++is) {
                                if (arch->weight(is, ic) <= 0.0f) {
                                    ds_display[row * view.nsub + is] = ds_flat;
                                }
                            }
                        }
                        ImPlot::PushColormap(afmhot);
                        ImPlot::PlotHeatmap("##rms", ds_display.data(),
                                            static_cast<int>(view.nchan),
                                            static_cast<int>(view.nsub),
                                            ds_lo, ds_hi, nullptr,
                                            ImPlotPoint(-0.5, -0.5),
                                            ImPlotPoint(static_cast<double>(view.nsub) - 0.5,
                                                        static_cast<double>(view.nchan) - 0.5));
                        ImPlot::PopColormap();

                        // Mouse interaction (axis limits are locked above, so
                        // ImPlot's own pan/zoom are inactive here and the drag
                        // is free for rubber-band selection):
                        //   click            -> toggle one cell
                        //   click + drag     -> flag the whole rectangle
                        // With the transposed axes: X -> subint, Y -> channel.
                        const int nchan_i = static_cast<int>(view.nchan);
                        const int nsub_i  = static_cast<int>(view.nsub);
                        if (ImPlot::IsPlotHovered()) {
                            ImPlotPoint mouse = ImPlot::GetPlotMousePos();
                            const int hs = std::clamp(static_cast<int>(mouse.x + 0.5),
                                                      0, nsub_i - 1);
                            const int hc = std::clamp(static_cast<int>(mouse.y + 0.5),
                                                      0, nchan_i - 1);
                            ImGui::SetTooltip("sub=%d chan=%d\nw=%.1f %s",
                                              hs, hc, arch->weight(hs, hc),
                                              arch->weight(hs, hc) <= 0.0f
                                                  ? "FLAGGED" : "active");
                            if (ImGui::IsMouseClicked(0)) {
                                drag_selecting  = true;
                                drag_start_sub  = hs;
                                drag_start_chan = hc;
                                drag_end_sub    = hs;
                                drag_end_chan   = hc;
                            }
                            if (drag_selecting && ImGui::IsMouseDown(0)) {
                                drag_end_sub  = hs;
                                drag_end_chan = hc;
                            }
                        }
                        if (drag_selecting && ImGui::IsMouseReleased(0)) {
                            drag_selecting = false;
                            const int sub_lo  = std::min(drag_start_sub, drag_end_sub);
                            const int sub_hi  = std::max(drag_start_sub, drag_end_sub);
                            const int chan_lo = std::min(drag_start_chan, drag_end_chan);
                            const int chan_hi = std::max(drag_start_chan, drag_end_chan);
                            const std::size_t n_cells =
                                static_cast<std::size_t>(sub_hi - sub_lo + 1) *
                                static_cast<std::size_t>(chan_hi - chan_lo + 1);
                            push_undo();
                            if (n_cells == 1) {
                                // Single click: toggle the cell.
                                const float cur = arch->weight(sub_lo, chan_lo);
                                arch->weight(sub_lo, chan_lo) = (cur > 0.0f) ? 0.0f : 1.0f;
                                status = arch->weight(sub_lo, chan_lo) <= 0.0f
                                             ? "Flagged" : "Unflagged";
                            } else {
                                // Rubber-band: flag every cell in the rectangle.
                                for (int is = sub_lo; is <= sub_hi; ++is)
                                    for (int ic = chan_lo; ic <= chan_hi; ++ic)
                                        arch->weight(static_cast<std::size_t>(is),
                                                     static_cast<std::size_t>(ic)) = 0.0f;
                                status = "Flagged " + std::to_string(n_cells) + " cells";
                            }
                            refresh_view(*arch, view);
                        }
                        // Draw the rubber-band rectangle while dragging
                        // (X uses the subint range, Y the channel range).
                        if (drag_selecting) {
                            ImDrawList* draw = ImPlot::GetPlotDrawList();
                            ImPlot::PushPlotClipRect();
                            const ImPlotPoint p0(std::min(drag_start_sub, drag_end_sub) - 0.5,
                                                 std::min(drag_start_chan, drag_end_chan) - 0.5);
                            const ImPlotPoint p1(std::max(drag_start_sub, drag_end_sub) + 0.5,
                                                 std::max(drag_start_chan, drag_end_chan) + 0.5);
                            draw->AddRect(ImPlot::PlotToPixels(p0), ImPlot::PlotToPixels(p1),
                                          IM_COL32(255, 255, 0, 220), 0.0f, 0, 2.0f);
                            ImPlot::PopPlotClipRect();
                        }
                        ImPlot::EndPlot();
                    }

                    ImPlot::EndSubplots();
                }
            }

            // ================================================================
            // Channel slice popup (overlay when a channel is selected)
            // ================================================================
            if (show_slice && view.valid && slice_chan < view.nchan) {
                const auto slice = load_channel_slice(*arch, slice_chan);
                ImGui::SetNextWindowSize(ImVec2(400, 300), ImGuiCond_FirstUseEver);
                if (ImGui::Begin("Channel Slice", &show_slice)) {
                    ImGui::Text("Channel %zu (f=%.1f MHz)", slice_chan,
                                view.valid ? arch->freq_mhz(0, slice_chan) : 0.0);
                    if (ImPlot::BeginPlot("##slice")) {
                        ImPlot::SetupAxes("Phase", "Flux",
                                          ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_AutoFit);
                        ImPlot::SetupAxisLimits(ImAxis_X1, 0.0, 1.0, ImPlotCond_Always);
                        ImPlot::PlotLine("##slice_prof", phases.data(), slice.data(),
                                         static_cast<int>(view.nbin));
                        ImPlot::EndPlot();
                    }
                    if (ImGui::Button("Flag This Channel")) {
                        push_undo();
                        for (std::size_t is = 0; is < arch->nsub(); ++is)
                            arch->weight(is, slice_chan) = 0.0f;
                        refresh_view(*arch, view);
                        status = "Flagged channel " + std::to_string(slice_chan);
                    }
                    ImGui::SameLine();
                    if (ImGui::Button("Close")) show_slice = false;
                }
                ImGui::End();
            }

            ImGui::End();
            ImGui::PopStyleVar(2);

            // ---- Render ----------------------------------------------------------
            ImGui::Render();
            int w = 0, h = 0;
            SDL_GL_GetDrawableSize(window, &w, &h);
            glViewport(0, 0, w, h);
            glClearColor(0.09f, 0.10f, 0.13f, 1.00f);
            glClear(GL_COLOR_BUFFER_BIT);
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
            SDL_GL_SwapWindow(window);
        }

        // ---- Shutdown -----------------------------------------------------------
        ImGui_ImplOpenGL3_Shutdown();
        ImGui_ImplSDL2_Shutdown();
        ImPlot::DestroyContext();
        ImGui::DestroyContext();
        SDL_GL_DeleteContext(gl_ctx);
        SDL_DestroyWindow(window);
        SDL_Quit();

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
