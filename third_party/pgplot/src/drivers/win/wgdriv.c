/* wgdriv.c -- PGPLOT Windows GDI window driver (/WG).
 *
 * The Windows counterpart of /XWINDOW: a single-process top-level
 * window, no helper daemon and no external dependencies -- only the
 * Win32 API every Windows C compiler ships (user32/gdi32).
 *
 * Rendering through the shared analytic-coverage engine
 * (raster_aa.h): the plot lives in a client-side premultiplied RGBA
 * buffer that is converted to a top-down 32bpp BGRA image and pushed
 * to the window with StretchDIBits (repainted from the buffer on
 * WM_PAINT).  This brings the same anti-aliased strokes, polygon
 * fill, native thick lines and (when built with FreeType) outline
 * text to the window as /PNG and /XWINDOW.
 *
 * Capabilities include cursor with rubber band (XOR pen, modes 1..7
 * like the X11 driver), area scroll, image rows.  The window is shown
 * only after its first frame is converted, so it never latches an
 * empty frame.
 *
 * Default window 900x720 at 120 dpi for a 1200px-wide reference (the
 * plot's physical width stays 10 inches; PGPLOT_WG_WIDTH/HEIGHT
 * override, minimum 200).  PGPLOT_WG_HOLD=0 skips the linger-on-close
 * wait (default: wait for the user).  Closing the window while a
 * cursor read is pending ends the program, like /XWINDOW.
 */
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "pgplot/pgplot_config.h"

#if PGPLOT_WITH_WG

#include <windows.h>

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

#define WG_MAXDEV 8
#define WG_NCOLORS 256
#define WG_DEF_WIDTH 900
#define WG_DEF_HEIGHT 720
#define WG_BASE_WIDTH 1200
#define WG_BASE_DPI 120.0f

static const char *wg_name = "WG (Windows GDI window on the desktop)";

typedef struct wg_dev {
    HWND hwnd;                  /* plot window (NULL once destroyed) */
    unsigned char *img;         /* top-down BGRA conversion of the buffer */
    int w, h;
    int bad_device;
    int open;
    pnr_ctx rc;                 /* premultiplied RGBA buffer (raster_aa) */
    int npages;
    int fnpts, fptgot;          /* polygon fill state (opcode 20) */
    float fvx[256], fvy[256];
    HPEN band_pen;              /* white pen drawn with R2_XORPEN */
    /* Damage rectangle (window pixels, y down) accumulated since the
     * last upload.  GRTERM is called after every drawing primitive,
     * so pushing the whole frame each time dominates interactive
     * drawing; a flush now transfers only what changed. */
    int dmg_valid, dmg_x0, dmg_y0, dmg_x1, dmg_y1;
} wg_dev;

static wg_dev *wg_devs[WG_MAXDEV];
static int wg_active = -1;
static int wg_first = 1;
static int wg_class_registered = 0;
static int wg_hold = -1;

static wg_dev *wg_cur(void)
{
    if (wg_active < 0)
        return NULL;
    return wg_devs[wg_active];
}

static void wg_init(void)
{
    int i;
    if (!wg_first)
        return;
    wg_first = 0;
    for (i = 0; i < WG_MAXDEV; i++)
        wg_devs[i] = NULL;
}

static int wg_clampi(int v, int lo, int hi)
{
    if (v < lo)
        return lo;
    if (v > hi)
        return hi;
    return v;
}

/* Convert a rectangle of the engine buffer (premultiplied RGBA, row 0
 * at the bottom) to the window image (BGRA, top-down).  Only the
 * pixels StretchDIBits will read are converted, so a small change
 * costs a small transfer even though the retained frame is full-size. */
static void wg_convert_rect(wg_dev *dev, int x0, int y0, int x1, int y1)
{
    int x, y;

    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > dev->rc.w - 1) x1 = dev->rc.w - 1;
    if (y1 > dev->rc.h - 1) y1 = dev->rc.h - 1;
    if (x0 > x1 || y0 > y1 || dev->img == NULL || dev->rc.px == NULL)
        return;
    for (y = y0; y <= y1; y++) {
        const unsigned char *src =
            &dev->rc.px[(size_t)(dev->rc.h - 1 - y) * dev->rc.w * 4 +
                        (size_t)x0 * 4];
        unsigned char *dst = dev->img +
                             ((size_t)y * dev->rc.w + (size_t)x0) * 4;
        for (x = x0; x <= x1; x++, src += 4, dst += 4) {
            dst[0] = src[2];            /* B */
            dst[1] = src[1];            /* G */
            dst[2] = src[0];            /* R */
            dst[3] = 0;
        }
    }
}

