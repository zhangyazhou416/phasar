/* xwdriv.c -- PGPLOT X11 window driver (/XWINDOW, /XSERVE).
 *
 * Rendering through the shared analytic-coverage engine
 * (raster_aa.h): the plot lives in a client-side premultiplied RGBA
 * buffer that is pushed to the window as a ZPixmap XImage (repainted
 * from the buffer on Expose).  This replaces the server-side Pixmap
 * and XDraw* calls, bringing anti-aliased strokes, polygon fill,
 * native thick lines and (when built with FreeType) outline text to
 * the window.
 *
 * Capabilities include cursor with rubber band, area scroll, image
 * rows.  The window is mapped only after its first frame is pushed,
 * so the window manager never latches an empty frame.
 *
 * Default window 900x720 at 90 dpi (the plot's physical width stays
 * 10 inches; PGPLOT_XW_WIDTH/HEIGHT override).  PGPLOT_XW_HOLD=0
 * skips the linger-on-close wait (default: wait for the user).
 */
#include "pgplot/pgplot_config.h"

#if PGPLOT_WITH_X11

#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <strings.h>

#endif

#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "pgprot.h"
#include "pgstr.h"
#include "raster_aa.h"
#ifdef PN_HAVE_FREETYPE
#include "text_ft.h"
#endif

#if PGPLOT_WITH_X11

#define XW_MAXDEV 8
#define XW_NCOLORS 256
#define XW_DEF_WIDTH 900
#define XW_DEF_HEIGHT 720
#define XW_BASE_WIDTH 1200
#define XW_BASE_DPI 120.0f

static const char *xw_name = "XWINDOW (X window window@node:display.screen/xw)";
static const char *xw_name_serve =
    "XSERVE  (A /XWINDOW window that persists for re-use)";

typedef struct xw_dev {
    Display *display;
    int screen;
    Window window;
    GC gc_band;         /* XOR rubber band */
    XImage *img;        /* ZPixmap conversion of the engine buffer */
    int w, h;
    int bad_device;
    int open;
    pnr_ctx rc;         /* premultiplied RGBA buffer (raster_aa) */
    int npages;
    int fnpts, fptgot;  /* polygon fill state (opcode 20) */
    float fvx[256], fvy[256];
    /* Damage rectangle (window pixels, y down) accumulated since the
     * last upload.  GRTERM is called after every drawing primitive,
     * so pushing the whole frame each time dominates interactive
     * drawing; a flush now transfers only what changed. */
    int dmg_valid, dmg_x0, dmg_y0, dmg_x1, dmg_y1;
} xw_dev;

static xw_dev *xw_devs[XW_MAXDEV];
static int xw_active = -1;
static int xw_first = 1;
static int xw_hold = -1;

static xw_dev *xw_cur(void)
{
    if (xw_active < 0)
        return NULL;
    return xw_devs[xw_active];
}

static void xw_init(void)
{
    int i;
    if (!xw_first)
        return;
    xw_first = 0;
    for (i = 0; i < XW_MAXDEV; i++)
        xw_devs[i] = NULL;
}

/* Ensure the ZPixmap XImage matches the engine buffer size. */
static int xw_ensure_image(xw_dev *dev)
{
    Visual *vis = DefaultVisual(dev->display, dev->screen);

    if (dev->img != NULL &&
        (dev->img->width != dev->rc.w || dev->img->height != dev->rc.h)) {
        XDestroyImage(dev->img);
        dev->img = NULL;
    }
    if (dev->img != NULL)
        return 1;
    dev->img = XCreateImage(dev->display, vis,
                            (unsigned)DefaultDepth(dev->display,
                                                   dev->screen),
                            ZPixmap, 0, NULL,
                            (unsigned)dev->rc.w, (unsigned)dev->rc.h,
                            32, 0);
    if (dev->img == NULL)
        return 0;
    dev->img->data = malloc(dev->img->bytes_per_line *
                            (size_t)dev->rc.h);
    if (dev->img->data == NULL) {
        XDestroyImage(dev->img);
        dev->img = NULL;
        return 0;
    }
    dev->img->byte_order = LSBFirst;
    return 1;
}

/* Upload an axis-aligned rectangle of the engine buffer.  Only the
 * pixels XPutImage will read are converted, so a small change costs a
 * small transfer even though the retained frame is full-size. */
