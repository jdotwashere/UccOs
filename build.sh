#!/usr/bin/env bash
# ============================================================
#  build.sh  —  UCC OS build script  (MSYS2 UCRT64 bash)
#
#  Usage:
#    ./build.sh          build uccos.exe  (full GUI OS)
#    ./build.sh runner   build ucc.exe    (standalone runner)
#    ./build.sh all      build both
#    ./build.sh clean    remove .exe files
# ============================================================

set -euo pipefail

CXX="${CXX:-g++}"
STD="-std=c++17"
OPT="-O2"
WARN="-Wall -Wextra"

# SDL2 paths for MSYS2 UCRT64
SDL_INC="-I/ucrt64/include/SDL2"
SDL_LIB="-L/ucrt64/lib -lmingw32 -lSDL2main -lSDL2 -lSDL2_ttf"

IFLAGS="-Iinclude $SDL_INC"

COMMON_SRC="src/lexer.cpp src/parser.cpp src/compiler.cpp \
            src/vm.cpp src/vfs.cpp src/shell.cpp"
GUI_SRC="src/uccos_main.cpp src/graphics.cpp src/window.cpp"
RUNNER_SRC="src/main.cpp"

TARGET="${1:-os}"

build_os() {
    echo "[BUILD] uccos.exe ..."
    $CXX $STD $OPT $WARN $IFLAGS \
        $GUI_SRC $COMMON_SRC \
        $SDL_LIB -pthread \
        -o uccos.exe
    echo "[OK]    uccos.exe"
}

build_runner() {
    echo "[BUILD] ucc.exe ..."
    $CXX $STD $OPT $WARN -Iinclude \
        $RUNNER_SRC $COMMON_SRC \
        -pthread \
        -o ucc.exe
    echo "[OK]    ucc.exe"
}

case "$TARGET" in
    os)     build_os ;;
    runner) build_runner ;;
    all)    build_os; build_runner ;;
    clean)
        echo "[CLEAN] removing uccos.exe ucc.exe"
        rm -f uccos.exe ucc.exe
        echo "[OK]    clean"
        ;;
    *)
        echo "Usage: $0 [os|runner|all|clean]"
        exit 1
        ;;
esac
