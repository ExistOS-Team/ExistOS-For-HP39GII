

include_directories(./)
include_directories(./core)
include_directories(./drivers)
include_directories(./graphics)
include_directories(./utils)
include_directories(./kernel/scheduler/freertos/core)
include_directories(./kernel/scheduler/freertos/port)
include_directories(./third_party/freertos/include)

include_directories(./filesystem)
include_directories(./filesystem/fatfs)
#include_directories(./filesystem/littlefs) 



#include_directories(./KLib/lvgl)

#include_directories(${CMAKE_SOURCE_DIR}/Libs/src/micropython-master/)
#include_directories(${CMAKE_SOURCE_DIR}/Libs/src/micropython-master/ports/eoslib)
#include_directories(${CMAKE_SOURCE_DIR}/Libs/src/micropython-master/ports/eoslib/build)
include_directories(${CMAKE_SOURCE_DIR}/Libs/src/libtommath-0.39/)
include_directories(${CMAKE_SOURCE_DIR}/Libs/src/khicas/)
include_directories(${CMAKE_SOURCE_DIR}/Libs/src/gmp/include/)


aux_source_directory(./core                                          SYS_SRCS)
aux_source_directory(./drivers                                       SYS_SRCS)
aux_source_directory(./graphics                                      SYS_SRCS)
aux_source_directory(./utils                                         SYS_SRCS)
aux_source_directory(./kernel/scheduler/freertos/core                SYS_SRCS)
aux_source_directory(./kernel/scheduler/freertos/port                SYS_SRCS)
aux_source_directory(./kernel/scheduler/freertos/memory              SYS_SRCS)
aux_source_directory(./filesystem                                    SYS_SRCS)
aux_source_directory(./filesystem/fatfs                              SYS_SRCS)
#aux_source_directory(./filesystem/littlefs                          SYS_SRCS)
aux_source_directory(./crush                                         SYS_SRCS)
list(APPEND SYS_SRCS ${CMAKE_CURRENT_SOURCE_DIR}/core/sys_startup.S)

#add_subdirectory(gb)
#add_subdirectory(KLib)
#add_subdirectory(emu48)

# Compile Giac's input_parser.cc with HP39 YYINITDEPTH=200 (2.4 KB stack frame
# instead of the 40.5 KB desktop YYINITDEPTH=4000 copy baked into libcas.libcpp).
# Linking this OBJECT library directly into sys.elf defines giac_yyparse before
# libcas.libcpp is scanned, cleanly overriding input_parser.o without mutating
# the precompiled archive.
add_library(giac_parser_hp39 OBJECT
    ${CMAKE_SOURCE_DIR}/Libs/src/khicas/input_parser.cc
)
target_include_directories(giac_parser_hp39 PRIVATE
    ${CMAKE_SOURCE_DIR}/Libs/src/libtommath-0.39
    ${CMAKE_SOURCE_DIR}/Libs/src/khicas
)
target_compile_options(giac_parser_hp39 PRIVATE
    -Os
    -mtune=arm926ej-s
    -mcpu=arm926ej-s
    -mlittle-endian
    -mfloat-abi=soft
    -mthumb
    -mthumb-interwork
    -std=c++11
    -fpermissive
    -fno-use-cxa-atexit
    -fno-strict-aliasing
    -fno-rtti
    -fno-exceptions
    -DHP39
    -DKHICAS
    -DHAVE_CONFIG_H
    -ffunction-sections
    -fdata-sections
    -w
)

