cmake_minimum_required(VERSION 3.16)

project(sysigner VERSION 0.1.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

add_executable(sysigner main.c)

target_compile_options(sysigner PRIVATE
    $<$<C_COMPILER_ID:GNU,Clang,AppleClang>:-O2 -Wall -Wextra -Wpedantic>
    $<$<C_COMPILER_ID:MSVC>:/W4>
)
