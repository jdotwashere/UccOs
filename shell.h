#pragma once
#include "vfs.h"
#include "vm.h"
#include "lexer.h"
#include "parser.h"
#include "compiler.h"

#include <string>
#include <vector>
#include <deque>
#include <mutex>
#include <condition_variable>
#include <chrono>
#include <stdexcept>

// ── TerminalBuffer ────────────────────────────────────────────────────────────
// Thread-safe ring-buffer of plain-text lines.
// Shell thread writes; SDL render thread reads via snapshot().

class TerminalBuffer {
public:
    static constexpr size_t MAX_LINES = 800;

    void push(const std::string& line) {
        std::lock_guard<std::mutex> lk(mtx_);
        lines_.push_back(line);
        if (lines_.size() > MAX_LINES) lines_.pop_front();
    }

    std::vector<std::string> snapshot() const {
        std::lock_guard<std::mutex> lk(mtx_);
        return { lines_.begin(), lines_.end() };
    }

    void clear() {
        std::lock_guard<std::mutex> lk(mtx_);
        lines_.clear();
    }

private:
    mutable std::mutex      mtx_;
    std::deque<std::string> lines_;
};

// ── CommandQueue ──────────────────────────────────────────────────────────────
// MPSC queue: SDL keyboard thread writes; shell REPL thread reads.

class CommandQueue {
public:
    void push(std::string cmd) {
        {
            std::lock_guard<std::mutex> lk(mtx_);
            q_.push_back(std::move(cmd));
        }
        cv_.notify_one();
    }

    // Block at most timeoutMs for a command.  Returns true if dequeued.
    bool waitPop(std::string& out, int timeoutMs = 50) {
        std::unique_lock<std::mutex> lk(mtx_);
        cv_.wait_for(lk, std::chrono::milliseconds(timeoutMs),
                     [this]{ return !q_.empty() || closed_; });
        if (q_.empty()) return false;
        out = std::move(q_.front());
        q_.pop_front();
        return true;
    }

    void close() {
        { std::lock_guard<std::mutex> lk(mtx_); closed_ = true; }
        cv_.notify_all();
    }

    bool isClosed() const {
        std::lock_guard<std::mutex> lk(mtx_);
        return closed_;
    }

private:
    mutable std::mutex      mtx_;
    std::condition_variable cv_;
    std::deque<std::string> q_;
    bool                    closed_ = false;
};

// ── InputQueue ────────────────────────────────────────────────────────────────
// Used when a running .uc program calls input(): shell thread blocks here
// waiting for the SDL keyboard thread to supply a line.
// close() unblocks waitPop() and causes it to throw, so the VM terminates.

class InputQueue {
public:
    void push(std::string line) {
        {
            std::lock_guard<std::mutex> lk(mtx_);
            line_  = std::move(line);
            ready_ = true;
        }
        cv_.notify_one();
    }

    // Block until a line is available, then return it.
    // Throws std::runtime_error("terminal_closed") if close() was called.
    std::string waitPop() {
        std::unique_lock<std::mutex> lk(mtx_);
        cv_.wait(lk, [this]{ return ready_ || closed_; });
        if (closed_) throw std::runtime_error("terminal_closed");
        ready_ = false;
        return std::move(line_);
    }

    // Unblock any blocked waitPop() and mark as closed.
    void close() {
        { std::lock_guard<std::mutex> lk(mtx_); closed_ = true; }
        cv_.notify_all();
    }

    bool isClosed() const {
        std::lock_guard<std::mutex> lk(mtx_);
        return closed_;
    }

    void reset() {
        std::lock_guard<std::mutex> lk(mtx_);
        ready_  = false;
        closed_ = false;
        line_.clear();
    }

private:
    mutable std::mutex      mtx_;
    std::condition_variable cv_;
    std::string             line_;
    bool                    ready_  = false;
    bool                    closed_ = false;
};

struct CmdLine {
    std::string              cmd;
    std::vector<std::string> args;
};

CmdLine parseCommand(const std::string& line);

// ── Shell ─────────────────────────────────────────────────────────────────────

class Shell {
public:
    // buf    : terminal output buffer (may be nullptr → stdout only)
    // gfxCbs : GFX callbacks for the VM (may be nullptr)
    Shell(VFS& vfs,
          TerminalBuffer* buf    = nullptr,
          GfxCallbacks*   gfxCbs = nullptr);

    // Blocking stdin REPL (standalone ucc.exe mode)
    void run();

    // GUI REPL: reads commands from a CommandQueue.
    // Returns when the queue is closed or 'exit' is typed.
    void run(CommandQueue& queue);

    // Override the line-reader used by cmdWrite.
    // Default (nullptr) → std::getline(std::cin, ...).
    // In GUI mode, set this to a lambda that blocks on the per-terminal InputQueue.
    void setReadLineFn(std::function<std::string()> fn) {
        readLineFn_ = std::move(fn);
    }

private:
    VFS&            vfs_;
    TerminalBuffer* buf_;
    GfxCallbacks*   gfxCbs_;
    bool            alive_ = true;

    // Optional override: called instead of std::getline(std::cin,...) in
    // cmdWrite line-by-line edit mode.
    std::function<std::string()> readLineFn_;

    void tpush    (const std::string& plain);
    void tpushAnsi(const std::string& ansi, const std::string& plain);
    void err(const std::string& msg);
    void ok (const std::string& msg);

    std::string prompt()      const;
    std::string promptPlain() const;

    void dispatch(const CmdLine& c);

    void cmdHelp (const std::vector<std::string>& a);
    void cmdLs   (const std::vector<std::string>& a);
    void cmdCd   (const std::vector<std::string>& a);
    void cmdPwd  (const std::vector<std::string>& a);
    void cmdRun  (const std::vector<std::string>& a);
    void cmdRead (const std::vector<std::string>& a);
    void cmdMkdir(const std::vector<std::string>& a);
    void cmdTree (const std::vector<std::string>& a);
    void cmdClear(const std::vector<std::string>& a);
    void cmdExit (const std::vector<std::string>& a);
    void cmdTouch(const std::vector<std::string>& a);
    void cmdWrite(const std::vector<std::string>& a);
    void cmdRm   (const std::vector<std::string>& a);

    void treeImpl(const std::string& abs, const std::string& prefix);
};
