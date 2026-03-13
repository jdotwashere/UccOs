// main.cpp  —  standalone UCC command-line runner
// Usage:
//   ucc <file.uc>             run a .uc program
//   ucc <file.uc> --dump      print bytecode disassembly then run
//   ucc --help                show this help

#include "lexer.h"
#include "parser.h"
#include "compiler.h"
#include "vm.h"

#include <iostream>
#include <fstream>
#include <sstream>
#include <cstdio>

static std::string readFile(const std::string& path) {
    std::ifstream f(path);
    if (!f.is_open()) throw std::runtime_error("Cannot open: " + path);
    std::ostringstream ss; ss << f.rdbuf(); return ss.str();
}

static const char* opName(Op o) {
    switch(o) {
        case Op::PUSHNUM:     return "PUSHNUM";
        case Op::PUSHSTR:     return "PUSHSTR";
        case Op::LOAD:        return "LOAD";
        case Op::STORE:       return "STORE";
        case Op::ADD:         return "ADD";
        case Op::SUB:         return "SUB";
        case Op::MUL:         return "MUL";
        case Op::DIV:         return "DIV";
        case Op::MOD:         return "MOD";
        case Op::CMP_EQ:      return "CMP_EQ";
        case Op::CMP_NEQ:     return "CMP_NEQ";
        case Op::CMP_LT:      return "CMP_LT";
        case Op::CMP_GT:      return "CMP_GT";
        case Op::CMP_LEQ:     return "CMP_LEQ";
        case Op::CMP_GEQ:     return "CMP_GEQ";
        case Op::JMP:         return "JMP";
        case Op::JMP_IF_FALSE:return "JIF";
        case Op::PRINT:       return "PRINT";
        case Op::INPUT:       return "INPUT";
        case Op::CALLGFX:     return "CALLGFX";
        case Op::HALT:        return "HALT";
        default:              return "???";
    }
}

static void disassemble(const BC& bc) {
    printf("=== BYTECODE DISASSEMBLY ===\n");
    printf("Nums  : "); for (auto v : bc.nums)  printf("%.6g ", v);  printf("\n");
    printf("Strs  : "); for (auto& s : bc.strs) printf("\"%s\" ", s.c_str()); printf("\n");
    printf("Names : "); for (auto& n : bc.names) printf("%s ", n.c_str());  printf("\n\n");
    printf("  %-6s  %-12s  %s\n", "ADDR", "OP", "ARG");
    printf("  %-6s  %-12s  %s\n", "----", "--", "---");
    for (size_t i = 0; i < bc.code.size(); ++i) {
        const Ins& ins = bc.code[i];
        printf("  %04zu    %-14s", i, opName(ins.op));
        switch (ins.op) {
            case Op::PUSHNUM:
                printf("#%d  (%.6g)", ins.arg, bc.nums[ins.arg]); break;
            case Op::PUSHSTR:
                printf("#%d  (\"%s\")", ins.arg, bc.strs[ins.arg].c_str()); break;
            case Op::LOAD: case Op::STORE:
                printf("#%d  (%s)", ins.arg, bc.names[ins.arg].c_str()); break;
            case Op::CALLGFX:
                printf("#%d  (%s)", ins.arg, bc.strs[ins.arg].c_str()); break;
            case Op::JMP: case Op::JMP_IF_FALSE:
                printf("→ %d", ins.arg); break;
            case Op::INPUT:
                printf(ins.arg ? "(with prompt)" : "(no prompt)"); break;
            default: break;
        }
        printf("\n");
    }
    printf("============================\n\n");
}

static void usage(const char* prog) {
    fprintf(stderr,
        "UCC — Universal Creative Code  v1.1\n\n"
        "Usage:\n"
        "  %s <file.uc>           run a .uc script\n"
        "  %s <file.uc> --dump    disassemble bytecode, then run\n"
        "  %s --help              show this help\n\n"
        "Language features:\n"
        "  variables, arithmetic (+ - * / %%)\n"
        "  strings, string concatenation\n"
        "  comparison  == != < > <= >=\n"
        "  if / else   { block }\n"
        "  while       { block }\n"
        "  print, input(prompt)\n"
        "  GFX: window() drawText() drawRect() clear()\n",
        prog, prog, prog);
}

int main(int argc, char* argv[]) {
    if (argc < 2) { usage(argv[0]); return 1; }

    std::string path;
    bool dump = false;

    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--help" || a == "-h") { usage(argv[0]); return 0; }
        else if (a == "--dump")          dump = true;
        else                             path = a;
    }

    if (path.empty()) { usage(argv[0]); return 1; }

    try {
        auto src    = readFile(path);
        auto tokens = Lexer(src).tokenize();
        auto stmts  = Parser(std::move(tokens)).parse();
        BC   bc     = Compiler().compile(stmts);
        if (dump) disassemble(bc);
        VM().execute(bc);
    } catch (const std::exception& e) {
        fprintf(stderr, "ucc: error: %s\n", e.what());
        return 1;
    }
    return 0;
}
