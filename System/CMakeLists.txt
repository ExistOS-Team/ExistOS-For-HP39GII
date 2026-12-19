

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
# The OFF build uses the same Newlib fallback as opt38 (for a hardware A/B).
option(EXISTOS_FAST_SYSTEM_MEMSET "Use the ARM926 System-only word fill/copy" ON)
if(EXISTOS_FAST_SYSTEM_MEMSET)
    list(APPEND SYS_SRCS
        ${CMAKE_CURRENT_SOURCE_DIR}/utils/fast_memset.S
        ${CMAKE_CURRENT_SOURCE_DIR}/utils/fast_memcpy.S
    )
endif()

#add_subdirectory(gb)
#add_subdirectory(emu48)

# Build pruned, hot-ARM-optimized libtommath and Giac CAS directly from source:
# - Replaces legacy precompiled -mthumb -Os archives (and drops unused libgmp.libcpp).
# - Excludes 9 unused heavy desktop/GUI modules (plot3d, tex, help, mathml, cocoa,
#   pari, isom, quater, k_cppsdk), stubbed ABI-safely in CasStubs.cpp.
set(TOMMATH_DIR "${CMAKE_SOURCE_DIR}/Libs/src/libtommath-0.39")
set(TOMMATH_SRCS
    ${TOMMATH_DIR}/bncore.c ${TOMMATH_DIR}/bn_mp_init.c ${TOMMATH_DIR}/bn_mp_clear.c
    ${TOMMATH_DIR}/bn_mp_exch.c ${TOMMATH_DIR}/bn_mp_grow.c ${TOMMATH_DIR}/bn_mp_shrink.c
    ${TOMMATH_DIR}/bn_mp_clamp.c ${TOMMATH_DIR}/bn_mp_zero.c ${TOMMATH_DIR}/bn_mp_set.c
    ${TOMMATH_DIR}/bn_mp_set_int.c ${TOMMATH_DIR}/bn_mp_init_size.c ${TOMMATH_DIR}/bn_mp_copy.c
    ${TOMMATH_DIR}/bn_mp_init_copy.c ${TOMMATH_DIR}/bn_mp_abs.c ${TOMMATH_DIR}/bn_mp_neg.c
    ${TOMMATH_DIR}/bn_mp_cmp_mag.c ${TOMMATH_DIR}/bn_mp_cmp.c ${TOMMATH_DIR}/bn_mp_cmp_d.c
    ${TOMMATH_DIR}/bn_mp_rshd.c ${TOMMATH_DIR}/bn_mp_lshd.c ${TOMMATH_DIR}/bn_mp_mod_2d.c
    ${TOMMATH_DIR}/bn_mp_div_2d.c ${TOMMATH_DIR}/bn_mp_mul_2d.c ${TOMMATH_DIR}/bn_mp_div_2.c
    ${TOMMATH_DIR}/bn_mp_mul_2.c ${TOMMATH_DIR}/bn_s_mp_add.c ${TOMMATH_DIR}/bn_s_mp_sub.c
    ${TOMMATH_DIR}/bn_fast_s_mp_mul_digs.c ${TOMMATH_DIR}/bn_s_mp_mul_digs.c
    ${TOMMATH_DIR}/bn_fast_s_mp_mul_high_digs.c ${TOMMATH_DIR}/bn_s_mp_mul_high_digs.c
    ${TOMMATH_DIR}/bn_fast_s_mp_sqr.c ${TOMMATH_DIR}/bn_s_mp_sqr.c
    ${TOMMATH_DIR}/bn_mp_add.c ${TOMMATH_DIR}/bn_mp_sub.c ${TOMMATH_DIR}/bn_mp_karatsuba_mul.c
    ${TOMMATH_DIR}/bn_mp_mul.c ${TOMMATH_DIR}/bn_mp_karatsuba_sqr.c ${TOMMATH_DIR}/bn_mp_sqr.c
    ${TOMMATH_DIR}/bn_mp_div.c ${TOMMATH_DIR}/bn_mp_mod.c ${TOMMATH_DIR}/bn_mp_add_d.c
    ${TOMMATH_DIR}/bn_mp_sub_d.c ${TOMMATH_DIR}/bn_mp_mul_d.c ${TOMMATH_DIR}/bn_mp_div_d.c
    ${TOMMATH_DIR}/bn_mp_mod_d.c ${TOMMATH_DIR}/bn_mp_expt_d.c ${TOMMATH_DIR}/bn_mp_addmod.c
    ${TOMMATH_DIR}/bn_mp_submod.c ${TOMMATH_DIR}/bn_mp_mulmod.c ${TOMMATH_DIR}/bn_mp_sqrmod.c
    ${TOMMATH_DIR}/bn_mp_gcd.c ${TOMMATH_DIR}/bn_mp_lcm.c ${TOMMATH_DIR}/bn_fast_mp_invmod.c
    ${TOMMATH_DIR}/bn_mp_invmod.c ${TOMMATH_DIR}/bn_mp_reduce.c ${TOMMATH_DIR}/bn_mp_montgomery_setup.c
    ${TOMMATH_DIR}/bn_fast_mp_montgomery_reduce.c ${TOMMATH_DIR}/bn_mp_montgomery_reduce.c
    ${TOMMATH_DIR}/bn_mp_exptmod_fast.c ${TOMMATH_DIR}/bn_mp_exptmod.c ${TOMMATH_DIR}/bn_mp_2expt.c
    ${TOMMATH_DIR}/bn_mp_n_root.c ${TOMMATH_DIR}/bn_mp_jacobi.c ${TOMMATH_DIR}/bn_reverse.c
    ${TOMMATH_DIR}/bn_mp_count_bits.c ${TOMMATH_DIR}/bn_mp_read_unsigned_bin.c
    ${TOMMATH_DIR}/bn_mp_read_signed_bin.c ${TOMMATH_DIR}/bn_mp_to_unsigned_bin.c
    ${TOMMATH_DIR}/bn_mp_to_signed_bin.c ${TOMMATH_DIR}/bn_mp_unsigned_bin_size.c
    ${TOMMATH_DIR}/bn_mp_signed_bin_size.c ${TOMMATH_DIR}/bn_mp_xor.c ${TOMMATH_DIR}/bn_mp_and.c
    ${TOMMATH_DIR}/bn_mp_or.c ${TOMMATH_DIR}/bn_mp_rand.c
    ${TOMMATH_DIR}/bn_mp_montgomery_calc_normalization.c ${TOMMATH_DIR}/bn_mp_prime_is_divisible.c
    ${TOMMATH_DIR}/bn_prime_tab.c ${TOMMATH_DIR}/bn_mp_prime_fermat.c
    ${TOMMATH_DIR}/bn_mp_prime_miller_rabin.c ${TOMMATH_DIR}/bn_mp_prime_is_prime.c
    ${TOMMATH_DIR}/bn_mp_prime_next_prime.c ${TOMMATH_DIR}/bn_mp_dr_reduce.c
    ${TOMMATH_DIR}/bn_mp_dr_is_modulus.c ${TOMMATH_DIR}/bn_mp_dr_setup.c
    ${TOMMATH_DIR}/bn_mp_reduce_setup.c ${TOMMATH_DIR}/bn_mp_toom_mul.c ${TOMMATH_DIR}/bn_mp_toom_sqr.c
    ${TOMMATH_DIR}/bn_mp_div_3.c ${TOMMATH_DIR}/bn_s_mp_exptmod.c ${TOMMATH_DIR}/bn_mp_reduce_2k.c
    ${TOMMATH_DIR}/bn_mp_reduce_is_2k.c ${TOMMATH_DIR}/bn_mp_reduce_2k_setup.c
    ${TOMMATH_DIR}/bn_mp_reduce_2k_l.c ${TOMMATH_DIR}/bn_mp_reduce_is_2k_l.c
    ${TOMMATH_DIR}/bn_mp_reduce_2k_setup_l.c ${TOMMATH_DIR}/bn_mp_radix_smap.c
    ${TOMMATH_DIR}/bn_mp_read_radix.c ${TOMMATH_DIR}/bn_mp_toradix.c ${TOMMATH_DIR}/bn_mp_radix_size.c
    ${TOMMATH_DIR}/bn_mp_fread.c ${TOMMATH_DIR}/bn_mp_fwrite.c ${TOMMATH_DIR}/bn_mp_cnt_lsb.c
    ${TOMMATH_DIR}/bn_error.c ${TOMMATH_DIR}/bn_mp_init_multi.c ${TOMMATH_DIR}/bn_mp_clear_multi.c
    ${TOMMATH_DIR}/bn_mp_exteuclid.c ${TOMMATH_DIR}/bn_mp_toradix_n.c
    ${TOMMATH_DIR}/bn_mp_prime_random_ex.c ${TOMMATH_DIR}/bn_mp_get_int.c ${TOMMATH_DIR}/bn_mp_sqrt.c
    ${TOMMATH_DIR}/bn_mp_is_square.c ${TOMMATH_DIR}/bn_mp_init_set.c ${TOMMATH_DIR}/bn_mp_init_set_int.c
    ${TOMMATH_DIR}/bn_mp_invmod_slow.c ${TOMMATH_DIR}/bn_mp_prime_rabin_miller_trials.c
    ${TOMMATH_DIR}/bn_mp_to_signed_bin_n.c ${TOMMATH_DIR}/bn_mp_to_unsigned_bin_n.c
)
add_library(tommath_hp39 STATIC ${TOMMATH_SRCS})
target_include_directories(tommath_hp39 PRIVATE ${TOMMATH_DIR})
target_compile_options(tommath_hp39 PRIVATE
    -O2 -marm -mthumb-interwork -mtune=arm926ej-s -mcpu=arm926ej-s -mlittle-endian
    -mfloat-abi=soft --specs=nano.specs -fomit-frame-pointer -ffunction-sections -fdata-sections -w
)

