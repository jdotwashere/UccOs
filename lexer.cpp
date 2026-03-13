#include "lexer.h"
#include <stdexcept>
#include <cctype>

// GFX built-in names tokenised as TT::CALLFN
static const char* GFX_FUNS[] = { "window","drawText","drawRect","clear", nullptr };

Lexer::Lexer(std::string src) : s_(std::move(src)) {}

char Lexer::pk(int o) const {
    size_t i = p_ + static_cast<size_t>(o);
    return i < s_.size() ? s_[i] : '\0';
}
char Lexer::adv() { char c = s_[p_++]; if (c=='\n') ++ln_; return c; }

void Lexer::skipWS() {
    while (p_ < s_.size()) {
        // skip whitespace (including newlines — statements are not newline-terminated)
        if (std::isspace((unsigned char)pk())) { adv(); continue; }
        // skip // line comments
        if (pk()=='/' && pk(1)=='/') { while (p_<s_.size()&&pk()!='\n') adv(); continue; }
        break;
    }
}

Token Lexer::readNum() {
    int l=ln_; size_t st=p_; bool dot=false;
    while (p_<s_.size()) {
        if (std::isdigit((unsigned char)pk())) adv();
        else if (pk()=='.'&&!dot&&std::isdigit((unsigned char)pk(1))) { dot=true; adv(); }
        else break;
    }
    return {TT::NUM, s_.substr(st, p_-st), l};
}

Token Lexer::readStr() {
    int l=ln_; adv(); std::string v;
    while (p_<s_.size()&&pk()!='"') {
        char c=adv();
        if (c=='\\') {
            char e=adv();
            switch(e){case 'n':v+='\n';break;case 't':v+='\t';break;case '"':v+='"';break;default:v+=e;break;}
        } else v+=c;
    }
    if (p_>=s_.size()) throw std::runtime_error("Unterminated string at line "+std::to_string(l));
    adv();
    return {TT::STR, v, l};
}

Token Lexer::readWord() {
    int l=ln_; size_t st=p_;
    while (p_<s_.size()&&(std::isalnum((unsigned char)pk())||pk()=='_')) adv();
    std::string w = s_.substr(st, p_-st);
    // Keywords
    if (w=="print") return {TT::PRINT, w, l};
    if (w=="if"   ) return {TT::IF,    w, l};
    if (w=="else" ) return {TT::ELSE,  w, l};
    if (w=="while") return {TT::WHILE, w, l};
    if (w=="input") return {TT::INPUT, w, l};
    // GFX built-ins
    for (int i=0; GFX_FUNS[i]; ++i)
        if (w==GFX_FUNS[i]) return {TT::CALLFN, w, l};
    return {TT::ID, w, l};
}

std::vector<Token> Lexer::tokenize() {
    std::vector<Token> out;
    while (true) {
        skipWS();
        if (p_>=s_.size()) { out.push_back({TT::EEOF,"",ln_}); break; }
        char c=pk();
        if (std::isdigit((unsigned char)c))         { out.push_back(readNum());  continue; }
        if (c=='"')                                  { out.push_back(readStr());  continue; }
        if (std::isalpha((unsigned char)c)||c=='_') { out.push_back(readWord()); continue; }
        adv();
        switch(c) {
        case '+': out.push_back({TT::PLUS,  "+",  ln_}); break;
        case '-': out.push_back({TT::MINUS, "-",  ln_}); break;
        case '*': out.push_back({TT::STAR,  "*",  ln_}); break;
        case '/': out.push_back({TT::SLASH, "/",  ln_}); break;
        case '%': out.push_back({TT::PERCENT,"%",ln_}); break;
        case '.': out.push_back({TT::DOT,   ".",  ln_}); break;
        case '(': out.push_back({TT::LPAREN,"(",  ln_}); break;
        case ')': out.push_back({TT::RPAREN,")",  ln_}); break;
        case '{': out.push_back({TT::LBRACE,"{",  ln_}); break;
        case '}': out.push_back({TT::RBRACE,"}",  ln_}); break;
        case ',': out.push_back({TT::COMMA, ",",  ln_}); break;
        case '=':
            if (pk()=='=') { adv(); out.push_back({TT::EQEQ, "==", ln_}); }
            else               out.push_back({TT::EQ,   "=",  ln_});
            break;
        case '!':
            if (pk()=='=') { adv(); out.push_back({TT::NEQ, "!=", ln_}); }
            else throw std::runtime_error(std::string("Unexpected '!' at line ")+std::to_string(ln_)+" (did you mean !=?)");
            break;
        case '<':
            if (pk()=='=') { adv(); out.push_back({TT::LEQ, "<=", ln_}); }
            else               out.push_back({TT::LT,  "<",  ln_});
            break;
        case '>':
            if (pk()=='=') { adv(); out.push_back({TT::GEQ, ">=", ln_}); }
            else               out.push_back({TT::GT,  ">",  ln_});
            break;
        default:
            throw std::runtime_error(std::string("Unexpected character '")+c+"' at line "+std::to_string(ln_));
        }
    }
    return out;
}