/* Push the whole engine buffer (repaint/full refresh). */
static void wg_convert_all(wg_dev *dev)
{
    wg_convert_rect(dev, 0, 0, dev->rc.w - 1, dev->rc.h - 1);
    dev->dmg_valid = 0;
}

/* Add a rectangle of device coordinates (y up) to the damage region. */
static void wg_damage(wg_dev *dev, float x0, float y0, float x1, float y1,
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

/* Convert the accumulated damage and mark it for repaint. */
static void wg_flush_damage(wg_dev *dev)
{
    RECT rect;

    if (dev == NULL || dev->bad_device || !dev->open || dev->hwnd == NULL)
        return;
    if (dev->dmg_valid) {
        wg_convert_rect(dev, dev->dmg_x0, dev->dmg_y0,
                        dev->dmg_x1, dev->dmg_y1);
        rect.left = dev->dmg_x0;
        rect.top = dev->dmg_y0;
        rect.right = dev->dmg_x1 + 1;
        rect.bottom = dev->dmg_y1 + 1;
        dev->dmg_valid = 0;
        InvalidateRect(dev->hwnd, &rect, FALSE);
    }
}

/* Copy the engine buffer to the window: convert everything, mark the
 * whole client area for repaint and let the WM_PAINT handler blit. */
static void wg_update(wg_dev *dev)
{
    if (dev == NULL || dev->bad_device || !dev->open ||
        dev->rc.px == NULL || dev->hwnd == NULL)
        return;
    wg_convert_all(dev);
    InvalidateRect(dev->hwnd, NULL, FALSE);
}

/* Drain the message queue without blocking (WM_PAINT handlers blit
 * through the window procedure).  A WM_QUIT means the window (or the
 * program) was torn down underneath us. */
static void wg_pump(wg_dev *dev)
{
    MSG msg;
    while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT) {
            dev->bad_device = 1;
            break;
        }
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }
}

/* Ensure the converted image matches the engine buffer size. */
static int wg_ensure_image(wg_dev *dev)
{
    size_t nbytes = (size_t)dev->rc.w * (size_t)dev->rc.h * 4;

    if (dev->img != NULL &&
        (dev->rc.w != dev->w || dev->rc.h != dev->h)) {
        free(dev->img);
        dev->img = NULL;
    }
    if (dev->img != NULL)
        return 1;
    dev->img = malloc(nbytes);
    return dev->img != NULL;
}

/* Environment window size (PGPLOT_WG_WIDTH/HEIGHT, >= 200). */
static void wg_env_size(int *w, int *h)
{
    int lv;
    char instr[80];
    *w = WG_DEF_WIDTH;
    *h = WG_DEF_HEIGHT;
    grgenv_("WG_WIDTH", instr, &lv, 8, (int)sizeof(instr));
    if (lv > 0) {
        int p = 1, v = grctoi_(instr, &p, lv);
        if (v >= 200) *w = v;
    }
    grgenv_("WG_HEIGHT", instr, &lv, 9, (int)sizeof(instr));
    if (lv > 0) {
        int p = 1, v = grctoi_(instr, &p, lv);
        if (v >= 200) *h = v;
    }
}

/* Window procedure: repaints from the retained BGRA image, marks the
 * device dead when the window goes away, and lets DefWindowProc set
 * the class cursor (hCursor is NULL so op17 can install the cross). */
