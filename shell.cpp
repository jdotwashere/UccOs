// shell.cpp  —  UCC OS shell
// All output goes to BOTH stdout (ANSI colour) AND TerminalBuffer (plain text).

#include "shell.h"
#include <iostream>
#include <sstream>
#include <cstdio>

// ── ANSI colour codes ─────────────────────────────────────────────────────────
namespace col {
    static const char* R  = "\033[0m";
    static const char* B  = "\033[1m";
    static const char* DM = "\033[2m";
    static const char* GR = "\033[32m";
    static const char* YL = "\033[33m";
    static const char* CY = "\033[36m";
    static const char* WH = "\033[97m";
    static const char* RE = "\033[31m";
    static const char* BL = "\033[34m";
}

// ── Command parser ─────────────────────────────────────────────────────────────

CmdLine parseCommand(const std::string& raw) {
    CmdLine out; size_t i=0;
    auto skipSp  = [&]{ while(i<raw.size()&&raw[i]==' ')++i; };
    auto nextTok = [&]()->std::string{
        skipSp(); if(i>=raw.size()) return "";
        std::string t;
        if(raw[i]=='"'){
            ++i;
            while(i<raw.size()&&raw[i]!='"'){
                if(raw[i]=='\\'&&i+1<raw.size()){++i;t+=raw[i];}
                else t+=raw[i];
                ++i;
            }
            if(i<raw.size())++i;
        } else {
            while(i<raw.size()&&raw[i]!=' ') t+=raw[i++];
        }
        return t;
    };
    out.cmd=nextTok();
    std::string a;
    while(!(a=nextTok()).empty()) out.args.push_back(a);
    return out;
}

// ── Constructor ───────────────────────────────────────────────────────────────

Shell::Shell(VFS& vfs, TerminalBuffer* buf, GfxCallbacks* gfxCbs)
    : vfs_(vfs), buf_(buf), gfxCbs_(gfxCbs) {}

// ── Output helpers ────────────────────────────────────────────────────────────

void Shell::tpush(const std::string& plain) {
    std::cout << plain << "\n";
    if (!buf_) return;
    std::istringstream ss(plain);
    std::string seg;
    while (std::getline(ss, seg)) buf_->push(seg);
}

void Shell::tpushAnsi(const std::string& ansi, const std::string& plain) {
    std::cout << ansi << "\n";
    if (!buf_) return;
    std::istringstream ss(plain);
    std::string seg;
    while (std::getline(ss, seg)) buf_->push(seg);
}

void Shell::err(const std::string& m) {
    tpushAnsi(std::string(col::RE)+"error: "+col::R+m, "error: "+m);
}
void Shell::ok(const std::string& m) {
    tpushAnsi(std::string(col::GR)+m+col::R, m);
}

std::string Shell::prompt() const {
    return std::string(col::B)+col::GR+"uccos"+col::R+
           col::DM+":"+col::R+col::CY+vfs_.cwd()+col::R+
           col::B+col::WH+" $ "+col::R;
}
std::string Shell::promptPlain() const { return "uccos:"+vfs_.cwd()+" $ "; }

// ── Shared command processing (called by both run() variants) ─────────────────

static std::string trim(const std::string& s) {
    auto a=s.find_first_not_of(" \t\r");
    if(a==std::string::npos) return "";
    auto b=s.find_last_not_of(" \t\r");
    return s.substr(a, b-a+1);
}

// ── run()  — blocking stdin REPL ──────────────────────────────────────────────

void Shell::run() {
    std::cout<<"\n"<<col::B<<col::CY
        <<"  ██╗   ██╗ ██████╗ ██████╗      ██████╗ ███████╗\n"
        <<"  ██║   ██║██╔════╝██╔════╝     ██╔═══██╗██╔════╝\n"
        <<"  ██║   ██║██║     ██║          ██║   ██║███████╗\n"
        <<"  ██║   ██║██║     ██║          ██║   ██║╚════██║\n"
        <<"  ╚██████╔╝╚██████╗╚██████╗     ╚██████╔╝███████║\n"
        <<"   ╚═════╝  ╚═════╝ ╚═════╝      ╚═════╝ ╚══════╝\n"
        <<col::R<<col::DM<<"  UCC OS v0.2  |  Type "
        <<col::R<<col::WH<<"help"<<col::DM<<" for commands.\n\n"<<col::R;
    if (buf_) { buf_->push("UCC OS v0.2  —  type commands here"); buf_->push(""); }

    std::string line;
    while (alive_) {
        std::cout << prompt() << std::flush;
        if (!std::getline(std::cin, line)) { std::cout<<"\n"; break; }
        line = trim(line); if (line.empty()) continue;
        auto cmd=parseCommand(line); if (!cmd.cmd.empty()) dispatch(cmd);
    }
}