static void xw_push_rect(xw_dev *dev, int x0, int y0, int x1, int y1)
{
    Visual *vis = DefaultVisual(dev->display, dev->screen);
    unsigned long rmask = vis->red_mask, gmask = vis->green_mask,
                  bmask = vis->blue_mask;
    int i, x, y;
    int rr, gg, bb;

    if (!xw_ensure_image(dev))
        return;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > dev->rc.w - 1) x1 = dev->rc.w - 1;
    if (y1 > dev->rc.h - 1) y1 = dev->rc.h - 1;
    if (x0 > x1 || y0 > y1)
        return;
    /* Channel shifts come from the visual masks and are recomputed on
     * every push: they only exist inside this function, and skipping
     * the scan made later pushes shift by the uninitialized value.
     * Take the LOWEST set bit of each mask; keeping the last match
     * would yield the highest bit instead. */
    rr = gg = bb = -1;
    for (i = 0; i < 32; i++) {
        if (rr < 0 && (rmask & (1UL << i))) rr = i;
        if (gg < 0 && (gmask & (1UL << i))) gg = i;
        if (bb < 0 && (bmask & (1UL << i))) bb = i;
    }
    if (rr < 0) rr = 16;
    if (gg < 0) gg = 8;
    if (bb < 0) bb = 0;
    for (y = y0; y <= y1; y++) {
        /* engine row 0 is at the bottom; image rows start at top */
        const unsigned char *srcrow =
            &dev->rc.px[(size_t)(dev->rc.h - 1 - y) * dev->rc.w * 4];
        unsigned char *out = (unsigned char *)dev->img->data +
                             (size_t)y * dev->img->bytes_per_line +
                             (size_t)x0 * 4;
        for (x = x0; x <= x1; x++, out += 4) {
            const unsigned char *src = srcrow + (size_t)x * 4;
            unsigned long pix = ((unsigned long)src[0] << rr) |
                                ((unsigned long)src[1] << gg) |
                                ((unsigned long)src[2] << bb);
            out[0] = (unsigned char)(pix & 0xFF);
            out[1] = (unsigned char)((pix >> 8) & 0xFF);
            out[2] = (unsigned char)((pix >> 16) & 0xFF);
            out[3] = (unsigned char)((pix >> 24) & 0xFF);
        }
    }
    XPutImage(dev->display, dev->window, DefaultGC(dev->display,
                                                   dev->screen),
              dev->img, x0, y0, x0, y0,
              (unsigned)(x1 - x0 + 1), (unsigned)(y1 - y0 + 1));
}

/* Push the whole engine buffer (repaint/expose/full refresh). */
static void xw_push_image(xw_dev *dev)
{
    xw_push_rect(dev, 0, 0, dev->rc.w - 1, dev->rc.h - 1);
    dev->dmg_valid = 0;
}

/* Add a rectangle of device coordinates (y up) to the damage region. */
static void xw_damage(xw_dev *dev, float x0, float y0, float x1, float y1,
                      float margin)
{
    int ix0, iy0, ix1, iy1;
    float t;

    if (dev == NULL || dev->rc.px == NULL || !dev->open)
        return;
    if (x0 > x1) { t = x0; x0 = x1; x1 = t; }
    if (y0 > y1) { t = y0; y0 = y1; y1 = t; }
    ix0 = (int)floorf(x0 - margin);
    ix1 = (int)ceilf(x1 + margin);
    /* device y up -> image row (top-down) */
    iy0 = (int)floorf((float)(dev->rc.h - 1) - (y1 + margin));
    iy1 = (int)ceilf((float)(dev->rc.h - 1) - (y0 - margin));
    if (ix0 < 0) ix0 = 0;
    if (iy0 < 0) iy0 = 0;
    if (ix1 > dev->rc.w - 1) ix1 = dev->rc.w - 1;
    if (iy1 > dev->rc.h - 1) iy1 = dev->rc.h - 1;
    if (ix0 > ix1 || iy0 > iy1)
        return;
    if (!dev->dmg_valid) {
        dev->dmg_x0 = ix0;
        dev->dmg_y0 = iy0;
        dev->dmg_x1 = ix1;
        dev->dmg_y1 = iy1;
        dev->dmg_valid = 1;
    } else {
        if (ix0 < dev->dmg_x0) dev->dmg_x0 = ix0;
        if (iy0 < dev->dmg_y0) dev->dmg_y0 = iy0;
        if (ix1 > dev->dmg_x1) dev->dmg_x1 = ix1;
        if (iy1 > dev->dmg_y1) dev->dmg_y1 = iy1;
    }
}

/* Flush only the accumulated damage (opcode 16). */
static void xw_flush_damage(xw_dev *dev)
{
    if (dev == NULL || dev->bad_device || !dev->open)
        return;
    if (dev->dmg_valid) {
        xw_push_rect(dev, dev->dmg_x0, dev->dmg_y0,
                     dev->dmg_x1, dev->dmg_y1);
        dev->dmg_valid = 0;
    }
    XFlush(dev->display);
}

/* Copy the engine buffer to the window. */
static void xw_update(xw_dev *dev)
{
    if (dev == NULL || dev->bad_device || !dev->open || dev->rc.px == NULL)
        return;
    xw_push_image(dev);
    XFlush(dev->display);
}