static LRESULT CALLBACK wg_wndproc(HWND hwnd, UINT msg, WPARAM wParam,
                                   LPARAM lParam)
{
    wg_dev *dev = (wg_dev *)GetWindowLongPtrA(hwnd, GWLP_USERDATA);

    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc;
        BITMAPINFO bi;

        hdc = BeginPaint(hwnd, &ps);
        if (dev != NULL && dev->img != NULL && dev->w > 0 && dev->h > 0) {
            ZeroMemory(&bi, sizeof(bi));
            bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bi.bmiHeader.biWidth = dev->w;
            bi.bmiHeader.biHeight = -dev->h;    /* top-down rows */
            bi.bmiHeader.biPlanes = 1;
            bi.bmiHeader.biBitCount = 32;
            bi.bmiHeader.biCompression = BI_RGB;
            StretchDIBits(hdc, 0, 0, dev->w, dev->h,
                          0, 0, dev->w, dev->h,
                          dev->img, &bi, DIB_RGB_COLORS, SRCCOPY);
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_ERASEBKGND:
        /* The class brush is black: paint over everything outside the
         * retained frame (e.g. when the user enlarged the window). */
        return DefWindowProcA(hwnd, msg, wParam, lParam);
    case WM_SIZE:
        if (dev != NULL)
            InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        if (dev != NULL) {
            dev->bad_device = 1;
            dev->hwnd = NULL;
        }
        return 0;
    default:
        return DefWindowProcA(hwnd, msg, wParam, lParam);
    }
}

static int wg_open_workstation(const int *mode, float *rbuf, int *nbuf,
                               char *chr, int *lchr)
{
    static const char *class_name = "PGPLOT_WG";
    int devnum = -1;
    int i;
    wg_dev *dev;
    HINSTANCE hinst;
    int w, h;
    RECT frame;

    (void)mode;
    for (i = 0; i < WG_MAXDEV; i++) {
        if (wg_devs[i] == NULL) {
            devnum = i;
            break;
        }
    }
    if (devnum < 0) {
        *nbuf = 2;
        rbuf[0] = 0.0f;
        rbuf[1] = 0.0f;
        grwarn_("maximum number of /WG devices exceeded", 37);
        return 0;
    }

    dev = calloc(1, sizeof(wg_dev));
    if (dev == NULL) {
        rbuf[0] = 0.0f;
        rbuf[1] = 0.0f;
        *nbuf = 2;
        return 0;
    }

    /* Window size from the environment (PGPLOT_WG_WIDTH/HEIGHT). */
    wg_env_size(&w, &h);
    dev->rc.w = w;
    dev->rc.h = h;
    dev->rc.dpi = WG_BASE_DPI * ((float)w / (float)WG_BASE_WIDTH);
    pnr_set_lw_units(&dev->rc, 1);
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
    for (i = 16; i < WG_NCOLORS; i++) {
        float v = (float)((i - 16) * 255 / (WG_NCOLORS - 17)) / 255.0f;
        pnr_set_crep(&dev->rc, i, v, v, v);
    }

    hinst = GetModuleHandleA(NULL);
    if (!wg_class_registered) {
        WNDCLASSEXA wc;
        ZeroMemory(&wc, sizeof(wc));
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = wg_wndproc;
        wc.hInstance = hinst;
        wc.hCursor = NULL;      /* op17 installs the cross itself */
        wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
        wc.lpszClassName = class_name;
        if (!RegisterClassExA(&wc)) {
            grwarn_("WGDRIV: cannot register window class", 37);
            free(dev);
            rbuf[0] = 0.0f;
            rbuf[1] = 0.0f;
            *nbuf = 2;
            return 0;
        }
        wg_class_registered = 1;
    }

    if (!pnr_set_size(&dev->rc, dev->rc.w, dev->rc.h) ||
        !wg_ensure_image(dev)) {
        grwarn_("WGDRIV: cannot allocate the pixel buffer", 41);
        pnr_free(&dev->rc);
        free(dev);
        rbuf[0] = 0.0f;
        rbuf[1] = 0.0f;
        *nbuf = 2;
        return 0;
    }

    /* Create hidden first: the first frame is converted and shown
     * only once it exists, like the X11 driver mapping after push. */
    frame.left = 0;
    frame.top = 0;
    frame.right = dev->w;
    frame.bottom = dev->h;
    AdjustWindowRect(&frame, WS_OVERLAPPEDWINDOW, FALSE);
    dev->hwnd = CreateWindowExA(
        0, class_name, "PGPLOT /WG", WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT,
        frame.right - frame.left, frame.bottom - frame.top,
        NULL, NULL, hinst, NULL);
    if (dev->hwnd == NULL) {
        grwarn_("WGDRIV: cannot create the plot window", 37);
        pnr_free(&dev->rc);
        free(dev->img);
        free(dev);
        rbuf[0] = 0.0f;
        rbuf[1] = 0.0f;
        *nbuf = 2;
        return 0;
    }
    SetWindowLongPtrA(dev->hwnd, GWLP_USERDATA, (LONG_PTR)dev);
    dev->band_pen = CreatePen(PS_SOLID, 1, RGB(255, 255, 255));

    /* First frame before showing: never latch an empty window. */
    wg_convert_all(dev);
    InvalidateRect(dev->hwnd, NULL, FALSE);
    ShowWindow(dev->hwnd, SW_SHOWNA);
    UpdateWindow(dev->hwnd);

    dev->open = 1;
    wg_devs[devnum] = dev;
    wg_active = devnum;

    rbuf[0] = (float)devnum;    /* identifier echoed by opcode 8 */
    rbuf[1] = 1.0f;
    *nbuf = 2;
    return 1;
}

