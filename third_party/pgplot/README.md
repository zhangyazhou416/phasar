# PGPLOT (C11 rewrite)

**English** | [中文](README.zh.md)

A pure **C11 rewrite** of the PGPLOT graphics subroutine library, API-compatible with the original [PGPLOT 5.2.2](https://astro.caltech.edu/~tjp/pgplot/) (source baseline: [pgplot-autotool](https://github.com/djerius/pgplot-autotool) 5.2.2-9):

- **C API**: 110 `cpg*` functions (`cpgplot.h`), signatures identical to the original
- **Fortran API**: exports gfortran-ABI symbols (`pgline_`, `grclip_`, ...), so existing Fortran programs link against the new library **without changing a single line**

No Fortran compiler or libgfortran runtime is needed anymore. Built with CMake, native on Linux and macOS.

## Highlights

- **Modern rendering on every raster surface** (PNG / PPM / SDL / XWINDOW): analytic-coverage anti-aliasing for strokes, exact polygon fills and subpixel-positioned, Lanczos-scaled text -- plot quality on par with matplotlib
- **Multilingual UTF-8 text**: labels in Chinese, Japanese, Korean, Russian, Greek ... on one plot, with per-script fallback faces discovered automatically through fontconfig
- **Flexible font customization**: font family, four per-style files, or a single all-purpose file -- one environment variable each
- **Vector output**: PDF, PostScript and a /LATEX driver whose output LaTeX typesets directly (native fonts, `\rotatebox` labels)
- **API compatible**: 110 `cpg*` functions plus the gfortran ABI -- existing C and Fortran programs relink unchanged
- **The original's bugs fixed** while behaviour stays compatible (each fix is documented in the commit and docs)

## Status

The core rewrite is complete and verified:

| Verification | Result |
|---|---|
| All 17 original Fortran demos (pgdemo1~17) link and run against the new library | All pass |
| Per-opcode driver call counts vs original (`PGPLOT_DEBUG`) | 17/17 identical |
| PostScript / PNG golden file comparison | Byte-identical (after normalizing date lines) |
| Unit tests (string semantics / font data / dual-library comparison / native text) | CTest 5/6 (the sixth, pgmatch, needs a reference Fortran library that is optional) |

See [docs/DESIGN.md](docs/DESIGN.md) (architecture and technical decisions) and [docs/devlog.md](docs/devlog.md) (development log).

## Output: same as the original — with the original's bugs fixed

The plots below were produced by the **same example source code**, rendered
once against this library and once against the original Fortran PGPLOT
5.2.2, on the same `/png` device at the same size (850 × 680).

**`example_showcase` — a high-detail composite: Mandelbrot escape-time
map (311 × 233 smooth rainbow), 30 overlaid contour levels, the dashed
escape orbit of a chaotic point and a colour wedge:**

![showcase example: this project vs original](docs/images/compare_showcase.png)

The same example rendered at 1700 × 1360 by this library alone — image
rows wider than the original's 1024-pixel limit are chunked, nothing is
dropped:

![showcase at 1700 x 1360](docs/images/showcase_hd.png)

**`example_fonts` — the four font styles: native outline text (this
project) vs the original's Hershey strokes:**

![fonts example: this project vs original](docs/images/compare_fonts.png)

**`example_contour` — identical contour geometry, with native outline
text on this side:**

![contour example: this project vs original](docs/images/compare_contour.png)

**Rendering quality, zoomed in.** Text is set in real outline fonts
(native text is the default on capable drivers), and all line work from
the raster/window drivers goes through an analytic anti-aliasing engine
with linear-light compositing — the original draws hard aliased pixels
with stroke fonts:

![rendering quality: native text and anti-aliasing](docs/images/compare_quality.png)

## What this rewrite adds over the original

| | Original Fortran PGPLOT 5.2.2 | This project |
|---|---|---|
| Build system | imake/autotools + Fortran compiler | CMake, any C11 compiler |
| Runtime dependencies | libgfortran always loaded | libc + libm; libpng / SDL2 / X11 / FreeType all optional |
| `/PDF` output | none (PostScript only) | native vector PDF 1.4, multi-page, selectable text (with `PGPLOT_NATIVE_TEXT`) |
| Interactive windows | X11 only (needs X server, pgxwin_server helper) | `/SDL`: one SDL2 code path native on Linux **and macOS** (no XQuartz); `/XWINDOW` single-process, no helper daemon; `/WG` native Win32 GDI on Windows (no extra libraries) |
| Outline text | none | FreeType on PNG/SDL/XW/WG; PDF/PS use the standard base-14 fonts |
| Images wider than 1024 px on 'P' devices | columns silently dropped | rows are chunked, nothing is lost (see gallery above) |
| Text | Hershey stroke fonts only | Hershey (default, byte-compatible) + optional native outline text |
| Testing | — | CTest suite incl. a dual-library acceptance gate diffed against the original |
| Debugging | — | `PGPLOT_DEBUG` per-opcode driver call counts, `/NULL` device |
| Documentation | manual (external) | `docs/DESIGN.md`, `docs/api.md`, `docs/devlog.md` in-repo |

## Build & install

Requirements: CMake ≥ 3.16, a C11 compiler. Optional: libpng (PNG driver), SDL2 (interactive window), libX11 (X11 drivers), FreeType (outline text for PNG/SDL/XW).

Debian/Ubuntu: install the optional dependencies with

```bash
sudo apt install libpng-dev libsdl2-dev libx11-dev libfreetype-dev
```

Each one is optional — CMake auto-disables the corresponding driver when
it is missing. For the Fortran examples also install `gfortran`.

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j$(nproc)
ctest --test-dir build          # unit tests
cmake --install build --prefix /usr/local
```

Installed layout:

```
include/pgplot/cpgplot.h       # C API header
include/pgplot/driver.h        # driver protocol header (for custom drivers)
lib/libpgplot.so               # everything: cpg* + pg*_ + gr*_ + drivers
lib/libpgplot.a                # static library
lib/libcpgplot.so              # compatibility symlink -> libpgplot.so
                               #   (old '-lcpgplot' build scripts keep working)
libexec/pgplot/grfont.dat      # Hershey font data
libexec/pgplot/rgb.txt         # colour-name database
lib/pkgconfig/{pgplot,cpgplot}.pc
```

CMake options (auto-disabled when a dependency is not found):

| Option | Default | Description |
|---|---|---|
| `PGPLOT_BUILD_SHARED` / `PGPLOT_BUILD_STATIC` | ON | shared / static library |
| `PGPLOT_FORTRAN_ABI` | ON | export `pg*_`/`gr*_` Fortran ABI symbols |
| `PGPLOT_WITH_SDL` | ON | `/SDL` interactive window driver (Linux+macOS, needs SDL2) |
| `PGPLOT_WITH_WG` | ON (Windows) | `/WG` interactive window driver (Windows, pure Win32 GDI -- no dependencies) |
| `PGPLOT_WITH_PNG` | ON | `/PNG`, `/TPNG` drivers (needs libpng) |
| `PGPLOT_WITH_X11` | ON | X11 drivers `/XWINDOW`, `/XSERVE` (needs libX11) |

## Usage

### C

```c
#include <math.h>
#include <cpgplot.h>          /* or <pgplot/cpgplot.h>, depending on -I */

int main(void)
{
    int id = cpgopen("/ps");              /* open device; <=0 on failure */
    if (id <= 0) return 1;

    cpgenv(0.0f, 10.0f, -1.0f, 1.0f, 0, 0);
    cpglab("x", "sin(x)", "Example");
    float x[100], y[100];
    for (int i = 0; i < 100; i++) {
        x[i] = 0.1f * i;
        y[i] = sinf(x[i]);
    }
    cpgline(100, x, y);
    cpgclos();
    return 0;
}
```

```bash
cc demo.c -o demo $(pkg-config --cflags --libs cpgplot) -lm
# or: -I<prefix>/include/pgplot -lpgplot
```

See [docs/api.md](docs/api.md) for the complete C API reference,
text escape sequences, the Fortran ABI and the driver interface.

### Fortran (existing programs unchanged)

```fortran
      PROGRAM DEMO
      CALL PGOPEN('/ps')
      CALL PGENV(0.0, 10.0, -1.0, 1.0, 0, 0)
      CALL PGLAB('x', 'sin(x)', 'Example')
      CALL PGLINE(N, X, Y)
      CALL PGCLOS
      END
```

```bash
gfortran demo.f -o demo -L<prefix>/lib -lpgplot -lm
```

## Devices

| Device | Type | Notes |
|---|---|---|
| `/NULL` | no output | testing / suppress output (`PGPLOT_DEBUG` prints driver call counts) |
| `/PS` `/VPS` `/CPS` `/VCPS` | PostScript | landscape/portrait × mono/colour, default file `pgplot.ps` |
| `/PNG` `/TPNG` | PNG | paletted PNG, default `pgplot.png` (`/TPNG` transparent); multi-page files are numbered `_N` |
| `/PDF` | PDF | native vector PDF (PDF 1.4), default file `pgplot.pdf`; multi-page plots go into one PDF; new in this rewrite |
| `/PPM` `/VPPM` | PPM (P6) | raw RGB raster, default `pgplot.ppm`; page '#' or `_N` naming |
| `/GIF` `/VGIF` | GIF87a | self-contained LZW, 256-colour palette, default `pgplot.gif` |
| `/LATEX` | LaTeX | `\put`/`\line`/`\multiput` picture environment, default `pgplot.tex`; text typeset with LaTeX fonts (`graphicx` for rotated labels) and PGIMAG/PGGRAY drawn as vector colour cells (`xcolor`) |
| `/CGM` `/CGMD` | CGM | Computer Graphics Metafile (indexed / direct colour), default `pgplot.cgm` |
| `/XWINDOW` `/XSERVE` | X11 window | Xlib, compatible device names with the original; single-process (no pgxwin_server); needs X11. /XSERVE is an alias for the same window |
| `/SDL` | interactive window | SDL2, one code path for Linux/macOS (no XQuartz needed on macOS) |
| `/WG` | interactive window | Windows GDI (user32/gdi32 ship with the OS): same raster engine and cursor protocol as `/XWINDOW`; `PGPLOT_WG_WIDTH/HEIGHT` set the window size, `PGPLOT_WG_HOLD=0` skips the linger-on-close wait |

Environment variables match the original (`PGPLOT_DEV`, `PGPLOT_FONT`, `PGPLOT_DIR`, `PGPLOT_RGB`, `PGPLOT_PS_WIDTH/HEIGHT`, `PGPLOT_PNG_WIDTH/HEIGHT`, ...); the PDF driver adds `PGPLOT_PDF_WIDTH/HEIGHT`. `PGOPEN('?')` prompts for a device. The `/PNG` driver renders modern output by default: 1700x1360 at 170 dpi (the original 10x8 in layout with twice the pixels; `PGPLOT_PNG_WIDTH/HEIGHT` override, and the dpi follows the width so the physical width stays 10 in) with anti-aliased rendering (`PGPLOT_PNG_AA`, default 1, `0` disables and keeps the original indexed-palette format; output is RGB, or RGBA for `/TPNG`).

The raster/window engines composite coverage in **linear light** (gamma 2.2, override with `PGPLOT_PNG_GAMMA`) and draw with subpixel geometry. Rectangle fills use exact fractional area coverage and polygon fills compute the exact polygon/pixel intersection area (the Agg cell-rasterizer result, without sub-scanline quantisation). FreeType text is positioned at subpixel coordinates at every scale (26.6 fixed-point deltas); with supersampling it is rendered unhinted at the higher resolution too.

For figures that need more, `PGPLOT_PNG_SUPERSAMPLE=2` (up to 4) rasters at 2x2 (or NxN) subpixel resolution and resamples down with a separable **Lanczos-3** filter: visibly smoother curves and text at about 4x the render time; `1` (the default) turns it off.

Interactive SDL windows **record the drawing operations** (lines, dots, fills, polygons, image rows, text glyphs and attribute changes) and, when the user resizes the window, re-rasterise the whole picture at the new resolution — vector-crisp text and curves, not a stretched bitmap. If the recording cannot be used (or has changed since the last replay), the driver falls back to Lanczos-3 resampling of the retained frame, and the backend's best texture filtering (`SDL_HINT_RENDER_SCALE_QUALITY=best`) is the last resort. Set `PGPLOT_SDL_REPLAY_SS=2` (up to 4) to supersample the replay as well; the default (1) keeps resizing responsive.

Presentation copies the premultiplied RGBA frame straight into a locked streaming texture (row-wise `memcpy`) and skips CPU resampling for pixel-level window-manager size adjustments, so a 1200x960 frame presents in a few milliseconds. `PGPLOT_SDL_VSYNC=0` disables the vblank wait (useful for benchmarks or software/remote rendering); the default is vsync on.

Image resampling is nearest-neighbour by default, matching the original library. Set `PGPLOT_IMAGE_FILTER=linear` (or `bilinear`) to bilinearly interpolate array values when images are scaled or rotated — the matplotlib-style `imshow` behaviour, opt-in so the default output stays byte-compatible.

PGPLOT's image API samples the data array onto the device pixel grid by definition (there is no interpolation parameter, unlike `imshow`); the engine renders those pixel blocks area-correctly, and under supersampling the final filter keeps their edges clean.

## Packaging (deb / rpm / tgz / dmg)

The CMake build carries CPack configuration with two components:
`runtime` (shared library + font/colour data) and `dev` (headers,
static library, pkg-config).  After a normal build:

```sh
cd build
cpack -G DEB        # pgplot-c11_<ver>.deb + pgplot-c11-dev_<ver>.deb
cpack -G RPM        # pgplot-1.0.0-1.x86_64.rpm + pgplot-devel-... (needs rpmbuild)
cpack -G TXZ        # portable pgplot-1.0.0-Linux.tar.xz
```

### Replacing a system PGPLOT installation

The packages are named `pgplot-c11` / `pgplot-c11-dev` so apt never
confuses them with the distribution's giza-based `libpgplot0`.  They
declare the standard drop-in contract:

```
Provides/Conflicts/Replaces: pgplot5, libpgplot0, libcpgplot0
```

so packages that depend on the original `pgplot5` are satisfied, and
the alternatives cannot be co-installed.  Installing also provides
everything older builds expect:

- `libpgplot.so.5`, `libcpgplot.so.5` symlinks (upstream sonames, for
  already-linked binaries)
- `libcpgplot.a` (static link name)
- `/usr/include/cpgplot.h` and `/usr/include/pgplot/`
- `/usr/lib/pgplot5/{grfont.dat,rgb.txt}` (legacy `PGPLOT_DIR`)
- `pkg-config` files `pgplot` and `cpgplot`

```sh
sudo apt install ./pgplot-c11_*.deb ./pgplot-c11-dev_*.deb
```

(this removes an existing `pgplot5` package automatically).  Verify
with `pkg-config --cflags --libs cpgplot` and a normal
`gcc prog.c -lpgplot -lm`.

On macOS `cpack -G DragNDrop` produces a .dmg.  The runtime package
carries automatic shared-library dependencies on Debian (dpkg-
shlibdeps).  Package metadata (maintainer, descriptions, release
number) lives in the CPack block at the end of the top-level
CMakeLists.txt; the project version lives in the root `VERSION` file
and drives the library version, pkg-config and package version alike.

## GitHub Releases

Packages are published automatically: tag a version and push, and CI
(Ubuntu + macOS) builds and attaches deb / rpm / txz / dmg to the
release page.

```sh
git tag v1.0.0
git push origin main v1.0.0
```

The tag must match the root `VERSION` file (v1.0.0 <-> 1.0.0).

## Fonts and native text

PGPLOT's built-in Hershey stroke fonts remain the base: four styles are
available through `pgscf` (C: `cpgscf`): `1` normal (default), `2`
roman, `3` italic, `4` script. They can also be switched inside a
string with `\fn`, `\fr`, `\fi`, `\fs`. `examples/c/fonts.c` draws a
sample of all four.

Native (outline) text is used by default on capable drivers -- `/PDF`,
`/PS` (all variants; base-14 fonts), `/LATEX` (T1 PostScript families,
typeset by LaTeX itself) and `/PNG` (FreeType, enabled when the library
was built with FreeType; falls back to strokes otherwise). Each
printable ASCII character is drawn with a standard font, and text
length, justification and text-background boxes use the same metrics.
Set `PGPLOT_NATIVE_TEXT=0` (or `NO`) to draw Hershey strokes instead.
`/LATEX` rotated labels use `\rotatebox`, so image/rotated-text figures
must load `\usepackage{graphicx}` (and `\usepackage{xcolor}` for
PGIMAG/PGGRAY cells).

| `pgscf` | `/PDF`, `/PS`, `/LATEX` font | `/PNG`, `/PPM`, `/SDL`, `/XW` font (FreeType) |
|---|---|---|
| 1 normal | Helvetica | family regular |
| 2 roman | Times-Roman | family bold |
| 3 italic | Times-Italic | family italic |
| 4 script | Times-BoldItalic (the standard 14 fonts have no script face) | family bold italic |

The raster drivers resolve the four styles of one font family through
`fc-match` with static path fallbacks.  The default family is
**Inter** (wide, modern; auto-detected among Inter / Noto Sans /
DejaVu Sans); switch it with `PGPLOT_FONT_FAMILY="Noto Serif"` (any
installed family).  When the matched file has no real italic style
(for example DejaVu Oblique is not installed), fonts 3 and 4 are
drawn with a synthesized ~12 deg oblique so they stay distinct from
fonts 1 and 2.

### Choosing a font family

The default family is auto-detected at run time (Inter, then Noto
Sans, then DejaVu Sans -- first one installed wins).  To use any
family known to fontconfig:

```sh
PGPLOT_FONT_FAMILY="Noto Serif"  ./example_formulas /png
PGPLOT_FONT_FAMILY="Liberation Sans" ./example_formulas /xwindow
```

![The same plot in three families](docs/images/font_families.png)

### Custom font files (per style)

For full control -- say a house font for regular text and a
companion bold for titles -- point each `pgscf` style at its own
file.  These override the family resolution:

```sh
PGPLOT_FONT_REGULAR=/path/MyFont-Regular.otf     # pgscf 1
PGPLOT_FONT_BOLD=/path/MyFont-Bold.otf           # pgscf 2
PGPLOT_FONT_ITALIC=/path/MyFont-Italic.otf       # pgscf 3
PGPLOT_FONT_BOLD_ITALIC=/path/MyFont-BoldItalic.otf  # pgscf 4
./example_formulas /pdf
```

A single file for all four styles works too:

```sh
PGPLOT_PNG_TTF=/path/OneFont.ttf ./example_line_plot /png
```

Precedence, most specific first: per-style files, then
`PGPLOT_PNG_TTF`, then `PGPLOT_FONT_FAMILY`, then the auto-detected
default, then built-in fallback paths.  (Historic note:
`PGPLOT_FONT` is unrelated -- it selects the Hershey stroke font
database used when characters fall back to strokes.)

### Multilingual text (UTF-8)

The native text path accepts full UTF-8: any codepoint the
configured family covers is rendered through FreeType; scripts the
family lacks (CJK, Cyrillic in a Latin-only face, ...) trigger an
on-demand fallback face discovered through fontconfig charset
matching (`fc-match ':charset=4E2D'`), so Chinese, Japanese and
Korean render on the same plot as Latin, Greek and Cyrillic without
any setup.  Characters with no glyph anywhere fall back to Hershey
strokes individually.  Justification and centering use the real
glyph advances.  (Complex-script shaping -- Arabic joining, RTL --
is not implemented.)

`example_multilang` renders one plot labelled in nine languages:

![Multilingual labels](docs/images/multilang.png)

## Repository layout

```
src/
├── pg/            # 141 pg*.c public API routines (1:1 with original pg*.f)
├── grpckg/        # 98 gr*.c internal routines (state/clip/text/image engine)
├── cpg/           # 110 cpg* C binding wrappers
├── drivers/       # null / ps / png / sdl + registry.c driver table
├── font/          # font loader + pgpack tool + Hershey source data
├── sys/           # system layer (date/user name/terminal)
├── pgstate.c      # global state (former COMMON blocks)
├── pgstr.c        # Fortran CHARACTER semantics helpers
└── pgsys.c        # GRGENV/GRWARN/GRGFIL system interface
include/pgplot/    # public headers (cpgplot.h, driver.h) + internal headers
tests/             # unit tests + new-vs-original dual-library comparison
```

`grfont.dat` is generated at build time from `grfont.txt` and compiled into the library.

## References

- Original PGPLOT: <https://astro.caltech.edu/~tjp/pgplot/>
- autotools port (source baseline of this project): <https://github.com/djerius/pgplot-autotool>
- Another C reimplementation (modern OpenGL interface): <https://github.com/danieljprice/giza/>

## License

Follows the original PGPLOT license: free for non-commercial use, retaining the copyright notices of Tim Pearson and contributors.
