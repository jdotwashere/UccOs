#include "parser.h"
#include <stdexcept>

Parser::Parser(std::vector<Token> t) : t_(std::move(t)) {}

// ── Helpers ───────────────────────────────────────────────────────────────────

Token& Parser::peek(int o) {
    size_t i = p_ + static_cast<size_t>(o);
    return i < t_.size() ? t_[i] : t_.back();
}
Token& Parser::adv() { Token& t=t_[p_]; if(p_+1<t_.size()) ++p_; return t; }
Token& Parser::expect(TT ty, const std::string& ctx) {
    Token& t=peek();
    if (t.type!=ty) throw std::runtime_error(
        "Parse error at line "+std::to_string(t.line)+": unexpected '"+t.val+"'"
        +(ctx.empty()?"":" — "+ctx));
    return adv();
}

// ── Top-level parse ───────────────────────────────────────────────────────────

std::vector<NP> Parser::parse() {
    std::vector<NP> v;
    while (peek().type != TT::EEOF) v.push_back(stmt());
    return v;
}

// ── Block: '{' stmt* '}' ─────────────────────────────────────────────────────

std::vector<NP> Parser::parseBlock() {
    expect(TT::LBRACE, "expected '{'");
    std::vector<NP> stmts;
    while (peek().type != TT::RBRACE && peek().type != TT::EEOF)
        stmts.push_back(stmt());
    expect(TT::RBRACE, "expected '}'");
    return stmts;
}

// ── Statement dispatcher ──────────────────────────────────────────────────────

NP Parser::stmt() {
    // Skip optional legacy '.' statement terminators
    while (peek().type == TT::DOT) adv();

    NP n;
    TT tt = peek().type;

    if      (tt == TT::IF)    n = ifStmt();
    else if (tt == TT::WHILE) n = whileStmt();
    else if (tt == TT::PRINT) n = printStmt();
    else if (tt == TT::CALLFN) n = callStmt();
    // Assignment: ID followed by a single '=' (not '==')
    else if (tt == TT::ID && peek(1).type == TT::EQ) n = assignStmt();
    else {
        Token& bad = peek();
        throw std::runtime_error(
            "Parse error at line "+std::to_string(bad.line)+
            ": unexpected '"+bad.val+"'");
    }

    // Consume optional trailing '.' for backward-compatibility with old scripts
    if (peek().type == TT::DOT) adv();
    return n;
}

// ── assign: ID '=' expr ───────────────────────────────────────────────────────

NP Parser::assignStmt() {
    Token& nm = expect(TT::ID, "expected variable name");
    expect(TT::EQ, "expected '='");
    NP val = expr();
    auto n = std::make_shared<Node>();
    n->type = NT::ASSIGN;
    n->s    = nm.val;
    n->L    = val;
    return n;
}

// ── print: 'print' expr ───────────────────────────────────────────────────────

NP Parser::printStmt() {
    adv();                          // consume 'print'
    auto n = std::make_shared<Node>();
    n->type = NT::PRINT;
    n->L    = expr();
    return n;
}

// ── GFX call: CALLFN '(' args ')' ────────────────────────────────────────────

NP Parser::callStmt() {
    Token& fn = adv();              // consume function name
    expect(TT::LPAREN, "expected '(' after "+fn.val);
    auto n  = std::make_shared<Node>();
    n->type = NT::CALL;
    n->s    = fn.val;
    if (peek().type != TT::RPAREN) {
        n->children.push_back(expr());
        while (peek().type == TT::COMMA) { adv(); n->children.push_back(expr()); }
    }
    expect(TT::RPAREN, "expected ')' after arguments");
    return n;
}

// ── if / if-else ──────────────────────────────────────────────────────────────

NP Parser::ifStmt() {
    adv();                          // consume 'if'
    auto n    = std::make_shared<Node>();
    n->type   = NT::IF;
    n->L      = expr();             // condition
    n->body   = parseBlock();       // then-block
    if (peek().type == TT::ELSE) {
        adv();                      // consume 'else'
        n->elseBody = parseBlock(); // else-block
    }
    return n;
}

// ── while ─────────────────────────────────────────────────────────────────────

NP Parser::whileStmt() {
    adv();                          // consume 'while'
    auto n    = std::make_shared<Node>();
    n->type   = NT::WHILE;
    n->L      = expr();             // condition
    n->body   = parseBlock();       // loop body
    return n;
}

// ── Expressions (precedence: comparison < add/sub < mul/div < factor) ─────────

NP Parser::expr() { return comparison(); }

NP Parser::comparison() {
    NP left = add();
    TT tt = peek().type;
    if (tt==TT::EQEQ||tt==TT::NEQ||
        tt==TT::LT||tt==TT::GT||
        tt==TT::LEQ||tt==TT::GEQ) {
        Token& op = adv();
        NP right  = add();
        auto n    = std::make_shared<Node>();
        n->type   = NT::BINOP;
        n->s      = op.val;
        n->L      = left;
        n->R      = right;
        return n;
    }
    return left;
}

NP Parser::add() {
    NP left = term();
    while (peek().type==TT::PLUS||peek().type==TT::MINUS) {
        Token& op = adv();
        auto n    = std::make_shared<Node>();
        n->type   = NT::BINOP;
        n->s      = op.val;
        n->L      = left;
        n->R      = term();
        left      = n;
    }
    return left;
}

NP Parser::term() {
    NP left = factor();
    while (peek().type==TT::STAR||peek().type==TT::SLASH||peek().type==TT::PERCENT) {
        Token& op = adv();
        auto n    = std::make_shared<Node>();
        n->type   = NT::BINOP;
        n->s      = op.val;
        n->L      = left;
        n->R      = factor();
        left      = n;
    }
    return left;
}

NP Parser::factor() {
    Token& t = peek();

    // Parenthesised expression
    if (t.type == TT::LPAREN) {
        adv();
        NP e = expr();
        expect(TT::RPAREN, "expected ')'");
        return e;
    }

    // Unary minus
    if (t.type == TT::MINUS) {
        adv();
        // Build  0 - factor
        auto zero = std::make_shared<Node>(); zero->type=NT::NUM; zero->n=0.0;
        auto f    = factor();
        auto n    = std::make_shared<Node>();
        n->type   = NT::BINOP; n->s = "-"; n->L = zero; n->R = f;
        return n;
    }

    // input(optional_prompt)
    if (t.type == TT::INPUT) {
        adv();
        expect(TT::LPAREN, "expected '(' after input");
        auto n    = std::make_shared<Node>();
        n->type   = NT::INPUT;
        if (peek().type != TT::RPAREN) n->L = expr();  // optional prompt
        expect(TT::RPAREN, "expected ')'");
        return n;
    }

    // Numeric literal
    if (t.type == TT::NUM) {
        adv();
        auto n = std::make_shared<Node>(); n->type=NT::NUM; n->n=std::stod(t.val);
        return n;
    }

    // String literal
    if (t.type == TT::STR) {
        adv();
        auto n = std::make_shared<Node>(); n->type=NT::STR; n->s=t.val;
        return n;
    }

    // Identifier (variable load)
    if (t.type == TT::ID) {
        adv();
        auto n = std::make_shared<Node>(); n->type=NT::ID; n->s=t.val;
        return n;
    }

    throw std::runtime_error(
        "Parse error at line "+std::to_string(t.line)+": unexpected '"+t.val+"'");
}
