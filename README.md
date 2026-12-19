# Phasar

**English** | [中文](README.zh.md)

A modern **C++17** folded pulsar archive processing library and unified CLI toolkit — a clean-room architectural redesign inspired by PSRCHIVE, built for **simplicity, performance, clear observability, extensibility, and effortless installation on Linux and macOS**.

## Highlights

- **Zero-Transpose 4D Data Model**: Stores folded profiles in a single 64-byte-aligned contiguous `[nsub, npol, nchan, nbin]` tensor, matching PSRFITS `SUBINT` layout directly (eliminating hundreds of thousands of per-profile heap allocations).
- **Pure-API PSRFITS + Dual Extension Interfaces**: Reads and writes PSRFITS (`PRIMARY`, `SUBINT`, `HISTORY`, `PSRPARAM`, `POLYCO`, `T2PREDICT`) via pure CFITSIO C APIs without external template files, with lossless passthrough for unparsed FITS HDUs. Pluggable `ArchiveCodec` / `CodecRegistry` and `FitsHduHandler` interfaces make adding future formats or FITS tables straightforward.
- **High-Precision Time & Physics State**: Three-part `MJD(int_day, int_sec, frac_sec)` preserving sub-femtosecond precision; explicit differential dedispersion state tracking (`applied_dm`, `applied_dm_ref_mhz`) prevents double-correction.
- **Zero-Network Offline Build**: Lightweight dependencies (`spdlog`, `PocketFFT`, `CLI11`, `nlohmann/json`, `Catch2`, Dear ImGui + ImPlot, and the C11 [pgplot](https://github.com/astronomy-software-hub/pgplot) rewrite) are vendored in [`third_party/`](third_party/README.md). Only **CFITSIO** is required from the OS/Homebrew.
- **Clear Structured Logging**: Backed privately by `spdlog` with per-module loggers (`core`, `io.psrfits`, `ops`, `rfi`, `plot`, `cli`). All logs go strictly to `stderr`, keeping `stdout` clean for `--json` and shell pipelines.
- **Publication & Interactive Plotting**: Optional `phasar_plot` module powered by the vendored C11 PGPLOT rewrite outputs anti-aliased PNG, native vector PDF, LaTeX, PostScript, and native `/SDL` windows — while keeping all core/signal libraries 100% graphics-free (`-DPHASAR_WITH_PGPLOT=OFF` for headless HPC clusters).
- **Verified Against PSRCHIVE**: Automated golden regression tests compare `phasar` (`dedisperse + pscrunch + fscrunch + tscrunch`) directly against PSRCHIVE `pam -DFTp` (max relative error `8.37e-6`, within 0.5 int16 LSB).

---

## Screenshots

| `psrpazi` — pazi-compatible PGPLOT zapper | `psrgui` — Dear ImGui + ImPlot workbench |
| :---: | :---: |
| ![psrpazi](docs/images/psrpazi.png) | ![psrgui](docs/images/psrgui.png) |

`psrpazi` is shown with all subints integrated (`a`), the per-channel cursor
line, the live frequency scale, the total profile and the information header.
`psrgui` shows the profile, dynamic spectrum, phase-vs-time and per-cell S/N
views with the DM sweep and RFI tools.

---

## Architecture

Each module lives in its own subdirectory with an independent `CMakeLists.txt` enforcing a strict unidirectional DAG:

```text
[L4] phasar_cli (CLI)          [L4] phasar_plot (optional C11 PGPLOT)
         │                                     │
         ├───────────────────┬─────────────────┘
         ▼                   ▼
[L2] phasar_ops         [L2] phasar_rfi
(FFT/DM/scrunch/pipe)   (Mask/Median/IQR/SumThreshold)
         │                   │
         └─────────┬─────────┘
                   ▼
          [L1] phasar_io (CodecRegistry + PsrfitsCodec + FitsHduHandler)
                   │
                   ▼
          [L0] phasar_core (MJD, Archive, ExtensionStore, Error, log)
```

For full architecture and extension guides, see [docs/DESIGN.md](docs/DESIGN.md).

---

## Build & Install (Linux & macOS)

### Prerequisites

- CMake ≥ 3.18, C11 & C++17 compiler (GCC 9+ / Clang 10+ / Apple Clang)
- **CFITSIO** (only mandatory system dependency)
- Optional (auto-detected for `phasar_plot` / parallelism): `OpenMP` (macOS: `libomp`), `SDL2`, `libpng`, `FreeType`, `X11`

#### Linux (Debian / Ubuntu / Deepin)

```bash
# Minimal (headless / core + PDF/PS/LaTeX plotting)
sudo apt install cmake g++ pkg-config libcfitsio-dev

# Optional: enable /SDL window, anti-aliased /PNG, and FreeType outline text
sudo apt install libsdl2-dev libpng-dev libfreetype-dev libx11-dev
```

#### macOS (Apple Silicon & Intel via Homebrew)

```bash
# Minimal
brew install cmake pkg-config cfitsio

# Optional: OpenMP parallelism + /SDL window + /PNG + FreeType text
brew install libomp sdl2 libpng freetype
```

### Compile, Test, and Install

```bash
cmake --preset release
cmake --build --preset release -j
ctest --preset release --output-on-failure

# Install (relocatable CMake config + pkg-config + RPATH included)
sudo cmake --install build/release
# Or custom prefix (no LD_LIBRARY_PATH / DYLD_LIBRARY_PATH needed):
cmake --install build/release --prefix ~/.local
```

### Build Options

| Option | Default | Description |
| :--- | :--- | :--- |
| `PHASAR_WITH_PGPLOT` | `ON` | Build `phasar_plot` and `phasar plot` using vendored C11 PGPLOT (`OFF` for headless HPC) |
| `PHASAR_WITH_OPENMP` | `ON` | Enable OpenMP parallelization (gracefully falls back to single-thread if absent) |
| `PHASAR_WITH_FFTW3` | `OFF` | Use system `fftw3f` instead of bundled BSD-3 PocketFFT |
| `PHASAR_USE_SYSTEM_DEPS` | `OFF` | Prefer system/Homebrew packages over `third_party/` |
| `PHASAR_BUILD_TESTS` | `ON` | Build Catch2 unit and golden regression tests |
| `PHASAR_ENABLE_SANITIZERS` | `OFF` | Enable AddressSanitizer + UndefinedBehaviorSanitizer (`cmake --preset asan`) |
| `BUILD_SHARED_LIBS` | `OFF` | Build shared libraries instead of static archives |

### Packaging (DEB / RPM / TXZ)

```bash
cd build/release
cpack -G DEB   # Debian/Ubuntu package
cpack -G RPM   # Fedora/RHEL package
cpack -G TXZ   # Portable tarball
```

---

## CLI Quick Start

> Full operations manual: [docs/COMMANDS.md](docs/COMMANDS.md) — all 25 commands with detailed options and examples.

Standalone `psr*` executables (`apps/psr*.cpp` maps 1:1 to `bin/psr*`):

| Executable | Replaces | Description |
| :--- | :--- | :--- |
| `psrinspect` | `vap`, `psrstat`, `vip` | Inspect header metadata and physical state (tabular or `--json`) |
| `psrstat` | `psrstat` | Profile statistics of the integrated profile: S/N, peak/phase, mean/RMS, off-pulse baseline, flux, W10/W50/equivalent widths |
| `psrflux` | `psrflux` | Dynamic spectrum: fit every (subint, channel) profile against a standard (cross-correlation shift fit, linear scale/offset) and write flux(t, f) with errors |
| `psrdiff` | `psrdiff` | Compare two archives profile by profile: reduced chi-square (optionally weighted by off-pulse noise variance), RMS/max difference, per-pol/per-chan breakdown |
| `psrsp` | `psrsp` | Spectral power: total flux spectrum (flux vs frequency) and bin-by-bin spectral slope (weighted linear fit of amplitude vs frequency at every phase bin) |
| `psrdnu` | `psrdnu` | Frequency-offset search: re-dedisperse at trial channel-frequency grids and find the offset that maximises the integrated S/N (equivalent to a fine DM search) |
| `psrreslice` | `reslice` | Shift every profile by a constant phase offset (wraps ops::rotate_phase) |
| `psrsh` | `psrsh` | Command-language interpreter: execute text scripts of `load`/`dedisperse`/`zap`/`fscrunch`/`stats`/`save` … processing steps on archives |
| `psrover` | `psrover` | Add Gaussian noise to all profiles (simulate noisier data) |
| `psrfix_single` | `fix_single` | Rotate all profiles by half a turn |
| `psrcull` | `psrcull` | Flag sub-integrations below a S/N threshold |
| `psrzap_periodic` | `zap_periodic_spikes` | Flag periodic phase-bin spikes |
| `psrdiffdelay` | `diffdelay` | Measure differential delay between band halves |
| `psrpol` | `psrpol` | Per-phase-bin polarisation statistics (L/I, |V|/I, PA, ellipticity) |
| `psr4th` | `psr4th` | 4th-moment Stokes statistics: PA/ellipticity histograms, cross-covariances |
| `psrstability` | `psrstability` | Profile stability vs time (per-subint RMS deviation from mean) |
| `psrwhite` | `psrwhite` | Whiten profiles by removing dominant PCA eigenprofiles |
| `psrmodel` | `psrmodel` | RVM evaluation: compare observed PA data against the Rotating Vector Model |
| `psrdm` | `pdmp` | DM grid search + optional folding-period offset sweep (`--period-range/--period-step`) |
| `psrmtm` | `mtm` | Full-Stokes Matrix Template Matching TOA (joint I and P=Q+iU fit with Q→I coupling) |
| `psrwt` | `psrwt` | Re-weight sub-integrations and channels by S/N threshold |
| `psrpac` | `pac` | Polarisation calibration: estimate receiver parameters (differential phase, leakages) from noise-diode CAL data, correct archives with the inverse Mueller matrix, and optionally flux-calibrate with a standard source |
| `psredit` | `psredit` | Edit metadata fields (`dm`, `rm`, `name`, `freq`, `bw`, `state`, `scale`, ...) |
| `psrprocess` | `pam`, `psrsh` | Dedisperse, scrunch (`-D -F -T -p -b`), baseline removal, JSON recipes |
| `psrzap` | `paz`, `psrzap` | Automatic (`--median`, `--iqr`, `--sum-threshold`) and manual RFI excision |
| `psrsmooth` | `psrsmooth` | Profile denoising: adaptive Fourier-domain (sinc) brick-wall filter with noise-band MSE cutoff, Gaussian or boxcar kernels, optional normalization, `-H` harmonic report |
| `psrspa` | `spa` | Single-pulse analysis: per-subint flux (total / peak / phase window), giant-pulse detection (mean normalisation, factor threshold) and flux probability histogram |
| `psrpca` | `psrpca` | PCA of a pulse stack: mean profile, eigenprofiles, eigenvalues/variance fractions and per-subint coefficients (subspace iteration + Jacobi) |
| `psrmerge` / `psrsplit` | `psradd`, `psrsplit` | Concatenate or split archives in time or frequency |
| `psrtoa` | `pat` | Fourier-domain (Taylor 1992) TOA measurement with pure C++ Polyco / tempo2-Chebyshev predictors |
| `psrfit` | `tempo` fit step | Weighted Gauss-Newton fit of offset / F0 / F1 / DM corrections to TOAs (archives or `.tim` input) with sigma clipping and `.par` output |
| `psrpredict` | tempo `-pred` | Generate TEMPO1 polyco (optionally written into an archive POLYCO table) or T2PREDICT ChebyModelSet predictors from a `.par` + JPL DE421. Full timing chain: clock tables (`--clock-file`), `--dut1`, leap seconds + TDB series, Roemer with proper motion/parallax, Shapiro (`--no-shapiro`), dispersion with `DISPERSION_CONSTANT K/f²`, spherical solar wind (`NE_SW`, `--no-solar-wind`), glitches (`GLEP_/GLPH_/GLF0_/GLF0D_/GLTD_…`), binary models BT/ELL1/ELL1H/DD/DDGR/T2/MSS. Observatory from archive ANT_X/Y/Z, `--site`, or `--site-xyz` |
| `psrrm` | `rmfit` | Rotation-measure search (RM synthesis) and Faraday correction of 4-pol archives |
| `psrplot` | `pav`, `psrplot` | Publication PDF/PNG/LaTeX or `/SDL` interactive window; kinds: summary, profile, pol, freq, time, dynspec, spectrum (flux vs freq), binslope (spectral slope vs phase) |
| `psrpazi` | `pazi` | PGPLOT keyboard/cursor zapper: f/t/b modes, right-click zap, bin editing, undo, save |
| `psrgui` | `pazi` | Dear ImGui workbench: heatmaps, rubber-band RFI flagging, DM preview, phase bin zapping |

### Examples

```bash
# Fast metadata-only inspection (does not load profile arrays)
psrinspect obs.fits
psrinspect -q --json obs.fits | jq '.shape'

# Edit DM and source name
psredit obs.fits -c dm=26.764,name=J0437-4715 -o obs_fixed.fits

# Dedisperse + frequency/time/polarization scrunch (equivalent to pam -DFTp)
psrprocess obs.fits -D -F -T -p -o obs.DFTp

# Run a declarative JSON processing pipeline
psrprocess obs.fits --pipeline recipe.json -o obs.proc.fits

# Automatic + manual RFI zapping
psrzap obs.fits --edge 0.05 --freq 1200:1220 --iqr --sum-threshold -e zap

# Merge / split archives
psrmerge part1.fits part2.fits -o combined.fits
psrsplit combined.fits --nsub 4 -o chunk

# Time-of-arrival measurement (tempo2-format .tim to stdout, or -o file)
psrtoa obs.ar -s template.ar > obs.tim
psrtoa obs.ar -s template.ar -n 64 -o obs.tim      # limit fit to 64 harmonics

# Plotting (interactive /SDL window or publication files)
psrplot obs.fits -D                             # /SDL window (2x2 summary)
psrplot obs.fits -D --kind summary -o fig.pdf   # Native vector PDF
psrplot obs.fits -D --kind pol -o pol.png       # Anti-aliased PNG (I, L, V + PA)
psrplot obs.fits -D --kind profile -o prof.tex  # Native LaTeX

# Fine-grained logging controls (always stderr; every line carries a
# [file:function@line] location tag; failures are logged once at the throw site)
psrprocess -v obs.fits -D -o out.fits
psrprocess --log-level=io.psrfits:debug,ops:info --log-file=run.log obs.fits -D -F -T -p -o out.fits
```

---

## C++17 Library Usage

```cpp
#include <phasar/core/log.hpp>
#include <phasar/io/codec.hpp>
#include <phasar/ops/dispersion.hpp>
#include <phasar/ops/scrunch.hpp>
#include <phasar/rfi/median_iqr.hpp>

int main() {
    phasar::log::init({phasar::log::Level::Info});

    phasar::Archive arch = phasar::io::load_archive("obs.fits");
    phasar::rfi::zap_iqr(arch);
    phasar::ops::dedisperse(arch);
    phasar::ops::pscrunch(arch);
    phasar::ops::fscrunch(arch, 0);
    phasar::ops::tscrunch(arch, 0);

    phasar::io::WriteOptions wopt;
    wopt.overwrite = true;
    phasar::io::save_archive(arch, "obs.DFTp", wopt);
    return 0;
}
```

**CMake downstream integration:**

```cmake
find_package(phasar REQUIRED)
target_link_libraries(my_app PRIVATE phasar::rfi phasar::ops phasar::io phasar::core)
```

**pkg-config integration:**

```bash
g++ -std=c++17 main.cpp -o my_app $(pkg-config --cflags --libs --static phasar)
```

---

## Roadmap

| Phase | Scope | Status |
| :--- | :--- | :--- |
| **M0** | CMake modular build, offline `third_party/`, `phasar_core`, `spdlog` logging | Done |
| **Phase 1A** | `phasar_io` (PSRFITS + `CodecRegistry` + `FitsHduHandler` + unknown HDU passthrough), `inspect` / `edit` | Done |
| **Phase 1B** | `phasar_ops` (PocketFFT/FFTW3f, `rotate`, `dedisperse`, `f/t/p/bscrunch`, `baseline`, `merge`/`split`, JSON `pipeline`), golden `pam` regression | Done |
| **Phase 1C** | `phasar_rfi` (`TimeFrequencyMask`, median, IQR, 2D SumThreshold), `zap` | Done |
| **Phase 1.5** | Vendored C11 PGPLOT + `phasar_plot` (`summary`, `profile`, `pol`, `freq`, `time`, `dynspec`) + `phasar plot` | Done |
| **Phase 2A** | `phasar_timing`: pure C++ `PolycoPredictor` (TEMPO1) + `Chebyshev2DPredictor` (tempo2 ChebyModelSet) + Taylor (1992) Fourier-domain TOA fit + `psrtoa`; golden-verified against `pat -A PGS` | Done |
| **Phase 2B** | `phasar_pol`: PSRCHIVE-exact `Coherence <-> Stokes` conversion (linear & circular feeds), differential `defaraday`, RM synthesis + `psrrm` | Done |
| **Phase 2C (python)** | `pybind11` zero-copy NumPy package: `phasar.load/save`, `Archive.data()` views, ops & RFI wrappers; installed into `lib/python3.X/site-packages` | Done |
| **Phase 2C (cal)** | Single-axis noise-diode / flux calibration (`psrcal`) | Done |
| **Phase 3** | `phasar_gui` (Dear ImGui + ImPlot interactive workbench) | Done |
| **Phase 4** | Ceres measurement-equation solver, optional additional format codecs | Planned |
