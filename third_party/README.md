# Third-Party Offline Dependencies

All libraries vendored in this directory are permissive open-source dependencies
kept offline so Phasar configures and builds identically on Linux and macOS
without network access. Pass `-DPHASAR_USE_SYSTEM_DEPS=ON` to prefer OS/Homebrew
packages instead.

| Directory | Library | Version | License | Usage |
| :--- | :--- | :--- | :--- | :--- |
| `spdlog/` | [gabime/spdlog](https://github.com/gabime/spdlog) (with bundled fmt) | v1.15.0 | MIT | Internal logging (`phasar::log`) |
| `catch2/` | [catchorg/Catch2](https://github.com/catchorg/Catch2) | v3.7.1 | BSL-1.0 | Unit & regression tests only |
| `cli11/` | [CLIUtils/CLI11](https://github.com/CLIUtils/CLI11) | v2.4.2 | BSD-3-Clause | CLI parsing (`phasar_cli`) |
| `nlohmann_json/` | [nlohmann/json](https://github.com/nlohmann/json) | v3.11.3 | MIT | JSON inspect output & pipelines |
| `pocketfft/` | [mreineck/pocketfft](https://github.com/mreineck/pocketfft) | cpp branch | BSD-3-Clause | Default R2C/C2R FFT engine (`phasar_ops`) |
| `pybind11/` | [pybind/pybind11](https://github.com/pybind/pybind11) | v2.13.6 | BSD-3-Clause | Zero-copy NumPy Python bindings (`_phasar`) |
| `pgplot/` | [astronomy-software-hub/pgplot](https://github.com/astronomy-software-hub/pgplot) C11 PGPLOT rewrite (local) | v1.1.1 | PGPLOT / local C11 rewrite | Publication & interactive PGPLOT drawing (`phasar_plot`, `psrplot`, `psrpazi`; `PHASAR_WITH_PGPLOT`) |
| `gui/` | [ocornut/imgui](https://github.com/ocornut/imgui) + [epezent/implot](https://github.com/epezent/implot) | 1.90.9 / 0.16 | MIT | Dear ImGui + ImPlot interactive workbench (`psrgui`; `PHASAR_WITH_GUI`) |

## Not vendored (system dependencies)

- **CFITSIO** — the only mandatory system dependency; required to read/write
  PSRFITS in `phasar_io`. Install with `apt install libcfitsio-dev` or
  `brew install cfitsio`.
- **Optional, auto-detected** — OpenMP (parallelism), SDL2/OpenGL (Dear ImGui
  window), X11 (PGPLOT `/xwindow`), libpng and FreeType (PGPLOT `/png` and
  outline text). Missing optional libraries simply disable the corresponding
  feature at configure time.