static void wg_close_workstation(void)
{
    wg_dev *dev = wg_cur();
    int i;
    if (dev == NULL)
        return;
    if (!dev->bad_device && dev->hwnd != NULL) {
        /* Hold the window open until the user dismisses it, like the
         * /XWINDOW driver; PGPLOT_WG_HOLD=0 skips the wait. */
        if (wg_hold < 0) {
            int hl;
            char tmp[16];
            grgenv_("WG_HOLD", tmp, &hl, 7, (int)sizeof(tmp));
            wg_hold = !(hl > 0 &&
                        (strncmp(tmp, "0", 1) == 0 ||
                         _strnicmp(tmp, "no", 2) == 0));
        }
        if (wg_hold) {
            int done = 0;
            /* Capture the filter handle: WM_DESTROY clears dev->hwnd,
             * and a NULL filter would make the next GetMessage wait on
             * every window -- an already-destroyed handle makes it
             * return -1 immediately instead. */
            HWND hwnd_wait = dev->hwnd;
            grmsg_("PGPLOT /WG: close the window or press Esc "
                   "to exit (PGPLOT_WG_HOLD=0 to skip this wait)", 80);
            while (!done) {
                MSG msg;
                int r = GetMessageA(&msg, hwnd_wait, 0, 0);
                if (r <= 0)
                    break;      /* window closed / WM_QUIT */
                switch (msg.message) {
                case WM_KEYDOWN:
                    if ((int)msg.wParam == VK_ESCAPE)
                        done = 1;
                    break;
                case WM_CHAR:
                    if (msg.wParam == 'q' || msg.wParam == 'Q' ||
                        msg.wParam == '\r')
                        done = 1;
                    break;
                default:
                    TranslateMessage(&msg);
                    DispatchMessageA(&msg);
                    break;
                }
            }
        }
    }
    if (dev->hwnd != NULL)
        DestroyWindow(dev->hwnd);
    if (dev->band_pen != NULL)
        DeleteObject(dev->band_pen);
    free(dev->img);
    pnr_free(&dev->rc);
    for (i = 0; i < WG_MAXDEV; i++) {
        if (wg_devs[i] == dev) {
            wg_devs[i] = NULL;
            if (wg_active == i)
                wg_active = -1;
        }
    }
    free(dev);
}

static void wg_begin_picture(wg_dev *dev, int w, int h)
{
    if (dev == NULL)
        return;
    if (w < 1) w = WG_DEF_WIDTH;
    if (h < 1) h = WG_DEF_HEIGHT;
    dev->rc.dpi = WG_BASE_DPI * ((float)w / (float)WG_BASE_WIDTH);
    pnr_set_lw_units(&dev->rc, 1);
    /* GRBPIC starts a new page: clear the retained engine buffer.  A
     * size-checked pnr_set_size would leave the previous page's pixels
     * in place whenever the dimensions did not change, so successive
     * pages would draw on top of each other. */
    if (!pnr_set_size(&dev->rc, w, h))
        return;
    if (w != dev->w || h != dev->h) {
        if (dev->hwnd != NULL) {
            RECT frame;
            frame.left = 0;
            frame.top = 0;
            frame.right = w;
            frame.bottom = h;
            AdjustWindowRect(&frame, WS_OVERLAPPEDWINDOW, FALSE);
            SetWindowPos(dev->hwnd, NULL, 0, 0,
                         frame.right - frame.left,
                         frame.bottom - frame.top,
                         SWP_NOZORDER | SWP_NOMOVE | SWP_NOACTIVATE);
        }
        dev->w = w;
        dev->h = h;
    }
    dev->npages++;
    /* Show the cleared frame right away. */
    wg_update(dev);
    wg_pump(dev);
}

