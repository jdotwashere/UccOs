#include "compiler.h"
#include <stdexcept>

BC Compiler::compile(const std::vector<NP>& stmts) {
    bc_ = {};
    cBlock(stmts);
    emit(Op::HALT);
    return bc_;
}

// ── Block helper ──────────────────────────────────────────────────────────────

void Compiler::cBlock(const std::vector<NP>& stmts) {
    for (auto& s : stmts) cStmt(s);
}

// ── Statement compiler ────────────────────────────────────────────────────────

void Compiler::cStmt(const NP& n) {
    switch (n->type) {

    case NT::ASSIGN:
        cExpr(n->L);
        emit(Op::STORE, iName(n->s));
        break;

    case NT::PRINT:
        cExpr(n->L);
        emit(Op::PRINT);
        break;

    case NT::CALL:
        // Push arguments left-to-right; VM pops right-to-left
        for (auto& child : n->children) cExpr(child);
        emit(Op::CALLGFX, iStr(n->s));
        break;

    // ── if [else] ────────────────────────────────────────────────────────────
    //
    //   <cond>
    //   JMP_IF_FALSE  →  [else_start or end]
    //   <then-body>
    //   JMP           →  [end]            (only when else exists)
    //   [else_start:]
    //   <else-body>
    //   [end:]
    case NT::IF: {
        cExpr(n->L);
        int jifIdx  = emit(Op::JMP_IF_FALSE, 0);   // placeholder

        cBlock(n->body);

        if (!n->elseBody.empty()) {
            int jmpIdx = emit(Op::JMP, 0);          // jump over else
            patch(jifIdx, (int)bc_.code.size());    // jif → else_start
            cBlock(n->elseBody);
            patch(jmpIdx, (int)bc_.code.size());    // jmp → end
        } else {
            patch(jifIdx, (int)bc_.code.size());    // jif → end
        }
        break;
    }

    // ── while ─────────────────────────────────────────────────────────────────
    //
    //   [loop_start:]
    //   <cond>
    //   JMP_IF_FALSE  →  [loop_end]
    //   <body>
    //   JMP           →  [loop_start]
    //   [loop_end:]
    case NT::WHILE: {
        int loopStart = (int)bc_.code.size();
        cExpr(n->L);
        int jifIdx = emit(Op::JMP_IF_FALSE, 0);     // placeholder
        cBlock(n->body);
        emit(Op::JMP, loopStart);
        patch(jifIdx, (int)bc_.code.size());        // jif → loop_end
        break;
    }

    default:
        throw std::runtime_error("Compiler: unexpected statement node type");
    }
}

// ── Expression compiler ───────────────────────────────────────────────────────

void Compiler::cExpr(const NP& n) {
    switch (n->type) {

    case NT::NUM:
        emit(Op::PUSHNUM, iNum(n->n));
        break;

    case NT::STR:
        emit(Op::PUSHSTR, iStr(n->s));
        break;

    case NT::ID:
        emit(Op::LOAD, iName(n->s));
        break;

    case NT::BINOP: {
        cExpr(n->L); cExpr(n->R);
        const std::string& op = n->s;
        if      (op=="+")  emit(Op::ADD);
        else if (op=="-")  emit(Op::SUB);
        else if (op=="*")  emit(Op::MUL);
        else if (op=="/")  emit(Op::DIV);
        else if (op=="%")  emit(Op::MOD);
        else if (op=="==") emit(Op::CMP_EQ);
        else if (op=="!=") emit(Op::CMP_NEQ);
        else if (op=="<")  emit(Op::CMP_LT);
        else if (op==">")  emit(Op::CMP_GT);
        else if (op=="<=") emit(Op::CMP_LEQ);
        else if (op==">=") emit(Op::CMP_GEQ);
        else throw std::runtime_error("Compiler: unknown operator '"+op+"'");
        break;
    }

    // input(optional_prompt)
    // Compiles to: [PUSHSTR prompt]  INPUT arg=1   or   INPUT arg=0
    case NT::INPUT:
        if (n->L) { cExpr(n->L); emit(Op::INPUT, 1); }
        else                     emit(Op::INPUT, 0);
        break;

    default:
        throw std::runtime_error("Compiler: unexpected expression node type");
    }
}

// ── Constant-pool helpers ─────────────────────────────────────────────────────

int Compiler::iNum(double v) {
    for (int i=0;i<(int)bc_.nums.size();++i) if(bc_.nums[i]==v) return i;
    bc_.nums.push_back(v); return (int)bc_.nums.size()-1;
}
int Compiler::iStr(const std::string& v) {
    for (int i=0;i<(int)bc_.strs.size();++i) if(bc_.strs[i]==v) return i;
    bc_.strs.push_back(v); return (int)bc_.strs.size()-1;
}
int Compiler::iName(const std::string& v) {
    for (int i=0;i<(int)bc_.names.size();++i) if(bc_.names[i]==v) return i;
    bc_.names.push_back(v); return (int)bc_.names.size()-1;
}
int Compiler::emit(Op op, int arg) {
    bc_.code.push_back({op, arg});
    return (int)bc_.code.size()-1;   // return instruction index for patching
}
void Compiler::patch(int insIdx, int target) {
    bc_.code[insIdx].arg = target;
}
