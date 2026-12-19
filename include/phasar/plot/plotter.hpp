#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "phasar/core/archive.hpp"

namespace phasar::plot {

enum class PlotKind {
    Summary,          // 2x2 overview: Profile + Freq-Phase + Time-Phase + Dynamic Spectrum
    Profile,          // Integrated 1D pulse profile
    Polarization,     // Stokes I, L=sqrt(Q^2+U^2), V (+ position angle panel when npol==4)
    FreqPhase,        // 2D frequency vs pulse phase heatmap
    TimePhase,        // 2D subintegration/time vs pulse phase heatmap
    DynamicSpectrum,  // 2D subintegration/time vs frequency RMS dynamic spectrum
    Spectrum,         // Total flux versus frequency (psrsp total_flux_spectrum)
    BinSlope,         // Spectral slope versus phase bin (psrsp bin_flux_spectrum)
    Waterfall,        // Time × frequency flux heatmap (integrated excess, not RMS)
    Stack,            // Single-pulse stack: subint profiles offset vertically
};

enum class Colormap {
    Viridis,
    Inferno,
    Grayscale,
    Heat,
};

struct PlotOptions {
    PlotKind    kind            = PlotKind::Summary;
    Colormap    colormap        = Colormap::Heat;  // pazi/PGPLOT default
    std::string device;                              // Explicit PGPLOT device, e.g. "/SDL", "a.pdf/PDF"
    std::string output_path;                         // Infers device from extension (.pdf/.png/.ps/.tex)
    std::string title;                               // Override auto-generated title
    bool        dedisperse      = false;             // Dedisperse temporary view before plotting
    bool        remove_baseline = false;             // Subtract off-pulse baseline before plotting
    bool        dark_theme      = false;             // Dark background (useful for /SDL windows)
    float       width_inches    = 10.0f;             // Physical canvas width
    float       aspect          = 0.72f;             // Height / width ratio
};

/// Parse a plot kind name ("summary", "profile", "pol", "freq", "time", "dynspec").
std::optional<PlotKind> parse_plot_kind(std::string_view name) noexcept;

/// Parse a colormap name ("viridis", "inferno", "gray", "heat").
std::optional<Colormap> parse_colormap(std::string_view name) noexcept;

/// Resolve final PGPLOT device specification from PlotOptions (defaults to "/SDL").
std::string resolve_device(const PlotOptions& opt);

/// Render an Archive diagnostic plot to an interactive window (/SDL) or file (/PDF, /PNG, /LATEX, /PS).
/// Never mutates the caller's Archive.
void render_archive(const Archive& arch, const PlotOptions& opt = {});

} // namespace phasar::plot