/* Parse the device part of "window@node:display.screen/xw":
 * accept "@display" or "display" prefixes; default = current display. */
static const char *xw_parse_display(const char *chr, int lchr, char *buf,
                                    int bufsz)
{
    int i, start = 0, n = 0;
    for (i = 0; i < lchr; i++) {
        if (chr[i] == '@') {
            start = i + 1;
            break;
        }
    }
    for (i = start; i < lchr && n < bufsz - 1; i++) {
        if (chr[i] == '/')
            break;
        buf[n++] = chr[i];
    }
    /* trim blanks (the default file name is a blank string) */
    while (n > 0 && buf[n - 1] == ' ')
        n--;
    buf[n] = '\0';
    /* Only a real display spec (contains ':') selects a display;
     * anything else (a file name from "name/XWINDOW", "window", ...)
     * falls back to the default DISPLAY. */
    if (n == 0 || strncmp(buf, "window", 6) == 0 ||
        strchr(buf, ':') == NULL)
        return NULL;
    return buf;
}

/* Environment window size (PGPLOT_XW_WIDTH/HEIGHT, >= 200). */
static void xw_env_size(int *w, int *h)
{
    int lv;
    char instr[80];
    *w = XW_DEF_WIDTH;
    *h = XW_DEF_HEIGHT;
    grgenv_("XW_WIDTH", instr, &lv, 8, (int)sizeof(instr));
    if (lv > 0) {
        int p = 1, v = grctoi_(instr, &p, lv);
        if (v >= 200) *w = v;
    }
    grgenv_("XW_HEIGHT", instr, &lv, 9, (int)sizeof(instr));
    if (lv > 0) {
        int p = 1, v = grctoi_(instr, &p, lv);
        if (v >= 200) *h = v;
    }
}

static int xw_open_workstation(const int *mode, float *rbuf, int *nbuf,
                               char *chr, int *lchr)
{
    int devnum = -1;
    int i;
    xw_dev *dev;
    char dispbuf[128];
    const char *dispspec;
    int scr;

    for (i = 0; i < XW_MAXDEV; i++) {
        if (xw_devs[i] == NULL) {
            devnum = i;
            break;
        }
    }
    if (devnum < 0) {
        *nbuf = 2;
        rbuf[0] = 0.0f;
        rbuf[1] = 0.0f;
        grwarn_("maximum number of X11 devices exceeded", 39);
        return 0;
    }

    dispspec = xw_parse_display(chr, *lchr, dispbuf, (int)sizeof(dispbuf));
    dev = calloc(1, sizeof(xw_dev));
    if (dev == NULL) {
        rbuf[0] = 0.0f;
        rbuf[1] = 0.0f;
        *nbuf = 2;
        return 0;
    }
    dev->display = XOpenDisplay(dispspec);
    if (dev->display == NULL) {
        char msg[160];
        int ml = snprintf(msg, sizeof(msg),
                          "XWDRIV: cannot open display %.100s",
                          dispspec ? dispspec : "(default)");
        grwarn_(msg, ml);
        free(dev);
        rbuf[0] = 0.0f;
        rbuf[1] = 0.0f;
        *nbuf = 2;
        return 0;
    }
    dev->screen = DefaultScreen(dev->display);
    scr = dev->screen;
    {
        int w, h;
        xw_env_size(&w, &h);
        dev->rc.w = w;
        dev->rc.h = h;
        dev->rc.dpi = XW_BASE_DPI * ((float)w / (float)XW_BASE_WIDTH);
        pnr_set_lw_units(&dev->rc, 1);
    }
    dev->w = dev->rc.w;
    dev->h = dev->rc.h;

    /* Default palette in the engine context (16 named + gray ramp). */
    for (i = 0; i < 16; i++) {
        static const unsigned char base[16][3] = {
            {   0,   0,   0 }, { 255, 255, 255 }, { 255,   0,   0 },
            {   0, 255,   0 }, {   0,   0, 255 }, {   0, 255, 255 },
            { 255,   0, 255 }, { 255, 255,   0 }, { 255, 128,   0 },
            { 128, 255,   0 }, {   0, 255, 128 }, {   0, 128, 255 },
            { 128,   0, 255 }, { 255,   0, 128 }, {  85,  85,  85 },
            { 170, 170, 170 }
        };
        pnr_set_crep(&dev->rc, i, base[i][0] / 255.0f,
                     base[i][1] / 255.0f, base[i][2] / 255.0f);
    }
    for (i = 16; i < XW_NCOLORS; i++) {
        float v = (float)((i - 16) * 255 / (XW_NCOLORS - 17)) / 255.0f;
        pnr_set_crep(&dev->rc, i, v, v, v);
    }

    dev->window = XCreateSimpleWindow(
        dev->display, RootWindow(dev->display, scr), 10, 10,
        (unsigned)dev->w, (unsigned)dev->h, 0,
        BlackPixel(dev->display, scr), BlackPixel(dev->display, scr));
    if (dev->window == 0) {
        XCloseDisplay(dev->display);
        free(dev);
        rbuf[0] = 0.0f;
        rbuf[1] = 0.0f;
        *nbuf = 2;
        return 0;
    }
    XStoreName(dev->display, dev->window,
               (*mode == 2) ? "PGPLOT /XSERVE" : "PGPLOT /XWINDOW");
    XSelectInput(dev->display, dev->window,
                 StructureNotifyMask | ExposureMask | KeyPressMask |
                 ButtonPressMask | ButtonReleaseMask | PointerMotionMask);
    {
        /* Advertise that the window accepts input focus and wants the
         * WM_DELETE_WINDOW / WM_TAKE_FOCUS protocols.  Without this,
         * click-to-focus WMs never move keyboard focus to the plot
         * (keys "do nothing") and the close button merely withdraws
         * the window, leaving the caller blocked in XNextEvent. */
        Atom proto[2];
        int nproto = 0;
        XWMHints *hints;
        proto[nproto++] = XInternAtom(dev->display,
                                      "WM_DELETE_WINDOW", False);
        proto[nproto++] = XInternAtom(dev->display,
                                      "WM_TAKE_FOCUS", False);
        XSetWMProtocols(dev->display, dev->window, proto, nproto);
        hints = XAllocWMHints();
        if (hints != NULL) {
            hints->flags = InputHint;
            hints->input = True;
            XSetWMHints(dev->display, dev->window, hints);
            XFree(hints);
        }
    }

    dev->gc_band = XCreateGC(dev->display, dev->window, 0, NULL);
    XSetFunction(dev->display, dev->gc_band, GXxor);
    XSetForeground(dev->display, dev->gc_band,
                   WhitePixel(dev->display, scr));

    /* First frame before mapping: the WM must never see an empty
     * window (kwin latches an undefined first frame forever). */
    if (pnr_set_size(&dev->rc, dev->rc.w, dev->rc.h)) {
        xw_push_image(dev);
        XFlush(dev->display);
    }
    XMapWindow(dev->display, dev->window);
    dev->open = 1;
    xw_devs[devnum] = dev;
    xw_active = devnum;

    rbuf[0] = (float)devnum;    /* identifier echoed by opcode 8 */
    rbuf[1] = 1.0f;
    *nbuf = 2;
    return 1;
}