// ── run(CommandQueue&)  — GUI REPL ────────────────────────────────────────────

void Shell::run(CommandQueue& queue) {
    if (buf_) { buf_->push("UCC OS v0.2  —  type commands here"); buf_->push(""); }

    std::string line;
    while (alive_) {
        if (!queue.waitPop(line, 50)) {
            if (queue.isClosed()) break;
            continue;
        }
        line = trim(line); if (line.empty()) continue;
        auto cmd=parseCommand(line); if (!cmd.cmd.empty()) dispatch(cmd);
    }
}

// ── Dispatcher ────────────────────────────────────────────────────────────────

void Shell::dispatch(const CmdLine& c) {
    if      (c.cmd=="help" ) cmdHelp (c.args);
    else if (c.cmd=="ls"   ) cmdLs   (c.args);
    else if (c.cmd=="cd"   ) cmdCd   (c.args);
    else if (c.cmd=="pwd"  ) cmdPwd  (c.args);
    else if (c.cmd=="run"  ) cmdRun  (c.args);
    else if (c.cmd=="read" ) cmdRead (c.args);
    else if (c.cmd=="mkdir") cmdMkdir(c.args);
    else if (c.cmd=="tree" ) cmdTree (c.args);
    else if (c.cmd=="clear") cmdClear(c.args);
    else if (c.cmd=="exit" ) cmdExit (c.args);
    else if (c.cmd=="touch") cmdTouch(c.args);
    else if (c.cmd=="write") cmdWrite(c.args);
    else if (c.cmd=="rm"   ) cmdRm   (c.args);
    else err("unknown command '"+c.cmd+"'  (type help)");
}

// ── help ─────────────────────────────────────────────────────────────────────

void Shell::cmdHelp(const std::vector<std::string>&) {
    struct E { const char* usage; const char* desc; };
    static const E cmds[]={
        {"help",           "Show this help"},
        {"ls [path]",      "List directory"},
        {"cd <path>",      "Change directory"},
        {"pwd",            "Print cwd"},
        {"run <file.uc>",  "Run .uc program"},
        {"read <file>",    "Display file"},
        {"mkdir <path>",   "Create directory"},
        {"touch <path>",   "Create empty file"},
        {"write <path>",   "Edit file (end with '.')"},
        {"rm <path>",      "Delete file/dir"},
        {"tree [path]",    "Show directory tree"},
        {"clear",          "Clear terminal"},
        {"exit",           "Quit UCC OS"},
    };
    std::cout<<"\n"<<col::B<<col::WH<<"  UCC OS v0.2 — Commands\n"<<col::R
             <<col::DM<<"  ──────────────────────────────────\n"<<col::R;
    for (auto& c:cmds)
        printf("  %s%-22s%s%s%s\n",col::YL,c.usage,col::R,col::DM,c.desc);
    std::cout<<col::R<<"\n";
    if (buf_) {
        buf_->push("Commands:");
        std::string row; int n=0;
        for (auto& c:cmds) {
            row+="  "; row+=c.usage;
            if(++n%4==0){buf_->push(row);row.clear();}
        }
        if(!row.empty()) buf_->push(row);
        buf_->push("");
    }
}

// ── ls ────────────────────────────────────────────────────────────────────────

