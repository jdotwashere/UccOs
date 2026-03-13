#pragma once
#include "lexer.h"
#include <memory>
#include <vector>

// ── Node types ────────────────────────────────────────────────────────────────

enum class NT {
    // literals / variables
    NUM, STR, ID,
    // expressions
    BINOP,          // arithmetic (+,-,*,/) and comparison (==,!=,<,>,<=,>=)
    INPUT,          // input(optional_prompt)
    // statements
    ASSIGN,         // var = expr
    PRINT,          // print expr
    CALL,           // GFX call: funcname(args...)
    IF,             // if cond { body } [else { elseBody }]
    WHILE,          // while cond { body }
};

// ── AST node ──────────────────────────────────────────────────────────────────

struct Node {
    NT          type;
    std::string s;          // variable name / operator string / function name
    double      n = 0;      // numeric literal value

    std::shared_ptr<Node> L;   // left child (condition for IF/WHILE, operand for BINOP/UNARY)
    std::shared_ptr<Node> R;   // right child (unused for IF/WHILE)

    // function call arguments (CALL, INPUT) and general child list
    std::vector<std::shared_ptr<Node>> children;

    // statement bodies
    std::vector<std::shared_ptr<Node>> body;       // then-body (IF) / loop body (WHILE)
    std::vector<std::shared_ptr<Node>> elseBody;   // else-body (IF only)
};

using NP = std::shared_ptr<Node>;

// ── Parser ────────────────────────────────────────────────────────────────────

class Parser {
public:
    explicit Parser(std::vector<Token> t);
    std::vector<NP> parse();

private:
    std::vector<Token> t_;
    size_t p_ = 0;

    Token& peek(int o=0);
    Token& adv();
    Token& expect(TT ty, const std::string& ctx="");

    // statement parsers
    std::vector<NP> parseBlock();      // '{' stmt* '}'
    NP stmt();
    NP assignStmt();
    NP printStmt();
    NP callStmt();
    NP ifStmt();
    NP whileStmt();

    // expression parsers (precedence climbing)
    NP expr();           // comparison level
    NP comparison();     // == != < > <= >=
    NP add();            // + -
    NP term();           // * /
    NP factor();         // literals, identifiers, (expr), input(), unary -
};
