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
| `pgplot/` | [astronomy-software-hub/pgplot](https://github.com/astronomy-software-hub/pgplot) C11 PGPLOT rewrite (local) | v1.1.1 | PGPLOT / local C11 rewrite | Optional publication & SDL plotting (`phasar_plot`) |