void Shell::cmdLs(const std::vector<std::string>& a) {
    std::string target=a.empty()?vfs_.cwd():vfs_.resolve(a[0]);
    try {
        auto entries=vfs_.list(target);
        std::cout<<"\n"; if(buf_)buf_->push("");
        if(entries.empty()){tpush("  (empty)");}
        else for(auto&[name,kind]:entries){
            if(kind==NodeKind::DIR){
                std::cout<<"  "<<col::B<<col::BL<<name<<"/"<<col::R<<"\n";
                if(buf_)buf_->push("  "+name+"/");
            }else{
                std::cout<<"  "<<col::WH<<name<<col::R<<"\n";
                if(buf_)buf_->push("  "+name);
            }
        }
        std::cout<<"\n"; if(buf_)buf_->push("");
    } catch(std::exception& e){err(e.what());}
}

// ── cd ────────────────────────────────────────────────────────────────────────

void Shell::cmdCd(const std::vector<std::string>& a) {
    if(a.empty()){vfs_.cd("/");return;}
    std::string abs=vfs_.resolve(a[0]);
    if(!vfs_.cd(abs)) err("no such directory: "+a[0]);
}

// ── pwd ───────────────────────────────────────────────────────────────────────

void Shell::cmdPwd(const std::vector<std::string>&) {
    tpushAnsi(std::string(col::CY)+vfs_.cwd()+col::R, vfs_.cwd());
}

// ── run ───────────────────────────────────────────────────────────────────────

void Shell::cmdRun(const std::vector<std::string>& a) {
    if(a.empty()){err("usage: run <file.uc>");return;}
    std::string abs=vfs_.resolve(a[0]);
    if(!vfs_.isFile(abs)){err("no such file: "+a[0]);return;}
    if(abs.size()<3||abs.substr(abs.size()-3)!=".uc"){err("not a .uc file: "+a[0]);return;}

    std::string src;
    try{src=vfs_.read(abs);}catch(std::exception& e){err(e.what());return;}

    tpush("run: "+abs);

    bool ok_flag = true;
    try {
        auto tokens = Lexer(src).tokenize();
        auto stmts  = Parser(std::move(tokens)).parse();
        BC   bc     = Compiler().compile(stmts);
        VM vm;
        if (gfxCbs_) {
            vm.setCallbacks(gfxCbs_);
            // gfxCbs_->input routes to this terminal's InputQueue (set by caller).
            // gfxCbs_->print routes "print" statements to this terminal's buffer.
            // Both are set up in uccos_main before Shell::run() is called.
        }
        vm.execute(bc);
    } catch(std::exception& e) {
        // "terminal_closed" means the window was shut mid-run — not a script error.
        std::string what = e.what();
        if (what != "terminal_closed")
            tpush("error: " + what);
        ok_flag = false;
    }

    if (ok_flag) tpush("done.");
    tpush("");
}

// ── read ──────────────────────────────────────────────────────────────────────

void Shell::cmdRead(const std::vector<std::string>& a) {
    if(a.empty()){err("usage: read <file>");return;}
    std::string abs=vfs_.resolve(a[0]);
    if(!vfs_.isFile(abs)){err("no such file: "+a[0]);return;}
    std::string content;
    try{content=vfs_.read(abs);}catch(std::exception& e){err(e.what());return;}
    std::cout<<"\n"<<col::DM<<"  ── "<<abs<<" ──\n"<<col::R;
    if(buf_){buf_->push("");buf_->push("-- "+abs+" --");}
    std::istringstream ss(content); std::string line; int ln=1;
    while(std::getline(ss,line)){
        printf("  %s%3d%s  %s\n",col::DM,ln++,col::R,line.c_str());
        if(buf_)buf_->push("  "+line);
    }
    std::cout<<col::DM<<"  ─────────────────────────────────\n\n"<<col::R;
    if(buf_)buf_->push("");
}

// ── mkdir ─────────────────────────────────────────────────────────────────────

void Shell::cmdMkdir(const std::vector<std::string>& a) {
    if(a.empty()){err("usage: mkdir <path>");return;}
    std::string abs=vfs_.resolve(a[0]);
    vfs_.mkdir(abs); ok("created: "+abs);
}

// ── tree ──────────────────────────────────────────────────────────────────────

