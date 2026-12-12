/* sdldriv.c -- PGPLOT SDL2 unified window driver.
 *
 * Software-raster into an RGBA pixel buffer, presented to an SDL window
 * via SDL_Texture on op14/op16. Interactive cursor/band through
 * SDL_PollEvent during op17.
 *
 * Device type: /SDL (single variant, no MODE parameter)
 * Capabilities: ICTATRQNYNS
 */
#include "pgplot/pgplot_config.h"

/* The whole driver needs SDL2.  When the configure probe did not find
 * it, the file compiles to an empty translation unit and registry.c
 * drops the /SDL entry. */
#if PGPLOT_WITH_SDL

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <SDL.h>
#include "raster_aa.h"
#ifdef PN_HAVE_FREETYPE
#include "text_ft.h"
#endif

#include "pgprot.h"
#include "pgstr.h"

#define SDL_DRV_MAXDEV    8
#define SDL_DRV_NCOLORS   256
#ifdef PN_HAVE_FREETYPE
#define SDL_DRV_CAPS      "ICTATRPNYNST"
#else
#define SDL_DRV_CAPS      "ICTATRPNYNS"
#endif
#define SDL_DRV_IDENT     "PGPLOT /SDL"
#define SDL_DRV_DEFNAM    ""
#define SDL_DRV_DEFAULT_W 900
#define SDL_DRV_DEFAULT_H 720
#define SDL_DRV_BASE_W    1200    /* width at which the base dpi applies */
#define SDL_DRV_BASE_DPI  120.0f

static const char *sdl_drv_name =
    "SDL   (SDL2 window [Linux/macOS unified])";

static const unsigned char sdl_colors[] = {
      0,   0,   0,  255, 255, 255,  255,   0,   0,    0, 255,   0,
      0,   0, 255,    0, 255, 255,  255,   0, 255,  255, 255,   0,
    255, 128,   0,  128, 255,   0,    0, 255, 128,    0, 128, 255,
    128,   0, 255,  255,   0, 128,   85,  85,  85,  170, 170, 170
};

/* Recorded drawing operations, replayed at the window resolution when
 * the user resizes (SDL has no retained mode of its own). */
enum {
    SDL_EV_BEGIN = 1,
    SDL_EV_LINE,
    SDL_EV_DOT,
    SDL_EV_SETCI,
    SDL_EV_SETCR,
    SDL_EV_SETLW,
    SDL_EV_POLY,
    SDL_EV_RECT,
    SDL_EV_PIXLINE,
    SDL_EV_TEXT
};

typedef struct {
    int type;
    int ci;                 /* SETCI: index; BEGIN: initial index */
    int lw;                 /* SETLW: PGPLOT line width units */
    int n;                  /* POLY/PIXLINE: element count */
    float a[6];             /* coords/attributes (see handlers) */
    unsigned char *data;    /* POLY: interleaved x,y floats; PIXLINE: indices */
} sdl_ev;

typedef struct {
    sdl_ev *ev;
    int n, cap;
    int w, h;               /* picture size the recording belongs to */
} sdl_rec;

typedef struct {
    int npages;
    int open;
    SDL_Window *window;
    SDL_Renderer *renderer;
    SDL_Texture *texture;
    int tex_w, tex_h;       /* texture dimensions (window size) */
    unsigned char *scaled;  /* Lanczos-resampled frame at window size */
    int scaled_w, scaled_h;
    Uint32 *stage;          /* ABGR8888 rows top-down, for the texture */
    int stage_w, stage_h;
    pnr_ctx rc;             /* premultiplied RGBA buffer (raster_aa) */
    int needs_present;
    int fnpts, fptgot;      /* polygon fill state (opcode 20) */
    float fvx[256], fvy[256];
    int lw_units;           /* current PGPLOT line width */
    sdl_rec rec;            /* recorded drawing operations */
    unsigned char *replay_px;   /* frame re-rendered at window size */
    int replay_w, replay_h;
    int replay_serial;      /* rec.n when replay_px was produced */
} sdl_dev_t;

static sdl_dev_t *sdl_devs[SDL_DRV_MAXDEV];
static int sdl_active = -1;
static int sdl_first = 1;
static int sdl_video_init;
static int sdl_hold = -1;   /* linger on close; -1 = not yet read */


static void sdl_drv_init(void)
{
    if (!sdl_first)
        return;
    sdl_first = 0;
    memset(sdl_devs, 0, sizeof(sdl_devs));
    /* SDL_Init installs SIGINT/SIGTERM handlers by default and turns
     * Ctrl+C into an SDL_QUIT event.  Only an SDL client that pumps
     * events would ever see it, but PGPLOT runs inside a host program
     * whose Ctrl+C must terminate it (as it does with every non-SDL
     * device).  Keep the process's signal dispositions untouched. */
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
    if (SDL_Init(SDL_INIT_VIDEO) < 0) {
        sdl_video_init = 0;
        return;
    }
    sdl_video_init = 1;
}

/* Upload one premultiplied RGBA frame (row 0 at the bottom) and show
 * it, recreating the texture/stage when the target size changes. */