set(KHICAS_DIR "${CMAKE_SOURCE_DIR}/Libs/src/khicas")
set(GIAC_CAS_SRCS
    ${KHICAS_DIR}/symbolic.cc
    ${KHICAS_DIR}/unary.cc
    ${KHICAS_DIR}/identificateur.cc
    ${KHICAS_DIR}/index.cc
    ${KHICAS_DIR}/tinymt32.cc
    ${KHICAS_DIR}/gen.cc
    ${KHICAS_DIR}/vecteur.cc
    ${KHICAS_DIR}/gausspol.cc
    ${KHICAS_DIR}/sym2poly.cc
    ${KHICAS_DIR}/modpoly.cc
    ${KHICAS_DIR}/subst.cc
    ${KHICAS_DIR}/global.cc
    ${KHICAS_DIR}/input_lexer.cc
    ${KHICAS_DIR}/input_parser.cc
    ${KHICAS_DIR}/threaded.cc
    ${KHICAS_DIR}/maple.cc
    ${KHICAS_DIR}/ti89.cc
    ${KHICAS_DIR}/moyal.cc
    ${KHICAS_DIR}/misc.cc
    ${KHICAS_DIR}/permu.cc
    ${KHICAS_DIR}/desolve.cc
    ${KHICAS_DIR}/modfactor.cc
    ${KHICAS_DIR}/ezgcd.cc
    ${KHICAS_DIR}/derive.cc
    ${KHICAS_DIR}/solve.cc
    ${KHICAS_DIR}/intg.cc
    ${KHICAS_DIR}/intgab.cc
    ${KHICAS_DIR}/risch.cc
    ${KHICAS_DIR}/lin.cc
    ${KHICAS_DIR}/series.cc
    ${KHICAS_DIR}/sparse.cc
    ${KHICAS_DIR}/csturm.cc
    ${KHICAS_DIR}/ifactor.cc
    ${KHICAS_DIR}/alg_ext.cc
    ${KHICAS_DIR}/gauss.cc
    ${KHICAS_DIR}/plot.cc
    ${KHICAS_DIR}/rpn.cc
    ${KHICAS_DIR}/prog.cc
    ${KHICAS_DIR}/usual.cc
    ${KHICAS_DIR}/first.cc
)
# The short positive sqrt shortcut certifies legacy display using this
# libm's audited binary64 sqrt. Other libm builds keep the old stream.
option(HP39_ENABLE_AUDITED_SQRT_STREAM "Enable the validated medium sqrt stream shortcut" OFF)
set(_hp39_sqrt_audited FALSE)
if(HP39_ENABLE_AUDITED_SQRT_STREAM AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND
   CMAKE_OBJDUMP AND
   (CMAKE_CXX_COMPILER_VERSION VERSION_EQUAL "10.3.1" OR
    CMAKE_CXX_COMPILER_VERSION VERSION_EQUAL "14.2.1"))
    separate_arguments(_hp39_cxx_flags NATIVE_COMMAND "${CMAKE_CXX_FLAGS}")
    execute_process(
        COMMAND "${CMAKE_CXX_COMPILER}" ${_hp39_cxx_flags}
                --specs=nano.specs -print-file-name=libm.a
        RESULT_VARIABLE _hp39_libm_status
        OUTPUT_VARIABLE _hp39_libm_path
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET)
    if(_hp39_libm_status EQUAL 0 AND IS_ABSOLUTE "${_hp39_libm_path}" AND
       EXISTS "${_hp39_libm_path}")
        file(SHA256 "${_hp39_libm_path}" _hp39_libm_sha)
        if(_hp39_libm_sha STREQUAL "cb6b95f46fa9c81018c5dbc3f77748e8dfb516195c272eae07d16bfaa9fa5567" OR
           _hp39_libm_sha STREQUAL "76b07f749a700a8aa696b65f35ce730e4528ec076dcaee92490b26eac3ee358a")
            set(_hp39_sqrt_audited TRUE)
            set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_hp39_libm_path}")
            set_property(SOURCE "${KHICAS_DIR}/intg.cc" APPEND PROPERTY
                         COMPILE_DEFINITIONS HP39_AUDITED_SQRT_STREAM)
            set_property(SOURCE "${KHICAS_DIR}/intg.cc" APPEND PROPERTY COMPILE_OPTIONS
                         -fno-fast-math -fno-unsafe-math-optimizations -ffp-contract=off)
        endif()
    endif()