void Shell::treeImpl(const std::string& abspath, const std::string& prefix) {
    std::vector<std::pair<std::string,NodeKind>> entries;
    try{entries=vfs_.list(abspath);}catch(...){return;}
    for(size_t i=0;i<entries.size();++i){
        bool last=(i+1==entries.size());
        auto&[name,kind]=entries[i];
        std::string conn=last?"\xe2\x94\x94\xe2\x94\x80\xe2\x94\x80 ":"\xe2\x94\x9c\xe2\x94\x80\xe2\x94\x80 ";
        std::string cpfx=prefix+(last?"    ":"\xe2\x94\x82   ");
        if(kind==NodeKind::DIR){
            std::cout<<prefix<<conn<<col::B<<col::BL<<name<<"/"<<col::R<<"\n";
            if(buf_)buf_->push(prefix+conn+name+"/");
            treeImpl((abspath=="/"?"/":abspath+"/")+name,cpfx);
        }else{
            std::cout<<prefix<<conn<<col::WH<<name<<col::R<<"\n";
            if(buf_)buf_->push(prefix+conn+name);
        }
    }
}

void Shell::cmdTree(const std::vector<std::string>& a) {
    std::string target=a.empty()?vfs_.cwd():vfs_.resolve(a[0]);
    if(!vfs_.isDir(target)){err("not a directory: "+target);return;}
    std::cout<<"\n"<<col::B<<col::BL<<target<<col::R<<"\n";
    if(buf_){buf_->push("");buf_->push(target);}
    treeImpl(target,"");
    std::cout<<"\n"; if(buf_)buf_->push("");
}

// ── touch ─────────────────────────────────────────────────────────────────────

void Shell::cmdTouch(const std::vector<std::string>& a) {
    if(a.empty()){err("usage: touch <path>");return;}
    std::string abs=vfs_.resolve(a[0]);
    try{vfs_.createFile(abs,"");ok("created: "+abs);}
    catch(std::exception& e){err(e.what());}
}

// ── write ─────────────────────────────────────────────────────────────────────

void Shell::cmdWrite(const std::vector<std::string>& a) {
    if(a.empty()){err("usage: write <path>");return;}
    std::string abs=vfs_.resolve(a[0]);
    if(!vfs_.isFile(abs)){err("no such file (use touch first): "+a[0]);return;}

    tpush("Editing: "+abs);
    tpush("Enter lines. Type '.' alone to save.");

    std::string buffer, line;
    int lineNum = 1;
    while (true) {
        std::string linePrompt = "  " + std::to_string(lineNum) + "  ";
        if (buf_) buf_->push(linePrompt);  // show line number prompt in GUI
        if (readLineFn_) {
            // GUI mode: block on the terminal's InputQueue
            try { line = readLineFn_(); }
            catch (...) { break; }   // terminal closed mid-edit
        } else {
            printf("  %s%3d%s  ", col::DM, lineNum, col::R); std::fflush(stdout);
            if (!std::getline(std::cin, line)) break;
        }
        if (line == ".") break;
        if (!buffer.empty()) buffer += '\n';
        buffer += line;
        if (buf_) buf_->push("  " + line);
        ++lineNum;
    }
    try {
        vfs_.writeFile(abs, buffer);
        int saved = lineNum - 1;
        ok("saved " + std::to_string(saved) + " line" + (saved==1?"":"s") + "  ->  " + abs);
    } catch(std::exception& e) { err(e.what()); }
}

// ── rm ────────────────────────────────────────────────────────────────────────

void Shell::cmdRm(const std::vector<std::string>& a) {
    if(a.empty()){err("usage: rm <path>");return;}
    std::string abs=vfs_.resolve(a[0]);
    try{vfs_.deleteNode(abs);ok("removed: "+abs);}
    catch(std::exception& e){err(e.what());}
}

// ── clear ─────────────────────────────────────────────────────────────────────

void Shell::cmdClear(const std::vector<std::string>&) {
    std::cout<<"\033[2J\033[H"<<std::flush;
    if(buf_)buf_->clear();
}

// ── exit ──────────────────────────────────────────────────────────────────────

void Shell::cmdExit(const std::vector<std::string>&) {
    std::cout<<col::DM<<"\n  UCC OS shutting down...\n"<<col::R
             <<col::CY<<"  Goodbye.\n\n"<<col::R;
    if(buf_)buf_->push("Shutting down...");
    alive_=false;
}