static void sdl_blit(sdl_dev_t *dev, const unsigned char *pix,
                     int ww, int wh)
{
    int x, y;
    if (!dev->window || !dev->renderer || pix == NULL)
        return;
    if (dev->texture == NULL || dev->tex_w != ww || dev->tex_h != wh) {
        if (dev->texture)
            SDL_DestroyTexture(dev->texture);
        dev->texture = SDL_CreateTexture(dev->renderer,
            SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING,
            ww, wh);
        dev->tex_w = dev->texture ? ww : 0;
        dev->tex_h = dev->texture ? wh : 0;
        if (dev->texture == NULL)
            return;
    }
    /* The engine buffer is already premultiplied RGBA, which is byte
     * for byte what an ABGR8888 streaming texture holds on a
     * little-endian host, so only a row-wise vertical flip is needed.
     * Locking the texture and memcpy-ing whole rows avoids the old
     * per-pixel Uint32 assembly and the extra staging copy. */
    {
        void *pixels = NULL;
        int pitch = 0;
        if (SDL_LockTexture(dev->texture, NULL, &pixels, &pitch) == 0) {
            for (y = 0; y < wh; y++) {
                const unsigned char *src =
                    &pix[(size_t)(wh - 1 - y) * (size_t)ww * 4];
                memcpy((unsigned char *)pixels + (size_t)y * (size_t)pitch,
                       src, (size_t)ww * 4);
            }
            SDL_UnlockTexture(dev->texture);
        } else {
            /* Fallback: convert through the staging buffer. */
            if (dev->stage == NULL || dev->stage_w != ww ||
                dev->stage_h != wh) {
                free(dev->stage);
                dev->stage = malloc((size_t)ww * (size_t)wh *
                                    sizeof(Uint32));
                dev->stage_w = dev->stage ? ww : 0;
                dev->stage_h = dev->stage ? wh : 0;
                if (dev->stage == NULL)
                    return;
            }
            for (y = 0; y < wh; y++) {
                const unsigned char *src =
                    &pix[(size_t)(wh - 1 - y) * (size_t)ww * 4];
                Uint32 *dst = &dev->stage[(size_t)y * (size_t)ww];
                for (x = 0; x < ww; x++, src += 4)
                    dst[x] = 0xFF000000u | ((Uint32)src[2] << 16) |
                             ((Uint32)src[1] << 8) | (Uint32)src[0];
            }
            SDL_UpdateTexture(dev->texture, NULL, dev->stage,
                              ww * sizeof(Uint32));
        }
    }
    SDL_RenderCopy(dev->renderer, dev->texture, NULL, NULL);
    SDL_RenderPresent(dev->renderer);
    dev->needs_present = 0;
}

static void sdl_present(sdl_dev_t *dev)
{
    int ww = dev->rc.w, wh = dev->rc.h;
    const unsigned char *pix = dev->rc.px;
    if (!dev->window || !dev->renderer || dev->rc.px == NULL)
        return;
    /* If the window was resized, prefer the frame re-rendered at the
     * window resolution from the recorded operations; fall back to a
     * Lanczos resample of the retained frame when the recording has
     * changed since (or replay was not possible). */
    {
        int w = 0, h = 0;
        SDL_GetWindowSize(dev->window, &w, &h);
        if (w > 0 && h > 0 && (w != ww || h != wh)) {
            /* Window managers often adjust a requested size by a few
             * pixels (e.g. 1200x960 -> 1198x958).  A CPU Lanczos
             * resample for such a tiny mismatch would run on every
             * present; let the texture filter handle it instead. */
            int dw = w > ww ? w - ww : ww - w;
            int dh = h > wh ? h - wh : wh - h;
            if (dw <= 4 && dh <= 4) {
                sdl_blit(dev, pix, ww, wh);
                return;
            }
            if (dev->replay_px != NULL && dev->replay_w == w &&
                dev->replay_h == h && dev->replay_serial == dev->rec.n) {
                pix = dev->replay_px;
                ww = w;
                wh = h;
            } else {
                if (dev->scaled_w != w || dev->scaled_h != h) {
                    free(dev->scaled);
                    dev->scaled = malloc((size_t)w * (size_t)h * 4);
                    dev->scaled_w = dev->scaled ? w : 0;
                    dev->scaled_h = dev->scaled ? h : 0;
                }
                if (dev->scaled != NULL &&
                    pnr_resample(dev->rc.px, dev->rc.w, dev->rc.h,
                                 dev->scaled, w, h)) {
                    pix = dev->scaled;
                    ww = w;
                    wh = h;
                }
            }
        }
    }
    sdl_blit(dev, pix, ww, wh);
}

/* Device (picture) coordinates <-> window pixels for the cursor. */
static int sdl_map_x(int d, int pdim, int wdim)
{
    return (int)((long long)d * wdim / (pdim > 0 ? pdim : 1));
}
static int sdl_map_y(int d, int pdim, int wdim)
{
    return (wdim - 1) - (int)((long long)d * wdim / (pdim > 0 ? pdim : 1));
}
static int sdl_unmap_x(int p, int pdim, int wdim)
{
    return (int)((long long)p * pdim / (wdim > 0 ? wdim : 1));
}
static int sdl_unmap_y(int p, int pdim, int wdim)
{
    return (int)((long long)(wdim - 1 - p) * pdim / (wdim > 0 ? wdim : 1));
}

/* Repaint the retained frame and overlay one rubber-band shape in
 * window pixel coordinates (y down).  Modes follow GRCURS/PGBAND:
 * 1 line, 2 rectangle, 3 two horizontal lines, 4 two vertical lines,
 * 5 one horizontal line, 6 one vertical line, 7 crosshair. */
static void sdl_band_draw(sdl_dev_t *dev, int mode, int x0, int y0,
                          int x, int y, int ww, int wh)
{
    SDL_Renderer *r = dev->renderer;
    if (r == NULL)
        return;
    if (dev->texture != NULL)
        SDL_RenderCopy(r, dev->texture, NULL, NULL);
    else
        SDL_RenderClear(r);
    SDL_SetRenderDrawColor(r, 255, 255, 255, 255);
    switch (mode) {
    case 1:
        SDL_RenderDrawLine(r, x0, y0, x, y);
        break;
    case 2: {
        SDL_Rect rc;
        rc.x = x0 < x ? x0 : x;
        rc.y = y0 < y ? y0 : y;
        rc.w = (x0 > x ? x0 - x : x - x0);
        rc.h = (y0 > y ? y0 - y : y - y0);
        SDL_RenderDrawRect(r, &rc);
        break;
    }
    case 3:
        SDL_RenderDrawLine(r, 0, y0, ww - 1, y0);
        if (y != y0)
            SDL_RenderDrawLine(r, 0, y, ww - 1, y);
        break;
    case 4:
        SDL_RenderDrawLine(r, x0, 0, x0, wh - 1);
        if (x != x0)
            SDL_RenderDrawLine(r, x, 0, x, wh - 1);
        break;
    case 5:
        SDL_RenderDrawLine(r, 0, y, ww - 1, y);
        break;
    case 6:
        SDL_RenderDrawLine(r, x, 0, x, wh - 1);
        break;
    case 7:
        SDL_RenderDrawLine(r, 0, y, ww - 1, y);
        SDL_RenderDrawLine(r, x, 0, x, wh - 1);
        break;
    default:
        break;
    }
    SDL_RenderPresent(r);
}