endif()
if(HP39_ENABLE_AUDITED_SQRT_STREAM AND NOT _hp39_sqrt_audited)
    message(STATUS "Medium sqrt shortcut disabled: legacy toolchain not audited")
endif()

add_library(giac_cas STATIC ${GIAC_CAS_SRCS})
target_include_directories(giac_cas SYSTEM PRIVATE ${TOMMATH_DIR} ${KHICAS_DIR})
target_compile_options(giac_cas PRIVATE
    -Os
    -mtune=arm926ej-s
    -mcpu=arm926ej-s
    -mlittle-endian
    -mfloat-abi=soft
    -mthumb
    -mthumb-interwork
    --specs=nano.specs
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
    -fno-ipa-sra
    -Wno-psabi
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
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/CalcNaturalEdit.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/CalcNaturalView.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/CalcApp.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/surface/SurfaceApp.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/python/PythonApp.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/CalcCatalog.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/CalcPretty.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/CalcStorage.cpp
)

# These profiles are tied to matching GCC versions. Unmeasured
# toolchains use the original VM and unmodified linker script by default.
set(_hp39_profile_known OFF)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND
   CMAKE_C_COMPILER_ID STREQUAL "GNU" AND
   CMAKE_C_COMPILER_VERSION VERSION_EQUAL "${CMAKE_CXX_COMPILER_VERSION}" AND
   (CMAKE_CXX_COMPILER_VERSION VERSION_EQUAL "10.3.1" OR
    CMAKE_CXX_COMPILER_VERSION VERSION_EQUAL "14.2.1"))
    set(_hp39_profile_known ON)
