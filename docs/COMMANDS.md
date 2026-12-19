# Phasar Operations Manual

This document describes all 25 `psr*` command-line tools of Phasar, organized by function. Each tool is cross-referenced with the PSRCHIVE command it replaces.

---

## Contents

1. [Inspection and Editing](#1-inspection-and-editing)
2. [Pre-processing](#2-pre-processing)
3. [RFI Mitigation](#3-rfi-mitigation)
4. [Merge and Split](#4-merge-and-split)
5. [Timing and Prediction](#5-timing-and-prediction)
6. [Polarisation and Calibration](#6-polarisation-and-calibration)
7. [Signal Analysis and Statistics](#7-signal-analysis-and-statistics)
8. [Plotting and Visualisation](#8-plotting-and-visualisation)
9. [Global Options](#9-global-options)

---

## 1. Inspection and Editing

### psrinspect — Inspect metadata and physical state

**Replaces**: `vap`, `psrstat`, `vip`

```bash
# Tabular output (default columns)
psrinspect obs.fits

# Custom columns
psrinspect -c file,name,nsub,nbin,freq,bw,dm,snr obs1.fits obs2.fits

# Structured JSON
psrinspect --json obs.fits

# Header only (skip loading profile arrays — very fast)
psrinspect -q obs.fits
```

| Option | Description |
|:---|:---|
| `-c,--columns` | Comma-separated field list (default: `file,name,nsub,npol,nchan,nbin,freq,bw,dm,length,state,dedisp`) |
| `--json` | Emit structured JSON |
| `--no-header` | Omit the column-header row |
| `-q` | Quiet (errors only on stderr) |

---

### psrstat — Profile statistics and pulse widths

**Replaces**: `psrstat` (profile-statistics subset)

```bash
# Default columns (S/N, peak, flux, W50, W10, ...)
psrstat obs.fits

# Custom selection
psrstat -c file,name,snr,peak,peak_phase,w50,w10 obs.fits

# Custom off-pulse fraction
psrstat --duty-cycle 0.2 obs.fits
```

| Option | Description |
|:---|:---|
| `-c,--columns` | Available fields: `file,name,nsub,npol,nchan,nbin,profiles,snr,peak,peak_phase,mean,rms,baseline,offpulse_rms,flux,weq,w50,w10` |
| `--no-header` | Omit the header row |
| `--duty-cycle` | Off-pulse baseline fraction (default 0.15) |

**Width definitions**:
- `w50`: full width at half maximum (linear interpolation between bins)
- `w10`: full width at 10% of peak excess
- `weq`: equivalent width = excess integral / peak excess (turns)

---

### psredit — Edit metadata fields

**Replaces**: `psredit`

```bash
# Change a single field
psredit obs.fits -c dm=26.764 -o fixed.fits

# Batch edit
psredit obs.fits -c name=J0437-4715,rm=-1.5,freq=1400 -o fixed.fits

# In-place edit
psredit obs.fits -m -c dm=26.764
```

| Option | Description |
|:---|:---|
| `-c` | `key=value` pairs; supported keys: `dm, rm, name, freq, bw, state, scale, site, telescope, observer, projid, mode, rcvr, be` |
| `-o,--output` | Output archive path |
| `-m,--in-place` | Modify in place |
| `-f,--force` | Overwrite existing output |

---

## 2. Pre-processing

### psrprocess — Composite pre-processing pipeline

**Replaces**: `pam`, `psrsh` (partial)

```bash
# Dedisperse + frequency-scrunch + time-scrunch + polarisation-scrunch
psrprocess obs.fits -D -F -T -p -o obs.DFTp

# Declarative JSON pipeline
psrprocess obs.fits --pipeline recipe.json -o obs.proc.fits

# Dedisperse only
psrprocess obs.fits -D -o dedisp.fits
```

| Option | Description |
|:---|:---|
| `-D,--dedisperse` | Dedisperse |
| `-F,--fscrunch` | Frequency-scrunch (all channels → 1) |
| `-T,--tscrunch` | Time-scrunch (all subints → 1) |
| `-p,--pscrunch` | Polarisation-scrunch (4 pols → total intensity) |
| `-b,--bscrunch` | Phase-scrunch (bin decimation) |
| `-r,--remove-baseline` | Subtract off-pulse baseline |
| `--pipeline` | JSON pipeline recipe file |
| `-o,--output` | Output path |
| `-m,--in-place` | Modify in place |

---

### psrsmooth — Adaptive profile denoising

**Replaces**: `psrsmooth`

```bash
# Adaptive Fourier (sinc) smoothing (default)
psrsmooth obs.fits -o obs.sm

# Gaussian kernel
psrsmooth obs.fits --method gaussian --sigma 2.0 -o obs.sm

# Boxcar moving average
psrsmooth obs.fits --method boxcar --width 5 -o obs.sm

# Normalise + print harmonic cutoffs
psrsmooth obs.fits -n -H
```

| Option | Description |
|:---|:---|
| `--method` | `sinc` (adaptive Fourier, default), `gaussian`, `boxcar` |
| `--sigma` | Gaussian kernel standard deviation in phase bins (default 1.0) |
| `--width` | Boxcar window width in phase bins (default 3) |
| `--min-harmonics` | Minimum harmonics retained by the sinc filter (default 2) |
| `--noise-band` | Fraction of highest harmonics used for noise-power estimation (default 0.3) |
| `-n,--normalize` | Normalise each profile so that sum-of-squares about DC = 1 |
| `-H,--print-harmonics` | Only print the per-(subint, channel) cutoff (do not write output) |
| `-e,--ext` | Output file extension (default `sm`) |
| `-o,--output` | Output path |

---

### psrreslice — Global phase rotation

**Replaces**: `reslice`

```bash
# Shift all profiles right by 0.1 turns
psrreslice obs.fits -p 0.1 -o shifted.fits

# In-place rotation
psrreslice obs.fits -p -0.05 -m -f
```

| Option | Description |
|:---|:---|
| `-p,--phase` | Phase shift in turns (positive = pulse moves left / earlier) |
| `-o,--output` | Output path |
| `-m,--in-place` | Modify in place |
| `-f,--force` | Overwrite |

---

## 3. RFI Mitigation

### psrzap — Automatic and manual RFI excision

**Replaces**: `paz`, `psrzap`

```bash
# Median + IQR detection
psrzap obs.fits --median --iqr -e zap

# 2D SumThreshold
psrzap obs.fits --sum-threshold -e zap

# Edge-channel clipping
psrzap obs.fits --edge 0.05 -e zap

# Manual frequency-band zap
psrzap obs.fits --freq 1200:1220 -e zap
```

| Option | Description |
|:---|:---|
| `--median` | Median-filter outlier detection |
| `--iqr` | Inter-quartile range threshold |
| `--sum-threshold` | 2D SumThreshold detection |
| `--edge` | Fraction of edge channels to clip |
| `--freq` | Frequency range to zap (`low:high` MHz) |
| `-e,--ext` | Output extension (e.g. `zap`) |
| `-o,--output` | Output path |
| `-m,--in-place` | Modify in place |

---

## 4. Merge and Split

### psrmerge — Concatenate along time or frequency

**Replaces**: `psradd`

```bash
# Time-concatenate
psrmerge part1.fits part2.fits -o combined.fits

# Frequency-concatenate
psrmerge --freq part1.fits part2.fits -o combined.fits
```

| Option | Description |
|:---|:---|
| `--freq` | Concatenate along the frequency axis (default: time) |
| `--no-sort` | Do not sort by epoch (time concatenation only) |
| `-o,--output` | Output path |
| `-f,--force` | Overwrite |

---

### psrsplit — Split along time or frequency

**Replaces**: `psrsplit`

```bash
# Split by sub-integration count
psrsplit obs.fits --nsub 4 -o chunk

# Split by channel count
psrsplit obs.fits --nchan 8 -o chunk
```

| Option | Description |
|:---|:---|
| `--nsub` | Max sub-integrations per chunk |
| `--nchan` | Max channels per chunk |
| `-o` | Output prefix (produces `prefix_000.fits` etc.) |

---

## 5. Timing and Prediction

### psrpredict — Generate phase predictors

**Replaces**: tempo `-pred`

```bash
# TEMPO1 polyco text
psrpredict obs.fits -p ephemeris.par -o polyco.dat

# T2PREDICT ChebyModelSet (--format cheby)
psrpredict obs.fits -p ephemeris.par --format cheby -o predictor.dat

# Embed POLYCO table into an archive
psrpredict obs.fits -p ephemeris.par --apply obs_with_polyco.fits
```

| Option | Description |
|:---|:---|
| `-p,--par` | `.par` ephemeris file |
| `-o,--output` | Output text file |
| `--apply` | Write the predictor into an output PSRFITS archive |
| `--format` | `polyco` (TEMPO1 text) or `cheby` (tempo2 ChebyModelSet) |
| `--site` | Observatory name (built-in table) |
| `--site-xyz` | Observatory ITRF coordinates `x,y,z` (km) |
| `--ephemeris` | JPL SPK ephemeris path (default `de421.bsp`) |
| `--nspan` | Block validity span in minutes (default 120) |
| `--ncoef` | Coefficients per block, 2..15 (default 15) |
| `--freq` | Reference frequency in MHz |
| `--freq-range` | Cheby frequency range `lo hi` in MHz |
| `--dut1` | UT1 − UTC in seconds (default 0) |
| `--clock-file` | Observatory clock-correction table (repeatable for chaining) |
| `--no-shapiro` | Disable solar-system Shapiro delay |
| `--no-solar-wind` | Disable spherical solar-wind delay |
| `-q` | Quiet mode |

---

### psrtoa — Time-of-arrival measurement

**Replaces**: `pat`

```bash
# Measure TOAs, write tempo2 .tim file
psrtoa obs.ar -s template.ar -o obs.tim

# Limit fit to 64 Fourier harmonics
psrtoa obs.ar -s template.ar -n 64 -o obs.tim

# Print to stdout
psrtoa obs.ar -s template.ar
```

| Option | Description |
|:---|:---|
| `-s,--template` | Template (standard) profile archive |
| `-o,--output` | `.tim` file path |
| `-n,--harmonics` | Maximum harmonic for the Fourier fit (0 = all) |
| `--format` | Output format: `tempo2` (default) or `format1` |
| `--no-be-delay` | Do not add PSRFITS BE_DELAY to arrival times |
| `--duty-cycle` | Off-pulse baseline fraction |

---

### psrfit — Timing-model fitting

**Replaces**: tempo fitting step

```bash
# Fit offset / F0 / F1 / DM from archives
psrfit obs1.ar obs2.ar -o updated.par

# Fit from .tim file
psrfit --tim toas.tim -p ephemeris.par -o updated.par

# Fit DM only, omit F1
psrfit obs.ar --no-f1 --fit-dm -o updated.par
```

| Option | Description |
|:---|:---|
| `-p,--par` | `.par` file (default: read from first archive's PSRPARAM) |
| `--tim` | Read TOAs from a `.tim` file (instead of computing from archives) |
| `-o,--output` | Output `.par` file |
| `--no-offset` | Do not fit the phase offset |
| `--no-f1` | Do not fit F1 |
| `--fit-dm` | Fit a DM correction |
| `--sigma-clip` | Sigma-clipping threshold (default 3.0) |

---

### psrdnu — Frequency-offset sweep

**Replaces**: `psrdnu`

```bash
# Search for optimal frequency offset
psrdnu obs.fits -n 50

# Custom baseline fraction
psrdnu obs.fits -n 100 -d 0.2
```

| Option | Description |
|:---|:---|
| `-n,--trials` | Number of trial steps (default 100, covering ±0.5 channel bandwidth) |
| `-d,--duty-cycle` | Off-pulse baseline fraction |

Output: `# frequency_offset snr` data rows.

---

## 6. Polarisation and Calibration

### psrcal — Single-axis noise-diode calibration

**Replaces**: `pac` (single-axis mode)

```bash
# Estimate differential gain/phase and apply to a pulsar archive
psrcal pulsar.ar --cal cal_on.ar --cal-off cal_off.ar -o cal.ar

# Print channel estimates only (JSON lines)
psrcal pulsar.ar --cal cal_on.ar --estimate-only
```

| Option | Description |
|:---|:---|
| `--cal` | CAL-ON archive |
| `--cal-off` | CAL-OFF archive (omit if `--cal` is already diode-differenced) |
| `-o,--output` | Calibrated archive path |
| `-m,--in-place` | Modify in place |
| `--estimate-only` | Only print the per-channel differential gain and phase |
| `--duty-cycle` | Off-pulse baseline fraction |

---

### psrpac — Full polarisation and flux-density calibration

**Replaces**: `pac` (full) + `fluxcal`

```bash
# Estimate receiver parameters from CAL data and correct
psrpac pulsar.ar --cal cal_on.ar --cal-off cal_off.ar -o cal.ar

# Save estimated parameters to JSON
psrpac pulsar.ar --cal cal_on.ar --save-model params.json --estimate-only

# Apply a pre-saved model
psrpac pulsar.ar --model params.json -o cal.ar

# Polarisation correction + flux calibration (10 Jy standard @ 1400 MHz,
# power-law index −0.7)
psrpac pulsar.ar --model params.json --flux-cal std.ar \
       --flux-jy 10.0 --flux-alpha -0.7 -o cal.ar
```

| Option | Description |
|:---|:---|
| `--cal` | CAL-ON archive |
| `--cal-off` | CAL-OFF archive |
| `--model` | Pre-computed receiver-model JSON file |
| `--save-model` | Write the estimated reception parameters to a JSON file |
| `--estimate-only` | Only estimate/print the parameters (skip correction) |
| `--flux-cal` | Standard-source observation for flux calibration |
| `--flux-jy` | Known flux density of the standard source (Jy) |
| `--flux-ref-freq` | Reference frequency of the flux density measurement (MHz, default 1400) |
| `--flux-alpha` | Spectral index α of the standard source (default 0) |
| `-o,--output` | Calibrated archive path |
| `-m,--in-place` | Modify in place |
| `--duty-cycle` | Off-pulse baseline fraction |

---

### psrrm — Faraday RM search and correction

**Replaces**: `rmfit`

```bash
# RM synthesis search (default −2000 to 2000 rad/m²)
psrrm obs.fits

# Search over a restricted range
psrrm obs.fits --rm-min -500 --rm-max 500 --rm-step 0.5

# Apply a known RM directly
psrrm obs.fits --rm -23.5 -o defarad.fits
```

| Option | Description |
|:---|:---|
| `--rm-min/max/step` | Search range and step (rad/m²) |
| `--rm` | Skip the search and apply this RM value |
| `--ref-freq` | Correction reference frequency (MHz; default: band centre) |
| `-o,--output` | Output path |
| `-m,--in-place` | Modify in place |

---

## 7. Signal Analysis and Statistics

### psrspa — Single-pulse analysis and giant-pulse detection

**Replaces**: `spa`

```bash
# Total-flux method, detection factor 5
psrspa obs.fits -g 5

# Peak method with a phase window
psrspa obs.fits -m peak -p 0.3 -w 0.05

# Logarithmic flux histogram
psrspa obs.fits -l -b 50
```

| Option | Description |
|:---|:---|
| `-m,--method` | `total` (sum of all bins), `peak` (maximum bin), `phase` (fixed phase window) |
| `-g,--factor` | Giant-pulse threshold factor (default 5) |
| `-n,--norm` | Flux normalisation (default: sample mean) |
| `--offset` | Additive offset applied to normalised fluxes |
| `-p,--phase` | Phase centre in turns (0..1) |
| `-w,--width` | Phase window width in turns |
| `-b,--bins` | Histogram bin count (default 30) |
| `-l,--log` | Logarithmic flux scale for the histogram |
| `--duty-cycle` | Off-pulse baseline fraction |

Output: pulse count, mean flux, detection threshold, giant-pulse table, probability histogram.

---

### psrpca — Pulse-stack principal component analysis

**Replaces**: `psrpca`

```bash
# Top 5 eigenprofiles
psrpca obs.fits -k 5

# Write eigenprofiles and coefficients to files
psrpca obs.fits -k 3 -o eigprof.txt -c coeffs.txt
```

| Option | Description |
|:---|:---|
| `-k,--components` | Number of eigenprofiles (default 5) |
| `--max-iterations` | Subspace-iteration limit (default 200) |
| `--tolerance` | Eigenvalue convergence tolerance (default 1e-9) |
| `--no-mean` | Do not subtract the mean profile |
| `-o,--output` | Eigenprofile table file |
| `-c,--coefficients` | Coefficients file |

---

### psrsp — Spectral power

**Replaces**: `psrsp`

```bash
# Total flux spectrum + bin-by-bin spectral slope
psrsp obs.fits

# Write to files
psrsp obs.fits -o myspec
# → produces myspec_total_flux.txt and myspec_bin_flux.txt
```

| Option | Description |
|:---|:---|
| `-o,--output` | Output file prefix (writes `<prefix>_total_flux.txt` and `<prefix>_bin_flux.txt`) |
| `-d,--duty-cycle` | Off-pulse baseline fraction |

Output:
- **Total flux spectrum**: `freq flux flux_error` per channel
- **Bin-by-bin spectral slope**: `phase slope slope_error intercept` per phase bin (weighted linear fit of amplitude vs frequency)

---

### psrflux — Dynamic spectrum

**Replaces**: `psrflux`

```bash
# Self-standard (the archive's own integrated profile)
psrflux obs.fits -o flux.ds

# External standard archive
psrflux obs.fits -s standard.ar -o flux.ds

# Global-alignment mode (dedisperse, align standard once)
psrflux obs.fits -a global -o flux.ds

# Per-profile shift fit
psrflux obs.fits -a each -o flux.ds
```

| Option | Description |
|:---|:---|
| `-s,--standard` | Standard-profile archive (default: self-standard) |
| `-a,--align` | Alignment mode: `global` (align once, default), `each` (per-profile shift fit), `none` (dedisperse only) |
| `-e,--ext` | Output extension (default `ds`) |
| `-o,--output` | Output text file |
| `--duty-cycle` | Off-pulse baseline fraction |

Output columns: `isub ichan time(min) freq(MHz) flux flux_err`.

---

### psrdiff — Profile-by-profile archive comparison

**Replaces**: `psrdiff`

```bash
# Compare two archives (first = reference)
psrdiff ref.ar data.ar

# Use -s to specify the reference explicitly
psrdiff -s ref.ar data1.ar data2.ar

# Weight by off-pulse noise variance, per-polarisation breakdown
psrdiff -W --per-pol ref.ar data.ar
```

| Option | Description |
|:---|:---|
| `-s,--standard` | Reference archive (positional args are then data archives) |
| `-W,--weighted` | Weight by off-pulse baseline variance (psrdiff -W) |
| `--per-pol` | Print per-polarisation breakdown |
| `--per-chan` | Print per-channel breakdown |
| `--duty-cycle` | Off-pulse baseline fraction |

Output: reduced χ², RMS difference, maximum absolute bin difference, number of profile pairs compared.

---

### psrdm — DM search

**Replaces**: `pdmp` (DM-sweep portion)

```bash
# Search for the optimal DM
psrdm obs.fits --dm-min 0 --dm-max 500 --dm-step 1.0
```

| Option | Description |
|:---|:---|
| `--dm-min/max/step` | DM search range and step (pc/cm³) |

Output: `# best_dm = ... S/N = ...` followed by the DM vs S/N table.

---

## 8. Plotting and Visualisation

### psrplot — Publication-quality static plots

**Replaces**: `pav`, `psrplot`

```bash
# Interactive /SDL window (default 2×2 summary)
psrplot obs.fits -D

# Summary plot to PDF
psrplot obs.fits -D --kind summary -o fig.pdf

# Polarisation plot (I, L, V + position angle)
psrplot obs.fits -D --kind pol -o pol.png

# Frequency-phase heatmap
psrplot obs.fits -D --kind freq -o freqphase.pdf

# Dark theme with viridis colormap
psrplot obs.fits -D --cmap viridis --dark -o fig.png
```

| Option | Description |
|:---|:---|
| `-k,--kind` | `summary` (2×2), `profile`, `pol`, `freq`, `time`, `dynspec` |
| `--cmap` | 2D colormap: `viridis`, `inferno`, `gray`, `heat` |
| `-o,--output` | Output file (`.pdf` / `.png` / `.ps` / `.tex`) |
| `-d,--device` | Explicit PGPLOT device (e.g. `/SDL`, `a.pdf/PDF`) |
| `-D,--dedisperse` | Dedisperse before plotting |
| `--remove-baseline` | Subtract off-pulse baseline before plotting |
| `--dark` | Dark background theme |
| `--width` | Canvas width in inches (default 10.0) |
| `--aspect` | Height / width ratio (default 0.72) |

---

### psrpazi — Interactive RFI zapper (terminal)

**Replaces**: `pazi`

```bash
psrpazi obs.fits
```

Keyboard controls (PGPLOT window):

| Key | Action |
|:---|:---|
| `f` | Frequency-phase mode |
| `t` | Time-phase mode |
| `b` | Phase-bin editing mode |
| `a` | Toggle integrated (all-subint / all-channel) view |
| `u` | Undo last operation |
| `Right-click` | Select / zap RFI regions |
| `s` | Save current mask state |
| `q` | Quit |

---

### psrgui — Modern interactive workbench

**Replaces**: `pazi`, `paas`, `pdmp` (partial)

```bash
psrgui obs.fits
```

Dear ImGui + ImPlot based GUI supporting:
- Heatmap rubber-band RFI flagging
- Real-time DM preview and dedispersion
- Median / IQR / SumThreshold automatic RFI detection
- Undo / redo (Ctrl+Z / Ctrl+Y)
- Save (Ctrl+S)

---

## 9. Global Options

All `psr*` commands share the following options:

| Option | Description |
|:---|:---|
| `-q,--quiet` | Quiet mode; only errors on stderr |
| `-v,--verbose` | Increase verbosity (`-v` = debug, `-vv` = trace) |
| `-V,--version` | Print version string |
| `--log-level` | Log level: `trace|debug|info|warn|error|critical|off`, with per-module overrides (e.g. `io.psrfits:debug,ops:warn`) |
| `--log-file` | Also write logs to a rotating file |
| `--no-color` | Disable coloured stderr output |

Environment variables:

| Variable | Description |
|:---|:---|
| `PHASAR_LOG_LEVEL` | Default log level (same syntax as `--log-level`) |
| `PHASAR_EPHEMERIS` | JPL SPK ephemeris path (used by `psrpredict`) |