#pragma once
#include "compiler.h"
#include <variant>
#include <unordered_map>
#include <vector>
#include <string>
#include <functional>

using Val = std::variant<double, std::string>;

// ── GfxCallbacks ──────────────────────────────────────────────────────────────

struct GfxCallbacks {
    std::function<void(std::string, int, int, int, int)> createWindow;
    std::function<void(int, int, std::string)>           drawText;
    std::function<void(int, int, int, int)>              drawRect;
    std::function<void(int, int, int)>                   clear;
    // GUI input(): push prompt to terminal, block until Enter
    std::function<std::string(const std::string&)>       input;
    // GUI print(): route "print" statements to terminal buffer (optional)
    std::function<void(const std::string&)>              print;
};

// ── VM ────────────────────────────────────────────────────────────────────────

class VM {
public:
    // Wire GFX host callbacks (nullptr = no-op for all GFX calls)
    void setCallbacks(GfxCallbacks* cbs) { gfxCbs_ = cbs; }

    // Override input: receives prompt string, returns a line.
    // Default (nullptr) reads from std::cin.
    void setInputFn(std::function<std::string(const std::string&)> fn) {
        inputFn_ = std::move(fn);
    }

    // Override print: receives the value string to output.
    // Default (nullptr) writes to std::cout.
    void setPrintFn(std::function<void(const std::string&)> fn) {
        printFn_ = std::move(fn);
    }

    void execute(const BC& bc);

private:
    std::vector<Val>                                       stk_;
    std::unordered_map<std::string, Val>                   vars_;
    GfxCallbacks*                                          gfxCbs_  = nullptr;
    std::function<std::string(const std::string&)>         inputFn_;
    std::function<void(const std::string&)>                printFn_;

    void        push(Val v);
    Val         pop();

    static std::string toStr(const Val& v);
    static double      toNum(const Val& v);
    static bool        isStr(const Val& v);
    static bool        isTruthy(const Val& v);
};
