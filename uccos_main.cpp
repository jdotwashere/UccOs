// uccos_main.cpp  —  UCC OS v0.6
//
// Threading model
//   main/SDL thread : event loop + rendering  (owns all gfx:: calls)
//   per-TermInst    : one Shell thread per open terminal window
//
// Key changes vs v0.5
//   - Global shell/queue/buffer replaced by per-terminal TermInst
//   - VM PRINT routes through GfxCallbacks::print → terminal buffer
//   - VM INPUT routes through GfxCallbacks::input → per-terminal InputQueue
//   - Multiple simultaneous terminal windows fully supported
//   - "write" command works in GUI mode (routes stdin through InputQueue)
//   - Closing a terminal window closes its queues → VM loop exits cleanly
//   - GFX (window/drawText/etc.) still routes to global ProgramWindowManager

#define SDL_MAIN_HANDLED
#include <SDL2/SDL.h>

#include "graphics.h"
#include "window.h"
#include "shell.h"
#include "vfs.h"
#include "vm.h"

#include <thread>
#include <atomic>
#include <mutex>
#include <memory>
#include <vector>
#include <string>
#include <cstdio>
#include <ctime>
#include <algorithm>

// ============================================================================
// DrawCmd / ProgWin  (GFX windows opened by .uc scripts)
// ============================================================================

struct DrawCmd {
    enum class Type { TEXT, RECT, CLEAR } type = Type::TEXT;
    int x=0, y=0, w=0, h=0;
    std::string text;
    uint8_t r=255, g=255, b=255;
};

struct ProgWin {
    uint32_t             id  = 0;
    wm::Window           win;
    std::vector<DrawCmd> cmds;
};

// ============================================================================
// ProgramWindowManager — thread-safe GFX window list
// ============================================================================

class ProgramWindowManager {
public:
    uint32_t createWindow(const std::string& title, int x, int y, int w, int h) {
        std::lock_guard<std::mutex> lk(mtx_);
        ProgWin pw;
        pw.id = nextId_++; pw.win.x=x; pw.win.y=y;
        pw.win.width=w; pw.win.height=h; pw.win.title=title;
        pw.win.showMinimize=true;
        wins_.push_back(std::move(pw));
        current_=(int)wins_.size()-1;
        return wins_[current_].id;
    }
    void drawText(int x,int y,const std::string& t){
        std::lock_guard<std::mutex> lk(mtx_);
        if(current_<0)return;
        DrawCmd c; c.type=DrawCmd::Type::TEXT; c.x=x;c.y=y;c.text=t;c.r=200;c.g=220;c.b=255;
        wins_[current_].cmds.push_back(c);
    }
    void drawRect(int x,int y,int w,int h){
        std::lock_guard<std::mutex> lk(mtx_);
        if(current_<0)return;
        DrawCmd c; c.type=DrawCmd::Type::RECT; c.x=x;c.y=y;c.w=w;c.h=h;c.r=0;c.g=180;c.b=255;
        wins_[current_].cmds.push_back(c);
    }
    void clearWindow(int r,int g,int b){
        std::lock_guard<std::mutex> lk(mtx_);
        if(current_<0)return;
        DrawCmd c; c.type=DrawCmd::Type::CLEAR;c.r=(uint8_t)r;c.g=(uint8_t)g;c.b=(uint8_t)b;
        wins_[current_].cmds.push_back(c);
    }
    std::vector<ProgWin> snapshot() const {
        std::lock_guard<std::mutex> lk(mtx_); return wins_;
    }
    int count() const { std::lock_guard<std::mutex> lk(mtx_); return (int)wins_.size(); }
    void moveWindowById(uint32_t id,int nx,int ny){
        std::lock_guard<std::mutex> lk(mtx_);
        for(auto&pw:wins_) if(pw.id==id){pw.win.x=nx;pw.win.y=ny;return;}
    }
    bool getWinById(uint32_t id,wm::Window&out)const{
        std::lock_guard<std::mutex> lk(mtx_);
        for(const auto&pw:wins_) if(pw.id==id){out=pw.win;return true;}
        return false;
    }
    void bringToFrontById(uint32_t id){
        std::lock_guard<std::mutex> lk(mtx_);
        for(int i=0;i<(int)wins_.size();++i) if(wins_[i].id==id){
            ProgWin pw=std::move(wins_[i]);
            wins_.erase(wins_.begin()+i);
            wins_.push_back(std::move(pw));
            current_=(int)wins_.size()-1; return;
        }
    }
    void setMinimized(uint32_t id,bool m){
        std::lock_guard<std::mutex> lk(mtx_);
        for(auto&pw:wins_) if(pw.id==id){pw.win.minimized=m;return;}
    }
    void closeWindow(uint32_t id){
        std::lock_guard<std::mutex> lk(mtx_);
        for(int i=0;i<(int)wins_.size();++i) if(wins_[i].id==id){
            wins_.erase(wins_.begin()+i);
            if(wins_.empty())current_=-1;
            else if(current_>=i)current_=std::max(0,current_-1);
            return;
        }
    }
private:
    mutable std::mutex   mtx_;
    std::vector<ProgWin> wins_;
    int                  current_=-1;
    uint32_t             nextId_=1;
};

// ============================================================================
// TermInst — one terminal window  (non-copyable, heap-allocated via shared_ptr)
// ============================================================================

struct TermInst {
    // --- SDL-thread-owned fields (no lock needed) ---
    uint32_t    id       = 0;
    wm::Window  win;
    std::string inputLine;          // live typed text (SDL thread only)
    int         scrollOffset = 0;   // lines scrolled up from bottom

    // --- Shared between SDL thread and shell thread ---
    TerminalBuffer    buf;
    CommandQueue      cmdQ;
    InputQueue        inputQ;
    std::atomic<bool> waitingInput{false};  // VM is blocked in input()
    std::atomic<bool> finished{false};      // shell thread has exited

    // --- Shell thread bookkeeping ---
    std::thread thread;

    // Non-copyable because of thread + atomics
    TermInst() = default;
    TermInst(const TermInst&) = delete;
    TermInst& operator=(const TermInst&) = delete;
};

// ============================================================================
// TerminalManager — thread-safe list of TermInst (via shared_ptr)
// ============================================================================

class TerminalManager {
public:
    using InstPtr = std::shared_ptr<TermInst>;

    // Called from SDL thread only.
    InstPtr create(uint32_t id, const std::string& title,
                   int x, int y, int w, int h)
    {
        auto inst = std::make_shared<TermInst>();
        inst->id          = id;
        inst->win.x       = x; inst->win.y      = y;
        inst->win.width   = w; inst->win.height  = h;
        inst->win.title   = title;
        inst->win.showMinimize = true;

        std::lock_guard<std::mutex> lk(mtx_);
        list_.push_back(inst);
        return inst;
    }

