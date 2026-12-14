cmake_minimum_required(VERSION 3.16)

project(ExistOS-Dump-Brige VERSION 0.1.0)

set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(edb
    EDBInterface.cpp
    main.cpp
)

target_include_directories(edb PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(edb PRIVATE -Wall -Wextra -Wpedantic)