static void xw_close_workstation(void)
{
    xw_dev *dev = xw_cur();
    int i;
    if (dev == NULL)
        return;
    if (!dev->bad_device) {
        XSync(dev->display, False);
        /* Hold the window open until the user dismisses it, like the
         * server-backed original; PGPLOT_XW_HOLD=0 skips the wait. */
        if (xw_hold < 0) {
            int hl;
            char tmp[16];
            grgenv_("XW_HOLD", tmp, &hl, 7, (int)sizeof(tmp));
            xw_hold = !(hl > 0 &&
                        (strncmp(tmp, "0", 1) == 0 ||
                         strncasecmp(tmp, "no", 2) == 0));
        }
        if (xw_hold) {
            XEvent ev;
            int done = 0;
            grmsg_("PGPLOT /XWINDOW: close the window or press Esc "
                   "to exit (PGPLOT_XW_HOLD=0 to skip this wait)", 86);
            while (!done) {
                XNextEvent(dev->display, &ev);
                switch (ev.type) {
                case Expose:
                    /* The server discards window contents when the
                     * window is resized or uncovered; repaint from the
                     * retained engine buffer. */
                    if (ev.xexpose.count == 0)
                        xw_update(dev);
                    break;
                case DestroyNotify:
                    dev->window = 0;    /* already destroyed by the WM */
                    done = 1;
                    break;
                case ClientMessage:
                    done = 1;
                    break;
                case KeyPress: {
                    KeySym ks = XLookupKeysym(&ev.xkey, 0);
                    if (ks == XK_Escape || ks == XK_Return ||
                        ks == XK_KP_Enter || ks == XK_q || ks == XK_Q)
                        done = 1;
                    break;
                }
                default:
                    break;
                }
            }
        }
    }
    if (dev->gc_band)
        XFreeGC(dev->display, dev->gc_band);
    if (dev->img)
        XDestroyImage(dev->img);
    if (dev->window)
        XDestroyWindow(dev->display, dev->window);
    if (dev->display)
        XCloseDisplay(dev->display);
    pnr_free(&dev->rc);
    for (i = 0; i < XW_MAXDEV; i++) {
        if (xw_devs[i] == dev) {
            xw_devs[i] = NULL;
            if (xw_active == i)
                xw_active = -1;
        }
    }
    free(dev);
}