    // Returns a copy of the shared_ptr list — fast, only copies pointers.
    std::vector<InstPtr> snapshot() const {
        std::lock_guard<std::mutex> lk(mtx_);
        return list_;
    }

    InstPtr getById(uint32_t id) const {
        std::lock_guard<std::mutex> lk(mtx_);
        for (auto& p : list_) if (p->id == id) return p;
        return nullptr;
    }

    // Remove by id (SDL thread).  Caller must have already closed queues and
    // joined the thread before removing.
    void removeById(uint32_t id) {
        std::lock_guard<std::mutex> lk(mtx_);
        list_.erase(std::remove_if(list_.begin(), list_.end(),
            [id](const InstPtr& p){ return p->id == id; }), list_.end());
    }

    void bringToFrontById(uint32_t id) {
        std::lock_guard<std::mutex> lk(mtx_);
        for (int i=0; i<(int)list_.size(); ++i) if (list_[i]->id==id) {
            auto p = list_[i];
            list_.erase(list_.begin()+i);
            list_.push_back(p);
            return;
        }
    }

    int count() const {
        std::lock_guard<std::mutex> lk(mtx_);
        return (int)list_.size();
    }

private:
    mutable std::mutex   mtx_;
    std::vector<InstPtr> list_;
};

// ============================================================================
// Shared globals
// ============================================================================

static std::atomic<bool>    g_quit{false};
static ProgramWindowManager g_progWinMgr;
static TerminalManager      g_termMgr;
static uint32_t             g_nextId = 1;   // monotonic for both terms + prog wins

// ============================================================================
// VFS seed
// ============================================================================

static void seedVFS(VFS& vfs) {
    vfs.mkfile("/apps/hello.uc", R"uc(
window("Hello App", 200, 120, 400, 260)
clear(18, 18, 40)
drawRect(8, 8, 384, 244)
drawText(20, 20, "Hello from UCC OS!")
drawText(20, 50, "A programmable GUI OS")
drawText(20, 80, "Powered by UCC VM v1.0")
drawText(20, 130, "Try: run apps/counter.uc")
print "Hello App window opened!"
)uc");

    vfs.mkfile("/apps/counter.uc", R"uc(
window("Counter", 260, 180, 280, 200)
clear(20, 30, 50)
a = 1
b = 2
c = a + b
d = c * 2
drawText(20, 20, "Counter Demo")
drawRect(10, 40, 260, 1)
drawText(20, 55, "a = " + a)
drawText(20, 75, "b = " + b)
drawText(20, 95, "a + b = " + c)
drawText(20, 115, "(a+b)*2 = " + d)
print "Counter window opened!"
)uc");

    vfs.mkfile("/apps/fizzbuzz.uc", R"uc(
window("FizzBuzz", 320, 160, 260, 300)
clear(15, 25, 45)
drawText(20, 15, "FizzBuzz 1-15")
drawRect(10, 35, 240, 1)
i = 1
y = 50
while i <= 15 {
    r3 = i - (i / 3) * 3
    r5 = i - (i / 5) * 5
    if r3 == 0 {
        if r5 == 0 { drawText(20, y, "FizzBuzz") }
        else { drawText(20, y, "Fizz") }
    } else {
        if r5 == 0 { drawText(20, y, "Buzz") }
        else { drawText(20, y, "" + i) }
    }
    y = y + 16
    i = i + 1
}
print "FizzBuzz done"
)uc");

    vfs.mkfile("/apps/ask.uc", R"uc(
your_name = input("What is your name? ")
print "Nice to meet you, " + your_name + "!"
age = input("How old are you? ")
print "You are " + age + " years old."
)uc");

    vfs.mkfile("/apps/math.uc", R"uc(
a = 10
b = 25
sum     = a + b
product = a * b
diff    = b - a
quarter = 100 / 4
print "Sum:      " + sum
print "Product:  " + product
print "Diff:     " + diff
print "Quarter:  " + quarter
)uc");

    vfs.mkfile("/apps/loop.uc", R"uc(
i = 1
while i <= 5 {
    print "count: " + i
    i = i + 1
}
print "done"
)uc");

    vfs.mkfile("/docs/readme.txt", R"uc(
UCC OS v0.6  --  Quick Reference
=================================
Variables : x = 5  |  name = "Alice"
Print     : print x + 1
Input     : name = input("Enter: ")
If/else   : if x > 5 { ... } else { ... }
While     : while i < 10 { i = i + 1 }
GFX API   : window(t,x,y,w,h)  drawText(x,y,t)
            drawRect(x,y,w,h)  clear(r,g,b)
)uc");

    vfs.mkfile("/system/version.txt", R"uc(
UCC OS  v0.6
UCC VM  v1.2
Shell   UCCShell/4  (multi-terminal)
Display SDL2+ttf
)uc");

    vfs.mkdir("/home/user");
    vfs.mkfile("/home/user/scratch.uc", R"uc(
title = "My Window"
window(title, 200, 180, 320, 180)
clear(20, 15, 35)
drawText(20, 20, title)
drawText(20, 50, "Edit: write /home/user/scratch.uc")
print title
)uc");
}

// ============================================================================
// Spawn a new terminal window
// Builds GfxCallbacks that route print/input to the TermInst's own queues,
// and GFX calls to g_progWinMgr.
// ============================================================================

// Forward-declared; VFS is shared (read-only after seed, writes guarded by
// the fact that write command is synchronous in one Shell at a time).
static VFS* g_vfs = nullptr;

static TerminalManager::InstPtr spawnTerminal(
    const std::string& title, int x, int y, int w, int h)
{
    uint32_t id = g_nextId++;
    auto inst = g_termMgr.create(id, title, x, y, w, h);

    // Build GfxCallbacks wired to this terminal instance.
    // Captured by shared_ptr copy so the lambda outlives the stack.
    auto cbs = std::make_shared<GfxCallbacks>();

    cbs->createWindow = [](std::string t, int x, int y, int w, int h) {
        g_progWinMgr.createWindow(t, x, y, w, h);
    };
    cbs->drawText = [](int x, int y, std::string txt) {
        g_progWinMgr.drawText(x, y, txt);
    };
    cbs->drawRect = [](int x, int y, int w, int h) {
        g_progWinMgr.drawRect(x, y, w, h);
    };
    cbs->clear = [](int r, int g, int b) {
        g_progWinMgr.clearWindow(r, g, b);
    };

    // print: push line to this terminal's buffer (called from shell thread)
    cbs->print = [inst](const std::string& s) {
        inst->buf.push(s);
    };

    // input: show prompt, block until SDL thread delivers a line
    cbs->input = [inst](const std::string& prompt) -> std::string {
        if (!prompt.empty()) inst->buf.push(prompt);
        inst->waitingInput = true;
        std::string line;
        try { line = inst->inputQ.waitPop(); }
        catch (...) { inst->waitingInput = false; throw; }
        inst->waitingInput = false;
        return line;
    };

    // Launch the shell thread.
    // Thread captures inst (shared_ptr) and cbs (shared_ptr) by value,
    // keeping both alive until the thread exits.
    inst->thread = std::thread([inst, cbs]() {
        Shell shell(*g_vfs, &inst->buf, cbs.get());

        // Wire cmdWrite to use this terminal's InputQueue instead of std::cin.
        shell.setReadLineFn([inst]() -> std::string {
            return inst->inputQ.waitPop();   // throws "terminal_closed" on close
        });

        inst->buf.push("UCC OS v0.6  --  type 'help' for commands");
        inst->buf.push("");
        shell.run(inst->cmdQ);
        inst->finished = true;
    });

    return inst;
}