# Native Calc CAS & 2D RPN plotter engine + Giac stubs (compiled with exact Giac C++11/KHICAS ABI)
add_library(calc_engine OBJECT
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/CalcEngine.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/CasStubs.cpp
)
target_include_directories(calc_engine PRIVATE
    ${CMAKE_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/core
    ${CMAKE_CURRENT_SOURCE_DIR}/drivers
    ${CMAKE_CURRENT_SOURCE_DIR}/graphics
    ${CMAKE_CURRENT_SOURCE_DIR}/utils
    ${CMAKE_CURRENT_SOURCE_DIR}/filesystem
    ${CMAKE_CURRENT_SOURCE_DIR}/filesystem/fatfs
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc
    ${CMAKE_CURRENT_SOURCE_DIR}/kernel/scheduler/freertos/core
    ${CMAKE_CURRENT_SOURCE_DIR}/kernel/scheduler/freertos/port
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/freertos/include
)
target_include_directories(calc_engine SYSTEM PRIVATE
    ${CMAKE_SOURCE_DIR}/Libs/src/libtommath-0.39
    ${CMAKE_SOURCE_DIR}/Libs/src/khicas
    ${CMAKE_SOURCE_DIR}/Libs/src/gmp/include
)
target_compile_options(calc_engine PRIVATE
    -Os
    -mtune=arm926ej-s
    -mcpu=arm926ej-s
    -mlittle-endian
    -mfloat-abi=soft
    -mthumb
    -mthumb-interwork
    --specs=nano.specs
    -std=c++11
    -fno-use-cxa-atexit
    -fno-strict-aliasing
    -fno-rtti
    -fno-exceptions
    -ffunction-sections
    -fdata-sections
    -DHP39
    -DKHICAS
    -DHAVE_CONFIG_H
)

list(APPEND SYS_SRCS
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/CalcApp.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/CalcCatalog.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/CalcPretty.cpp
)

add_executable(sys.elf ${SYS_SRCS} $<TARGET_OBJECTS:giac_parser_hp39> $<TARGET_OBJECTS:calc_engine>)

set(LINKER_SCRIPT "${CMAKE_SOURCE_DIR}/Script/sys_ld.script")
set(FONT_DIR "${CMAKE_SOURCE_DIR}/fonts")
target_link_options(sys.elf PRIVATE
    --specs=nano.specs
    -nostartfiles
    "LINKER:-L,${FONT_DIR}"
    "LINKER:-T,${LINKER_SCRIPT}"
    "LINKER:--gc-sections"
    "LINKER:-u,_printf_float"
    "LINKER:-u,_scanf_float")
set_property(TARGET sys.elf APPEND PROPERTY LINK_DEPENDS
    "${LINKER_SCRIPT}" "${FONT_DIR}/fonts_hzk16s.ld")

# Keep ARM-mode assembly / 16-bit SWI / CPSR-access files in ARM mode
set_source_files_properties(
    ${CMAKE_CURRENT_SOURCE_DIR}/core/sys_startup.S
    ./utils/sys_llapi.c
    ./crush/CrashLog.c
    ./kernel/scheduler/freertos/port/port.c
    ./kernel/scheduler/freertos/port/portISR.c
    PROPERTIES COMPILE_OPTIONS "-marm;-mthumb-interwork"
)

target_compile_options(sys.elf PRIVATE
    -mtune=arm926ej-s
    -mcpu=arm926ej-s
    -mlittle-endian
    -mfloat-abi=soft
    -mthumb
    -mthumb-interwork
    --specs=nano.specs
    -Os
    -pipe
    -DHP39
    -ffunction-sections
    -fdata-sections
    -fno-exceptions
    $<$<COMPILE_LANGUAGE:CXX>:-fno-rtti>
    $<$<COMPILE_LANGUAGE:CXX>:-fno-use-cxa-atexit>
)

target_link_libraries(sys.elf
    -Wl,--start-group
    ${CMAKE_SOURCE_DIR}/Libs/libcas.libcpp
    ${CMAKE_SOURCE_DIR}/Libs/libtommath.libcpp
    ${CMAKE_SOURCE_DIR}/Libs/libgmp.libcpp
    -lstdc++_nano
    -lc_nano
    -lm
    -lgcc
    -Wl,--end-group
)

# build time in UTC ISO 8601
FILE (WRITE ${CMAKE_BINARY_DIR}/timestamp.cmake "STRING(TIMESTAMP TIMEZ UTC)\n")
FILE (APPEND ${CMAKE_BINARY_DIR}/timestamp.cmake "FILE(WRITE timestamp.h \"#ifndef TIMESTAMP_H\\n\")\n")
FILE (APPEND ${CMAKE_BINARY_DIR}/timestamp.cmake "FILE(APPEND timestamp.h \"#define TIMESTAMP_H\\n\\n\")\n")
FILE (APPEND ${CMAKE_BINARY_DIR}/timestamp.cmake "FILE(APPEND timestamp.h \"#define _TIMEZ_ \\\"\${TIMEZ}\\\"\\n\\n\")\n")
FILE (APPEND ${CMAKE_BINARY_DIR}/timestamp.cmake "FILE(APPEND timestamp.h \"#endif // TIMESTAMP_H\\n\")\n")

ADD_CUSTOM_TARGET (
    timestamp
    COMMAND ${CMAKE_COMMAND} -P ${CMAKE_BINARY_DIR}/timestamp.cmake
    DEPENDS ${CMAKE_BINARY_DIR}/timestamp.cmake)

include_directories(${CMAKE_CURRENT_BINARY_DIR})
add_dependencies(sys.elf timestamp)

add_custom_command(TARGET sys.elf  POST_BUILD
    COMMAND arm-none-eabi-size ${CMAKE_CURRENT_BINARY_DIR}/sys.elf 
    )

add_custom_target(
  ExistOS.sys ALL
  COMMAND ${CMAKE_OBJCOPY} -I elf32-little -O binary -R .note -R .comment -S ${CMAKE_CURRENT_BINARY_DIR}/sys.elf ${CMAKE_CURRENT_BINARY_DIR}/ExistOS.sys 
  COMMAND ${CMAKE_NM} -n ${CMAKE_CURRENT_BINARY_DIR}/sys.elf > ${CMAKE_CURRENT_BINARY_DIR}/sys_symtab.txt 
  COMMAND ${CMAKE_SOURCE_DIR}/tools/sysigner ${CMAKE_CURRENT_BINARY_DIR}/sys_symtab.txt ${CMAKE_CURRENT_BINARY_DIR}/ExistOS.sys 
  DEPENDS sys.elf 
  )

  add_custom_target(
    edb_flash_sys 
    COMMAND ${CMAKE_SOURCE_DIR}/tools/edb -r -s -f ${CMAKE_CURRENT_BINARY_DIR}/ExistOS.sys 1984
    DEPENDS ExistOS.sys
    )

add_dependencies(edb_flash_sys timestamp)
