@echo off
setlocal EnableDelayedExpansion
REM ============================================================
REM  build_standalone.bat  —  UCC OS  one-shot standalone build
REM
REM  Run this ONCE from the MSYS2 UCRT64 shell:
REM      bash build_standalone.sh
REM
REM  Or from a normal cmd.exe window if MSYS2\ucrt64\bin is on PATH:
REM      build_standalone.bat
REM
REM  What it does:
REM    1. Compiles uccos.exe  (the full SDL2 GUI OS)
REM    2. Compiles ucc.exe    (the standalone .uc runner)
REM    3. Bundles every required DLL next to the exes in  dist\uccos\
REM    4. Writes  dist\uccos\Run UCC OS.bat  — just double-click that!
REM
REM  After this you NEVER need MSYS2 again.
REM  Zip up  dist\uccos\  and share it with anyone.
REM ============================================================

REM ── Locate MSYS2 UCRT64 ──────────────────────────────────────────────────────
set "UCRT="
for %%D in (
    "C:\msys64\ucrt64"
    "C:\msys2\ucrt64"
    "D:\msys64\ucrt64"
    "%USERPROFILE%\msys64\ucrt64"
) do (
    if not defined UCRT (
        if exist "%%~D\bin\g++.exe" set "UCRT=%%~D"
    )
)

if not defined UCRT (
    echo [ERROR] Could not find MSYS2 UCRT64.
    echo         Looked in C:\msys64, C:\msys2, D:\msys64 and %%USERPROFILE%%\msys64.
    echo         Please edit this script and set UCRT= manually.
    pause & exit /b 1
)

echo [INFO]  Found MSYS2 UCRT64 at: %UCRT%

REM ── Compiler settings ────────────────────────────────────────────────────────
set "CXX=%UCRT%\bin\g++.exe"
set "STD=-std=c++17"
set "OPT=-O2"
set "WARN=-Wall -Wextra"
set "IFLAGS=-I%UCRT%\include\SDL2"
set "LFLAGS=-L%UCRT%\lib -lmingw32 -lSDL2main -lSDL2 -lSDL2_ttf -pthread"

set "COMMON=lexer.cpp parser.cpp compiler.cpp vm.cpp vfs.cpp shell.cpp"
set "GUI_SRC=uccos_main.cpp graphics.cpp window.cpp"
set "RUNNER_SRC=main.cpp"

REM ── Output folder ────────────────────────────────────────────────────────────
set "DIST=dist\uccos"
if exist "%DIST%" rmdir /s /q "%DIST%"
mkdir "%DIST%"
echo [INFO]  Output folder: %DIST%

REM ── Compile uccos.exe ────────────────────────────────────────────────────────
echo.
echo [BUILD] Compiling uccos.exe ...
"%CXX%" %STD% %OPT% %WARN% %IFLAGS% ^
    %GUI_SRC% %COMMON% ^
    %LFLAGS% ^
    -o "%DIST%\uccos.exe"
if errorlevel 1 ( echo [FAIL]  uccos.exe & pause & exit /b 1 )
echo [OK]    uccos.exe

REM ── Compile ucc.exe (standalone runner, no SDL) ───────────────────────────
echo.
echo [BUILD] Compiling ucc.exe ...
"%CXX%" %STD% %OPT% %WARN% ^
    %RUNNER_SRC% %COMMON% ^
    -pthread ^
    -o "%DIST%\ucc.exe"
if errorlevel 1 ( echo [FAIL]  ucc.exe & pause & exit /b 1 )
echo [OK]    ucc.exe

REM ── Bundle DLLs ──────────────────────────────────────────────────────────────
echo.
echo [DLL]   Bundling runtime DLLs from %UCRT%\bin ...

REM Core SDL2 DLLs
call :copyDll SDL2.dll
call :copyDll SDL2_ttf.dll

REM MinGW runtime
call :copyDll libstdc++-6.dll
call :copyDll libgcc_s_seh-1.dll
call :copyDll libwinpthread-1.dll

REM SDL_ttf / freetype dependencies
call :copyDll libfreetype-6.dll
call :copyDll zlib1.dll
call :copyDll libpng16-16.dll
call :copyDll libbz2-1.dll
call :copyDll libharfbuzz-0.dll
call :copyDll libglib-2.0-0.dll
call :copyDll libgraphite2.dll
call :copyDll libbrotlidec.dll
call :copyDll libbrotlicommon.dll
call :copyDll libintl-8.dll
call :copyDll libiconv-2.dll
call :copyDll libpcre2-8-0.dll

REM Some builds of harfbuzz pull in extra deps — copy if present
call :copyDllOpt libgobject-2.0-0.dll
call :copyDllOpt libffi-8.dll
call :copyDllOpt libcairo-2.dll
call :copyDllOpt libpixman-1-0.dll

echo [OK]    DLLs bundled.

REM ── Sample .uc scripts ───────────────────────────────────────────────────────
echo.
echo [COPY]  Adding sample scripts ...
mkdir "%DIST%\samples"

>"%DIST%\samples\hello.uc" echo // hello.uc — prints a greeting
>>"%DIST%\samples\hello.uc" echo name = "World"
>>"%DIST%\samples\hello.uc" echo print "Hello, " + name + "!"