// Close a terminal: drain queues so the shell thread can exit, then join.
static void closeTerminal(uint32_t id) {
    auto inst = g_termMgr.getById(id);
    if (!inst) return;

    // Unblock any blocking call inside the shell thread.
    inst->inputQ.close();
    inst->cmdQ.close();

    // Wait for the shell thread to see the closure and exit.
    if (inst->thread.joinable())
        inst->thread.join();

    g_termMgr.removeById(id);
}

// ============================================================================
// Drag state
// ============================================================================

enum class DragKind { NONE, SYSWIN, PROGWIN, TERMINAL };

struct DragState {
    DragKind kind   = DragKind::NONE;
    int      sysIdx = -1;     // for SYSWIN
    uint32_t winId  = 0;      // for PROGWIN and TERMINAL
    int      offX   = 0;
    int      offY   = 0;
};

// ============================================================================
// Focus
// ============================================================================

struct FocusState {
    DragKind kind    = DragKind::NONE;
    int      sysIdx  = -1;
    uint32_t termId  = 0;    // focused terminal id (0 = none)
    uint32_t progId  = 0;    // focused GFX prog-window id (0 = none)
};

// ============================================================================
// Desktop shell layout constants
// ============================================================================

constexpr int TASKBAR_H      = 48;
constexpr int START_BTN_W    = 52;
constexpr int TRAY_W         = 110;
constexpr int TASK_BTN_MAX_W = 160;
constexpr int TASK_BTN_MIN_W =  60;
constexpr int TASK_BTN_GAP   =   3;
constexpr int TASK_BTN_VPAD  =   5;

constexpr int ICON_CELL_W  = 80;
constexpr int ICON_CELL_H  = 90;
constexpr int ICON_TILE_SZ = 48;
constexpr int ICON_GRID_X  = 14;
constexpr int ICON_GRID_Y  = 16;

constexpr int SMENU_W        = 280;
constexpr int SMENU_HEADER_H = 46;
constexpr int SMENU_ITEM_H   = 36;
constexpr int SMENU_MAX_H    = 400;

// ============================================================================
// Task-button list
// ============================================================================

struct TaskBtn {
    wm::Rect    rect;
    std::string label;
    // What kind of thing this button represents:
    DragKind    kind;       // SYSWIN | TERMINAL | PROGWIN
    int         sysIdx;
    uint32_t    winId;      // termId or progId
    bool        active;
    bool        minimized;
};

// ============================================================================
// Desktop icons & Start menu
// ============================================================================

struct DesktopIcon {
    std::string path;        // VFS path to run, or ""
    std::string label;
    std::string glyph;
    uint8_t     tR, tG, tB;
    bool        isTerminal;  // true → spawn a new terminal
    wm::Rect    cellRect;
    wm::Rect    tileRect;
};

struct StartItem {
    std::string label;
    std::string path;
    bool        isTerminal;  // true → spawn terminal
    bool        isSysWin;
    int         sysWinIdx;
};

// ============================================================================
// Utilities
// ============================================================================

static constexpr int CHAR_W = 8;

static bool ptIn(const wm::Rect& r, int mx, int my) {
    return mx>=r.x && mx<r.x+r.w && my>=r.y && my<r.y+r.h;
}

static std::string truncate(const std::string& s, int maxC) {
    if (maxC<=0) return "";
    if ((int)s.size()<=maxC) return s;
    return s.substr(0, maxC-1)+"~";
}

// ============================================================================
// Terminal window rendering
// ============================================================================

static void renderTerminalContent(
    const wm::Window&                win,
    const std::vector<std::string>&  lines,
    const std::string&               inputLine,
    bool                             focused,
    bool                             waitingInput,
    int                              scrollOffset,
    int lineH=17, int pad=8)
{
    wm::Rect cr = wm::contentRect(win);
    if (cr.h <= 0) return;

    const int inputH  = lineH + 6;
    const int scrollH = cr.h - inputH - pad;
    int maxVis = std::max(0, scrollH / lineH);

    // Apply scroll: scrollOffset=0 shows the bottom (newest) lines.
    int totalLines = (int)lines.size();
    int endIdx   = totalLines - scrollOffset;
    int startIdx = std::max(0, endIdx - maxVis);
    if (startIdx < 0) startIdx = 0;
    if (endIdx   > totalLines) endIdx = totalLines;

    int drawY = cr.y + pad;
    for (int i = startIdx; i < endIdx; ++i) {
        if (drawY + lineH > cr.y + cr.h - inputH) break;
        const std::string& ln = lines[i];
        uint8_t r=200, g=200, b=208;
        // Colour-code well-known prefixes
        if      (ln.size()>=6  && ln.substr(0,6)=="uccos:") { r=80;  g=220; b=80;  }
        else if (ln.size()>=7  && ln.substr(0,7)=="error: ") { r=255; g=80;  b=80;  }
        else if (ln.size()>=5  && ln.substr(0,5)=="run: ")   { r=80;  g=180; b=255; }
        else if (ln.size()>=8  && ln.substr(0,8)=="done.")   { r=80;  g=200; b=120; }
        else if (ln.size()>=9  && ln.substr(0,9)=="Editing: "){ r=255; g=200; b=80;  }
        else if (!ln.empty()   && ln[0]=='-')                 { r=90;  g=90;  b=110; }
        gfx::drawText(cr.x+pad, drawY, ln, r, g, b);
        drawY += lineH;
    }

    // Scroll indicator (right edge) when not at bottom
    if (scrollOffset > 0) {
        int indicY = cr.y + pad;
        int indicH = std::min(30, scrollH);
        gfx::drawRect(cr.x+cr.w-3, indicY, 3, indicH, 60, 120, 220, true);
    }

    // Separator above input line
    int sepY   = cr.y + cr.h - inputH - 1;
    int inputY = cr.y + cr.h - inputH + 3;
    gfx::drawRect(cr.x, sepY, cr.w, 1, 0, 55, 80, true);

    // Prompt glyph + input line
    const char* promptGlyph = waitingInput ? "? " : "$ ";
    uint8_t pr = waitingInput ? 255 : 80;
    uint8_t pg = waitingInput ? 200 : 220;
    uint8_t pb = waitingInput ? 60  : 80;
    gfx::drawText(cr.x+pad, inputY, promptGlyph, pr, pg, pb);
    int ppx = 2 * CHAR_W;  // prompt is always 2 chars
    if (!inputLine.empty())
        gfx::drawText(cr.x+pad+ppx, inputY, inputLine, 240, 240, 240);

    // Blinking cursor on focused active terminal
    if (focused && (SDL_GetTicks()%1000)<500) {
        int cx = cr.x+pad+ppx+(int)inputLine.size()*CHAR_W;
        gfx::drawRect(cx, inputY, 2, lineH-2, 80, 180, 255, true);
    }
}

