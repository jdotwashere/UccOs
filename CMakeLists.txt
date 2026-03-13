cmake_minimum_required(VERSION 3.16)
project(ucc VERSION 1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
include_directories(include)

set(VM_SOURCES
    src/lexer.cpp src/parser.cpp src/compiler.cpp src/vm.cpp)

# standalone ucc runner
add_executable(ucc src/main.cpp ${VM_SOURCES})
target_compile_options(ucc PRIVATE -Wall -Wextra)

# UCC OS
add_executable(uccos src/uccos_main.cpp src/vfs.cpp src/shell.cpp ${VM_SOURCES})
target_compile_options(uccos PRIVATE -Wall -Wextra)

install(TARGETS ucc uccos DESTINATION bin)