static void xw_begin_picture(xw_dev *dev, int w, int h)
{
    if (dev == NULL)
        return;
    if (w < 1) w = XW_DEF_WIDTH;
    if (h < 1) h = XW_DEF_HEIGHT;
    dev->rc.dpi = XW_BASE_DPI * ((float)w / (float)XW_BASE_WIDTH);
    pnr_set_lw_units(&dev->rc, 1);
    /* GRBPIC starts a new page: the retained engine buffer must be
     * cleared to the background colour, exactly as the server-backed
     * original erased the window.  pnr_set_size both resizes and
     * clears, so calling it on every page (not only when the size
     * changes) is what keeps successive pages from accumulating. */
    if (!pnr_set_size(&dev->rc, w, h))
        return;
    if (w != dev->w || h != dev->h) {
        dev->w = w;
        dev->h = h;
        XResizeWindow(dev->display, dev->window, (unsigned)dev->w,
                      (unsigned)dev->h);
    }
    dev->npages++;
    /* Show the cleared frame right away. */
    xw_update(dev);
}

static int xw_clampi(int v, int lo, int hi)
{
    if (v < lo)
        return lo;
    if (v > hi)
        return hi;
    return v;
}

/* Draw one rubber-band cursor shape with the XOR GC; drawing the same
 * shape twice erases it.  (x0,y0) is the anchor, (x,y) the cursor,
 * both in window pixels (y down). */
static void xw_band_draw(xw_dev *dev, int mode, int x0, int y0, int x, int y)
{
    Display *d = dev->display;
    Window w = dev->window;
    GC gc = dev->gc_band;
    int xmax = dev->w > 0 ? dev->w - 1 : 0;
    int ymax = dev->h > 0 ? dev->h - 1 : 0;

    switch (mode) {
    case 1: /* line from anchor to cursor */
        XDrawLine(d, w, gc, x0, y0, x, y);
        break;
    case 2: { /* rectangle with opposite corners anchor/cursor */
        int rx = x0 < x ? x0 : x;
        int ry = y0 < y ? y0 : y;
        unsigned int rw = (unsigned int)(x0 > x ? x0 - x : x - x0);
        unsigned int rh = (unsigned int)(y0 > y ? y0 - y : y - y0);
        XDrawRectangle(d, w, gc, rx, ry, rw, rh);
        break;
    }
    case 3: /* two horizontal lines (anchor and cursor) */
        XDrawLine(d, w, gc, 0, y0, xmax, y0);
        if (y != y0)
            XDrawLine(d, w, gc, 0, y, xmax, y);
        break;
    case 4: /* two vertical lines (anchor and cursor) */
        XDrawLine(d, w, gc, x0, 0, x0, ymax);
        if (x != x0)
            XDrawLine(d, w, gc, x, 0, x, ymax);
        break;
    case 5: /* horizontal line through the cursor */
        XDrawLine(d, w, gc, 0, y, xmax, y);
        break;
    case 6: /* vertical line through the cursor */
        XDrawLine(d, w, gc, x, 0, x, ymax);
        break;
    case 7: /* crosshair through the cursor */
        XDrawLine(d, w, gc, 0, y, xmax, y);
        XDrawLine(d, w, gc, x, 0, x, ymax);
        break;
    default:
        break;
    }
    XFlush(d);
}

/* Opcode 17: read cursor.  Protocol (from GRCURS): rbuf[0..1] = initial
 * cursor position, rbuf[2..3] = anchor, rbuf[4] = band mode 0..7,
 * rbuf[5] = position-cursor flag; returns the final position in
 * rbuf[0..1] and the key/button alias in chr[0] ('\0' on failure).
 * Mouse buttons map to 'A' (left), 'D' (middle), 'X' (others), as in
 * the original /XWINDOW driver. */