/* Draw one rubber-band cursor shape with the XOR pen; drawing the same
 * shape twice erases it.  (x0,y0) is the anchor, (x,y) the cursor,
 * both in window pixels (y down). */
static void wg_band_draw(wg_dev *dev, int mode, int x0, int y0, int x,
                         int y)
{
    HDC hdc;
    HGDIOBJ old;
    int xmax = dev->w > 0 ? dev->w - 1 : 0;
    int ymax = dev->h > 0 ? dev->h - 1 : 0;

    hdc = GetDC(dev->hwnd);
    if (hdc == NULL)
        return;
    old = SelectObject(hdc, dev->band_pen);
    SetROP2(hdc, R2_XORPEN);
    switch (mode) {
    case 1: /* line from anchor to cursor */
        MoveToEx(hdc, x0, y0, NULL);
        LineTo(hdc, x, y);
        break;
    case 2: /* rectangle with opposite corners anchor/cursor */
        Rectangle(hdc, x0 < x ? x0 : x, y0 < y ? y0 : y,
                  x0 > x ? x0 : x, y0 > y ? y0 : y);
        break;
    case 3: /* two horizontal lines (anchor and cursor) */
        MoveToEx(hdc, 0, y0, NULL);
        LineTo(hdc, xmax, y0);
        if (y != y0) {
            MoveToEx(hdc, 0, y, NULL);
            LineTo(hdc, xmax, y);
        }
        break;
    case 4: /* two vertical lines (anchor and cursor) */
        MoveToEx(hdc, x0, 0, NULL);
        LineTo(hdc, x0, ymax);
        if (x != x0) {
            MoveToEx(hdc, x, 0, NULL);
            LineTo(hdc, x, ymax);
        }
        break;
    case 5: /* horizontal line through the cursor */
        MoveToEx(hdc, 0, y, NULL);
        LineTo(hdc, xmax, y);
        break;
    case 6: /* vertical line through the cursor */
        MoveToEx(hdc, x, 0, NULL);
        LineTo(hdc, x, ymax);
        break;
    case 7: /* crosshair through the cursor */
        MoveToEx(hdc, 0, y, NULL);
        LineTo(hdc, xmax, y);
        MoveToEx(hdc, x, 0, NULL);
        LineTo(hdc, x, ymax);
        break;
    default:
        break;
    }
    SelectObject(hdc, old);
    ReleaseDC(dev->hwnd, hdc);
}

/* Opcode 17: read cursor.  Protocol (from GRCURS): rbuf[0..1] = initial
 * cursor position, rbuf[2..3] = anchor, rbuf[4] = band mode 0..7,
 * rbuf[5] = position-cursor flag; returns the final position in
 * rbuf[0..1] and the key/button alias in chr[0] ('\0' on failure).
 * Mouse buttons map to 'A' (left), 'D' (middle), 'X' (others), as in
 * the original /XWINDOW driver.  Closing the window while the cursor
 * is pending ends the program, like WM_DELETE_WINDOW on X11. */
