#pragma once
#include "parser.h"
#include <cstdint>
#include <vector>
#include <string>

// ── Opcode set ────────────────────────────────────────────────────────────────

enum class Op : uint8_t {
    // stack / memory
    PUSHNUM,        // push nums[arg]
    PUSHSTR,        // push strs[arg]
    LOAD,           // push vars[names[arg]]
    STORE,          // pop → vars[names[arg]]

    // arithmetic
    ADD, SUB, MUL, DIV, MOD,

    // comparison  (pop b, pop a → push 1.0 or 0.0)
    CMP_EQ, CMP_NEQ,
    CMP_LT, CMP_GT,
    CMP_LEQ, CMP_GEQ,

    // control flow
    JMP,            // ip = arg  (unconditional)
    JMP_IF_FALSE,   // pop; if falsy → ip = arg

    // I/O
    PRINT,          // pop, print to stdout
    INPUT,          // arg=0 no prompt / arg=1 pop prompt; push input line

    // GFX host calls
    CALLGFX,        // arg = strs index of function name

    HALT
};

struct Ins { Op op; int arg = 0; };

struct BC {
    std::vector<Ins>         code;
    std::vector<double>      nums;
    std::vector<std::string> strs;
    std::vector<std::string> names;
};

// ── Compiler ──────────────────────────────────────────────────────────────────

class Compiler {
public:
    BC compile(const std::vector<NP>& stmts);

private:
    BC bc_;

    void cStmt   (const NP& n);
    void cExpr   (const NP& n);
    void cBlock  (const std::vector<NP>& stmts);

    // constant-pool helpers
    int  iNum (double v);
    int  iStr (const std::string& v);
    int  iName(const std::string& v);

    // emit an instruction; returns its index (for patching)
    int  emit (Op op, int arg=0);

    // back-patch a previously emitted JMP / JMP_IF_FALSE
    void patch(int insIdx, int target);
};
