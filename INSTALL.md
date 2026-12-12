# Building and Installing Phasar

## Prerequisites

| Platform | Mandatory | Optional |
| :--- | :--- | :--- |
| Linux (Debian/Ubuntu/Deepin) | `cmake g++ pkg-config libcfitsio-dev` | `libsdl2-dev libpng-dev libfreetype-dev libx11-dev` (plot/GUI), `python3-dev` (Python), `libomp-dev` (OpenMP) |
| macOS (Homebrew) | `cmake pkg-config cfitsio` | `sdl2 libpng freetype` (plot/GUI), `libomp` (OpenMP) |

All lightweight dependencies (spdlog, Catch2, CLI11, nlohmann/json, PocketFFT,
pybind11, ImGui, ImPlot, C11 PGPLOT) are vendored offline in `third_party/`.

## Quick Build

```bash
cmake --preset release
cmake --build --preset release -j
ctest --preset release --output-on-failure
cmake --install build/release
```

## Build Presets

| Preset | Purpose |
| :--- | :--- |
| `debug` | `-g -O0`, all trace logs, for debugging |
| `release` | `-O3 -DNDEBUG`, for production and installation |
| `asan` | Debug + AddressSanitizer + UBSan (Linux: requires `setarch $(uname -m) -R`) |

## CMake Options

| Option | Default | Description |
| :--- | :--- | :--- |
| `PHASAR_WITH_PGPLOT` | `ON` | Publication plotting (vendored C11 PGPLOT) |
| `PHASAR_WITH_GUI` | `ON` | Interactive workbench (vendored Dear ImGui + ImPlot) |
| `PHASAR_BUILD_PYTHON` | `ON` | pybind11 zero-copy NumPy extension |
| `PHASAR_WITH_OPENMP` | `ON` | OpenMP parallelization |
| `PHASAR_WITH_FFTW3` | `OFF` | Use system FFTW3f instead of bundled PocketFFT |
| `PHASAR_USE_SYSTEM_DEPS` | `OFF` | Prefer system/Homebrew over `third_party/` |
| `PHASAR_BUILD_TESTS` | `ON` | Catch2 unit + golden tests |
| `PHASAR_ENABLE_SANITIZERS` | `OFF` | ASan + UBSan (Debug preset only) |

## Install

```bash
sudo cmake --install build/release
# Or to a user prefix (no root needed):
cmake --install build/release --prefix ~/.local
```

Installed layout:
```
bin/psr{inspect,edit,process,merge,split,zap,plot,toa,rrm,cal,dm}
lib/libphasar_{core,io,ops,rfi,pol,timing,plot}.a
include/phasar/{core,io,ops,rfi,pol,timing,plot}.hpp
lib/cmake/phasar/          # find_package(phasar)
lib/pkgconfig/phasar.pc    # pkg-config --cflags --libs phasar
lib/python3.X/site-packages/phasar/  # import phasar
```

## Packaging

```bash
cd build/release
cpack -G DEB   # phasar_0.1.0_amd64.deb
cpack -G RPM
cpack -G TXZ   # portable tarball
```

## Python

```bash
# Option A: from build tree
PYTHONPATH=build/release/python:python python3 -c "import phasar; print(phasar.Archive(1,1,1,1))"

# Option B: pip install (requires cmake + compiler)
pip install .
```