static void wg_cursor(wg_dev *dev, float *rbuf, int *nbuf, char *chr,
                      int *lchr)
{
    MSG msg;
    int done = 0, band_on = 0;
    int mode, posn, xc, yc, x0, y0;
    HCURSOR old_cursor;
    /* Capture the filter handle before the loop: closing the window
     * clears dev->hwnd (see wg_close_workstation), and a NULL filter
     * would make GetMessage wait on every window instead of failing
     * fast for the destroyed one. */
    HWND hwnd_wait = dev->hwnd;

    chr[0] = '\0';
    *lchr = 1;
    *nbuf = 0;
    if (dev == NULL || dev->bad_device || dev->hwnd == NULL)
        return;

    mode = nintf_(rbuf[4]);
    posn = nintf_(rbuf[5]) > 0;
    if (mode < 0 || mode > 7)
        mode = 0;

    /* Device coordinates have the origin at the bottom left with one
     * unit per pixel; window pixels are top-down. */
    xc = wg_clampi(nintf_(rbuf[0]), 0, dev->w - 1);
    yc = dev->h - 1 - wg_clampi(nintf_(rbuf[1]), 0, dev->h - 1);
    x0 = wg_clampi(nintf_(rbuf[2]), 0, dev->w - 1);
    y0 = dev->h - 1 - wg_clampi(nintf_(rbuf[3]), 0, dev->h - 1);

    wg_update(dev);
    wg_pump(dev);
    if (dev->bad_device)
        return;

    if (posn) {
        /* Warp the pointer to the requested position. */
        POINT pt;
        pt.x = xc;
        pt.y = yc;
        ClientToScreen(dev->hwnd, &pt);
        SetCursorPos(pt.x, pt.y);
    } else {
        /* Start from the current pointer position when it is inside
         * the window. */
        POINT pt;
        RECT client;
        GetCursorPos(&pt);
        ScreenToClient(dev->hwnd, &pt);
        GetClientRect(dev->hwnd, &client);
        if (pt.x >= client.left && pt.x < client.right &&
            pt.y >= client.top && pt.y < client.bottom) {
            xc = wg_clampi(pt.x, 0, dev->w - 1);
            yc = wg_clampi(pt.y, 0, dev->h - 1);
        }
    }

    /* Discard stale button/key/motion events from an earlier call. */
    while (PeekMessageA(&msg, dev->hwnd, WM_MOUSEFIRST, WM_MOUSELAST,
                        PM_REMOVE))
        ;
    while (PeekMessageA(&msg, dev->hwnd, WM_KEYFIRST, WM_KEYLAST,
                        PM_REMOVE))
        ;

    SetFocus(dev->hwnd);
    old_cursor = SetCursor(LoadCursorA(NULL, IDC_CROSS));

    if (mode != 0) {
        wg_band_draw(dev, mode, x0, y0, xc, yc);
        band_on = 1;
    }

    while (!done) {
        int r = GetMessageA(&msg, hwnd_wait, 0, 0);
        if (r <= 0) {
            /* Window closed while the cursor was pending: the session
             * is over -- exit cleanly (matches /XWINDOW, where closing
             * the plot window ends the program). */
            exit(0);
        }
        switch (msg.message) {
        case WM_PAINT:
            /* Repaint from the retained buffer, then restore the band. */
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
            if (band_on)
                wg_band_draw(dev, mode, x0, y0, xc, yc);
            break;
        case WM_MOUSEMOVE:
            if (band_on)
                wg_band_draw(dev, mode, x0, y0, xc, yc);
            xc = wg_clampi((short)(short)LOWORD(msg.lParam), 0, dev->w - 1);
            yc = wg_clampi((short)HIWORD(msg.lParam), 0, dev->h - 1);
            if (band_on)
                wg_band_draw(dev, mode, x0, y0, xc, yc);
            break;
        case WM_LBUTTONDOWN:
        case WM_MBUTTONDOWN:
        case WM_RBUTTONDOWN:
        case WM_XBUTTONDOWN:
            if (band_on) {
                wg_band_draw(dev, mode, x0, y0, xc, yc);
                band_on = 0;
            }
            xc = wg_clampi((short)LOWORD(msg.lParam), 0, dev->w - 1);
            yc = wg_clampi((short)HIWORD(msg.lParam), 0, dev->h - 1);
            /* Return the key alias of the button that selected the
             * cursor. */
            if (msg.message == WM_LBUTTONDOWN)
                chr[0] = 'A';
            else if (msg.message == WM_MBUTTONDOWN)
                chr[0] = 'D';
            else
                chr[0] = 'X';
            done = 1;
            break;
        case WM_CHAR:
            if (msg.wParam >= 32 && msg.wParam < 127) {
                if (band_on) {
                    wg_band_draw(dev, mode, x0, y0, xc, yc);
                    band_on = 0;
                }
                chr[0] = (char)msg.wParam;
                done = 1;
            }
            break;
        case WM_QUIT:
            exit(0);
            break;
        default:
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
            break;
        }
    }
    SetCursor(old_cursor);

    /* Window pixel -> device coordinate (1 device unit per pixel). */
    rbuf[0] = (float)xc;
    rbuf[1] = (float)(dev->h - 1 - yc);
    *nbuf = 2;
}