/* ---- recorded drawing operations (replayed on window resize) ---- */

static void sdl_rec_clear(sdl_dev_t *dev)
{
    int i;
    for (i = 0; i < dev->rec.n; i++)
        free(dev->rec.ev[i].data);
    free(dev->rec.ev);
    dev->rec.ev = NULL;
    dev->rec.n = 0;
    dev->rec.cap = 0;
    free(dev->replay_px);
    dev->replay_px = NULL;
    dev->replay_w = dev->replay_h = 0;
    dev->replay_serial = 0;
}

static sdl_ev *sdl_rec_add(sdl_dev_t *dev, int type)
{
    sdl_ev *e;
    if (dev->rec.n >= dev->rec.cap) {
        int ncap = dev->rec.cap ? dev->rec.cap * 2 : 256;
        sdl_ev *nev = realloc(dev->rec.ev,
                              (size_t)ncap * sizeof(sdl_ev));
        if (nev == NULL)
            return NULL;
        dev->rec.ev = nev;
        dev->rec.cap = ncap;
    }
    e = &dev->rec.ev[dev->rec.n++];
    memset(e, 0, sizeof(*e));
    e->type = type;
    return e;
}

/* Re-rasterise the recorded picture at the current window size. */
static int sdl_replay(sdl_dev_t *dev)
{
    pnr_ctx tmp;
    int i, ww, wh;
    float fx, fy, fs;

    if (!dev->window || dev->rec.n == 0 || dev->rec.w < 1 ||
        dev->rec.h < 1)
        return 0;
    SDL_GetWindowSize(dev->window, &ww, &wh);
    if (ww < 2 || wh < 2)
        return 0;
    tmp = dev->rc;
    tmp.px = NULL;
    tmp.out = NULL;
    tmp.iw = tmp.ih = 0;
    tmp.w = ww;
    tmp.h = wh;
    /* Supersampling for the replay is opt-in: PGPLOT_SDL_REPLAY_SS=2..4.
     * The default (1) keeps window resizing responsive. */
    tmp.ss = 1;
    {
        char b[16];
        int lv;
        grgenv_("SDL_REPLAY_SS", b, &lv, 13, (int)sizeof(b));
        if (lv > 0) {
            int v = atoi(b);
            if (v >= 1 && v <= 4)
                tmp.ss = v;
        }
    }
    tmp.dpi = dev->rc.dpi * (float)ww / (float)dev->rec.w;
    tmp.cindex = 1;
    if (!pnr_set_size(&tmp, ww, wh)) {
        pnr_free(&tmp);
        return 0;
    }
    pnr_set_lw_units(&tmp, 1);
    fx = (float)ww / (float)dev->rec.w;
    fy = (float)wh / (float)dev->rec.h;
    fs = fx < fy ? fx : fy;
    for (i = 0; i < dev->rec.n; i++) {
        sdl_ev *e = &dev->rec.ev[i];
        switch (e->type) {
        case SDL_EV_BEGIN:
            tmp.cindex = e->ci;
            pnr_set_lw_units(&tmp, e->lw);
            break;
        case SDL_EV_LINE:
            pnr_stroke(&tmp, e->a[0] * fx, e->a[1] * fy,
                       e->a[2] * fx, e->a[3] * fy);
            break;
        case SDL_EV_DOT:
            pnr_dot(&tmp, e->a[0] * fx, e->a[1] * fy);
            break;
        case SDL_EV_SETCI:
            pnr_set_index(&tmp, e->ci);
            break;
        case SDL_EV_SETCR:
            pnr_set_crep(&tmp, e->ci, e->a[0], e->a[1], e->a[2]);
            break;
        case SDL_EV_SETLW:
            pnr_set_lw_units(&tmp, e->lw);
            break;
        case SDL_EV_POLY:
            if (e->data != NULL && e->n >= 3) {
                float *px = malloc(sizeof(float) * (size_t)e->n);
                float *py = malloc(sizeof(float) * (size_t)e->n);
                const float *src = (const float *)e->data;
                int k;
                if (px != NULL && py != NULL) {
                    for (k = 0; k < e->n; k++) {
                        px[k] = src[k * 2] * fx;
                        py[k] = src[k * 2 + 1] * fy;
                    }
                    pnr_fill_polygon(&tmp, e->n, px, py);
                }
                free(px);
                free(py);
            }
            break;
        case SDL_EV_RECT:
            pnr_fill_rect(&tmp, e->a[0] * fx, e->a[1] * fy,
                          e->a[2] * fx, e->a[3] * fy);
            break;
        case SDL_EV_PIXLINE:
            if (e->data != NULL) {
                int k;
                for (k = 0; k < e->n; k++) {
                    int x0 = (int)floorf((e->a[0] + (float)k) * fx);
                    int x1 = (int)ceilf((e->a[0] + (float)k + 1.0f) * fx);
                    int y0 = (int)floorf(e->a[1] * fy);
                    int y1 = (int)ceilf((e->a[1] + 1.0f) * fy);
                    int xx, yy;
                    /* Opaque nearest-neighbour blocks: adjacent image
                     * pixels must tile without AA seams. */
                    for (yy = y0; yy < y1; yy++)
                        for (xx = x0; xx < x1; xx++)
                            pnr_put_pixel(&tmp, xx, yy, e->data[k]);
                }
            }
            break;
#ifdef PN_HAVE_FREETYPE
        case SDL_EV_TEXT:
            pgt_ft_draw_glyph(&tmp, (int)e->a[4], (int)e->a[5],
                              e->a[0] * fx, e->a[1] * fy,
                              e->a[2], e->a[3] * fs);
            break;
#endif
        default:
            break;
        }
    }
    if (tmp.ss > 1) {
        /* Resample the supersampled replay to window size (Lanczos). */
        if (pnr_output(&tmp) == NULL || tmp.out == NULL) {
            pnr_free(&tmp);
            return 0;
        }
        free(dev->replay_px);
        dev->replay_px = tmp.out;
        tmp.out = NULL;
    } else {
        free(dev->replay_px);
        dev->replay_px = tmp.px;
        tmp.px = NULL;
    }
    dev->replay_w = ww;
    dev->replay_h = wh;
    dev->replay_serial = dev->rec.n;
    pnr_free(&tmp);
    if (dev->replay_px != NULL)
        sdl_blit(dev, dev->replay_px, ww, wh);
    return dev->replay_px != NULL;
}