endif()
add_subdirectory(third_party/micropython)
add_executable(sys.elf ${SYS_SRCS} $<TARGET_OBJECTS:calc_engine>)
target_compile_definitions(sys.elf PRIVATE EXISTOS_UI_ZH=1)
if(_hp39_profile_known)
    # Stamp intended metadata explicitly for these measured GNU ARM linkers.
    target_link_options(sys.elf PRIVATE "LINKER:-z,noexecstack")
endif()

option(HP39_TIMING_CARD "Expose last successful Calc worker milliseconds in Apps Info (diagnostic build only)" OFF)
if(HP39_TIMING_CARD)
    target_compile_definitions(sys.elf PRIVATE HP39_TIMING_CARD=1)
endif()
option(HP39_TEXT6 "Stream packed 6px text rows in A32 on measured ARM926 builds" OFF)
if(HP39_TEXT6)
    if(NOT _hp39_profile_known)
        message(FATAL_ERROR "HP39_TEXT6 requires a measured GNU ARM toolchain")
    endif()
    target_compile_definitions(sys.elf PRIVATE HP39_TEXT6=1)
endif()

set(LINKER_SCRIPT "${CMAKE_SOURCE_DIR}/Script/sys_ld.script")
# The balanced .text order comes from 60 calculations and six UI traces.
# Enabling it never enables a different integral path or a Loader option.
option(HP39_PROFILE_VROM "Use the measured System function order" ${_hp39_profile_known})
option(HP39_PROFILE_VROM_OPT55 "Use the older opt55 order instead of the balanced one" OFF)
option(HP39_DIRECT_BLX "System-only ARMv5 direct interworking trial" OFF)
if(HP39_PROFILE_VROM_OPT55 AND NOT HP39_PROFILE_VROM)
    message(FATAL_ERROR "HP39_PROFILE_VROM_OPT55 needs HP39_PROFILE_VROM=ON")
