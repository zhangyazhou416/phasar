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

# Step 7: psrpredict (polyco, cheby, clock chain, --apply)
cat > "$TEST_DIR/predict.par" <<'PAREOF'
PSRJ           J0437-4715
RAJ            04:37:15.8
DECJ           -47:15:09
F0             173.687900
PEPOCH         60500.0
DM             2.64476
PAREOF
printf '# obs -> GPS\n60000.0 0.001\n' > "$TEST_DIR/obs2gps.clk"
printf '# GPS -> UTC\n60000.0 -0.0004\n' > "$TEST_DIR/gps2utc.clk"
"$BIN_DIR/psrpredict" -q "$TEST_DIR/clean.ar" -p "$TEST_DIR/predict.par" \
    --ephemeris "$ROOT/third_party/ephemeris/de421.bsp" \
    --clock-file "$TEST_DIR/obs2gps.clk" --clock-file "$TEST_DIR/gps2utc.clk" \
    --dut1 0.1 --nspan 60 --ncoef 10 -o "$TEST_DIR/polyco.dat"
[ -s "$TEST_DIR/polyco.dat" ]
grep -q "0437-4715" "$TEST_DIR/polyco.dat"
echo "  predict polyco: OK"

"$BIN_DIR/psrpredict" -q "$TEST_DIR/clean.ar" -p "$TEST_DIR/predict.par" \
    --ephemeris "$ROOT/third_party/ephemeris/de421.bsp" \
    --format cheby --nspan 60 --ncoef 10 -o "$TEST_DIR/predict.dat"
grep -q "ChebyModelSet" "$TEST_DIR/predict.dat"
grep -q "DISPERSION_CONSTANT -" "$TEST_DIR/predict.dat"
echo "  predict cheby: OK"

"$BIN_DIR/psrpredict" -q "$TEST_DIR/clean.ar" -p "$TEST_DIR/predict.par" \
    --ephemeris "$ROOT/third_party/ephemeris/de421.bsp" \
    --nspan 60 --ncoef 10 --apply "$TEST_DIR/withpred.ar" -o "$TEST_DIR/polyco2.dat"
cat > "$TEST_DIR/verify_predictor.cpp" <<'CPPEOF'
#include <iostream>
#include "phasar/core/archive.hpp"
#include "phasar/core/predictor.hpp"
#include "phasar/io/codec.hpp"
int main(int argc, char** argv) {
    const auto registry = phasar::io::CodecRegistry::create_default();
    auto archive = registry.load(argv[1]);
    const auto* ext = archive.extensions.get<phasar::PolycoExtension>();
    if (!ext || ext->rows.empty()) { std::cerr << "missing POLYCO extension\n"; return 1; }
    std::cout << ext->rows.size() << " polyco row(s)\n";
    return 0;
}
CPPEOF
"$CXX_BIN" -std=c++17 "$TEST_DIR/verify_predictor.cpp" \
  -I "$ROOT/include" "${LINK_INPUTS[@]}" $CFITSIO_FLAGS $OMP_FLAG -lpthread \
  -o "$TEST_DIR/verify_predictor"
"$TEST_DIR/verify_predictor" "$TEST_DIR/withpred.ar" | grep -q "polyco row"
echo "  predict apply: OK"

# Step 8: psrsmooth (adaptive Fourier-domain denoising)
"$BIN_DIR/psrsmooth" -q "$TEST_DIR/clean.ar" -o "$TEST_DIR/smooth.ar"
[ -f "$TEST_DIR/smooth.ar" ]
"$BIN_DIR/psrinspect" -q "$TEST_DIR/smooth.ar" | grep -q "J0437-4715"
"$BIN_DIR/psrsmooth" -q "$TEST_DIR/clean.ar" -H > "$TEST_DIR/harmonics.txt"
[ -s "$TEST_DIR/harmonics.txt" ]
echo "  smooth: OK"

