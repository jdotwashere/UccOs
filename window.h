#pragma once

// ── window.h ─────────────────────────────────────────────────────────────────
//
// UCC OS window manager  —  chrome, hit-testing, layout constants.
// All drawing is done through gfx:: (graphics.h / graphics.cpp).

#include <string>

namespace wm {

// ── Chrome constants ──────────────────────────────────────────────────────────

constexpr int TITLEBAR_H    = 32;   // title bar height (includes top border)
constexpr int BORDER_W      = 2;    // window border thickness (px)
constexpr int TITLE_PAD_X   = 12;   // left padding for title text
constexpr int CORNER_CLIP   = 4;    // simulated rounded corner size (px)

// Drop shadow — layered transparent rects offset down-right
constexpr int SHADOW_OFFSET = 7;    // pixels offset (x and y)
constexpr int SHADOW_LAYERS = 3;    // number of shadow layers
constexpr int SHADOW_ALPHA  = 65;   // max alpha for the closest layer

// Close button
constexpr int CLOSE_W       = 20;   // hit-box width
constexpr int CLOSE_H       = 20;   // hit-box height
constexpr int CLOSE_MR      = 7;    // right margin from inner border edge

// Minimize button (sits left of close button, only when showMinimize == true)
constexpr int MIN_W         = 20;
constexpr int MIN_H         = 20;
constexpr int MIN_GAP       = 4;    // gap between minimize and close buttons

// ── Colour palette (dark-mode cyber theme) ────────────────────────────────────

struct Colour { unsigned char r, g, b; };

// Desktop fill — used by corner-clip to blend into background
constexpr Colour COL_DESKTOP           = {  15,  18,  34 };  // #0f1222

// Border
constexpr Colour COL_BORDER_ACTIVE     = {  40, 140, 255 };  // #288fff
constexpr Colour COL_BORDER_INACTIVE   = {  28,  44,  72 };  // #1c2c48

// Title bar gradient top/bottom (active)
constexpr Colour COL_TB_ACT_TOP        = {  32,  52,  98 };  // #203462
constexpr Colour COL_TB_ACT_BOT        = {  18,  30,  62 };  // #121e3e

// Title bar gradient top/bottom (inactive)
constexpr Colour COL_TB_INACT_TOP      = {  18,  24,  44 };  // #12182c
constexpr Colour COL_TB_INACT_BOT      = {  12,  16,  30 };  // #0c101e

// Title text
constexpr Colour COL_TITLE_ACT         = { 200, 220, 255 };  // #c8dcff
constexpr Colour COL_TITLE_INACT       = {  60,  80, 115 };  // #3c5073

// Content area
constexpr Colour COL_CONTENT           = {  10,  14,  26 };  // #0a0e1a

// Accent line below title bar
constexpr Colour COL_ACCENT_ACT        = {  40, 130, 255 };  // #2882ff
constexpr Colour COL_ACCENT_INACT      = {  24,  44,  74 };  // #182c4a

// Close button states
constexpr Colour COL_CLOSE_OFF         = {  55,  20,  20 };  // dim red
constexpr Colour COL_CLOSE_READY       = { 180,  38,  38 };  // warm red
constexpr Colour COL_CLOSE_HOT         = { 232,  17,  35 };  // bright Win11 red
constexpr Colour COL_CLOSE_X_DIM       = {  88,  36,  36 };
constexpr Colour COL_CLOSE_X_LIT      = { 255, 225, 225 };

// Minimize button states
constexpr Colour COL_MIN_OFF           = {  20,  36,  64 };
constexpr Colour COL_MIN_READY         = {  36,  82, 156 };
constexpr Colour COL_MIN_HOT           = {  48, 110, 210 };
constexpr Colour COL_MIN_BAR_DIM       = {  52,  86, 130 };
constexpr Colour COL_MIN_BAR_LIT       = { 170, 200, 255 };

// ── Window descriptor ─────────────────────────────────────────────────────────

struct Window {
    int         x      = 0;
    int         y      = 0;
    int         width  = 200;
    int         height = 150;
    std::string title;
    bool        minimized    = false;  // true = collapsed to title bar only
    bool        showMinimize = false;  // true = show a minimize button
};

// ── Rect helper ───────────────────────────────────────────────────────────────

struct Rect { int x, y, w, h; };

// ── Layout functions ──────────────────────────────────────────────────────────

// Content rect inside the window chrome.
// Returns zero height (h=0) when minimized.
Rect contentRect      (const Window& w);

// Draggable title-bar area (excludes button zone on the right).
Rect titleBarRect     (const Window& w);

// Hit-box for the close   button.
Rect closeButtonRect  (const Window& w);

// Hit-box for the minimize button (only valid when showMinimize == true).
Rect minimizeButtonRect(const Window& w);

// ── Hit tests ─────────────────────────────────────────────────────────────────

bool hitTestTitleBar      (const Window& w, int mx, int my);
bool hitTestCloseButton   (const Window& w, int mx, int my);
bool hitTestMinimizeButton(const Window& w, int mx, int my);  // false when !showMinimize

// ── Draw ──────────────────────────────────────────────────────────────────────

// Draw shadow + chrome (border, title bar, buttons) + content background.
//   focused         — this window has keyboard focus
//   closeHovered    — cursor is over the close button
//   minimizeHovered — cursor is over the minimize button
void drawWindow(const Window& w,
                bool focused         = false,
                bool closeHovered    = false,
                bool minimizeHovered = false);

} // namespace wm