endif()
if(HP39_DIRECT_BLX)
    if(NOT _hp39_profile_known)
        message(FATAL_ERROR "HP39_DIRECT_BLX requires a measured GNU ARM toolchain")
    endif()
    # The explicit ARM entry veneer preserves _sys_entry at +16 and the
    # Tier-1 symbol positions. This macro is private to the startup object.
    set_property(SOURCE ${CMAKE_CURRENT_SOURCE_DIR}/core/sys_startup.S
        APPEND PROPERTY COMPILE_DEFINITIONS HP39_DIRECT_BLX)
    target_link_options(sys.elf PRIVATE "LINKER:--use-blx")
endif()
option(HP39_PROFILE_VM "Use the measured fast MicroPython function order" ${_hp39_profile_known})
if(HP39_PROFILE_VROM OR (HP39_FAST_VM AND HP39_PROFILE_VM))
    if(NOT _hp39_profile_known)
        message(FATAL_ERROR "Unknown VROM profile; disable HP39_PROFILE_VROM and HP39_PROFILE_VM")
    endif()
    string(REGEX MATCH "^[0-9]+" _profile_gcc "${CMAKE_CXX_COMPILER_VERSION}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${LINKER_SCRIPT}")
    file(READ "${LINKER_SCRIPT}" _script)
    # Only .text selectors. Keep tier 1 and the page-aligned division
    # kernel intact. Builds never train on local files or run an emulator.
    if(HP39_PROFILE_VROM)
        if(HP39_PROFILE_VROM_OPT55)
            set(_profile_file "${CMAKE_SOURCE_DIR}/Script/vrom-opt55-gcc${_profile_gcc}.ld")
        else()
            set(_profile_file "${CMAKE_SOURCE_DIR}/Script/vrom-gcc${_profile_gcc}.ld")
        endif()
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_profile_file}")
        file(READ "${_profile_file}" _profile)
        set(_anchor "/* High-frequency small")
        string(FIND "${_script}" "${_anchor}" _index)
        if(_index LESS 0 OR _profile STREQUAL "")
            message(FATAL_ERROR "Update the VROM layout profile and check the pinned area")
        endif()
        string(REPLACE "${_anchor}" "${_profile}${_anchor}" _script "${_script}")
        message(STATUS "System .text profile: ${_profile_file}")
    endif()
    # This archive already follows the rest of the image. Distribute
    # its frequently co-executed functions within that same final region,
    # leaving other firmware code and constant order alone.
    if(HP39_FAST_VM AND HP39_PROFILE_VM)
        if(HP39_SCRIPT_CORE_ACTIVE)
            set(_vm_file "${CMAKE_SOURCE_DIR}/Script/python-core-gcc${_profile_gcc}.ld")
        else()
            set(_vm_file "${CMAKE_SOURCE_DIR}/Script/python-gcc${_profile_gcc}.ld")
        endif()
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_vm_file}")
        file(READ "${_vm_file}" _vm_profile)
        set(_vm_anchor "*(.text .text.* .gnu.linkonce.t.*)")
        string(FIND "${_script}" "${_vm_anchor}" _vm_index)
        if(_vm_index LESS 0 OR _vm_profile STREQUAL "")
            message(FATAL_ERROR "Update Python VROM selectors or set HP39_PROFILE_VM=OFF")
        endif()
        string(REPLACE "${_vm_anchor}"
               "EXCLUDE_FILE (*libmicropython_hp39.a:*) ${_vm_anchor}\n${_vm_profile}        ${_vm_anchor}"
               _script "${_script}")
        message(STATUS "MicroPython .text profile: ${_vm_file}")
    endif()
    set(LINKER_SCRIPT "${CMAKE_CURRENT_BINARY_DIR}/sys_profile.script")
    file(GENERATE OUTPUT "${LINKER_SCRIPT}" CONTENT "${_script}")