// ============================================================================
// GFX program-window rendering
// ============================================================================

static void renderProgWindow(const ProgWin& pw, bool focused,
                             bool closeHov, bool minHov)
{
    wm::drawWindow(pw.win, focused, closeHov, minHov);
    if (pw.win.minimized) return;
    wm::Rect cr = wm::contentRect(pw.win);
    for (const DrawCmd& cmd : pw.cmds) {
        switch (cmd.type) {
        case DrawCmd::Type::CLEAR:
            gfx::drawRect(cr.x, cr.y, cr.w, cr.h, cmd.r, cmd.g, cmd.b, true); break;
        case DrawCmd::Type::TEXT:
            gfx::drawText(cr.x+cmd.x, cr.y+cmd.y, cmd.text, cmd.r, cmd.g, cmd.b); break;
        case DrawCmd::Type::RECT:
            gfx::drawRect(cr.x+cmd.x, cr.y+cmd.y, cmd.w, cmd.h, cmd.r, cmd.g, cmd.b, false); break;
        }
    }
}

// ============================================================================
// Desktop icon rendering
// ============================================================================

static void drawWindowsLogo(int cx, int cy, int sz) {
    int half=sz/2-1, gap=2;
    gfx::drawRect(cx-half-gap/2-half, cy-half-gap/2-half, half,half, 240, 80, 80,true);
    gfx::drawRect(cx+gap/2,           cy-half-gap/2-half, half,half, 110,200, 80,true);
    gfx::drawRect(cx-half-gap/2-half, cy+gap/2,           half,half,  80,130,240,true);
    gfx::drawRect(cx+gap/2,           cy+gap/2,           half,half, 240,200, 60,true);
}

static void layoutDesktopIcons(std::vector<DesktopIcon>& icons, int /*sw*/) {
    for (int i=0; i<(int)icons.size(); ++i) {
        int cx=ICON_GRID_X, cy=ICON_GRID_Y+i*ICON_CELL_H;
        icons[i].cellRect = {cx, cy, ICON_CELL_W, ICON_CELL_H};
        icons[i].tileRect = {cx+(ICON_CELL_W-ICON_TILE_SZ)/2, cy+4, ICON_TILE_SZ, ICON_TILE_SZ};
    }
}

static void drawDesktopIcon(const DesktopIcon& ic, bool hov) {
    if (hov) gfx::drawRectAlpha(ic.cellRect.x,ic.cellRect.y,
                                ic.cellRect.w,ic.cellRect.h, 255,255,255,28);
    const wm::Rect& t=ic.tileRect;
    gfx::drawRect(t.x,t.y,t.w,t.h, ic.tR,ic.tG,ic.tB, true);
    gfx::drawRect(t.x,t.y,t.w,t.h,
                  std::min(255,(int)ic.tR+40),
                  std::min(255,(int)ic.tG+40),
                  std::min(255,(int)ic.tB+40), false);
    int gx=t.x+(t.w-(int)ic.glyph.size()*CHAR_W)/2;
    int gy=t.y+(t.h-15)/2;
    gfx::drawTextTitle(gx,gy,ic.glyph, 220,235,255);
    std::string lbl=truncate(ic.label,(ic.cellRect.w/CHAR_W)+1);
    int lx=ic.cellRect.x+(ic.cellRect.w-(int)lbl.size()*CHAR_W)/2;
    int ly=t.y+t.h+5;
    uint8_t lr=hov?255:210, lg=hov?255:215, lb=hov?255:220;
    gfx::drawText(lx,ly,lbl,lr,lg,lb);
}

// ============================================================================
// Taskbar
// ============================================================================

static wm::Rect startBtnRect(int sh){return {0,sh-TASKBAR_H,START_BTN_W,TASKBAR_H};}

static std::vector<TaskBtn> computeTaskBtns(
    const std::vector<wm::Window>&            sysWins,
    const std::vector<TerminalManager::InstPtr>& terms,
    const std::vector<ProgWin>&               progs,
    const FocusState&                         focus,
    int screenW, int screenH)
{
    std::vector<TaskBtn> btns;

    for (int i=0;i<(int)sysWins.size();++i) {
        TaskBtn b{}; b.kind=DragKind::SYSWIN; b.sysIdx=i;
        b.label=sysWins[i].title;
        b.active=(focus.kind==DragKind::SYSWIN && focus.sysIdx==i);
        b.minimized=sysWins[i].minimized;
        btns.push_back(b);
    }
    for (auto& inst : terms) {
        TaskBtn b{}; b.kind=DragKind::TERMINAL; b.winId=inst->id;
        b.label=inst->win.title;
        b.active=(focus.kind==DragKind::TERMINAL && focus.termId==inst->id);
        b.minimized=inst->win.minimized;
        btns.push_back(b);
    }
    for (auto& pw : progs) {
        TaskBtn b{}; b.kind=DragKind::PROGWIN; b.winId=pw.id;
        b.label=pw.win.title;
        b.active=(focus.kind==DragKind::PROGWIN && focus.progId==pw.id);
        b.minimized=pw.win.minimized;
        btns.push_back(b);
    }

    int runX=START_BTN_W+6, runEnd=screenW-TRAY_W, runW=runEnd-runX;
    int n=(int)btns.size(), tbY=screenH-TASKBAR_H;
    if (n>0 && runW>0) {
        int btnW=std::min(TASK_BTN_MAX_W,std::max(TASK_BTN_MIN_W,(runW-(n-1)*TASK_BTN_GAP)/n));
        for (int i=0;i<n;++i)
            btns[i].rect={runX+i*(btnW+TASK_BTN_GAP), tbY+TASK_BTN_VPAD,
                          btnW, TASKBAR_H-TASK_BTN_VPAD*2};
    }
    return btns;
}

