#include "vm.h"
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <cmath>

void VM::execute(const BC& bc) {
    stk_.clear();
    vars_.clear();

    size_t ip = 0;
    while (ip < bc.code.size()) {
        const Ins& ins = bc.code[ip++];

        switch (ins.op) {

        // ── Stack / memory ────────────────────────────────────────────────────
        case Op::PUSHNUM: push(bc.nums[ins.arg]);  break;
        case Op::PUSHSTR: push(bc.strs[ins.arg]);  break;

        case Op::LOAD: {
            const std::string& nm = bc.names[ins.arg];
            auto it = vars_.find(nm);
            if (it == vars_.end())
                throw std::runtime_error("Undefined variable '"+nm+"'");
            push(it->second);
            break;
        }
        case Op::STORE:
            vars_[bc.names[ins.arg]] = pop();
            break;

        // ── Arithmetic ────────────────────────────────────────────────────────
        case Op::ADD: {
            Val b=pop(), a=pop();
            if (isStr(a)||isStr(b)) push(toStr(a)+toStr(b));
            else push(std::get<double>(a)+std::get<double>(b));
            break;
        }
        case Op::SUB: { Val b=pop(),a=pop(); push(toNum(a)-toNum(b)); break; }
        case Op::MUL: { Val b=pop(),a=pop(); push(toNum(a)*toNum(b)); break; }
        case Op::DIV: {
            Val b=pop(),a=pop();
            double d=toNum(b);
            if (d==0.0) throw std::runtime_error("Division by zero");
            push(toNum(a)/d);
            break;
        }
        case Op::MOD: {
            Val b=pop(),a=pop();
            double d=toNum(b);
            if (d==0.0) throw std::runtime_error("Modulo by zero");
            push(std::fmod(toNum(a),d));
            break;
        }

        // ── Comparison (pushes 1.0 = true, 0.0 = false) ──────────────────────
        case Op::CMP_EQ: {
            Val b=pop(),a=pop();
            push( (isStr(a)||isStr(b)) ? double(toStr(a)==toStr(b))
                                       : double(toNum(a)==toNum(b)) );
            break;
        }
        case Op::CMP_NEQ: {
            Val b=pop(),a=pop();
            push( (isStr(a)||isStr(b)) ? double(toStr(a)!=toStr(b))
                                       : double(toNum(a)!=toNum(b)) );
            break;
        }
        case Op::CMP_LT:  { Val b=pop(),a=pop(); push(double(toNum(a)<toNum(b)));  break; }
        case Op::CMP_GT:  { Val b=pop(),a=pop(); push(double(toNum(a)>toNum(b)));  break; }
        case Op::CMP_LEQ: { Val b=pop(),a=pop(); push(double(toNum(a)<=toNum(b))); break; }
        case Op::CMP_GEQ: { Val b=pop(),a=pop(); push(double(toNum(a)>=toNum(b))); break; }

        // ── Control flow ──────────────────────────────────────────────────────
        case Op::JMP:
            ip = static_cast<size_t>(ins.arg);
            break;

        case Op::JMP_IF_FALSE:
            if (!isTruthy(pop()))
                ip = static_cast<size_t>(ins.arg);
            break;

        // ── I/O ───────────────────────────────────────────────────────────────
        case Op::PRINT: {
            std::string s = toStr(pop());
            // Route through GFX print callback first, then per-VM override,
            // then fall back to stdout (standalone ucc.exe mode).
            if (gfxCbs_ && gfxCbs_->print)
                gfxCbs_->print(s);
            else if (printFn_)
                printFn_(s);
            else
                std::cout << s << "\n";
            break;
        }

        case Op::INPUT: {
            std::string prompt = (ins.arg == 1) ? toStr(pop()) : "";
            std::string line;
            if (inputFn_) {
                line = inputFn_(prompt);
            } else {
                if (!prompt.empty()) std::cout << prompt << std::flush;
                std::getline(std::cin, line);
            }
            push(line);
            break;
        }

        // ── GFX host calls ────────────────────────────────────────────────────
        // Args pushed left-to-right, popped right-to-left.
        // Stack is always fully drained even when no callbacks are registered.
        case Op::CALLGFX: {
            const std::string& fn = bc.strs[ins.arg];
            if (fn == "window") {
                Val h=pop(),w=pop(),y=pop(),x=pop(),title=pop();
                if (gfxCbs_&&gfxCbs_->createWindow)
                    gfxCbs_->createWindow(toStr(title),(int)toNum(x),(int)toNum(y),(int)toNum(w),(int)toNum(h));
            } else if (fn == "drawText") {
                Val text=pop(),y=pop(),x=pop();
                if (gfxCbs_&&gfxCbs_->drawText)
                    gfxCbs_->drawText((int)toNum(x),(int)toNum(y),toStr(text));
            } else if (fn == "drawRect") {
                Val h=pop(),w=pop(),y=pop(),x=pop();
                if (gfxCbs_&&gfxCbs_->drawRect)
                    gfxCbs_->drawRect((int)toNum(x),(int)toNum(y),(int)toNum(w),(int)toNum(h));
            } else if (fn == "clear") {
                Val b=pop(),g=pop(),r=pop();
                if (gfxCbs_&&gfxCbs_->clear)
                    gfxCbs_->clear((int)toNum(r),(int)toNum(g),(int)toNum(b));
            }
            break;
        }

        case Op::HALT:
            return;
        }
    }
}

// ── Stack helpers ─────────────────────────────────────────────────────────────

void VM::push(Val v) { stk_.push_back(std::move(v)); }

Val VM::pop() {
    if (stk_.empty()) throw std::runtime_error("Stack underflow");
    Val v = std::move(stk_.back());
    stk_.pop_back();
    return v;
}

// ── Value coercions ───────────────────────────────────────────────────────────

std::string VM::toStr(const Val& v) {
    if (isStr(v)) return std::get<std::string>(v);
    double d = std::get<double>(v);
    if (d == std::floor(d) && !std::isinf(d))
        return std::to_string((long long)d);
    std::ostringstream o; o << d; return o.str();
}

double VM::toNum(const Val& v) {
    if (!isStr(v)) return std::get<double>(v);
    // Try string → number coercion (for e.g. input() results used in arithmetic)
    const std::string& s = std::get<std::string>(v);
    try { return std::stod(s); }
    catch (...) {
        throw std::runtime_error("Expected number, got string '"+s+"'");
    }
}

bool VM::isStr(const Val& v) { return std::holds_alternative<std::string>(v); }

// Truthy: non-zero numbers, non-empty strings
bool VM::isTruthy(const Val& v) {
    if (isStr(v)) return !std::get<std::string>(v).empty();
    return std::get<double>(v) != 0.0;
}
