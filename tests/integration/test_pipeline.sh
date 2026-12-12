#!/usr/bin/env bash
# End-to-end: PSRFITS → inspect → zap → process → toa → .tim
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
# Build tree location: ctest passes PHASAR_BUILD_DIR (the configured build
# tree); the default matches a `cmake --preset release` checkout.
BUILD="${PHASAR_BUILD_DIR:-${ROOT}/build/release}"
BIN_DIR="${BUILD}/apps"
TEST_DIR=$(mktemp -d)
trap 'rm -rf "$TEST_DIR"' EXIT

# Generator link inputs: static archives when present (BUILD_SHARED_LIBS=OFF,
# the default), otherwise the shared libraries plus an rpath into the build
# tree.
LINK_INPUTS=()
if [ -f "${BUILD}/src/io/libphasar_io.a" ]; then
    LINK_INPUTS=("${BUILD}/src/io/libphasar_io.a"
                 "${BUILD}/src/ops/libphasar_ops.a"
                 "${BUILD}/src/core/libphasar_core.a")
elif [ -f "${BUILD}/src/io/libphasar_io${CMAKE_SHARED_LIBRARY_SUFFIX:-.so}" ] ||
     [ -f "${BUILD}/src/io/libphasar_io.dylib" ]; then
    LINK_INPUTS=("-L${BUILD}/src/io" "-L${BUILD}/src/ops" "-L${BUILD}/src/core"
                 "-lphasar_io" "-lphasar_ops" "-lphasar_core"
                 "-Wl,-rpath,${BUILD}/src/io"
                 "-Wl,-rpath,${BUILD}/src/ops"
                 "-Wl,-rpath,${BUILD}/src/core")
else
    echo "phasar libraries not found under ${BUILD}" >&2
    exit 1
fi

# Compiler: honour $CXX (set by the environment), fall back to g++/clang++.
CXX_BIN="${CXX:-}"
if [ -z "$CXX_BIN" ]; then
    for candidate in g++ clang++ c++; do
        if command -v "$candidate" >/dev/null 2>&1; then
            CXX_BIN="$candidate"
            break
        fi
    done
fi

# -fopenmp only when the compiler (and its runtime) actually support it —
# Apple clang without libomp rejects the flag, and the phasar libraries are
# built single-threaded in that case anyway.
OMP_FLAG=""
if echo 'int main(){return 0;}' | "$CXX_BIN" -fopenmp -x c++ - -o "$TEST_DIR/omp_probe" >/dev/null 2>&1; then
    OMP_FLAG="-fopenmp"
fi

# CFITSIO flags from pkg-config when available (covers Homebrew's non-standard
# include layout), else bare -lcfitsio from the default search path.
CFITSIO_FLAGS="$(pkg-config --cflags --libs cfitsio 2>/dev/null || echo -lcfitsio)"

# Generate synthetic PSRFITS via C++
cat > "$TEST_DIR/gen.cpp" <<'CPPEOF'
#include <cmath>
#include "phasar/core/archive.hpp"
#include "phasar/io/codec.hpp"
using namespace phasar;
int main(int argc, char** argv) {
    constexpr std::size_t NS=4, NP=4, NC=16, NB=128;
    constexpr double P = 0.714520, DM = 2.64476;
    Archive a(NS, NP, NC, NB);
    a.meta.source_name = "J0437-4715";
    a.meta.telescope = "PARKES";
    a.meta.centre_freq_mhz = 1400.0;
    a.meta.bandwidth_mhz = -320.0;
    a.state.pol_state = PolState::Coherence;
    a.state.dm = DM;
    a.meta.epochs_convention = "VALID";
    a.meta.start_epoch = MJD(60500, 3600, 0.0);
    for (std::size_t is = 0; is < NS; ++is) {
        a.durations_sec[is] = 10.0;
        a.epochs[is] = a.meta.start_epoch.add_seconds(10.0*is+5.0);
        a.folding_periods[is] = P;
        for (std::size_t ic = 0; ic < NC; ++ic) {
            double f = 1560.0 - 20.0*ic;
            a.freq_mhz(is, ic) = f;
            a.weight(is, ic) = (ic==7)?0.0f:1.0f;
            double chi = DM * std::pow(299.792458/f, 2);
            double center = 0.5 + chi/P;
            for (std::size_t ip = 0; ip < NP; ++ip) {
                double sc = (ip==0)?1.0:(ip==1?0.8:0.1);
                float* prof = a.profile_ptr(is, ip, ic);
                for (std::size_t ib = 0; ib < NB; ++ib) {
                    double ph = double(ib)/NB;
                    double v = 0.5;
                    for (int k=1;k<=8;++k) v += 2.0*std::exp(-0.08*k*k)*std::cos(2*M_PI*k*(ph-center));
                    prof[ib] = static_cast<float>(sc*v*10.0);
                }
            }
        }
    }
    for (std::size_t ib = 0; ib < NB; ++ib) a.profile_ptr(1,0,5)[ib] += 500.0f;
    io::WriteOptions w; w.storage = io::WriteOptions::StorageType::Float32; w.overwrite = true;
    io::save_archive(a, argv[1], w);
    return 0;
}
CPPEOF

"$CXX_BIN" -std=c++17 "$TEST_DIR/gen.cpp" \
  -I "$ROOT/include" \
  "${LINK_INPUTS[@]}" \
  $CFITSIO_FLAGS $OMP_FLAG -lpthread -o "$TEST_DIR/gen"
"$TEST_DIR/gen" "$TEST_DIR/input.fits"

# Step 2: inspect
"$BIN_DIR/psrinspect" -q "$TEST_DIR/input.fits" | grep -q "J0437-4715"
echo "  inspect: OK"

# Step 3: zap (RFI)
"$BIN_DIR/psrzap" -q "$TEST_DIR/input.fits" --iqr -e zap
[ -f "$TEST_DIR/input.zap" ]
echo "  zap: OK"

# Step 4: process (dedisperse + scrunch)
"$BIN_DIR/psrprocess" -q "$TEST_DIR/input.zap" -D -F -T -p -o "$TEST_DIR/clean.ar" -f
[ -f "$TEST_DIR/clean.ar" ]
echo "  process: OK"

# Step 5: toa
"$BIN_DIR/psrtoa" -q "$TEST_DIR/clean.ar" -s "$TEST_DIR/clean.ar" > "$TEST_DIR/out.tim"
[ -s "$TEST_DIR/out.tim" ]
echo "  toa: OK"

# Step 6: verify .tim
grep -q "J0437-4715" "$TEST_DIR/out.tim"
grep -q "PARKES" "$TEST_DIR/out.tim"
echo "  .tim format: OK"

echo "INTEGRATION PASSED"