static void drawTaskbar(int sw, int sh,
                        const std::vector<TaskBtn>& btns,
                        bool startOpen, int hmx, int hmy,
                        bool anyWaiting)
{
    int tbY=sh-TASKBAR_H;
    gfx::drawRect(0,tbY,sw,TASKBAR_H, 18,20,36,true);
    gfx::drawRect(0,tbY,sw,1, 45,100,200,true);

    // Start button
    wm::Rect sb=startBtnRect(sh);
    bool sHov=ptIn(sb,hmx,hmy);
    uint8_t sBgR=startOpen?50:(sHov?40:18);
    uint8_t sBgG=startOpen?90:(sHov?70:20);
    uint8_t sBgB=startOpen?160:(sHov?130:36);
    gfx::drawRect(sb.x,sb.y,sb.w,sb.h, sBgR,sBgG,sBgB,true);
    if(startOpen) gfx::drawRect(sb.x+4,sb.y,sb.w-8,2, 80,160,255,true);
    drawWindowsLogo(sb.x+sb.w/2, sb.y+sb.h/2, 20);

    // Task buttons
    for (const auto& tb:btns) {
        const wm::Rect& r=tb.rect;
        bool hov=ptIn(r,hmx,hmy);
        uint8_t bgR,bgG,bgB;
        if(tb.active){bgR=30;bgG=65;bgB=130;}
        else if(hov){bgR=30;bgG=40;bgB=75;}
        else{bgR=22;bgG=25;bgB=46;}
        gfx::drawRect(r.x,r.y,r.w,r.h, bgR,bgG,bgB,true);
        if(tb.active)     gfx::drawRect(r.x+3,r.y+r.h-3,r.w-6,3, 70,160,255,true);
        else if(!tb.minimized) gfx::drawRect(r.x+3,r.y+r.h-2,r.w-6,1, 50,75,130,true);
        gfx::drawRect(r.x,r.y,r.w,r.h, tb.active?50:35,tb.active?115:55,tb.active?220:100,false);
        std::string lbl=truncate(tb.label,(r.w-10)/CHAR_W);
        int lx=r.x+(r.w-(int)lbl.size()*CHAR_W)/2, ly=r.y+(r.h-13)/2;
        uint8_t lr=tb.minimized?110:(tb.active?210:175);
        uint8_t lg=tb.minimized?125:(tb.active?225:190);
        uint8_t lb=tb.minimized?160:(tb.active?255:220);
        gfx::drawText(lx,ly,lbl,lr,lg,lb);
    }

    // Tray separator
    gfx::drawRect(sw-TRAY_W,tbY+8,1,TASKBAR_H-16, 40,55,100,true);

    // Input-waiting amber indicator
    if (anyWaiting) gfx::drawRect(sw-TRAY_W,tbY,TRAY_W,2, 255,200,50,true);

    // Real clock
    time_t now=time(nullptr); struct tm* lt=localtime(&now);
    char buf[9]; snprintf(buf,sizeof(buf),"%02d:%02d:%02d",lt->tm_hour,lt->tm_min,lt->tm_sec);
    gfx::drawText(sw-TRAY_W+(TRAY_W-8*CHAR_W)/2, tbY+(TASKBAR_H-13)/2, buf, 160,180,220);
}

// ============================================================================
// Start menu
// ============================================================================

static wm::Rect startMenuRect(int itemCount, int sh) {
    int h=SMENU_HEADER_H+itemCount*SMENU_ITEM_H+8;
    h=std::min(h,SMENU_MAX_H);
    return {0, sh-TASKBAR_H-h, SMENU_W, h};
}

static wm::Rect startItemRect(const wm::Rect& menu, int i) {
    return {menu.x+4, menu.y+SMENU_HEADER_H+i*SMENU_ITEM_H, menu.w-8, SMENU_ITEM_H};
}

static void drawStartMenu(const std::vector<StartItem>& items,
                          int sh, int hmx, int hmy)
{
    wm::Rect menu=startMenuRect((int)items.size(),sh);
    gfx::drawRect(menu.x,menu.y,menu.w,menu.h, 22,26,46,true);
    gfx::drawRect(menu.x,menu.y,menu.w,1, 50,110,220,true);
    gfx::drawRect(menu.x+menu.w-1,menu.y,1,menu.h, 40,80,180,true);
    gfx::drawRect(menu.x,menu.y,menu.w,SMENU_HEADER_H, 28,34,60,true);
    gfx::drawRect(menu.x,menu.y+SMENU_HEADER_H-1,menu.w,1, 40,80,180,true);
    gfx::drawTextTitle(menu.x+16,menu.y+(SMENU_HEADER_H-16)/2,"UCC OS", 180,210,255);

    for (int i=0;i<(int)items.size();++i) {
        wm::Rect ir=startItemRect(menu,i);
        bool hov=ptIn(ir,hmx,hmy);
        if(hov) gfx::drawRect(ir.x,ir.y,ir.w,ir.h, 40,55,110,true);
        uint8_t tR=items[i].isTerminal?40:(items[i].isSysWin?20:25);
        uint8_t tG=items[i].isTerminal?160:(items[i].isSysWin?80:60);
        uint8_t tB=items[i].isTerminal?160:(items[i].isSysWin?80:160);
        gfx::drawRect(ir.x+4,ir.y+8,20,20, tR,tG,tB,true);
        gfx::drawText(ir.x+30,ir.y+(ir.h-13)/2, items[i].label,
                      hov?255:210, hov?255:215, 255);
    }
}

// ============================================================================
// main
// ============================================================================

