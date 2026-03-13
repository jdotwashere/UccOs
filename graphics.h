#pragma once

// ── graphics.h ───────────────────────────────────────────────────────────────
//
// SDL2 + SDL_ttf graphics subsystem for UCC OS.
//
// Two font slots:
//   body  font  (fontSize)     — terminal, content, UI labels
//   title font  (fontSize + 2) — window title bars (slightly larger/heavier)

#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include <string>

namespace gfx {

// ── Lifecycle ─────────────────────────────────────────────────────────────────

bool initGraphics(const char* title,
                  int         width,
                  int         height,
                  const char* fontPath,
                  int         fontSize = 13);

void shutdownGraphics();

// ── Per-frame ─────────────────────────────────────────────────────────────────

void beginFrame();
void clearScreen(Uint8 r, Uint8 g, Uint8 b);

// Body font — terminal text, labels, content.
void drawText(int x, int y, const std::string& text,
              Uint8 r = 255, Uint8 g = 255, Uint8 b = 255);

// Title font — window title bars. Slightly larger than body.
void drawTextTitle(int x, int y, const std::string& text,
                   Uint8 r = 255, Uint8 g = 255, Uint8 b = 255);

// Solid filled / outlined rectangle (alpha = 255).
void drawRect(int x, int y, int width, int height,
              Uint8 r = 255, Uint8 g = 255, Uint8 b = 255,
              bool filled = true);

// Filled rectangle with per-pixel alpha blend.
void drawRectAlpha(int x, int y, int width, int height,
                   Uint8 r, Uint8 g, Uint8 b, Uint8 a);

// Vertical gradient: top colour blends into bottom colour.
// Implemented as horizontal scanlines — cheap for small heights.
void drawGradientV(int x, int y, int width, int height,
                   Uint8 r1, Uint8 g1, Uint8 b1,   // top
                   Uint8 r2, Uint8 g2, Uint8 b2);  // bottom

void endFrame();

// ── Queries ───────────────────────────────────────────────────────────────────

SDL_Renderer* getRenderer();
SDL_Window*   getWindow();
TTF_Font*     getFont();       // body font
TTF_Font*     getTitleFont();  // title font (may be same as body if title load failed)
int           windowWidth();
int           windowHeight();

} // namespace gfx
