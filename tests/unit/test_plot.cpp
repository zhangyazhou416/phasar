#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>

#include <catch2/catch_test_macros.hpp>

#include "phasar/core/archive.hpp"
#include "phasar/core/error.hpp"
#include "phasar/ops/dispersion.hpp"
#include "phasar/plot/plotter.hpp"

namespace fs = std::filesystem;

namespace {

phasar::Archive make_plot_archive() {
    phasar::Archive arch(6, 4, 16, 128);
    arch.meta.source_name     = "J0437-4715";
    arch.meta.telescope       = "FAST";
    arch.meta.centre_freq_mhz = 1250.0;
    arch.meta.bandwidth_mhz   = -320.0;
    arch.state.pol_state      = phasar::PolState::Stokes;
    arch.state.dm             = 12.5;
    arch.state.dedispersed    = false;

    for (std::size_t is = 0; is < arch.nsub(); ++is) {
        arch.durations_sec[is]   = 10.0;
        arch.folding_periods[is] = 0.25;
        for (std::size_t ic = 0; ic < arch.nchan(); ++ic) {
            const double freq   = 1400.0 - 20.0 * static_cast<double>(ic);
            arch.freq_mhz(is, ic) = freq;
            arch.weight(is, ic)   = (ic == 5) ? 0.0f : 1.0f;
            const double dt       = phasar::ops::dispersion_delay_sec(12.5, freq, 1250.0);
            const double center   = 0.5 + dt / 0.25;

            for (std::size_t ib = 0; ib < arch.nbin(); ++ib) {
                const double ph  = static_cast<double>(ib) / static_cast<double>(arch.nbin());
                const double env = std::exp(-0.5 * std::pow((ph - center) / 0.035, 2.0));
                arch.profile_ptr(is, 0, ic)[ib] = static_cast<float>(10.0 * env + 0.1 * (ib % 3));
                arch.profile_ptr(is, 1, ic)[ib] = static_cast<float>(3.0 * env * std::cos(6.0 * (ph - center)));
                arch.profile_ptr(is, 2, ic)[ib] = static_cast<float>(3.0 * env * std::sin(6.0 * (ph - center)));
                arch.profile_ptr(is, 3, ic)[ib] = static_cast<float>(-1.5 * env);
            }
        }
    }
    return arch;
}

std::string read_prefix(const fs::path& p, std::size_t n) {
    std::ifstream ifs(p, std::ios::binary);
    std::string   buf(n, '\0');
    ifs.read(buf.data(), static_cast<std::streamsize>(n));
    buf.resize(static_cast<std::size_t>(ifs.gcount()));
    return buf;
}

} // namespace

TEST_CASE("Plot option parsing and device resolution", "[plot]") {
    using phasar::plot::Colormap;
    using phasar::plot::PlotKind;
    using phasar::plot::PlotOptions;

    REQUIRE(phasar::plot::parse_plot_kind("summary") == PlotKind::Summary);
    REQUIRE(phasar::plot::parse_plot_kind("profile") == PlotKind::Profile);
    REQUIRE(phasar::plot::parse_plot_kind("pol") == PlotKind::Polarization);
    REQUIRE(phasar::plot::parse_plot_kind("freq") == PlotKind::FreqPhase);
    REQUIRE(phasar::plot::parse_plot_kind("time") == PlotKind::TimePhase);
    REQUIRE(phasar::plot::parse_plot_kind("dynspec") == PlotKind::DynamicSpectrum);
    REQUIRE(!phasar::plot::parse_plot_kind("invalid").has_value());

    REQUIRE(phasar::plot::parse_colormap("viridis") == Colormap::Viridis);
    REQUIRE(phasar::plot::parse_colormap("inferno") == Colormap::Inferno);
    REQUIRE(phasar::plot::parse_colormap("gray") == Colormap::Grayscale);
    REQUIRE(phasar::plot::parse_colormap("heat") == Colormap::Heat);

    PlotOptions o;
    REQUIRE(phasar::plot::resolve_device(o) == "/SDL");
    o.output_path = "fig.pdf";
    REQUIRE(phasar::plot::resolve_device(o) == "fig.pdf/PDF");
    o.output_path = "fig.png";
    REQUIRE(phasar::plot::resolve_device(o) == "fig.png/PNG");
    o.output_path = "fig.tex";
    REQUIRE(phasar::plot::resolve_device(o) == "fig.tex/LATEX");
    o.output_path = "fig.unknown";
    REQUIRE_THROWS_AS(phasar::plot::resolve_device(o), phasar::Error);
}