int main(int, char**) {
    VFS vfs;
    seedVFS(vfs);
    g_vfs = &vfs;

    SDL_SetMainReady();
    if (!gfx::initGraphics("UCC OS v0.6", 960, 700,
                           "C:/Windows/Fonts/consola.ttf", 13)) {
        return 1;
    }
    SDL_StartTextInput();

    // ── Static "info" system windows (no shell — read-only panels) ────────────
    // These never run scripts; they're just rendered content.
    std::vector<wm::Window> sysWins = {
        { 700,  60, 240, 290, "System Info", true, false },
        { 700, 360, 240, 300, "Commands",    true, false },
    };

    // ── Desktop icons ─────────────────────────────────────────────────────────
    std::vector<DesktopIcon> desktopIcons = {
        { "",               "Terminal",  ">_", 20, 100, 100, true,  {},{} },
        { "/apps/hello.uc", "Hello App", "H",  25,  60, 150, false, {},{} },
        { "/apps/counter.uc","Counter",  "C",  20,  90,  55, false, {},{} },
        { "/apps/fizzbuzz.uc","FizzBuzz","F",  80,  40, 120, false, {},{} },
        { "/apps/ask.uc",   "Ask",       "A",  15, 100,  90, false, {},{} },
        { "/apps/math.uc",  "Math",      "M",  90,  65,  20, false, {},{} },
    };

    // ── Start menu items ──────────────────────────────────────────────────────
    std::vector<StartItem> startItems = {
        { "New Terminal",   "",                   true,  false, -1 },
        { "System Info",    "",                   false, true,   0 },
        { "Commands",       "",                   false, true,   1 },
        { "Hello App",      "/apps/hello.uc",     false, false, -1 },
        { "Counter",        "/apps/counter.uc",   false, false, -1 },
        { "FizzBuzz",       "/apps/fizzbuzz.uc",  false, false, -1 },
        { "Ask (input)",    "/apps/ask.uc",       false, false, -1 },
        { "Math",           "/apps/math.uc",      false, false, -1 },
        { "Loop",           "/apps/loop.uc",      false, false, -1 },
    };

    // ── Focus / drag state ────────────────────────────────────────────────────
    FocusState focus;
    DragState  drag;
    bool       startMenuOpen  = false;
    int        hoveredIconIdx = -1;

    // Terminal spawn counter for staggered placement
    int termSpawnCount = 0;

    auto bringToFrontSys = [&](int i) {
        if (i<0||i>=(int)sysWins.size()) return;
        auto tmp=sysWins[i]; sysWins.erase(sysWins.begin()+i); sysWins.push_back(tmp);
    };

    auto focusSysWin = [&](int idx) {
        sysWins[idx].minimized=false;
        bringToFrontSys(idx);
        focus.kind=DragKind::SYSWIN;
        focus.sysIdx=(int)sysWins.size()-1;
    };

    // Spawn a terminal and give it focus.
    // Stagger placement so multiple terminals don't stack exactly.
    auto doSpawnTerminal = [&]() {
        int ox = 40 + (termSpawnCount % 5) * 24;
        int oy = 40 + (termSpawnCount % 5) * 22;
        ++termSpawnCount;
        auto inst = spawnTerminal("Terminal", ox, oy, 700, 480);
        g_termMgr.bringToFrontById(inst->id);
        focus.kind   = DragKind::TERMINAL;
        focus.termId = inst->id;
    };

    // Launch a script in the most-recently-focused terminal.
    // If no terminal exists, spawn one first.
    auto launchInTerminal = [&](const std::string& path) {
        TerminalManager::InstPtr inst = g_termMgr.getById(focus.termId);
        if (!inst) {
            // No focused terminal — spawn a new one
            auto newInst = spawnTerminal("Terminal", 40, 40, 700, 480);
            ++termSpawnCount;
            focus.kind   = DragKind::TERMINAL;
            focus.termId = newInst->id;
            inst = newInst;
        }
        // Feed the run command into that terminal's command queue
        inst->cmdQ.push("run " + path);
    };

    // Reaper: join finished terminal threads and remove them from the manager.
    // Called once per frame before rendering.
    auto reapFinished = [&]() {
        auto snap = g_termMgr.snapshot();
        for (auto& inst : snap) {
            if (inst->finished.load()) {
                // Ensure queues are closed before joining
                inst->inputQ.close();
                inst->cmdQ.close();
                if (inst->thread.joinable()) inst->thread.join();
                if (focus.termId == inst->id) {
                    focus = FocusState{};
                }
                g_termMgr.removeById(inst->id);
            }
        }
    };

    std::string inputLine;  // used by SDL_TEXTINPUT temporarily
    SDL_Event   ev;

    while (!g_quit) {
        int screenW = gfx::windowWidth();
        int screenH = gfx::windowHeight();

        reapFinished();

        auto termSnap = g_termMgr.snapshot();
        auto progSnap = g_progWinMgr.snapshot();

        auto taskBtns = computeTaskBtns(sysWins, termSnap, progSnap,
                                        focus, screenW, screenH);

        layoutDesktopIcons(desktopIcons, screenW);

        int hmx, hmy;
        SDL_GetMouseState(&hmx, &hmy);

        hoveredIconIdx = -1;
        for (int i=0;i<(int)desktopIcons.size();++i)
            if (ptIn(desktopIcons[i].cellRect,hmx,hmy)) { hoveredIconIdx=i; break; }

        // ── Event loop ────────────────────────────────────────────────────────
        while (SDL_PollEvent(&ev)) {
            switch (ev.type) {

            case SDL_QUIT:
                g_quit = true;
                break;

            case SDL_KEYDOWN: {
                SDL_Keycode k = ev.key.keysym.sym;
                if (k==SDLK_ESCAPE) {
                    if (startMenuOpen) startMenuOpen=false;
                    else g_quit=true;
                    break;
                }

                // Keyboard goes to focused terminal only
                if (focus.kind != DragKind::TERMINAL) break;
                auto inst = g_termMgr.getById(focus.termId);
                if (!inst || inst->win.minimized) break;

                if (k==SDLK_RETURN||k==SDLK_KP_ENTER) {
                    if (inst->waitingInput) {
                        // Script called input() — deliver typed line
                        inst->buf.push("> " + inst->inputLine);
                        inst->inputQ.push(inst->inputLine);
                    } else {
                        // Shell command
                        std::string echo = "uccos:" + vfs.cwd() + " $ " + inst->inputLine;
                        inst->buf.push(echo);
                        inst->cmdQ.push(inst->inputLine);
                    }
                    inst->inputLine.clear();
                    inst->scrollOffset = 0;  // snap back to bottom
                }
                else if (k==SDLK_BACKSPACE) {
                    if (!inst->inputLine.empty()) inst->inputLine.pop_back();
                }
                else if (k==SDLK_PAGEUP) {
                    inst->scrollOffset = std::min(inst->scrollOffset + 5,
                                                  (int)inst->buf.snapshot().size());
                }
                else if (k==SDLK_PAGEDOWN) {
                    inst->scrollOffset = std::max(0, inst->scrollOffset - 5);
                }
                else if (k==SDLK_v && (SDL_GetModState()&KMOD_CTRL)) {
                    char* clip=SDL_GetClipboardText();
                    if(clip){inst->inputLine+=clip; SDL_free(clip);}
                }
                break;
            }

            case SDL_MOUSEWHEEL:
                if (focus.kind==DragKind::TERMINAL) {
                    auto inst = g_termMgr.getById(focus.termId);
                    if (inst) {
                        int delta = ev.wheel.y;  // positive = scroll up
                        inst->scrollOffset = std::max(0,
                            std::min(inst->scrollOffset - delta,
                                     (int)inst->buf.snapshot().size()));
                    }
                }
                break;

            case SDL_TEXTINPUT:
                if (focus.kind==DragKind::TERMINAL) {
                    auto inst = g_termMgr.getById(focus.termId);
                    if (inst && !inst->win.minimized)
                        inst->inputLine += ev.text.text;
                }
                break;

            case SDL_MOUSEBUTTONDOWN:
            if (ev.button.button==SDL_BUTTON_LEFT) {
                int mx=ev.button.x, my=ev.button.y;
                drag = {};
                bool hit = false;

                // ── Start menu (when open, intercept everything) ──────────────
                if (startMenuOpen) {
                    wm::Rect menu=startMenuRect((int)startItems.size(),screenH);
                    if (ptIn(menu,mx,my)) {
                        for (int i=0;i<(int)startItems.size()&&!hit;++i) {
                            if (!ptIn(startItemRect(menu,i),mx,my)) continue;
                            const StartItem& si=startItems[i];
                            if (si.isTerminal) {
                                doSpawnTerminal();
                            } else if (si.isSysWin) {
                                focusSysWin(si.sysWinIdx);
                            } else {
                                launchInTerminal(si.path);
                            }
                            startMenuOpen=false; hit=true;
                        }
                        if (!hit) hit=true;
                    } else {
                        startMenuOpen=false;
                        // fall through to handle underlying click
                    }
                }

                // ── Taskbar ───────────────────────────────────────────────────
                if (!hit && my>=screenH-TASKBAR_H) {
                    wm::Rect sb=startBtnRect(screenH);
                    if (ptIn(sb,mx,my)) {
                        startMenuOpen=!startMenuOpen; hit=true;
                    } else {
                        for (const auto& tb:taskBtns) {
                            if (!ptIn(tb.rect,mx,my)) continue;
                            if (tb.kind==DragKind::SYSWIN) {
                                int idx=tb.sysIdx;
                                if (tb.active&&!tb.minimized) {
                                    sysWins[idx].minimized=true; focus=FocusState{};
                                } else { focusSysWin(idx); }
                            } else if (tb.kind==DragKind::TERMINAL) {
                                auto inst=g_termMgr.getById(tb.winId);
                                if (inst) {
                                    if (tb.active&&!tb.minimized) {
                                        inst->win.minimized=true; focus=FocusState{};
                                    } else {
                                        inst->win.minimized=false;
                                        g_termMgr.bringToFrontById(tb.winId);
                                        focus.kind=DragKind::TERMINAL;
                                        focus.termId=tb.winId;
                                    }
                                }
                            } else { // PROGWIN
                                if (tb.active&&!tb.minimized) {
                                    g_progWinMgr.setMinimized(tb.winId,true);
                                    focus=FocusState{};
                                } else {
                                    g_progWinMgr.setMinimized(tb.winId,false);
                                    g_progWinMgr.bringToFrontById(tb.winId);
                                    focus.kind=DragKind::PROGWIN;
                                    focus.progId=tb.winId;
                                }
                            }
                            hit=true; break;
                        }
                        if (!hit) hit=true;
                    }
                }

                // ── Terminal windows (back-to-front in list) ──────────────────
                if (!hit) {
                    auto tSnap=g_termMgr.snapshot();
                    for (int i=(int)tSnap.size()-1;i>=0&&!hit;--i) {
                        auto& inst=tSnap[i];
                        const wm::Window& w=inst->win;
                        int visH=w.minimized?wm::TITLEBAR_H:w.height;
                        if (mx<w.x||mx>=w.x+w.width||my<w.y||my>=w.y+visH) continue;

                        if (wm::hitTestCloseButton(w,mx,my)) {
                            // Close this terminal
                            uint32_t cid=inst->id;
                            if (focus.termId==cid) focus=FocusState{};
                            closeTerminal(cid);
                            hit=true; break;
                        }
                        if (wm::hitTestMinimizeButton(w,mx,my)) {
                            inst->win.minimized=!inst->win.minimized;
                            focus.kind=DragKind::TERMINAL; focus.termId=inst->id;
                            hit=true; break;
                        }
                        g_termMgr.bringToFrontById(inst->id);
                        focus.kind=DragKind::TERMINAL; focus.termId=inst->id;
                        startMenuOpen=false;
                        if (wm::hitTestTitleBar(w,mx,my)||w.minimized) {
                            drag.kind=DragKind::TERMINAL; drag.winId=inst->id;
                            drag.offX=mx-w.x; drag.offY=my-w.y;
                        }
                        hit=true;
                    }
                }

                // ── GFX program windows ───────────────────────────────────────
                if (!hit) {
                    for (int i=(int)progSnap.size()-1;i>=0&&!hit;--i) {
                        const wm::Window& w=progSnap[i].win;
                        int visH=w.minimized?wm::TITLEBAR_H:w.height;
                        if (mx<w.x||mx>=w.x+w.width||my<w.y||my>=w.y+visH) continue;

                        if (wm::hitTestCloseButton(w,mx,my)) {
                            g_progWinMgr.closeWindow(progSnap[i].id);
                            if (focus.progId==progSnap[i].id) focus=FocusState{};
                            hit=true; break;
                        }
                        if (wm::hitTestMinimizeButton(w,mx,my)) {
                            g_progWinMgr.setMinimized(progSnap[i].id,!w.minimized);
                            focus.kind=DragKind::PROGWIN; focus.progId=progSnap[i].id;
                            hit=true; break;
                        }
                        g_progWinMgr.bringToFrontById(progSnap[i].id);
                        focus.kind=DragKind::PROGWIN; focus.progId=progSnap[i].id;
                        startMenuOpen=false;
                        if (wm::hitTestTitleBar(w,mx,my)||w.minimized) {
                            drag.kind=DragKind::PROGWIN; drag.winId=progSnap[i].id;
                            drag.offX=mx-w.x; drag.offY=my-w.y;
                        }
                        hit=true;
                    }
                }

                // ── System windows ────────────────────────────────────────────
                if (!hit) {
                    for (int i=(int)sysWins.size()-1;i>=0&&!hit;--i) {
                        wm::Window& sw=sysWins[i];
                        int visH=sw.minimized?wm::TITLEBAR_H:sw.height;
                        if (mx<sw.x||mx>=sw.x+sw.width||my<sw.y||my>=sw.y+visH) continue;

                        if (wm::hitTestCloseButton(sw,mx,my)) {
                            sw.minimized=true; focus=FocusState{};
                            hit=true; break;
                        }
                        if (wm::hitTestMinimizeButton(sw,mx,my)) {
                            sw.minimized=!sw.minimized; hit=true; break;
                        }
                        bringToFrontSys(i); focusSysWin((int)sysWins.size()-1);
                        startMenuOpen=false;
                        if (wm::hitTestTitleBar(sysWins[focus.sysIdx],mx,my)||
                            sysWins[focus.sysIdx].minimized) {
                            drag.kind=DragKind::SYSWIN;
                            drag.sysIdx=focus.sysIdx;
                            drag.offX=mx-sysWins[focus.sysIdx].x;
                            drag.offY=my-sysWins[focus.sysIdx].y;
                        }
                        hit=true;
                    }
                }

                // ── Desktop icons ─────────────────────────────────────────────
                if (!hit) {
                    for (int i=0;i<(int)desktopIcons.size()&&!hit;++i) {
                        if (!ptIn(desktopIcons[i].cellRect,mx,my)) continue;
                        if (desktopIcons[i].isTerminal) doSpawnTerminal();
                        else launchInTerminal(desktopIcons[i].path);
                        startMenuOpen=false; hit=true;
                    }
                }

                if (!hit) { startMenuOpen=false; focus=FocusState{}; }
            }
            break;

            case SDL_MOUSEBUTTONUP:
                if (ev.button.button==SDL_BUTTON_LEFT) drag={};
                break;

            case SDL_MOUSEMOTION:
                if (drag.kind!=DragKind::NONE) {
                    int mx=ev.motion.x, my=ev.motion.y;
                    constexpr int MAR=10;

                    auto clamped=[&](int winW,int /*winH*/)->std::pair<int,int>{
                        int nx=mx-drag.offX, ny=my-drag.offY;
                        nx=std::clamp(nx,-winW+MAR,screenW-MAR);
                        ny=std::clamp(ny,0,screenH-TASKBAR_H-MAR);
                        return{nx,ny};
                    };

                    if (drag.kind==DragKind::SYSWIN &&
                        drag.sysIdx>=0&&drag.sysIdx<(int)sysWins.size()) {
                        auto [nx,ny]=clamped(sysWins[drag.sysIdx].width,
                                             sysWins[drag.sysIdx].height);
                        sysWins[drag.sysIdx].x=nx; sysWins[drag.sysIdx].y=ny;
                    }
                    else if (drag.kind==DragKind::TERMINAL) {
                        auto inst=g_termMgr.getById(drag.winId);
                        if (inst) {
                            auto[nx,ny]=clamped(inst->win.width,inst->win.height);
                            inst->win.x=nx; inst->win.y=ny;
                        } else drag={};
                    }
                    else if (drag.kind==DragKind::PROGWIN) {
                        wm::Window w;
                        if (g_progWinMgr.getWinById(drag.winId,w)) {
                            auto[nx,ny]=clamped(w.width,w.height);
                            g_progWinMgr.moveWindowById(drag.winId,nx,ny);
                        } else drag={};
                    }
                }
                break;

            default: break;
            }
        } // event loop

        // ── Render ────────────────────────────────────────────────────────────
        gfx::beginFrame();

        gfx::clearScreen(wm::COL_DESKTOP.r, wm::COL_DESKTOP.g, wm::COL_DESKTOP.b);
        gfx::drawRectAlpha(0,0,screenW,screenH/3, 255,255,255,5);

        // Desktop icons
        for (int i=0;i<(int)desktopIcons.size();++i)
            drawDesktopIcon(desktopIcons[i], i==hoveredIconIdx);

        // System info panels — back to front
        for (int i=0;i<(int)sysWins.size();++i) {
            const wm::Window& sw=sysWins[i];
            bool foc=(focus.kind==DragKind::SYSWIN&&focus.sysIdx==i);
            bool closeHov=wm::hitTestCloseButton(sw,hmx,hmy);
            wm::drawWindow(sw,foc,closeHov);
            if (sw.minimized) continue;
            wm::Rect cr=wm::contentRect(sw);
            const std::string& t=sw.title;

            if (t=="System Info") {
                const int lh=18,px=cr.x+10; int y=cr.y+10;
                gfx::drawText(px,y,"OS    UCC OS v0.6",    200,200,210); y+=lh;
                gfx::drawText(px,y,"VM    UCC VM v1.2",    200,200,210); y+=lh;
                gfx::drawText(px,y,"GFX   SDL2 + SDL_ttf", 200,200,210); y+=lh;
                gfx::drawText(px,y,"Shell multi-terminal",  80,220, 80); y+=lh;
                gfx::drawText(px,y,"VFS   mounted",         80,220, 80); y+=lh+6;
                char buf2[32];
                snprintf(buf2,sizeof(buf2),"Terminals  %d",g_termMgr.count());
                gfx::drawText(px,y,buf2, 80,160,255); y+=lh;
                snprintf(buf2,sizeof(buf2),"GFX wins   %d",g_progWinMgr.count());
                gfx::drawText(px,y,buf2, 80,160,255);
            }
            else if (t=="Commands") {
                const int lh=17,px=cr.x+10; int y=cr.y+8;
                struct{const char*c;const char*d;}H[]={
                    {"run <file>",  "run .uc script"},{"ls [path]",   "list dir"},
                    {"cd <path>",   "change dir"},    {"read <file>", "print file"},
                    {"touch <p>",   "create file"},   {"write <p>",   "edit file"},
                    {"rm <path>",   "delete"},         {"mkdir <p>",   "make dir"},
                    {"tree [path]", "show tree"},      {"clear",       "clear buffer"},
                    {"help",        "all commands"},   {"exit",        "close terminal"},
                };
                for(auto&h:H){if(y+lh>cr.y+cr.h)break;
                    gfx::drawText(px,y,h.c,80,160,255);
                    gfx::drawText(px+108,y,h.d,110,130,165); y+=lh;}
                y+=5; if(y+1<=cr.y+cr.h) gfx::drawRect(px,y,cr.w-20,1,24,50,90,true); y+=6;
                const char*api[]={"window(t,x,y,w,h)","drawText(x,y,str)",
                                  "drawRect(x,y,w,h)","clear(r,g,b)","input(prompt)"};
                if(y+lh<=cr.y+cr.h){gfx::drawText(px,y,"Script API:",255,195,50);y+=lh;}
                for(const char*f:api){if(y+lh>cr.y+cr.h)break;
                    gfx::drawText(px,y,f,100,190,255);y+=lh;}
            }
        }

        // Terminal windows — back to front
        {
            auto tSnap=g_termMgr.snapshot();
            for (auto& inst:tSnap) {
                bool foc=(focus.kind==DragKind::TERMINAL&&focus.termId==inst->id);
                bool closeHov=wm::hitTestCloseButton(inst->win,hmx,hmy);
                bool minHov  =wm::hitTestMinimizeButton(inst->win,hmx,hmy);
                wm::drawWindow(inst->win,foc,closeHov,minHov);

                if (!inst->win.minimized) {
                    auto lines=inst->buf.snapshot();
                    renderTerminalContent(
                        inst->win, lines, inst->inputLine,
                        foc, inst->waitingInput.load(),
                        inst->scrollOffset);
                }
            }
        }

        // GFX program windows — always on top of terminals
        for (auto& pw:progSnap) {
            bool foc=(focus.kind==DragKind::PROGWIN&&focus.progId==pw.id);
            bool closeHov=wm::hitTestCloseButton(pw.win,hmx,hmy);
            bool minHov  =wm::hitTestMinimizeButton(pw.win,hmx,hmy);
            renderProgWindow(pw,foc,closeHov,minHov);
        }

        // Check if any terminal is waiting for input (for taskbar indicator)
        bool anyWaiting=false;
        for (auto& inst:g_termMgr.snapshot())
            if (inst->waitingInput) { anyWaiting=true; break; }

        // Taskbar
        drawTaskbar(screenW,screenH,taskBtns,startMenuOpen,hmx,hmy,anyWaiting);

        // Start menu (drawn last — above everything)
        if (startMenuOpen) drawStartMenu(startItems,screenH,hmx,hmy);

        gfx::endFrame();
    } // main loop

    // ── Shutdown: close all terminals cleanly ─────────────────────────────────
    SDL_StopTextInput();
    {
        auto snap=g_termMgr.snapshot();
        for (auto& inst:snap) closeTerminal(inst->id);
    }
    gfx::shutdownGraphics();
    return 0;
}
