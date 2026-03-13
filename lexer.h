#pragma once
#include <string>
#include <vector>

enum class TT {
    // literals
    NUM, STR,
    // identifiers + keywords
    ID,
    PRINT,                       // print
    IF, ELSE, WHILE,             // control flow
    INPUT,                       // input() built-in
    CALLFN,                      // GFX built-ins: window / drawText / drawRect / clear
    // arithmetic operators
    PLUS, MINUS, STAR, SLASH, PERCENT,  // %  modulo
    // assignment
    EQ,                          // =  (single equals, assignment only)
    // comparison operators
    EQEQ, NEQ,                   // == !=
    LT, GT, LEQ, GEQ,            // < > <= >=
    // punctuation
    DOT,                         // .  (optional legacy statement terminator)
    LPAREN, RPAREN,              // ( )
    LBRACE, RBRACE,              // { }
    COMMA,                       // ,
    EEOF
};

struct Token { TT type; std::string val; int line; };

class Lexer {
public:
    explicit Lexer(std::string src);
    std::vector<Token> tokenize();
private:
    std::string s_; size_t p_=0; int ln_=1;
    char  pk(int o=0) const;
    char  adv();
    void  skipWS();
    Token readNum();
    Token readStr();
    Token readWord();
};