static void xw_cursor(xw_dev *dev, float *rbuf, int *nbuf, char *chr,
                      int *lchr)
{
    XEvent ev;
    int done = 0, band_on = 0;
    int mode, posn, xc, yc, x0, y0;

    chr[0] = '\0';
    *lchr = 1;
    *nbuf = 0;
    if (dev == NULL || dev->bad_device || dev->window == 0)
        return;

    mode = nintf_(rbuf[4]);
    posn = nintf_(rbuf[5]) > 0;
    if (mode < 0 || mode > 7)
        mode = 0;

    /* Device coordinates have the origin at the bottom left with one
     * unit per pixel; window pixels are top-down. */
    xc = xw_clampi(nintf_(rbuf[0]), 0, dev->w - 1);
    yc = dev->h - 1 - xw_clampi(nintf_(rbuf[1]), 0, dev->h - 1);
    x0 = xw_clampi(nintf_(rbuf[2]), 0, dev->w - 1);
    y0 = dev->h - 1 - xw_clampi(nintf_(rbuf[3]), 0, dev->h - 1);

    xw_update(dev);
    XMapRaised(dev->display, dev->window);

    if (posn) {
        XWarpPointer(dev->display, None, dev->window, 0, 0, 0, 0, xc, yc);
    } else {
        /* Start from the current pointer position when it is inside
         * the window. */
        Window root_ret, child_ret;
        int rx, ry, wx, wy;
        unsigned int mask;
        if (XQueryPointer(dev->display, dev->window, &root_ret,
                          &child_ret, &rx, &ry, &wx, &wy, &mask)) {
            xc = xw_clampi(wx, 0, dev->w - 1);
            yc = xw_clampi(wy, 0, dev->h - 1);
        }
    }
    /* Give the plot window keyboard focus: without this, a
     * click-to-focus window manager may deliver keys elsewhere. */
    XSetInputFocus(dev->display, dev->window, RevertToPointerRoot,
                   CurrentTime);

    /* Discard stale button/key/motion events from an earlier call. */
    while (XCheckMaskEvent(dev->display,
                           ButtonPressMask | ButtonReleaseMask |
                               KeyPressMask | PointerMotionMask, &ev))
        ;
    XFlush(dev->display);

    if (mode != 0) {
        xw_band_draw(dev, mode, x0, y0, xc, yc);
        band_on = 1;
    }

    while (!done) {
        XNextEvent(dev->display, &ev);
        switch (ev.type) {
        case Expose:
            xw_update(dev);
            if (band_on)
                xw_band_draw(dev, mode, x0, y0, xc, yc);
            break;
        case MotionNotify:
            if (band_on)
                xw_band_draw(dev, mode, x0, y0, xc, yc);
            xc = xw_clampi(ev.xmotion.x, 0, dev->w - 1);
            yc = xw_clampi(ev.xmotion.y, 0, dev->h - 1);
            if (band_on)
                xw_band_draw(dev, mode, x0, y0, xc, yc);
            break;
        case ButtonPress:
            if (band_on) {
                xw_band_draw(dev, mode, x0, y0, xc, yc);
                band_on = 0;
            }
            xc = xw_clampi(ev.xbutton.x, 0, dev->w - 1);
            yc = xw_clampi(ev.xbutton.y, 0, dev->h - 1);
            /* Return the key alias of the button that selected the
             * cursor. */
            switch (ev.xbutton.button) {
            case Button1:
                chr[0] = 'A';
                break;
            case Button2:
                chr[0] = 'D';
                break;
            default:
                chr[0] = 'X';
                break;
            }
            done = 1;
            break;
        case ButtonRelease:
            /* Selection completes on ButtonPress; a release left over
             * from the previous call is discarded above. */
            break;
        case KeyPress: {
            char buf[8];
            KeySym ks;
            int n = XLookupString(&ev.xkey, buf, (int)sizeof(buf), &ks,
                                  NULL);
            /* Ignore modifier keys and all but single-character keys. */
            if (n == 1 && !(ks >= XK_Shift_L && ks <= XK_Hyper_R)) {
                if (band_on) {
                    xw_band_draw(dev, mode, x0, y0, xc, yc);
                    band_on = 0;
                }
                xc = xw_clampi(ev.xkey.x, 0, dev->w - 1);
                yc = xw_clampi(ev.xkey.y, 0, dev->h - 1);
                chr[0] = buf[0];
                done = 1;
            }
            break;
        }
        case ClientMessage:
            /* WM_DELETE_WINDOW: the user closed the plot window -- the
             * session is over, exit cleanly (matches the pgxwin_server
             * behaviour where closing the window ends the program).
             * WM_TAKE_FOCUS: claim keyboard focus so keys reach us. */
            if (ev.xclient.message_type ==
                XInternAtom(dev->display, "WM_PROTOCOLS", False)) {
                Atom del = XInternAtom(dev->display,
                                       "WM_DELETE_WINDOW", True);
                Atom take = XInternAtom(dev->display,
                                        "WM_TAKE_FOCUS", True);
                if (del != None &&
                    (Atom)ev.xclient.data.l[0] == del) {
                    XDestroyWindow(dev->display, dev->window);
                    dev->window = 0;
                    XCloseDisplay(dev->display);
                    dev->display = NULL;
                    exit(0);
                }
                if (take != None &&
                    (Atom)ev.xclient.data.l[0] == take) {
                    XSetInputFocus(dev->display, dev->window,
                                   RevertToPointerRoot, CurrentTime);
                    XFlush(dev->display);
                }
            }
            break;
        case DestroyNotify:
            dev->bad_device = 1;
            *nbuf = 0;
            return;
        default:
            break;
        }
    }
    /* Window pixel -> device coordinate (1 device unit per pixel). */
    rbuf[0] = (float)xc;
    rbuf[1] = (float)(dev->h - 1 - yc);
    *nbuf = 2;
}

