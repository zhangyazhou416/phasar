# Phasar C++ API Reference

This page documents the main library headers for downstream users who
want to embed Phasar in their own C++ projects.

## Overview

```
phasar_core   — Archive, MJD, metadata, logging, error handling
phasar_io     — PSRFITS codec, CodecRegistry, FitsHduHandler
phasar_ops    — dedisperse, scrunch, baseline, RFI, FFT, PCA, DM search
phasar_rfi    — TimeFrequencyMask, median/IQR/SumThreshold
phasar_timing — polyco/Chebyshev predictors, TOA, MTM, timing model
phasar_pol    — Stokes conversion, Faraday, reception calibration
phasar_plot   — PGPLOT-based diagnostic plots (optional)
```

---

## phasar::core

### Archive
```cpp
#include <phasar/core/archive.hpp>

// Construct with shape (nsub, npol, nchan, nbin)
phasar::Archive arch(4, 4, 128, 1024);

// Access profiles (mutable float*)
float* profile = arch.profile_ptr(isub, ipol, ichan);

// Weights and frequencies
arch.weight(isub, ichan) = 1.0f;
arch.freq_mhz(isub, ichan) = 1420.0;

// Epochs and folding periods
arch.epochs[isub]         = phasar::MJD::from_double_days(60000.0);
arch.folding_periods[isub] = 0.714520;  // seconds
arch.durations_sec[isub]  = 30.0;

// Metadata
arch.meta.source_name      = "J0437-4715";
arch.meta.centre_freq_mhz  = 1400.0;
arch.meta.bandwidth_mhz    = -320.0;
arch.state.dm              = 26.764;
arch.state.pol_state       = phasar::PolState::Stokes;

// Shape queries
arch.nsub(); arch.npol(); arch.nchan(); arch.nbin();
arch.has_data(); arch.validate();
```

### MJD
```cpp
#include <phasar/core/mjd.hpp>

phasar::MJD t(60000, 43200, 0.5);  // day, sec, frac
phasar::MJD t2 = phasar::MJD::from_double_days(60000.5);
double sec = t.diff_seconds(t2);   // signed difference
phasar::MJD t3 = t.add_seconds(1.5);
```

---

## phasar::io

```cpp
#include <phasar/io/codec.hpp>

auto registry = phasar::io::CodecRegistry::create_default();
auto arch = registry.load("obs.fits");

phasar::io::WriteOptions wopt;
wopt.overwrite = true;
registry.save(arch, "out.fits", "psrfits", wopt);
```

---

## phasar::ops

### Dedisperse
```cpp
#include <phasar/ops/dispersion.hpp>

phasar::ops::DedisperseOptions opt;
opt.dm = 26.764;             // target DM (defaults to archive DM)
opt.ref_freq_mhz = 1400.0;   // reference frequency
phasar::ops::dedisperse(arch, opt);
```

### Scrunch
```cpp
#include <phasar/ops/scrunch.hpp>

phasar::ops::fscrunch(arch);   // all channels → 1
phasar::ops::tscrunch(arch);   // all sub-integrations → 1
phasar::ops::pscrunch(arch);   // all polarisations → total intensity
phasar::ops::bscrunch(arch, 2); // decimate phase bins by factor 2
```

### Baseline
```cpp
#include <phasar/ops/baseline.hpp>

auto base = phasar::ops::find_baseline(profile, nbin, 0.15);
// base.mean, base.rms, base.start_bin, base.width

auto stats = phasar::ops::compute_profile_stats(profile, nbin, 0.15);
// stats.peak, stats.snr, stats.mean, stats.rms, stats.baseline

phasar::ops::BaselineOptions bopt;
bopt.duty_cycle = 0.15;
phasar::ops::remove_baseline(arch, bopt);
```

### Profile Statistics & Widths
```cpp
#include <phasar/ops/profile_stats.hpp>

auto widths = phasar::ops::measure_widths(profile, nbin, 0.15);
// widths.peak_phase, widths.w50_phase, widths.w10_phase,
// widths.equivalent_width_phase

auto summary = phasar::ops::summarize_profile(profile, nbin, 0.15);
// summary.snr, summary.peak, summary.peak_phase, summary.excess_integral

auto arch_summary = phasar::ops::summarize_archive(arch, 0.15);
// arch_summary.integrated.snr, arch_summary.integrated.widths.w50_phase
```

### DM Search
```cpp
#include <phasar/ops/dm_search.hpp>

phasar::ops::DmSearchOptions opt;
opt.dm_min = 0.0; opt.dm_max = 500.0; opt.dm_step = 1.0;
auto result = phasar::ops::dm_search(arch, opt);
// result.best_dm, result.best_snr, result.dm_grid, result.snr
```