TEST_CASE("Vendored C11 PGPLOT renders valid PDF, PNG, LaTeX, and all plot kinds", "[plot]") {
    const phasar::Archive arch = make_plot_archive();

    const fs::path pdf_path = fs::temp_directory_path() / "phasar_test_summary.pdf";
    const fs::path png_path = fs::temp_directory_path() / "phasar_test_pol.png";
    const fs::path tex_path = fs::temp_directory_path() / "phasar_test_profile.tex";
    std::error_code ec;
    fs::remove(pdf_path, ec);
    fs::remove(png_path, ec);
    fs::remove(tex_path, ec);

    SECTION("Summary 2x2 dashboard -> native vector PDF") {
        phasar::plot::PlotOptions opt;
        opt.kind            = phasar::plot::PlotKind::Summary;
        opt.output_path     = pdf_path.string();
        opt.dedisperse      = true;
        opt.remove_baseline = true;
        phasar::plot::render_archive(arch, opt);

        REQUIRE(fs::exists(pdf_path));
        REQUIRE(fs::file_size(pdf_path) > 1024);
        REQUIRE(read_prefix(pdf_path, 5) == "%PDF-");
    }

    SECTION("Polarization profile (PA + I/L/V) -> anti-aliased PNG") {
        phasar::plot::PlotOptions opt;
        opt.kind        = phasar::plot::PlotKind::Polarization;
        opt.output_path = png_path.string();
        opt.dedisperse  = true;
        phasar::plot::render_archive(arch, opt);

        REQUIRE(fs::exists(png_path));
        REQUIRE(fs::file_size(png_path) > 1024);
        const std::string hdr = read_prefix(png_path, 4);
        REQUIRE(hdr.size() == 4);
        REQUIRE(static_cast<unsigned char>(hdr[0]) == 0x89);
        REQUIRE(hdr.substr(1, 3) == "PNG");
    }

    SECTION("1D profile -> native LaTeX output") {
        phasar::plot::PlotOptions opt;
        opt.kind        = phasar::plot::PlotKind::Profile;
        opt.output_path = tex_path.string();
        opt.dedisperse  = true;
        phasar::plot::render_archive(arch, opt);

        REQUIRE(fs::exists(tex_path));
        REQUIRE(fs::file_size(tex_path) > 256);
    }

    SECTION("All remaining plot kinds render cleanly to /NULL") {
        for (auto kind : {phasar::plot::PlotKind::FreqPhase,
                          phasar::plot::PlotKind::TimePhase,
                          phasar::plot::PlotKind::DynamicSpectrum}) {
            phasar::plot::PlotOptions opt;
            opt.kind     = kind;
            opt.device   = "/NULL";
            opt.colormap = phasar::plot::Colormap::Inferno;
            REQUIRE_NOTHROW(phasar::plot::render_archive(arch, opt));
        }
    }

    SECTION("Rejects empty / header-only archive") {
        phasar::Archive hdr;
        hdr.resize_header_only(2, 1, 4, 32);
        phasar::plot::PlotOptions opt;
        opt.device = "/NULL";
        REQUIRE_THROWS_AS(phasar::plot::render_archive(hdr, opt), phasar::Error);
    }

    fs::remove(pdf_path, ec);
    fs::remove(png_path, ec);
    fs::remove(tex_path, ec);
}
