// graphics.cpp  --  UCC OS SDL2 + SDL_ttf graphics subsystem

#include "graphics.h"
#include <cstdio>
#include <algorithm>

namespace gfx {

namespace {
    SDL_Window*   s_window    = nullptr;
    SDL_Renderer* s_renderer  = nullptr;
    TTF_Font*     s_font      = nullptr;   // body text
    TTF_Font*     s_fontTitle = nullptr;   // title bars (fontSize + 2)
    int           s_width     = 0;
    int           s_height    = 0;
}

// Try font path, then common Windows fallbacks.
static TTF_Font* tryOpenFont(const char* primary, int size) {
    const char* paths[] = {
        primary,
        "C:/Windows/Fonts/consola.ttf",
        "C:/Windows/Fonts/cour.ttf",
        "C:/Windows/Fonts/arial.ttf",
        nullptr
    };
    for (int i = 0; paths[i]; ++i) {
        if (TTF_Font* f = TTF_OpenFont(paths[i], size)) return f;
    }
    return nullptr;
}

// ── Lifecycle ─────────────────────────────────────────────────────────────────

bool initGraphics(const char* title, int width, int height,
                  const char* fontPath, int fontSize)
{
    s_width  = width;
    s_height = height;

    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        SDL_Log("[gfx] SDL_Init: %s", SDL_GetError());
        return false;
    }
    if (TTF_Init() != 0) {
        SDL_Log("[gfx] TTF_Init: %s", TTF_GetError());
        SDL_Quit(); return false;
    }

    s_window = SDL_CreateWindow(title,
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        width, height,
        SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE);
    if (!s_window) {
        SDL_Log("[gfx] CreateWindow: %s", SDL_GetError());
        TTF_Quit(); SDL_Quit(); return false;
    }

    s_renderer = SDL_CreateRenderer(s_window, -1,
        SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!s_renderer) {
        SDL_Log("[gfx] CreateRenderer: %s", SDL_GetError());
        SDL_DestroyWindow(s_window);
        TTF_Quit(); SDL_Quit(); return false;
    }

    // Enable alpha blending so drawRectAlpha and drawGradientV work correctly.
    SDL_SetRenderDrawBlendMode(s_renderer, SDL_BLENDMODE_BLEND);

    s_font      = tryOpenFont(fontPath, fontSize);
    s_fontTitle = tryOpenFont(fontPath, fontSize + 2);
    if (!s_fontTitle) s_fontTitle = s_font;   // graceful fall-back

    if (!s_font)
        SDL_Log("[gfx] WARNING: no body font — text will not render");

    SDL_Log("[gfx] OK  %dx%d  body=%dpt  title=%dpt",
            width, height, fontSize, fontSize + 2);
    return true;
}

void shutdownGraphics() {
    if (s_fontTitle && s_fontTitle != s_font)
        TTF_CloseFont(s_fontTitle);
    if (s_font)     TTF_CloseFont(s_font);
    if (s_renderer) SDL_DestroyRenderer(s_renderer);
    if (s_window)   SDL_DestroyWindow(s_window);
    s_font = s_fontTitle = nullptr;
    s_renderer = nullptr; s_window = nullptr;
    TTF_Quit(); SDL_Quit();
}

// ── Per-frame ─────────────────────────────────────────────────────────────────

void beginFrame() {
    SDL_GetWindowSize(s_window, &s_width, &s_height);
}

void clearScreen(Uint8 r, Uint8 g, Uint8 b) {
    SDL_SetRenderDrawColor(s_renderer, r, g, b, 255);
    SDL_RenderClear(s_renderer);
}

static void doDrawText(TTF_Font* f, int x, int y,
                       const std::string& text, Uint8 r, Uint8 g, Uint8 b)
{
    if (!f || text.empty()) return;
    SDL_Color col = { r, g, b, 255 };
    SDL_Surface* surf = TTF_RenderUTF8_Blended(f, text.c_str(), col);
    if (!surf) return;
    SDL_Texture* tex = SDL_CreateTextureFromSurface(s_renderer, surf);
    SDL_FreeSurface(surf);
    if (!tex) return;
    int tw = 0, th = 0;
    SDL_QueryTexture(tex, nullptr, nullptr, &tw, &th);
    SDL_Rect dst = { x, y, tw, th };
    SDL_RenderCopy(s_renderer, tex, nullptr, &dst);
    SDL_DestroyTexture(tex);
}

void drawText(int x, int y, const std::string& text,
              Uint8 r, Uint8 g, Uint8 b)
{
    doDrawText(s_font, x, y, text, r, g, b);
}

void drawTextTitle(int x, int y, const std::string& text,
                   Uint8 r, Uint8 g, Uint8 b)
{
    doDrawText(s_fontTitle ? s_fontTitle : s_font, x, y, text, r, g, b);
}

void drawRect(int x, int y, int width, int height,
              Uint8 r, Uint8 g, Uint8 b, bool filled)
{
    SDL_SetRenderDrawColor(s_renderer, r, g, b, 255);
    SDL_Rect rect = { x, y, width, height };
    if (filled) SDL_RenderFillRect(s_renderer, &rect);
    else        SDL_RenderDrawRect(s_renderer, &rect);
}

void drawRectAlpha(int x, int y, int width, int height,
                   Uint8 r, Uint8 g, Uint8 b, Uint8 a)
{
    SDL_SetRenderDrawColor(s_renderer, r, g, b, a);
    SDL_Rect rect = { x, y, width, height };
    SDL_RenderFillRect(s_renderer, &rect);
}

void drawGradientV(int x, int y, int width, int height,
                   Uint8 r1, Uint8 g1, Uint8 b1,
                   Uint8 r2, Uint8 g2, Uint8 b2)
{
    if (height <= 0 || width <= 0) return;
    for (int row = 0; row < height; ++row) {
        float t = (height > 1) ? (float)row / (float)(height - 1) : 0.f;
        Uint8 cr = (Uint8)std::clamp((int)(r1 + (r2-r1)*t + 0.5f), 0, 255);
        Uint8 cg = (Uint8)std::clamp((int)(g1 + (g2-g1)*t + 0.5f), 0, 255);
        Uint8 cb = (Uint8)std::clamp((int)(b1 + (b2-b1)*t + 0.5f), 0, 255);
        SDL_SetRenderDrawColor(s_renderer, cr, cg, cb, 255);
        SDL_RenderDrawLine(s_renderer, x, y+row, x+width-1, y+row);
    }
}

void endFrame() { SDL_RenderPresent(s_renderer); }

// ── Queries ───────────────────────────────────────────────────────────────────

SDL_Renderer* getRenderer()  { return s_renderer;  }
SDL_Window*   getWindow()    { return s_window;     }
TTF_Font*     getFont()      { return s_font;       }
TTF_Font*     getTitleFont() { return s_fontTitle;  }
int           windowWidth()  { return s_width;      }
int           windowHeight() { return s_height;     }

} // namespace gfx