endif()
target_link_options(sys.elf PRIVATE
    --specs=nano.specs
    -nostartfiles
    "LINKER:-T,${LINKER_SCRIPT}"
    "LINKER:--gc-sections"
    # Share ARM/Thumb interworking veneers across 1 MiB groups. This changes
    # only linker-generated System stubs, not the Boot ABI or instruction set.
    "LINKER:--stub-group-size=1048576"
    "LINKER:-Map=${CMAKE_CURRENT_BINARY_DIR}/sys.map"
    "LINKER:-u,_printf_float"
    "LINKER:-u,_scanf_float")
set_property(TARGET sys.elf APPEND PROPERTY LINK_DEPENDS
    "${LINKER_SCRIPT}")

# Keep ARM-mode assembly / 16-bit SWI / CPSR-access files in ARM mode
set_source_files_properties(
    ${CMAKE_CURRENT_SOURCE_DIR}/core/sys_startup.S
    ./utils/sys_llapi.c
    ./crush/CrashLog.c
    ./kernel/scheduler/freertos/port/port.c
    ./kernel/scheduler/freertos/port/portISR.c
    PROPERTIES COMPILE_OPTIONS "-marm;-mthumb-interwork"
)

# Compile ultra-hot System kernel, allocator lock, and 2D math typesetter in ARM -O2
set_source_files_properties(
    ./core/SysIRQ.c
    ./utils/newlib_stub.c
    ./kernel/scheduler/freertos/core/tasks.c
    ./kernel/scheduler/freertos/core/queue.c
    ./kernel/scheduler/freertos/core/list.c
    ./kernel/scheduler/freertos/memory/memMang.c
    PROPERTIES COMPILE_OPTIONS "-marm;-mthumb-interwork;-O2"
)

# Keep the pixel painter at -O2 (in CalcPretty.cpp). The larger typesetter
# parser/cold layout cases use compact ARM code. Both toolchains are replayed.
set_source_files_properties(${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/CalcPretty.cpp
    PROPERTIES COMPILE_OPTIONS "-marm;-mthumb-interwork;-Os")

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
    giac_cas
    tommath_hp39
    micropython_hp39
    -lstdc++_nano
    -lc_nano
    -lm
    -lgcc
    -Wl,--end-group
)

if(_hp39_sqrt_audited)
    add_custom_command(TARGET sys.elf POST_BUILD
        COMMAND "${CMAKE_COMMAND}" "-DLIBM_EXPECTED=${_hp39_libm_path}"
                "-DLIBM_SHA_EXPECTED=${_hp39_libm_sha}"
                "-DLINK_MAP=${CMAKE_CURRENT_BINARY_DIR}/sys.map"
                "-DELF=$<TARGET_FILE:sys.elf>"
                "-DOBJDUMP=${CMAKE_OBJDUMP}"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/VerifySqrtStream.cmake"
        VERBATIM)
endif()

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
