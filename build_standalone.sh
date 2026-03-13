#!/usr/bin/env bash
# ============================================================
#  build_standalone.sh  —  UCC OS one-shot standalone build
#
#  Run from the MSYS2 UCRT64 shell:
#      bash build_standalone.sh
#
#  What it does:
#    1. Compiles uccos.exe  (full SDL2 GUI OS)
#    2. Compiles ucc.exe    (standalone .uc runner)
#    3. Bundles every DLL next to the exes in  dist/uccos/
#    4. Writes  dist/uccos/Run UCC OS.bat  — double-click it!
#
#  After this you NEVER need MSYS2 again.
# ============================================================

set -euo pipefail

UCRT="${UCRT:-/ucrt64}"
BIN="$UCRT/bin"
CXX="${CXX:-g++}"
STD="-std=c++17"
OPT="-O2"
WARN="-Wall -Wextra"
IFLAGS="-I$UCRT/include/SDL2"
LFLAGS="-L$UCRT/lib -lmingw32 -lSDL2main -lSDL2 -lSDL2_ttf -pthread"

COMMON="lexer.cpp parser.cpp compiler.cpp vm.cpp vfs.cpp shell.cpp"
GUI_SRC="uccos_main.cpp graphics.cpp window.cpp"
RUNNER_SRC="main.cpp"

DIST="dist/uccos"

echo ""
echo "=== UCC OS Standalone Build ==="
echo "UCRT64 : $UCRT"
echo "Output : $DIST"
echo ""

# ── Clean & create output folder ─────────────────────────────────────────────
rm -rf "$DIST"
mkdir -p "$DIST/samples"

# ── Compile uccos.exe ─────────────────────────────────────────────────────────
echo "[BUILD] Compiling uccos.exe ..."
$CXX $STD $OPT $WARN $IFLAGS \
    $GUI_SRC $COMMON \
    $LFLAGS \
    -o "$DIST/uccos.exe"
echo "[OK]    uccos.exe"

# ── Compile ucc.exe ───────────────────────────────────────────────────────────
echo "[BUILD] Compiling ucc.exe ..."
$CXX $STD $OPT $WARN \
    $RUNNER_SRC $COMMON \
    -pthread \
    -o "$DIST/ucc.exe"
echo "[OK]    ucc.exe"

# ── Bundle DLLs using ldd ─────────────────────────────────────────────────────
echo ""
echo "[DLL]   Bundling runtime DLLs ..."

copy_dll() {
    local dll="$1"
    local optional="${2:-required}"
    local path="$BIN/$dll"
    if [[ -f "$path" ]]; then
        cp -f "$path" "$DIST/$dll"
        echo "        + $dll"
    elif [[ "$optional" == "optional" ]]; then
        : # silently skip optional DLLs
    else
        echo "[WARN]  $dll not found in $BIN"
    fi
}

# Try ldd-based discovery first (most reliable)
if command -v ldd &>/dev/null; then
    echo "        (using ldd to discover dependencies)"
    for exe in "$DIST/uccos.exe" "$DIST/ucc.exe"; do
        ldd "$exe" 2>/dev/null | grep -i "ucrt64\|msys64\|msys2" | awk '{print $3}' | while read -r deppath; do
            if [[ -f "$deppath" ]]; then
                dllname="$(basename "$deppath")"
                if [[ ! -f "$DIST/$dllname" ]]; then
                    cp -f "$deppath" "$DIST/$dllname"
                    echo "        + $dllname (ldd)"
                fi
            fi
        done
    done
fi

# Always copy the known critical DLLs explicitly as a safety net
copy_dll "SDL2.dll"
copy_dll "SDL2_ttf.dll"
copy_dll "libstdc++-6.dll"
copy_dll "libgcc_s_seh-1.dll"
copy_dll "libwinpthread-1.dll"
copy_dll "libfreetype-6.dll"
copy_dll "zlib1.dll"
copy_dll "libpng16-16.dll"
copy_dll "libbz2-1.dll"
copy_dll "libharfbuzz-0.dll"
copy_dll "libglib-2.0-0.dll"
copy_dll "libgraphite2.dll"
copy_dll "libbrotlidec.dll"
copy_dll "libbrotlicommon.dll"
copy_dll "libintl-8.dll"
copy_dll "libiconv-2.dll"
copy_dll "libpcre2-8-0.dll"
copy_dll "libgobject-2.0-0.dll" optional
copy_dll "libffi-8.dll"         optional
copy_dll "libcairo-2.dll"       optional
copy_dll "libpixman-1-0.dll"    optional

echo "[OK]    DLLs bundled."

# ── Sample scripts ────────────────────────────────────────────────────────────
echo ""
echo "[COPY]  Writing sample .uc scripts ..."

