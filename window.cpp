// window.cpp  --  UCC OS window chrome

#include "window.h"
#include "graphics.h"
#include <algorithm>

namespace wm {

// ── Helpers ───────────────────────────────────────────────────────────────────

static bool inRect(const Rect& r, int mx, int my) {
    return mx >= r.x && mx < r.x + r.w &&
           my >= r.y && my < r.y + r.h;
}

// Total pixel width consumed by buttons on the right side of the title bar.
static int buttonZoneW(const Window& w) {
    int bz = CLOSE_W + CLOSE_MR + BORDER_W;   // close + right margin + border
    if (w.showMinimize) bz += MIN_W + MIN_GAP;
    return bz;
}

// ── Layout ────────────────────────────────────────────────────────────────────

Rect contentRect(const Window& w) {
    if (w.minimized) return { w.x + BORDER_W, w.y + TITLEBAR_H, 0, 0 };
    return {
        w.x + BORDER_W,
        w.y + TITLEBAR_H,
        w.width  - BORDER_W * 2,
        w.height - TITLEBAR_H - BORDER_W
    };
}

Rect closeButtonRect(const Window& w) {
    int bx = w.x + w.width - CLOSE_W - CLOSE_MR - BORDER_W;
    int by = w.y + BORDER_W + (TITLEBAR_H - BORDER_W - CLOSE_H) / 2;
    return { bx, by, CLOSE_W, CLOSE_H };
}

Rect minimizeButtonRect(const Window& w) {
    Rect cb = closeButtonRect(w);
    return { cb.x - MIN_W - MIN_GAP,
             w.y + BORDER_W + (TITLEBAR_H - BORDER_W - MIN_H) / 2,
             MIN_W, MIN_H };
}

Rect titleBarRect(const Window& w) {
    // Draggable zone stops just before the leftmost button, with a 4px guard.
    int leftX  = w.x + BORDER_W;
    int rightX = w.x + w.width - buttonZoneW(w) - 4;
    int dragW  = std::max(0, rightX - leftX);
    return { leftX, w.y + BORDER_W, dragW, TITLEBAR_H - BORDER_W };
}

// ── Hit tests ─────────────────────────────────────────────────────────────────

bool hitTestTitleBar      (const Window& w, int mx, int my) { return inRect(titleBarRect(w),      mx, my); }
bool hitTestCloseButton   (const Window& w, int mx, int my) { return inRect(closeButtonRect(w),   mx, my); }
bool hitTestMinimizeButton(const Window& w, int mx, int my) {
    return w.showMinimize && inRect(minimizeButtonRect(w), mx, my);
}

// ── Internal draw primitives ──────────────────────────────────────────────────

// X glyph — two 2-px-thick diagonal stripes inside rect r.
static void drawX(const Rect& r, Colour col, int pad = 4) {
    int x0 = r.x + pad,          y0 = r.y + pad;
    int x1 = r.x + r.w - pad - 1;
    int len = x1 - x0 + 1;
    for (int k = 0; k < len; ++k) {
        gfx::drawRect(x0 + k, y0 + k, 2, 2, col.r, col.g, col.b, true);  // '\'
        gfx::drawRect(x1 - k, y0 + k, 2, 2, col.r, col.g, col.b, true);  // '/'
    }
}

// Minus glyph — 3-px-tall horizontal bar centred inside rect r.
static void drawMinusBar(const Rect& r, Colour col, int pad = 5) {
    gfx::drawRect(r.x + pad, r.y + r.h/2 - 1,
                  r.w - pad*2, 3, col.r, col.g, col.b, true);
}

// Paint CORNER_CLIP×CORNER_CLIP squares over the four corners of the window
// in the desktop background colour, faking rounded corners cheaply.
static void clipCorners(int x, int y, int w, int h) {
    constexpr int R = CORNER_CLIP;
    Colour bg = COL_DESKTOP;
    gfx::drawRect(x,         y,         R, R, bg.r, bg.g, bg.b, true);  // TL
    gfx::drawRect(x + w - R, y,         R, R, bg.r, bg.g, bg.b, true);  // TR
    gfx::drawRect(x,         y + h - R, R, R, bg.r, bg.g, bg.b, true);  // BL
    gfx::drawRect(x + w - R, y + h - R, R, R, bg.r, bg.g, bg.b, true);  // BR
}

// ── drawWindow ────────────────────────────────────────────────────────────────

void drawWindow(const Window& w, bool focused,
                bool closeHovered, bool minimizeHovered)
{
    // Visible height: minimized windows collapse to just the title bar.
    const int visH = w.minimized ? TITLEBAR_H : w.height;

    // ── 1. Drop shadow ────────────────────────────────────────────────────────
    // Draw SHADOW_LAYERS semi-transparent black rects, each slightly spread,
    // offset down-right. Earlier (larger spread) layers are more transparent.
    for (int i = SHADOW_LAYERS; i >= 1; --i) {
        Uint8 alpha = (Uint8)(SHADOW_ALPHA / i);
        int spread  = i;
        gfx::drawRectAlpha(
            w.x + SHADOW_OFFSET - spread,
            w.y + SHADOW_OFFSET - spread,
            w.width  + spread * 2,
            visH     + spread * 2,
            0, 0, 0, alpha);
    }

    // ── 2. Border ─────────────────────────────────────────────────────────────
    // Draw as four filled strips — ensures exact BORDER_W thickness.
    Colour bdr = focused ? COL_BORDER_ACTIVE : COL_BORDER_INACTIVE;
    auto bline = [&](int bx, int by, int bw, int bh) {
        gfx::drawRect(bx, by, bw, bh, bdr.r, bdr.g, bdr.b, true);
    };
    bline(w.x,                    w.y,               w.width, BORDER_W);           // top
    bline(w.x,                    w.y + visH - BORDER_W, w.width, BORDER_W);       // bottom
    bline(w.x,                    w.y,               BORDER_W, visH);              // left
    bline(w.x + w.width - BORDER_W, w.y,             BORDER_W, visH);             // right

    // ── 3. Title bar gradient ─────────────────────────────────────────────────
    const int tbX = w.x + BORDER_W;
    const int tbY = w.y + BORDER_W;
    const int tbW = w.width - BORDER_W * 2;
    const int tbH = TITLEBAR_H - BORDER_W;

    if (focused) {
        gfx::drawGradientV(tbX, tbY, tbW, tbH,
            COL_TB_ACT_TOP.r,   COL_TB_ACT_TOP.g,   COL_TB_ACT_TOP.b,
            COL_TB_ACT_BOT.r,   COL_TB_ACT_BOT.g,   COL_TB_ACT_BOT.b);
    } else {
        gfx::drawGradientV(tbX, tbY, tbW, tbH,
            COL_TB_INACT_TOP.r, COL_TB_INACT_TOP.g, COL_TB_INACT_TOP.b,
            COL_TB_INACT_BOT.r, COL_TB_INACT_BOT.g, COL_TB_INACT_BOT.b);
    }

    // Accent line at the bottom of the title bar
    Colour acc = focused ? COL_ACCENT_ACT : COL_ACCENT_INACT;
    gfx::drawRect(tbX, w.y + TITLEBAR_H - 1, tbW, 1, acc.r, acc.g, acc.b, true);

    // ── 4. Title text (centred vertically) ────────────────────────────────────
    // Use the title font (slightly larger). ~16px cap height assumed for centering.
    int textY  = w.y + BORDER_W + (tbH - 16) / 2;
    Colour tfc = focused ? COL_TITLE_ACT : COL_TITLE_INACT;
    gfx::drawTextTitle(w.x + TITLE_PAD_X, textY,
                       w.title, tfc.r, tfc.g, tfc.b);

    // ── 5. Minimize button (only when showMinimize == true) ───────────────────
    if (w.showMinimize) {
        Rect mb = minimizeButtonRect(w);
        Colour fill = minimizeHovered ? COL_MIN_HOT
                    : focused         ? COL_MIN_READY
                    :                   COL_MIN_OFF;
        Colour bar  = (minimizeHovered || focused) ? COL_MIN_BAR_LIT : COL_MIN_BAR_DIM;
        gfx::drawRect(mb.x, mb.y, mb.w, mb.h, fill.r, fill.g, fill.b, true);
        gfx::drawRect(mb.x, mb.y, mb.w, mb.h, bdr.r,  bdr.g,  bdr.b,  false);
        drawMinusBar(mb, bar);
    }

    // ── 6. Close button ───────────────────────────────────────────────────────
    {
        Rect cb = closeButtonRect(w);
        Colour fill = closeHovered ? COL_CLOSE_HOT
                    : focused      ? COL_CLOSE_READY
                    :                COL_CLOSE_OFF;
        Colour xc   = (closeHovered || focused) ? COL_CLOSE_X_LIT : COL_CLOSE_X_DIM;
        gfx::drawRect(cb.x, cb.y, cb.w, cb.h, fill.r, fill.g, fill.b, true);
        gfx::drawRect(cb.x, cb.y, cb.w, cb.h, bdr.r,  bdr.g,  bdr.b,  false);
        drawX(cb, xc);
    }

    // ── 7. Content background (skip when minimized) ───────────────────────────
    if (!w.minimized) {
        Rect cr = contentRect(w);
        gfx::drawRect(cr.x, cr.y, cr.w, cr.h,
                      COL_CONTENT.r, COL_CONTENT.g, COL_CONTENT.b, true);
    }

    // ── 8. Rounded corner clips ───────────────────────────────────────────────
    // Overdraw the four outer corners in the desktop background colour.
    // This fakes rounded corners without real geometry clipping.
    clipCorners(w.x, w.y, w.width, visH);
}

} // namespace wm