void xwdriv_(const int *ifunc, float *rbuf, int *nbuf, char *chr,
             int *lchr, int chr_cap, const int *mode)
{
    xw_dev *dev = (*ifunc >= 8 && *ifunc <= 31) ? xw_cur() : NULL;

    xw_init();

    switch (*ifunc) {

    case 1: /* Device name */
        {
            const char *name = (*mode == 2) ? xw_name_serve : xw_name;
            pgstr_assign(chr, chr_cap, name, (int)strlen(name));
            *lchr = (int)strlen(name);
        }
        return;

    case 2:
        rbuf[0] = 0.0f;
        rbuf[1] = -1.0f;
        rbuf[2] = 0.0f;
        rbuf[3] = -1.0f;
        rbuf[4] = 0.0f;
        rbuf[5] = (float)(XW_NCOLORS - 1);
        *nbuf = 6;
        return;

    case 3: {
        float dpi = dev ? dev->rc.dpi
                        : XW_BASE_DPI * ((float)XW_DEF_WIDTH /
                                         (float)XW_BASE_WIDTH);
        rbuf[0] = dpi;
        rbuf[1] = dpi;
        rbuf[2] = 1.0f;
        *nbuf = 3;
        return;
    }

    case 4:
#ifdef PN_HAVE_FREETYPE
        pgstr_assign(chr, chr_cap, "ICNATRPNYNST", 12);
        *lchr = 12;
#else
        pgstr_assign(chr, chr_cap, "ICNATRPNYNS", 11);
        *lchr = 11;
#endif
        return;

    case 5:
        pgstr_assign(chr, chr_cap, "", 0);
        *lchr = 0;
        return;

    case 6: {
        int w, h;
        xw_env_size(&w, &h);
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

    case 8:
        xw_active = nintf_(rbuf[1]);
        return;

    case 9:
        xw_open_workstation(mode, rbuf, nbuf, chr, lchr);
        return;

    case 10:
        xw_close_workstation();
        return;

    case 11: /* Begin picture */
        if (dev)
            xw_begin_picture(dev, nintf_(rbuf[0]) + 1,
                             nintf_(rbuf[1]) + 1);
        return;

    case 12: /* Draw line */
        if (dev && dev->rc.px && !dev->bad_device) {
            pnr_stroke(&dev->rc, rbuf[0], rbuf[1], rbuf[2], rbuf[3]);
            xw_damage(dev, rbuf[0], rbuf[1], rbuf[2], rbuf[3],
                      dev->rc.lw_px * 0.5f + 2.0f);
        }
        return;

    case 13: /* Draw dot */
        if (dev && dev->rc.px && !dev->bad_device) {
            pnr_dot(&dev->rc, rbuf[0], rbuf[1]);
            xw_damage(dev, rbuf[0], rbuf[1], rbuf[0], rbuf[1],
                      dev->rc.lw_px * 0.5f + 2.0f);
        }
        return;

    case 14: /* End picture */
        if (dev)
            xw_update(dev);
        return;

    case 15: /* Set color index */
        if (dev)
            pnr_set_index(&dev->rc, nintf_(rbuf[0]));
        return;

    case 16: /* Flush */
        if (dev) {
            XEvent ev;
            while (XPending(dev->display)) {
                XNextEvent(dev->display, &ev);
                if (ev.type == Expose)
                    xw_update(dev);
            }
            xw_flush_damage(dev);
        }
        return;

    case 17: /* Read cursor */
        if (dev)
            xw_cursor(dev, rbuf, nbuf, chr, lchr);
        else
            *nbuf = 0;
        return;

    case 18: /* Erase alpha: no-op */
        return;

    case 19: /* Line style: software dashing at core level */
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
            int k;
            float xmin = dev->fvx[0], xmax = dev->fvx[0];
            float ymin = dev->fvy[0], ymax = dev->fvy[0];
            pnr_fill_polygon(&dev->rc, dev->fnpts, dev->fvx, dev->fvy);
            for (k = 1; k < dev->fnpts; k++) {
                if (dev->fvx[k] < xmin) xmin = dev->fvx[k];
                if (dev->fvx[k] > xmax) xmax = dev->fvx[k];
                if (dev->fvy[k] < ymin) ymin = dev->fvy[k];
                if (dev->fvy[k] > ymax) ymax = dev->fvy[k];
            }
            xw_damage(dev, xmin, ymin, xmax, ymax, 2.0f);
            dev->fnpts = 0;
            dev->fptgot = 0;
        }
        return;

    case 21: /* Set color representation */
        if (!dev)
            return;
        pnr_set_crep(&dev->rc, nintf_(rbuf[0]), rbuf[1], rbuf[2], rbuf[3]);
        return;

    case 22: /* Set line width */
        if (!dev)
            return;
        pnr_set_lw_units(&dev->rc, nintf_(rbuf[0]));
        return;

    case 23: /* Escape */
        return;

    case 24: /* Rectangle fill */
        if (dev && dev->rc.px) {
            pnr_fill_rect(&dev->rc, rbuf[0], rbuf[1], rbuf[2], rbuf[3]);
            xw_damage(dev, rbuf[0], rbuf[1], rbuf[2], rbuf[3], 2.0f);
        }
        return;

    case 26: { /* Line of pixels */
        int i;
        if (!dev || !dev->rc.px)
            return;
        {
            int x = nintf_(rbuf[0]);
            int y = nintf_(rbuf[1]);
            for (i = 0; i < *nbuf - 2; i++)
                pnr_put_pixel(&dev->rc, x + i, y,
                              nintf_(rbuf[i + 2]));
            if (*nbuf > 2)
                xw_damage(dev, (float)x, (float)y,
                          (float)(x + *nbuf - 3), (float)y, 2.0f);
        }
        return;
    }

    case 28: /* Markers: software at core level */
        return;

    case 29: { /* Query color representation */
        int ci;
        if (!dev) {
            *nbuf = 0;
            return;
        }
        ci = nintf_(rbuf[0]);
        if (ci < 0 || ci >= XW_NCOLORS)
            ci = 0;
        rbuf[1] = dev->rc.ctable[ci * 3 + 0] / 255.0f;
        rbuf[2] = dev->rc.ctable[ci * 3 + 1] / 255.0f;
        rbuf[3] = dev->rc.ctable[ci * 3 + 2] / 255.0f;
        *nbuf = 4;
        return;
    }

    case 30: /* Scroll rectangle: shift pixels in the engine buffer
             * (row 0 at the bottom; direct row indices). */
        if (dev && dev->rc.px) {
            int dx = nintf_(rbuf[4]);
            int dy = nintf_(rbuf[5]);
            int x1 = nintf_(rbuf[0]), y1 = nintf_(rbuf[1]);
            int x2 = nintf_(rbuf[2]), y2 = nintf_(rbuf[3]);
            int w = x2 - x1 + 1;
            int h = y2 - y1 + 1;
            unsigned char *tmp = malloc((size_t)w * (size_t)h * 4);
            int yy;
            if (!tmp)
                return;
            for (yy = 0; yy < h; yy++)
                memcpy(tmp + (size_t)yy * w * 4,
                       &dev->rc.px[(size_t)(y1 + yy) * dev->rc.w * 4 +
                                   (size_t)x1 * 4],
                       (size_t)w * 4);
            for (yy = 0; yy < h; yy++) {
                int ty = y1 + yy + dy;
                int tx = x1 + dx;
                if (ty >= 0 && ty < dev->rc.h && tx >= 0 &&
                    tx + w <= dev->rc.w)
                    memcpy(&dev->rc.px[(size_t)ty * dev->rc.w * 4 +
                                       (size_t)tx * 4],
                           tmp + (size_t)yy * w * 4, (size_t)w * 4);
            }
            free(tmp);
            xw_update(dev);
        }
        return;

#ifdef PN_HAVE_FREETYPE
    case 31: { /* Native text: draw one glyph, return its advance */
        float adv;
        if (!dev || !dev->rc.px || dev->bad_device) { *nbuf = 0; return; }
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
            /* Mark the glyph's advance segment plus a generous margin
             * for ascenders/descenders and italic overhang. */
            float rad = rbuf[2] * 0.0174532925199433f;
            float dx = adv * cosf(rad), dy = adv * sinf(rad);
            xw_damage(dev, rbuf[0], rbuf[1], rbuf[0] + dx, rbuf[1] + dy,
                      rbuf[3] * 1.5f + 4.0f);
        }
        rbuf[0] = adv;
        *nbuf = 1;
        return;
    }
#endif

    default:
        *nbuf = -1;
        return;
    }
}

#else /* !PGPLOT_WITH_X11 */

/* Stub so the symbol exists in no-X11 builds (never registered). */
void xwdriv_(const int *ifunc, float *rbuf, int *nbuf, char *chr,
             int *lchr, int chr_cap, const int *mode)
{
    (void)ifunc; (void)rbuf; (void)nbuf; (void)chr; (void)lchr;
    (void)chr_cap; (void)mode;
    *nbuf = -1;
}

#endif /* PGPLOT_WITH_X11 */