# Step 9: single-pulse analysis (psrspa) and pulse-stack PCA (psrpca)
"$BIN_DIR/psrspa" -q "$TEST_DIR/input.fits" -b 10 -g 2 > "$TEST_DIR/spa.txt"
grep -q "pulses: 4" "$TEST_DIR/spa.txt"
grep -q "histogram" "$TEST_DIR/spa.txt"
"$BIN_DIR/psrpca" -q "$TEST_DIR/input.fits" -k 2 \
    -o "$TEST_DIR/pca_profiles.txt" -c "$TEST_DIR/pca_coeffs.txt" \
    > "$TEST_DIR/pca.txt"
grep -q "total_variance" "$TEST_DIR/pca.txt"
[ -s "$TEST_DIR/pca_profiles.txt" ]
[ -s "$TEST_DIR/pca_coeffs.txt" ]
echo "  single-pulse/PCA: OK"

# Step 10: profile statistics (psrstat)
"$BIN_DIR/psrstat" -q "$TEST_DIR/clean.ar" -c name,snr,peak,flux,w50,w10 \
    > "$TEST_DIR/stat.txt"
grep -q "J0437-4715" "$TEST_DIR/stat.txt"
echo "  stat: OK"

# Step 11: dynamic spectrum (psrflux)
"$BIN_DIR/psrflux" -q "$TEST_DIR/clean.ar" -o "$TEST_DIR/flux.ds"
grep -q "Dynamic spectrum computed by psrflux" "$TEST_DIR/flux.ds"
grep -q "isub ichan time(min) freq(MHz) flux flux_err" "$TEST_DIR/flux.ds"
[ "$(grep -vc '^#' "$TEST_DIR/flux.ds")" -gt 0 ]
echo "  flux: OK"

# Step 12: profile difference (psrdiff)
"$BIN_DIR/psrdiff" -q "$TEST_DIR/clean.ar" "$TEST_DIR/clean.ar" \
    > "$TEST_DIR/diff.txt"
grep -q "reduced_chisq = 0" "$TEST_DIR/diff.txt"
echo "  diff: OK"

# Step 13: spectral power (psrsp)
"$BIN_DIR/psrsp" -q "$TEST_DIR/clean.ar" -o "$TEST_DIR/spec"
grep -q "total_flux_spectrum" "$TEST_DIR/spec_total_flux.txt"
grep -q "bin_flux_spectrum" "$TEST_DIR/spec_bin_flux.txt"
echo "  spectral: OK"

# Step 14: frequency-offset search (psrdnu); needs nchan >= 2 so use
# the zapped archive (before fscrunch).
"$BIN_DIR/psrdnu" -q "$TEST_DIR/input.zap" -n 20 > "$TEST_DIR/freq_offset.txt"
grep -q "frequency_offset" "$TEST_DIR/freq_offset.txt"
[ "$(grep -vc '^#' "$TEST_DIR/freq_offset.txt")" -eq 20 ]
echo "  dnu: OK"

# Step 15: command script interpreter (psrsh)
cat > "$TEST_DIR/script.psh" <<'PSHEOF'
# Test load + dedisperse + stats
load clean.ar
stats
# Test fscrunch to confirm channel count
fscrunch
stats
PSHEOF
(cd "$TEST_DIR" && "$BIN_DIR/psrsh" -q script.psh 2>/dev/null) > "$TEST_DIR/psh_out.txt"
grep -q "nchan" "$TEST_DIR/psh_out.txt"
echo "  sh: OK"

# Step 16: period-offset search (psrdm --period-range; nsub >= 2)
"$BIN_DIR/psrdm" -q "$TEST_DIR/input.zap" --dm-min 0 --dm-max 0 \
    --period-range 5 --period-step 2 --no-dedisperse \
    > "$TEST_DIR/period_offset.txt"
grep -q "best_period_offset" "$TEST_DIR/period_offset.txt"
echo "  period: OK"

# Step 17: quick smoke-test the new small tools (existence check)
for tool in psrover psrfix_single psrcull psrzap_periodic psrdiffdelay \
            psrpol psr4th psrstability psrwhite psrmodel psrwt; do
    "$BIN_DIR/$tool" --help >/dev/null 2>&1
done
echo "  small-tools: OK"

echo "INTEGRATION PASSED"