### Period-Offset Search
```cpp
#include <phasar/ops/period_offset.hpp>

phasar::ops::PeriodOffsetOptions opt;
opt.range_us = 10.0; opt.step_us = 0.5;
auto results = phasar::ops::search_period_offset(arch, opt);
// results[i].period_offset_us, results[i].snr
```

### PCA (Pulse-Stack Eigenprofiles)
```cpp
#include <phasar/ops/single_pulse.hpp>

phasar::ops::PcaOptions opt;
opt.components = 5;
auto pca = phasar::ops::profile_pca(arch, opt);
// pca.mean_profile, pca.eigenprofiles, pca.eigenvalues, pca.coefficients
```

---

## phasar::timing

### Loading a Predictor
```cpp
#include <phasar/timing/predictor.hpp>

auto predictor = phasar::timing::load_predictor(arch);
auto phase = predictor->phase(epoch, freq_mhz);
auto fspin = predictor->spin_freq_hz(epoch);
```

### Generating Predictors
```cpp
#include <phasar/timing/predict.hpp>

auto par    = phasar::timing::parse_par(par_text);
auto site   = phasar::timing::site_by_name("PARKES");
auto eph    = phasar::timing::JplEphemeris::from_file("de421.bsp");
auto model  = phasar::timing::TimingModel(par, site, *eph);

auto rows   = phasar::timing::generate_polyco(model, start, end);
auto text   = phasar::timing::format_polyco_text(rows);
auto cheby  = phasar::timing::generate_cheby_text(model, start, end, opt, lo, hi);
```

### TOA Measurement
```cpp
#include <phasar/timing/toa.hpp>

auto toas = phasar::timing::compute_toas(observation, template_ptr, nbin);
auto tim  = phasar::timing::format_tim(toas, "tempo2");
```

### Matrix Template Matching (MTM)
```cpp
#include <phasar/timing/mtm.hpp>

phasar::timing::MtmOptions opt;
opt.max_harmonic = 128;  // 0 = all
auto res = phasar::timing::mtm_fit(
    obs_I, obs_Q, obs_U, obs_V,
    tmpl_I, tmpl_Q, tmpl_U, tmpl_V, nbin, opt);
// res.shift_turns, res.shift_error_turns
// res.scale_i, res.scale_q, res.scale_l, res.diff_phase_deg
```

---

## phasar::pol

### Stokes Conversion
```cpp
#include <phasar/pol/stokes.hpp>

phasar::pol::convert_state(arch, phasar::PolState::Stokes);
phasar::pol::convert_state(arch, phasar::PolState::Coherence);
```

### Faraday Rotation
```cpp
#include <phasar/pol/faraday.hpp>

phasar::pol::RmSynthesisOptions opt;
opt.rm_min = -2000; opt.rm_max = 2000; opt.rm_step = 1.0;
auto result = phasar::pol::rm_synthesis(arch, opt);
// result.best_rm

phasar::pol::DefaradayOptions dopt;
dopt.rm = -23.5;
phasar::pol::defaraday(arch, dopt);
```

### Polarisation Calibration
```cpp
#include <phasar/pol/reception.hpp>

auto params = phasar::pol::estimate_reception(cal_on, cal_off);
phasar::pol::correct_reception(pulsar, params);
```

### Flux Calibration
```cpp
#include <phasar/pol/flux_cal.hpp>

phasar::pol::FluxCalibrationOptions fopt;
fopt.reference_flux_jy = 10.0;
auto flux = phasar::pol::calibrate_flux(standard_obs, fopt);
phasar::pol::apply_flux_scale(pulsar, flux.scale_factors_jy);
```

---

## phasar::rfi

```cpp
#include <phasar/rfi/median_iqr.hpp>
#include <phasar/rfi/mask.hpp>

// Automatic RFI detection
std::size_t flagged = phasar::rfi::zap_median(arch);
std::size_t flagged2 = phasar::rfi::zap_iqr(arch);

// Manual frequency-range flagging
phasar::rfi::TimeFrequencyMask mask(arch.nsub(), arch.nchan());
mask.flag_freq_range(arch, 1200.0, 1220.0);
mask.flag_edge_fraction(0.05);
mask.apply(arch);
```

---

## Logging

```cpp
#include <phasar/core/log.hpp>

phasar::log::Config cfg;
cfg.default_level = phasar::log::Level::Info;
phasar::log::init(cfg);

// Module-specific levels
phasar::log::configure_levels("io.psrfits:debug,ops:info");
```

---

## CMake Integration

```cmake
find_package(phasar REQUIRED)
target_link_libraries(my_app PRIVATE
    phasar::core
    phasar::io
    phasar::ops
    phasar::timing
    phasar::pol
    phasar::rfi
)
```

## pkg-config

```bash
g++ -std=c++17 main.cpp -o my_app $(pkg-config --cflags --libs --static phasar)
```
