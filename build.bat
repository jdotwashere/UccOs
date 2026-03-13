@echo off
REM ============================================================
REM  build.bat  —  UCC OS build script  (MSYS2 UCRT64)
REM
REM  Run this from the MSYS2 UCRT64 shell or a cmd window where
REM  g++ is already on PATH (the MSYS2 UCRT64 g++ is required).
REM
REM  Targets:
REM    build.bat          builds uccos.exe  (full GUI OS)
REM    build.bat runner   builds ucc.exe    (standalone .uc runner)
REM    build.bat all      builds both
REM    build.bat clean    removes all .exe files
REM ============================================================

setlocal

set CXX=g++
set STD=-std=c++17
set OPT=-O2
set WARN=-Wall -Wextra
set IFLAGS=-Iinclude -I/ucrt64/include/SDL2
set LFLAGS=-L/ucrt64/lib -lmingw32 -lSDL2main -lSDL2 -lSDL2_ttf -pthread

set COMMON_SRC=src\lexer.cpp src\parser.cpp src\compiler.cpp src\vm.cpp src\vfs.cpp src\shell.cpp
set GUI_SRC=src\uccos_main.cpp src\graphics.cpp src\window.cpp
set RUNNER_SRC=src\main.cpp

REM ── Parse argument ───────────────────────────────────────────
set TARGET=%1
if "%TARGET%"=="" set TARGET=os

if "%TARGET%"=="clean" goto :clean
if "%TARGET%"=="runner" goto :runner
if "%TARGET%"=="all" goto :all
if "%TARGET%"=="os" goto :os

echo Unknown target: %TARGET%
echo Usage: build.bat [os^|runner^|all^|clean]
exit /b 1

REM ── uccos.exe (full SDL GUI OS) ───────────────────────────────
:os
echo [BUILD] uccos.exe ...
%CXX% %STD% %OPT% %WARN% %IFLAGS% ^
    %GUI_SRC% %COMMON_SRC% ^
    %LFLAGS% ^
    -o uccos.exe
if errorlevel 1 ( echo [FAIL] uccos.exe & exit /b 1 )
echo [OK]   uccos.exe
goto :eof

REM ── ucc.exe (standalone command-line runner) ──────────────────
:runner
echo [BUILD] ucc.exe ...
%CXX% %STD% %OPT% %WARN% -Iinclude ^
    %RUNNER_SRC% %COMMON_SRC% ^
    -pthread ^
    -o ucc.exe
if errorlevel 1 ( echo [FAIL] ucc.exe & exit /b 1 )
echo [OK]   ucc.exe
goto :eof

REM ── both ──────────────────────────────────────────────────────
:all
call :os
call :runner
goto :eof

REM ── clean ─────────────────────────────────────────────────────
:clean
echo [CLEAN] removing uccos.exe ucc.exe
if exist uccos.exe del uccos.exe
if exist ucc.exe   del ucc.exe
echo [OK]   clean
goto :eof