cat > "$DIST/samples/hello.uc" << 'EOF'
// hello.uc — simple greeting
name = "World"
print "Hello, " + name + "!"
EOF

cat > "$DIST/samples/counter.uc" << 'EOF'
// counter.uc — count from 1 to 10
i = 1
while i <= 10 {
    print "count: " + i
    i = i + 1
}
print "done!"
EOF

cat > "$DIST/samples/ask.uc" << 'EOF'
// ask.uc — demonstrates input()
your_name = input("What is your name? ")
print "Nice to meet you, " + your_name + "!"
age = input("How old are you? ")
print "Wow, " + age + " years old!"
EOF

cat > "$DIST/samples/fizzbuzz.uc" << 'EOF'
// fizzbuzz.uc — classic 1..20
i = 1
while i <= 20 {
    r3 = i - (i / 3) * 3
    r5 = i - (i / 5) * 5
    if r3 == 0 {
        if r5 == 0 {
            print "FizzBuzz"
        } else {
            print "Fizz"
        }
    } else {
        if r5 == 0 {
            print "Buzz"
        } else {
            print i
        }
    }
    i = i + 1
}
EOF

cat > "$DIST/samples/gui_demo.uc" << 'EOF'
// gui_demo.uc — opens a colourful window
window("My First Window", 100, 100, 500, 300)
clear(15, 15, 35)
drawRect(10, 10, 480, 280)
drawText(20, 20, "Hello from your own language!")
drawText(20, 55, "Variables, loops, if/else,")
drawText(20, 75, "and a full GUI — built by you.")
print "Window opened!"
EOF

echo "[OK]    Samples written."

# ── Launcher ─────────────────────────────────────────────────────────────────
echo ""
echo "[GEN]   Writing launchers ..."

cat > "$DIST/Run UCC OS.bat" << 'EOF'
@echo off
cd /d "%~dp0"
start "" uccos.exe
EOF

cat > "$DIST/run_script.bat" << 'EOF'
@echo off
REM  Drag a .uc file onto this, or: run_script.bat myscript.uc
cd /d "%~dp0"
if "%~1"=="" (
    echo Usage: drag a .uc file onto this script
    pause
    exit /b 1
)
ucc.exe "%~1"
pause
EOF

echo "[OK]    Launchers written."

# ── README ────────────────────────────────────────────────────────────────────
cat > "$DIST/README.txt" << 'EOF'
UCC OS — Standalone Build
=========================

HOW TO LAUNCH
-------------
Double-click:  "Run UCC OS.bat"
This opens the full SDL2 GUI OS with the built-in terminal.

RUNNING .uc SCRIPTS FROM THE GUI
---------------------------------
Type into the terminal panel:
  run apps/hello.uc
  run apps/counter.uc
  run apps/fizzbuzz.uc
  run apps/iftest.uc
  run apps/loop.uc
  run home/user/scratch.uc    <- edit this one freely!

Tip: type  ls /apps  to see what's available.

RUNNING .uc SCRIPTS FROM THE COMMAND LINE
------------------------------------------
Open cmd.exe, cd into this folder, then:
  ucc.exe samples\hello.uc
  ucc.exe samples\ask.uc
  ucc.exe myscript.uc --dump    (prints bytecode disassembly first)

Or drag a .uc file onto  run_script.bat.

LANGUAGE QUICK REFERENCE
-------------------------
Variables:   x = 42        name = "Alice"
Print:       print "Hello " + name
Input:       answer = input("Your name? ")
Arithmetic:  + - * / %
Comparisons: == != < > <= >=
If/else:     if x > 5 { print "big" } else { print "small" }
While:       while i < 10 { print i    i = i + 1 }

GUI API:
  window("Title", x, y, width, height)
  clear(r, g, b)
  drawText(x, y, "some text")
  drawRect(x, y, width, height)

SHELL COMMANDS (GUI terminal)
------------------------------
ls [path]      list directory
cd <path>      change directory
run <file.uc>  run a .uc program
read <file>    display a file
write <file>   edit a file
touch <file>   create an empty file
rm <file>      delete a file
mkdir <path>   make a directory
tree [path]    show the file tree
clear          clear the terminal
exit           quit UCC OS
EOF

echo "[OK]    README.txt written."

# ── Summary ───────────────────────────────────────────────────────────────────
echo ""
echo "============================================================"
echo " BUILD COMPLETE!"
echo ""
echo " Standalone folder: $DIST/"
echo ""
echo " To launch UCC OS, double-click:"
echo "   $(cygpath -w "$DIST/Run UCC OS.bat" 2>/dev/null || echo "$DIST/Run UCC OS.bat")"
echo ""
echo " Zip up dist/uccos/ to share with anyone."
echo " No MSYS2 or any other install needed on the target PC."
echo "============================================================"
echo ""