void wgdriv_(const int *ifunc, float *rbuf, int *nbuf, char *chr,
             int *lchr, int chr_cap, const int *mode)
{
    wg_dev *dev = (*ifunc >= 8 && *ifunc <= 31) ? wg_cur() : NULL;

    wg_init();

    switch (*ifunc) {

    case 1: /* Device name */
        pgstr_assign(chr, chr_cap, wg_name, (int)strlen(wg_name));
        *lchr = (int)strlen(wg_name);
        return;

    case 2:
        rbuf[0] = 0.0f;
        rbuf[1] = -1.0f;
        rbuf[2] = 0.0f;
        rbuf[3] = -1.0f;
        rbuf[4] = 0.0f;
        rbuf[5] = (float)(WG_NCOLORS - 1);
        *nbuf = 6;
        return;

    case 3: {
        float dpi = dev ? dev->rc.dpi
                        : WG_BASE_DPI * ((float)WG_DEF_WIDTH /
                                         (float)WG_BASE_WIDTH);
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
        wg_env_size(&w, &h);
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
        wg_active = nintf_(rbuf[1]);
        return;

    case 9:
        wg_open_workstation(mode, rbuf, nbuf, chr, lchr);
        return;

    case 10:
        wg_close_workstation();
        return;

    case 11: /* Begin picture */
        if (dev)
            wg_begin_picture(dev, nintf_(rbuf[0]) + 1,
                             nintf_(rbuf[1]) + 1);
        return;

    case 12: /* Draw line */
        if (dev && dev->rc.px && !dev->bad_device) {
            pnr_stroke(&dev->rc, rbuf[0], rbuf[1], rbuf[2], rbuf[3]);
            wg_damage(dev, rbuf[0], rbuf[1], rbuf[2], rbuf[3],
                      dev->rc.lw_px * 0.5f + 2.0f);
        }
        return;

    case 13: /* Draw dot */
        if (dev && dev->rc.px && !dev->bad_device) {
            pnr_dot(&dev->rc, rbuf[0], rbuf[1]);
            wg_damage(dev, rbuf[0], rbuf[1], rbuf[0], rbuf[1],
                      dev->rc.lw_px * 0.5f + 2.0f);
        }
        return;

    case 14: /* End picture */
        if (dev)
            wg_update(dev);
        return;

    case 15: /* Set color index */
        if (dev)
            pnr_set_index(&dev->rc, nintf_(rbuf[0]));
        return;

    case 16: /* Flush: push the damage and keep the UI responsive. */
        if (dev && dev->hwnd != NULL) {
            wg_flush_damage(dev);
            UpdateWindow(dev->hwnd);
            wg_pump(dev);
        }
        return;

    case 17: /* Read cursor */
        if (dev)
            wg_cursor(dev, rbuf, nbuf, chr, lchr);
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
            wg_damage(dev, xmin, ymin, xmax, ymax, 2.0f);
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
            wg_damage(dev, rbuf[0], rbuf[1], rbuf[2], rbuf[3], 2.0f);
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
                wg_damage(dev, (float)x, (float)y,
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
        if (ci < 0 || ci >= WG_NCOLORS)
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
            wg_update(dev);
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
                                (unsigned long)nintf_(rbuf[5]), rbuf[0],
                                rbuf[1], rbuf[2], rbuf[3]);
        if (adv <= 0.0f)
            return;
        {
            /* Mark the glyph's advance segment plus a generous margin
             * for ascenders/descenders and italic overhang. */
            float rad = rbuf[2] * 0.0174532925199433f;
            float dx = adv * cosf(rad), dy = adv * sinf(rad);
            wg_damage(dev, rbuf[0], rbuf[1], rbuf[0] + dx, rbuf[1] + dy,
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

#else /* !PGPLOT_WITH_WG (non-Windows) */

/* Stub so the symbol exists in non-Windows builds (never registered). */
void wgdriv_(const int *ifunc, float *rbuf, int *nbuf, char *chr,
             int *lchr, int chr_cap, const int *mode)
{
    (void)ifunc; (void)rbuf; (void)nbuf; (void)chr; (void)lchr;
    (void)chr_cap; (void)mode;
    *nbuf = -1;
}

#endif /* PGPLOT_WITH_WG */