void sdldriv_(const int *ifunc, float *rbuf, int *nbuf, char *chr,
              int *lchr, int chr_cap, const int *mode)
{
    sdl_dev_t *dev;
    int i;

    (void)mode;

    if (*ifunc >= 8 && *ifunc <= 31 && sdl_active >= 0)
        dev = sdl_devs[sdl_active];
    else
        dev = NULL;

    switch (*ifunc) {

    case 1: /* Device name */
        pgstr_assign(chr, chr_cap, sdl_drv_name, (int)strlen(sdl_drv_name));
        *lchr = (int)strlen(sdl_drv_name);
        return;

    case 2:
        rbuf[0] = 0.0f; rbuf[1] = -1.0f;
        rbuf[2] = 0.0f; rbuf[3] = -1.0f;
        rbuf[4] = 0.0f; rbuf[5] = 255.0f;
        *nbuf = 6;
        return;

    case 3: /* Resolution: dpi follows the window width so the plot's
             * physical width stays 10 inches (90 dpi at 900 px). */
        rbuf[0] = SDL_DRV_BASE_DPI * ((float)SDL_DRV_DEFAULT_W /
                                      (float)SDL_DRV_BASE_W);
        rbuf[1] = rbuf[0];
        rbuf[2] = 1.0f;
        *nbuf = 3;
        return;

    case 4: /* Capabilities */
        pgstr_assign(chr, chr_cap, SDL_DRV_CAPS,
                     (int)strlen(SDL_DRV_CAPS));
        *lchr = (int)strlen(SDL_DRV_CAPS);
        return;

    case 5: /* Default file name (none for window) */
        pgstr_assign(chr, chr_cap, SDL_DRV_DEFNAM,
                     (int)strlen(SDL_DRV_DEFNAM));
        *lchr = (int)strlen(SDL_DRV_DEFNAM);
        return;

    case 6: { /* Default size (PGPLOT_SDL_WIDTH/HEIGHT override) */
        int w = SDL_DRV_DEFAULT_W, h = SDL_DRV_DEFAULT_H, lv;
        char instr[80];
        grgenv_("SDL_WIDTH", instr, &lv, 9, (int)sizeof(instr));
        if (lv > 0) {
            int p = 1, v = grctoi_(instr, &p, lv);
            if (v >= 200) w = v;
        }
        grgenv_("SDL_HEIGHT", instr, &lv, 10, (int)sizeof(instr));
        if (lv > 0) {
            int p = 1, v = grctoi_(instr, &p, lv);
            if (v >= 200) h = v;
        }
        rbuf[0] = 0.0f;
        rbuf[1] = (float)(w - 1);
        rbuf[2] = 0.0f;
        rbuf[3] = (float)(h - 1);
        *nbuf = 4;
        return;
    }

    case 7:
        rbuf[0] = 1.0f;
        *nbuf = 1;
        return;

    case 8: /* Select plot: rbuf[1] is the identifier returned by
             * opcode 9 (the device number, 0-based) */
        sdl_active = nintf_(rbuf[1]);
        return;

    case 9: { /* Open workstation */
        int devnum = -1;
        sdl_dev_t *newdev;
        /* Initialise SDL only when this driver is actually selected.
         * Device-type lookup (GRDTYP) probes every registered driver
         * with opcodes 0 and 1, so initialising at the top of this
         * function would drag SDL (and its process-wide side effects)
         * into plots that use a different device, e.g. /XWINDOW. */
        sdl_drv_init();
        for (i = 0; i < SDL_DRV_MAXDEV; i++) {
            if (sdl_devs[i] == NULL) { devnum = i; break; }
        }
        if (devnum < 0) {
            rbuf[1] = 0.0f;
            return;
        }
        if (!sdl_video_init) {
            grwarn_("SDL2 video not available", 24);
            rbuf[1] = 0.0f;
            return;
        }
        newdev = calloc(1, sizeof(sdl_dev_t));
        if (!newdev) { rbuf[1] = 0.0f; return; }
        for (i = 0; i < 16; i++)
            pnr_set_crep(&newdev->rc, i, sdl_colors[i * 3 + 0] / 255.0f,
                         sdl_colors[i * 3 + 1] / 255.0f,
                         sdl_colors[i * 3 + 2] / 255.0f);
        for (i = 16; i < SDL_DRV_NCOLORS; i++) {
            unsigned char v = (unsigned char)
                ((i - 16) * 255 / (SDL_DRV_NCOLORS - 17));
            pnr_set_crep(&newdev->rc, i, v / 255.0f, v / 255.0f,
                         v / 255.0f);
        }
        {
            int w = SDL_DRV_DEFAULT_W, h = SDL_DRV_DEFAULT_H, lv;
            char instr[80];
            grgenv_("SDL_WIDTH", instr, &lv, 9, (int)sizeof(instr));
            if (lv > 0) {
                int p = 1, v = grctoi_(instr, &p, lv);
                if (v >= 200) w = v;
            }
            grgenv_("SDL_HEIGHT", instr, &lv, 10, (int)sizeof(instr));
            if (lv > 0) {
                int p = 1, v = grctoi_(instr, &p, lv);
                if (v >= 200) h = v;
            }
            newdev->rc.w = w;
            newdev->rc.h = h;
            newdev->rc.dpi = SDL_DRV_BASE_DPI * ((float)w /
                                                 (float)SDL_DRV_BASE_W);
            newdev->lw_units = 1;
            pnr_set_lw_units(&newdev->rc, 1);
            newdev->window = SDL_CreateWindow(
                "PGPLOT /SDL",
                SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                w, h, SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE);
        }
        if (!newdev->window) {
            free(newdev);
            grwarn_("SDL_CreateWindow failed", 23);
            rbuf[1] = 0.0f;
            return;
        }
        /* Smooth resampling when the window is resized: the texture is
         * stretched, so ask for the best available filter (Lanczos-like
         * anisotropic filtering where the backend offers it). */
        SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "best");
        {
            /* PGPLOT_SDL_VSYNC=0 removes the vblank wait (useful for
             * benchmarks and remote/软件 rendering, where a blocked
             * present can dominate frame time). */
            int vsync = 1;
            char vb[16];
            int vl;
            grgenv_("SDL_VSYNC", vb, &vl, 9, (int)sizeof(vb));
            if (vl > 0 &&
                (vb[0] == '0' ||
                 (vl >= 2 && (vb[0] == 'n' || vb[0] == 'N') &&
                  (vb[1] == 'o' || vb[1] == 'O'))))
                vsync = 0;
            newdev->renderer = SDL_CreateRenderer(
                newdev->window, -1,
                SDL_RENDERER_ACCELERATED |
                    (vsync ? SDL_RENDERER_PRESENTVSYNC : 0));
        }
        if (!newdev->renderer)
            newdev->renderer = SDL_CreateRenderer(
                newdev->window, -1, SDL_RENDERER_SOFTWARE);
        if (!newdev->renderer) {
            SDL_DestroyWindow(newdev->window);
            free(newdev);
            grwarn_("SDL_CreateRenderer failed", 26);
            rbuf[1] = 0.0f;
            return;
        }
        /* Map the window with real content from the start: an unmapped-
         * content gap between CreateWindow (opcode 9) and the first
         * begin-picture present (opcode 11) lets the window manager
         * latch onto an undefined frame and never refresh it again
         * (observed with kwin + NVIDIA: the window then shows stale
         * garbage for its whole life). Raise + clear + present now. */
        SDL_RaiseWindow(newdev->window);
        SDL_SetRenderDrawColor(newdev->renderer, 0, 0, 0, 255);
        SDL_RenderClear(newdev->renderer);
        SDL_RenderPresent(newdev->renderer);
        sdl_devs[devnum] = newdev;
        sdl_active = devnum;
        rbuf[0] = (float)devnum;
        rbuf[1] = 1.0f;
        *nbuf = 2;
        return;
    }

    case 10: /* Close workstation */
        if (!dev) return;
        /* Make sure the held frame matches the current window size:
         * if the user resized during drawing, a mid-drawing replay may
         * already be stale. */
        if (dev->window) {
            int w = 0, h = 0;
            SDL_GetWindowSize(dev->window, &w, &h);
            if (w > 0 && h > 0 && (w != dev->rc.w || h != dev->rc.h))
                sdl_replay(dev);
        }
        /* The X11 driver keeps its window alive through the external
         * pgxwin_server; with a single-process SDL driver the closest
         * equivalent is to hold the final frame until the user
         * dismisses the window (close button, Esc, Enter or Q).
         * PGPLOT_SDL_HOLD=0 disables the wait (useful for scripts). */
        if (dev->texture && dev->window) {
            if (sdl_hold < 0) {
                int hl;
                char tmp[16];
                grgenv_("SDL_HOLD", tmp, &hl, 8, (int)sizeof(tmp));
                sdl_hold = !(hl > 0 &&
                             (strncmp(tmp, "0", 1) == 0 ||
                              strncasecmp(tmp, "no", 2) == 0));
            }
            if (sdl_hold) {
                SDL_Event event;
                int done = 0;
                sdl_present(dev);
                fprintf(stderr,
                        "PGPLOT /SDL: close the window or press Esc "
                        "to exit (PGPLOT_SDL_HOLD=0 to skip this wait)\n");
                while (!done) {
                    if (SDL_WaitEventTimeout(&event, 100)) {
                        switch (event.type) {
                        case SDL_QUIT:
                        case SDL_WINDOWEVENT:
                            if (event.type == SDL_QUIT ||
                                event.window.event ==
                                    SDL_WINDOWEVENT_CLOSE)
                                done = 1;
                            else if (event.window.event ==
                                     SDL_WINDOWEVENT_EXPOSED)
                                sdl_present(dev);
                            else if (event.window.event ==
                                         SDL_WINDOWEVENT_SIZE_CHANGED ||
                                     event.window.event ==
                                         SDL_WINDOWEVENT_RESIZED)
                                sdl_replay(dev);
                            break;
                        case SDL_KEYDOWN:
                            switch (event.key.keysym.sym) {
                            case SDLK_ESCAPE:
                            case SDLK_RETURN:
                            case SDLK_KP_ENTER:
                            case SDLK_q:
                                done = 1;
                                break;
                            default:
                                break;
                            }
                            break;
                        default:
                            break;
                        }
                    }
                }
            }
        }
        if (dev->texture) SDL_DestroyTexture(dev->texture);
        if (dev->renderer) SDL_DestroyRenderer(dev->renderer);
        if (dev->window) SDL_DestroyWindow(dev->window);
        sdl_rec_clear(dev);
        pnr_free(&dev->rc);
        free(dev->stage);
        free(dev->scaled);
        free(dev);
        sdl_devs[sdl_active] = NULL;
        sdl_active = -1;
        return;

    case 11: { /* Begin picture */
        int w = nintf_(rbuf[0]) + 1;
        int h = nintf_(rbuf[1]) + 1;
        if (!dev) return;
        if (dev->texture) SDL_DestroyTexture(dev->texture);
        dev->texture = NULL;
        dev->tex_w = dev->tex_h = 0;
        free(dev->stage);
        dev->stage = NULL;
        free(dev->scaled);
        dev->scaled = NULL;
        dev->scaled_w = dev->scaled_h = 0;
        pnr_set_lw_units(&dev->rc, 1);
        if (!pnr_set_size(&dev->rc, w, h)) return;
        /* Start a fresh recording for replay-on-resize. */
        sdl_rec_clear(dev);
        dev->rec.w = w;
        dev->rec.h = h;
        {
            sdl_ev *e = sdl_rec_add(dev, SDL_EV_BEGIN);
            if (e != NULL) {
                e->ci = dev->rc.cindex;
                e->lw = dev->lw_units > 0 ? dev->lw_units : 1;
            }
        }
        dev->npages++;
        dev->needs_present = 0;
        /* Fill with background colour (CI 0) and present immediately:
         * the window must never be visible without content (kwin). */
        sdl_present(dev);
        return;
    }

    case 12: /* Draw line */
        if (!dev || !dev->rc.px) return;
        pnr_stroke(&dev->rc, rbuf[0], rbuf[1], rbuf[2], rbuf[3]);
        {
            sdl_ev *e = sdl_rec_add(dev, SDL_EV_LINE);
            if (e != NULL) {
                e->a[0] = rbuf[0]; e->a[1] = rbuf[1];
                e->a[2] = rbuf[2]; e->a[3] = rbuf[3];
            }
        }
        dev->needs_present = 1;
        return;

    case 13: /* Draw dot */
        if (!dev || !dev->rc.px) return;
        pnr_dot(&dev->rc, rbuf[0], rbuf[1]);
        {
            sdl_ev *e = sdl_rec_add(dev, SDL_EV_DOT);
            if (e != NULL) {
                e->a[0] = rbuf[0];
                e->a[1] = rbuf[1];
            }
        }
        dev->needs_present = 1;
        return;

    case 14: /* End picture */
        if (!dev) return;
        {
            int w = 0, h = 0;
            if (dev->window)
                SDL_GetWindowSize(dev->window, &w, &h);
            if (w > 0 && h > 0 && (w != dev->rc.w || h != dev->rc.h)) {
                /* The window was resized; re-render the completed
                 * picture at its resolution. */
                sdl_replay(dev);
            } else if (dev->needs_present) {
                sdl_present(dev);
            }
        }
        return;

    case 15: /* Set color index */
        if (!dev) return;
        pnr_set_index(&dev->rc, nintf_(rbuf[0]));
        {
            sdl_ev *e = sdl_rec_add(dev, SDL_EV_SETCI);
            if (e != NULL)
                e->ci = nintf_(rbuf[0]);
        }
        return;

    case 16: /* Flush */
        if (!dev) return;
        if (dev->needs_present)
            sdl_present(dev);
        /* Pump events so window doesn't freeze; a resize re-renders
         * the recorded picture at the new window resolution. */
        {
            SDL_Event event;
            while (SDL_PollEvent(&event)) {
                if (event.type == SDL_QUIT) {
                    exit(0);
                } else if (event.type == SDL_WINDOWEVENT) {
                    if (event.window.event == SDL_WINDOWEVENT_SIZE_CHANGED ||
                        event.window.event == SDL_WINDOWEVENT_RESIZED)
                        sdl_replay(dev);
                    else if (event.window.event == SDL_WINDOWEVENT_EXPOSED)
                        sdl_present(dev);
                }
            }
        }
        return;

    case 17: { /* Read cursor (GRCURS protocol: rbuf[0..1] position,
                * rbuf[2..3] anchor, rbuf[4] band mode, rbuf[5] posn;
                * returns position in rbuf[0..1], key in chr[0]). */
        SDL_Event event;
        int done = 0, mode, posn;
        int pw, ph, ww, wh;
        int xc, yc, x0, y0, mx = 0, my = 0;

        chr[0] = '\0';
        *lchr = 1;
        *nbuf = 0;
        if (!dev || !dev->window || !dev->rc.px)
            return;
        mode = nintf_(rbuf[4]);
        posn = nintf_(rbuf[5]) > 0;
        if (mode < 0 || mode > 7)
            mode = 0;

        pw = dev->rc.w > 0 ? dev->rc.w : SDL_DRV_DEFAULT_W;
        ph = dev->rc.h > 0 ? dev->rc.h : SDL_DRV_DEFAULT_H;
        SDL_GetWindowSize(dev->window, &ww, &wh);
        if (ww < 1) ww = pw;
        if (wh < 1) wh = ph;

        rbuf[0] = (float)(rbuf[0] < 0.0f ? 0.0f :
                          rbuf[0] > (float)(pw - 1) ? (float)(pw - 1)
                                                    : rbuf[0]);
        rbuf[1] = (float)(rbuf[1] < 0.0f ? 0.0f :
                          rbuf[1] > (float)(ph - 1) ? (float)(ph - 1)
                                                    : rbuf[1]);
        rbuf[2] = (float)(rbuf[2] < 0.0f ? 0.0f :
                          rbuf[2] > (float)(pw - 1) ? (float)(pw - 1)
                                                    : rbuf[2]);
        rbuf[3] = (float)(rbuf[3] < 0.0f ? 0.0f :
                          rbuf[3] > (float)(ph - 1) ? (float)(ph - 1)
                                                    : rbuf[3]);
        xc = sdl_map_x(nintf_(rbuf[0]), pw, ww);
        yc = sdl_map_y(nintf_(rbuf[1]), ph, wh);
        x0 = sdl_map_x(nintf_(rbuf[2]), pw, ww);
        y0 = sdl_map_y(nintf_(rbuf[3]), ph, wh);

        /* Present current state and position the pointer. */
        sdl_present(dev);
        SDL_RaiseWindow(dev->window);
        if (posn)
            SDL_WarpMouseInWindow(dev->window, xc, yc);
        else {
            SDL_GetMouseState(&mx, &my);
            xc = mx < 0 ? 0 : mx >= ww ? ww - 1 : mx;
            yc = my < 0 ? 0 : my >= wh ? wh - 1 : my;
        }
        if (mode != 0)
            sdl_band_draw(dev, mode, x0, y0, xc, yc, ww, wh);

        while (!done) {
            while (SDL_PollEvent(&event)) {
                switch (event.type) {
                case SDL_QUIT:
                    exit(0);
                case SDL_MOUSEMOTION:
                    xc = event.motion.x < 0 ? 0 :
                         event.motion.x >= ww ? ww - 1 : event.motion.x;
                    yc = event.motion.y < 0 ? 0 :
                         event.motion.y >= wh ? wh - 1 : event.motion.y;
                    if (mode != 0)
                        sdl_band_draw(dev, mode, x0, y0, xc, yc, ww, wh);
                    break;
                case SDL_MOUSEBUTTONDOWN:
                    xc = event.button.x < 0 ? 0 :
                         event.button.x >= ww ? ww - 1 : event.button.x;
                    yc = event.button.y < 0 ? 0 :
                         event.button.y >= wh ? wh - 1 : event.button.y;
                    switch (event.button.button) {
                    case SDL_BUTTON_LEFT:
                        chr[0] = 'A';
                        break;
                    case SDL_BUTTON_MIDDLE:
                        chr[0] = 'D';
                        break;
                    default:
                        chr[0] = 'X';
                        break;
                    }
                    done = 1;
                    break;
                case SDL_MOUSEBUTTONUP:
                    /* Selection completes on button press. */
                    break;
                case SDL_KEYDOWN: {
                    SDL_Keycode sym = event.key.keysym.sym;
                    if (sym >= 32 && sym <= 126) {
                        chr[0] = (char)sym;
                        done = 1;
                    } else if (sym == SDLK_RETURN ||
                               sym == SDLK_KP_ENTER) {
                        chr[0] = '\r';
                        done = 1;
                    } else if (sym == SDLK_ESCAPE) {
                        chr[0] = '\033';
                        done = 1;
                    }
                    break;
                }
                case SDL_WINDOWEVENT:
                    if (event.window.event == SDL_WINDOWEVENT_EXPOSED) {
                        sdl_present(dev);
                    } else if (event.window.event ==
                                   SDL_WINDOWEVENT_SIZE_CHANGED ||
                               event.window.event ==
                                   SDL_WINDOWEVENT_RESIZED) {
                        sdl_replay(dev);
                        SDL_GetWindowSize(dev->window, &ww, &wh);
                        if (ww < 1) ww = pw;
                        if (wh < 1) wh = ph;
                        xc = xc >= ww ? ww - 1 : xc;
                        yc = yc >= wh ? wh - 1 : yc;
                        x0 = sdl_map_x(nintf_(rbuf[2]), pw, ww);
                        y0 = sdl_map_y(nintf_(rbuf[3]), ph, wh);
                    }
                    if (mode != 0)
                        sdl_band_draw(dev, mode, x0, y0, xc, yc, ww, wh);
                    break;
                default:
                    break;
                }
            }
            if (!done)
                SDL_Delay(5);
        }
        /* Remove the rubber band before returning. */
        sdl_present(dev);
        rbuf[0] = (float)sdl_unmap_x(xc, pw, ww);
        rbuf[1] = (float)sdl_unmap_y(yc, ph, wh);
        *nbuf = 2;
        return;
    }

    case 18: /* Erase alpha: no-op */
    case 19: /* Set line style: not implemented */
        return;

    case 20: /* Polygon fill (capability 'A'); GRFA contract */
        if (!dev || !dev->rc.px)
            return;
        if (dev->fnpts == 0) {
            int nv = nintf_(rbuf[0]);
            if (nv < 3 || nv > 256)
                return;
            dev->fnpts = nv;
            dev->fptgot = 0;
            return;
        }
        dev->fvx[dev->fptgot] = rbuf[0];
        dev->fvy[dev->fptgot] = rbuf[1];
        dev->fptgot++;
        if (dev->fptgot >= dev->fnpts) {
            pnr_fill_polygon(&dev->rc, dev->fnpts, dev->fvx, dev->fvy);
            {
                sdl_ev *e = sdl_rec_add(dev, SDL_EV_POLY);
                if (e != NULL) {
                    float *v = malloc((size_t)dev->fnpts * 2 *
                                      sizeof(float));
                    if (v != NULL) {
                        int k;
                        for (k = 0; k < dev->fnpts; k++) {
                            v[k * 2] = dev->fvx[k];
                            v[k * 2 + 1] = dev->fvy[k];
                        }
                        e->n = dev->fnpts;
                        e->data = (unsigned char *)v;
                    }
                }
            }
            dev->fnpts = 0;
            dev->fptgot = 0;
            dev->needs_present = 1;
        }
        return;

    case 21: /* Set color representation */
        if (!dev) return;
        pnr_set_crep(&dev->rc, nintf_(rbuf[0]), rbuf[1], rbuf[2], rbuf[3]);
        {
            sdl_ev *e = sdl_rec_add(dev, SDL_EV_SETCR);
            if (e != NULL) {
                e->ci = nintf_(rbuf[0]);
                e->a[0] = rbuf[1];
                e->a[1] = rbuf[2];
                e->a[2] = rbuf[3];
            }
        }
        return;

    case 22: /* Set line width */
        if (!dev) return;
        pnr_set_lw_units(&dev->rc, nintf_(rbuf[0]));
        dev->lw_units = nintf_(rbuf[0]);
        {
            sdl_ev *e = sdl_rec_add(dev, SDL_EV_SETLW);
            if (e != NULL)
                e->lw = dev->lw_units;
        }
        return;

    case 23: /* Escape */
        return;

    case 24: /* Rectangle fill */
        if (!dev || !dev->rc.px) return;
        pnr_fill_rect(&dev->rc, rbuf[0], rbuf[1], rbuf[2], rbuf[3]);
        {
            sdl_ev *e = sdl_rec_add(dev, SDL_EV_RECT);
            if (e != NULL) {
                e->a[0] = rbuf[0]; e->a[1] = rbuf[1];
                e->a[2] = rbuf[2]; e->a[3] = rbuf[3];
            }
        }
        dev->needs_present = 1;
        return;

    case 26: /* Line of pixels */
        if (!dev || !dev->rc.px) return;
        {
            int x = (int)rbuf[0], y = (int)rbuf[1];
            int np = *nbuf - 2;
            for (i = 0; i < np; i++)
                pnr_put_pixel(&dev->rc, x + i, y, (int)rbuf[i + 2]);
            {
                sdl_ev *e = sdl_rec_add(dev, SDL_EV_PIXLINE);
                if (e != NULL && np > 0) {
                    unsigned char *d = malloc((size_t)np);
                    if (d != NULL) {
                        for (i = 0; i < np; i++)
                            d[i] = (unsigned char)((int)rbuf[i + 2] & 0xFF);
                        e->n = np;
                        e->data = d;
                    }
                }
                if (e != NULL) {
                    e->a[0] = (float)x;
                    e->a[1] = (float)y;
                }
            }
        }
        dev->needs_present = 1;
        return;

    case 28: /* Marker */
        /* Use software markers (grmker) -- no hardware marker needed */
        return;

#ifdef PN_HAVE_FREETYPE
    case 31: { /* Native text: draw one glyph, return its advance */
        float adv;
        if (!dev || !dev->rc.px) { *nbuf = 0; return; }
        *nbuf = 0;
        if (rbuf[6] != 0.0f) {
            float asc, desc;
            if (!pgt_ft_glyph_metrics(nintf_(rbuf[4]),
                                       (unsigned long)nintf_(rbuf[5]),
                                      rbuf[3], &adv, &asc, &desc))
                return;
            rbuf[0] = adv;
            rbuf[1] = asc;
            rbuf[2] = desc;
            *nbuf = 1;
            return;
        }
        adv = pgt_ft_draw_glyph(&dev->rc, nintf_(rbuf[4]),
                                (unsigned long)nintf_(rbuf[5]), rbuf[0], rbuf[1],
                                rbuf[2], rbuf[3]);
        if (adv <= 0.0f)
            return;
        {
            sdl_ev *e = sdl_rec_add(dev, SDL_EV_TEXT);
            if (e != NULL) {
                e->a[0] = rbuf[0];
                e->a[1] = rbuf[1];
                e->a[2] = rbuf[2];
                e->a[3] = rbuf[3];
                e->a[4] = rbuf[4];   /* font */
                e->a[5] = rbuf[5];   /* character code */
            }
        }
        rbuf[0] = adv;
        *nbuf = 1;
        return;
    }
#endif

    case 29: /* Query color representation */
        if (!dev) { *nbuf = 0; return; }
        {
            int ci = nintf_(rbuf[0]);
            if (ci < 0 || ci >= SDL_DRV_NCOLORS) ci = 1;
            rbuf[1] = dev->rc.ctable[ci * 3 + 0] / 255.0f;
            rbuf[2] = dev->rc.ctable[ci * 3 + 1] / 255.0f;
            rbuf[3] = dev->rc.ctable[ci * 3 + 2] / 255.0f;
            *nbuf = 4;
        }
        return;

    case 30: /* Scroll rectangle: shift pixels inside the engine
             * buffer (row 0 at the bottom; direct row indices). */
        if (!dev || !dev->rc.px) return;
        {
            int dx = (int)rbuf[4], dy = (int)rbuf[5];
            int x1 = (int)rbuf[0], y1 = (int)rbuf[1];
            int x2 = (int)rbuf[2], y2 = (int)rbuf[3];
            int w = x2 - x1 + 1, h = y2 - y1 + 1;
            unsigned char *tmp = malloc((size_t)w * (size_t)h * 4);
            if (!tmp) return;
            for (int yy = 0; yy < h; yy++)
                memcpy(tmp + (size_t)yy * w * 4,
                       &dev->rc.px[(size_t)(y1 + yy) * dev->rc.w * 4 +
                                   (size_t)x1 * 4],
                       (size_t)w * 4);
            for (int yy = 0; yy < h; yy++) {
                int ty = y1 + yy + dy;
                int tx = x1 + dx;
                if (ty >= 0 && ty < dev->rc.h && tx >= 0 &&
                    tx + w <= dev->rc.w)
                    memcpy(&dev->rc.px[(size_t)ty * dev->rc.w * 4 +
                                       (size_t)tx * 4],
                           tmp + (size_t)yy * w * 4, (size_t)w * 4);
            }
            free(tmp);
            dev->needs_present = 1;
        }
        return;

    default:
        *nbuf = -1;
        return;
    }
}

#endif /* PGPLOT_WITH_SDL */