>"%DIST%\samples\counter.uc" echo // counter.uc — count 1 to 10
>>"%DIST%\samples\counter.uc" echo i = 1
>>"%DIST%\samples\counter.uc" echo while i ^<= 10 {
>>"%DIST%\samples\counter.uc" echo     print "count: " + i
>>"%DIST%\samples\counter.uc" echo     i = i + 1
>>"%DIST%\samples\counter.uc" echo }
>>"%DIST%\samples\counter.uc" echo print "done!"

>"%DIST%\samples\ask.uc" echo // ask.uc — uses input()
>>"%DIST%\samples\ask.uc" echo your_name = input("What is your name? ")
>>"%DIST%\samples\ask.uc" echo print "Nice to meet you, " + your_name + "!"

echo [OK]    Samples written.

REM ── Launcher scripts ─────────────────────────────────────────────────────────
echo.
echo [GEN]   Writing launchers ...

REM  "Run UCC OS.bat" — double-click this in dist\uccos\
>"Run UCC OS.bat" echo @echo off
>>"Run UCC OS.bat" echo cd /d "%%~dp0"
>>"Run UCC OS.bat" echo start "" uccos.exe

copy /y "Run UCC OS.bat" "%DIST%\Run UCC OS.bat" >nul
del "Run UCC OS.bat"

REM  "ucc runner.bat" helper for running a .uc file from cmd
>"%DIST%\run_script.bat" echo @echo off
>>"%DIST%\run_script.bat" echo REM  Usage:  drag a .uc file onto this batch file, or:
>>"%DIST%\run_script.bat" echo REM           run_script.bat myscript.uc
>>"%DIST%\run_script.bat" echo cd /d "%%~dp0"
>>"%DIST%\run_script.bat" echo if "%%~1"=="" ( echo Usage: drag a .uc file onto this script & pause & exit /b 1 )
>>"%DIST%\run_script.bat" echo ucc.exe "%%~1"
>>"%DIST%\run_script.bat" echo pause

echo [OK]    Launchers written.

REM ── README ───────────────────────────────────────────────────────────────────
>"dist\uccos\README.txt" (
echo UCC OS — Standalone Build
echo =========================
echo.
echo  HOW TO LAUNCH
echo  -------------
echo  Double-click:  "Run UCC OS.bat"
echo  This opens the full SDL2 GUI with the built-in terminal.
echo.
echo  RUNNING A .uc SCRIPT FROM THE GUI
echo  ----------------------------------
echo    Type into the terminal:
echo      run apps/hello.uc
echo      run apps/counter.uc
echo      run apps/fizzbuzz.uc
echo    (These live in the virtual filesystem — already loaded!)
echo.
echo    Or to run a file from your PC, first use the shell's write command
echo    to copy it in, or use ucc.exe from the command line (see below^).
echo.
echo  RUNNING A .uc SCRIPT FROM THE COMMAND LINE
echo  -------------------------------------------
echo    Open a normal cmd.exe window, cd into this folder, then:
echo      ucc.exe myscript.uc
echo      ucc.exe myscript.uc --dump    (shows bytecode disassembly first^)
echo.
echo    Or drag a .uc file onto  run_script.bat.
echo.
echo  LANGUAGE REFERENCE (quick)
echo  ---------------------------
echo    Variables:   x = 42   name = "Alice"
echo    Print:       print "Hello " + name
echo    Input:       answer = input("Your name? "^)
echo    Arithmetic:  + - * / %%
echo    Comparisons: == != ^< ^> ^<= ^>=
echo    If/else:     if x ^> 5 { print "big" } else { print "small" }
echo    While:       while i ^< 10 { print i   i = i + 1 }
echo    GUI:         window("Title",x,y,w,h^)  drawText(x,y,str^)
echo                 drawRect(x,y,w,h^)        clear(r,g,b^)
echo.
echo  SHELL COMMANDS (in the GUI terminal^)
echo  ---------------------------------------
echo    ls [path]      — list directory
echo    cd ^<path^>      — change directory
echo    run ^<file.uc^>  — run a .uc program
echo    read ^<file^>    — display a file
echo    write ^<file^>   — edit a file
echo    touch ^<file^>   — create empty file
echo    rm ^<file^>      — delete file
echo    mkdir ^<path^>   — make directory
echo    tree [path]    — show file tree
echo    clear          — clear terminal
echo    exit           — quit
)

echo [OK]    README.txt written.

REM ── Done ─────────────────────────────────────────────────────────────────────
echo.
echo ============================================================
echo  BUILD COMPLETE!
echo.
echo  Your standalone folder is ready:
echo    %DIST%\
echo.
echo  To launch UCC OS, just double-click:
echo    %DIST%\Run UCC OS.bat
echo.
echo  You can copy or zip the entire  dist\uccos\  folder
echo  and run it on ANY Windows PC — no MSYS2 needed!
echo ============================================================
echo.
pause
goto :eof

REM ── Helpers ──────────────────────────────────────────────────────────────────
:copyDll
if exist "%UCRT%\bin\%~1" (
    copy /y "%UCRT%\bin\%~1" "%DIST%\%~1" >nul
    echo         + %~1
) else (
    echo [WARN]  %~1 not found — may not be needed on this SDL2 build
)
goto :eof

:copyDllOpt
if exist "%UCRT%\bin\%~1" (
    copy /y "%UCRT%\bin\%~1" "%DIST%\%~1" >nul
    echo         + %~1 (optional)
)
goto :eof
