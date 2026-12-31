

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
    -Os -mthumb -mthumb-interwork -mtune=arm926ej-s -mcpu=arm926ej-s -mlittle-endian
    -mfloat-abi=soft --specs=nano.specs -fomit-frame-pointer -ffunction-sections -fdata-sections -w
)
set_source_files_properties(
    ${TOMMATH_DIR}/bn_fast_s_mp_mul_digs.c
    ${TOMMATH_DIR}/bn_fast_s_mp_sqr.c
    ${TOMMATH_DIR}/bn_s_mp_add.c
    ${TOMMATH_DIR}/bn_s_mp_sub.c
    PROPERTIES COMPILE_OPTIONS "-O2;-marm;-mthumb-interwork"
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
# Only discard imperative rasterization if the same active sink used by
# CasStubs consumes no pixels. Never discard symbolic objects or native draws.
option(HP39_LEGACY_RASTER_DISPATCH "Use immediate raster sink capability" ON)
option(HP39_SPARSE_TRACE_WORKSPACE "Tile implicit-curve trace origin records" ON)
# Only our two translation units include this generated capability header.
# Changing the backend must not force a rebuild of the entire CAS.
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/hp39_giac_plot_config.h" CONTENT
"#pragma once
#define HP39_DISPATCH_LEGACY_RASTER $<BOOL:${HP39_LEGACY_RASTER_DISPATCH}>
#define HP39_SPARSE_TRACE_WORKSPACE $<BOOL:${HP39_SPARSE_TRACE_WORKSPACE}>
")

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
    -DHP39_NO_STDIOSTREAM
    -DNDEBUG
    -ffunction-sections
    -fdata-sections
    -Wno-psabi
    -w
)

# The HP39 native message shim is an identity for valid C strings. Preserve
# visible warning/print streams; only literal gettext round-trips are folded.
target_compile_definitions(giac_cas PRIVATE HP39_INLINE_CATALOG_IDENTITY=1)
option(HP39_GIAC_PARTITION_LTO "Use audited size-oriented LTO for the portable part of Giac" ON)
# OFF = original IR output; SECTIONS = recover function/data GC and the old
# VROM selectivity; COACCESS additionally orders audited Giac sections below UI.
set(HP39_GIAC_COLD_PROFILE "OFF" CACHE STRING "Giac cold locality A/B/C: OFF, SECTIONS, or COACCESS")
set_property(CACHE HP39_GIAC_COLD_PROFILE PROPERTY STRINGS OFF SECTIONS COACCESS)
if(NOT HP39_GIAC_COLD_PROFILE MATCHES "^(OFF|SECTIONS|COACCESS)$")
    message(FATAL_ERROR "Unknown HP39_GIAC_COLD_PROFILE: ${HP39_GIAC_COLD_PROFILE}")
endif()
set(_hp39_giac_ipo FALSE)
if(HP39_GIAC_PARTITION_LTO AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND
   (CMAKE_CXX_COMPILER_VERSION VERSION_EQUAL "10.3.1" OR CMAKE_CXX_COMPILER_VERSION VERSION_EQUAL "14.2.1"))
    # CMake selects gcc-ar/gcc-ranlib so the archive contains a real plugin index.
    set_property(TARGET giac_cas PROPERTY INTERPROCEDURAL_OPTIMIZATION TRUE)
    set(_hp39_giac_ipo TRUE)
    target_compile_options(giac_cas PRIVATE -fipa-sra -fipa-icf -fmerge-all-constants)
    if(CMAKE_CXX_COMPILER_VERSION VERSION_GREATER_EQUAL "12")
        target_compile_options(giac_cas PRIVATE -Oz)
    endif()
endif()

# Native Calc CAS & 2D RPN plotter engine + Giac stubs (compiled with exact Giac C++11/KHICAS ABI)
add_library(calc_engine OBJECT
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/CalcEngine.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/CasStubs.cpp
    # Keep CalcEngine first, so its shared Giac inline functions retain the R11 hot owner.
    applications/user/sheet/SheetCas.cpp
)
# Fold only the compatibility backends into Giac; CalcEngine stays native.
# Its observable console and replaceable allocation APIs retain native boundaries.
if(_hp39_giac_ipo)
    set_property(SOURCE
        "${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/CasStubs.cpp"
        APPEND PROPERTY COMPILE_OPTIONS -flto -fno-fat-lto-objects -fconserve-stack)
endif()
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
    -DHP39_NO_STDIOSTREAM
)
if(CMAKE_CXX_COMPILER_VERSION VERSION_GREATER_EQUAL "12")
    target_compile_options(calc_engine PRIVATE -Oz)
endif()

list(APPEND SYS_SRCS
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/CalcNaturalEdit.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/CalcNaturalView.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/CalcApp.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/CalcPageInput.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/CalcPlotApp.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/CalcGraphStore.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/CalcGraphSampling.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/CalcGraphScene.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/CalcGraphKeys.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/CalcGraphViews.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/CalcPlotCanvas.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/CalcDataApp.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/CalcGridInput.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/CalcWorkbookInput.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/CalcSpectrumApp.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/CalcWorkbookMenu.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/CalcWorkbookStudy.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/CalcDataPreview.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/workbench/WorkbenchRef.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/workbench/WorkbenchSolver.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/workbench/WorkbenchEvaluate.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/workbench/WorkbenchProbSys.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/CalcWorkspaceActions.cpp
    applications/user/calc/CalcEditorActions.cpp
    applications/user/calc/CalcStatusChrome.cpp
    applications/user/calc/CalcHistoryInk.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/CalcHistoryCodec.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/CalcHistoryStore.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/CalcNumericKernels.cpp
    applications/user/calc/CalcDecimal.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/CalcPlotPaper.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/CalcTraceLine.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/CalcViews.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/CalcGraphMenu.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/GraphForm.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/surface/SurfaceApp.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/python/PythonApp.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/CalcCatalog.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/CalcPickerUi.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/CalcPopupUi.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/CalcPretty.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/CalcStorage.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/CalcLabCsv.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/CalcCsvInspect.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/VerifiedCsv.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/CalcResponseBridge.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/CalcWorkbenchSession.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/CalcSession.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/applications/user/calc/CalcPySciBridge.cpp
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
set(SHEET_UNITS
    applications/user/sheet/SheetModel.cpp
    applications/user/sheet/SheetExpr.cpp
    applications/user/sheet/SheetAgg.cpp
    applications/user/sheet/SheetExtract.cpp
    applications/user/sheet/SheetBridge.cpp
    applications/user/sheet/SheetBindings.cpp
    applications/user/sheet/SheetWorker.cpp
    applications/user/sheet/SheetCodec.cpp
    applications/user/sheet/SheetStorage.cpp
    applications/user/sheet/SheetApp.cpp
    applications/user/sheet/SheetDialogs.cpp
    applications/user/sheet/SheetPaint.cpp
    applications/user/sheet/SheetScatter.cpp
    applications/user/sheet/SheetPeriodic.cpp)
set_property(SOURCE ${SHEET_UNITS} applications/user/sheet/SheetCas.cpp
    APPEND PROPERTY COMPILE_OPTIONS -fconserve-stack -fno-rtti -fno-exceptions -Wframe-larger-than=608)
add_executable(sys.elf ${SYS_SRCS} ${SHEET_UNITS} $<TARGET_OBJECTS:calc_engine>)
# Cold, independently measured portable services only. Native display/keyboard
# and ABI/decimal owners remain directly visible to the pager and stack audit.
option(HP39_NATIVE_SERVICE_LTO "Size-oriented LTO for tested cold service owners" OFF)
if(HP39_NATIVE_SERVICE_LTO AND _hp39_giac_ipo)
  set(_hp39_services
    applications/user/workbench/WorkbenchRef.cpp applications/user/workbench/WorkbenchSolver.cpp applications/user/workbench/WorkbenchProbSys.cpp
    # Surface has a different definition environment for low-level types;
    # never merge its ABI through this partition (dual-chain ODR audit).
    applications/user/python/PythonApp.cpp
    applications/user/calc/CalcDataApp.cpp applications/user/calc/CalcCatalog.cpp
    applications/user/calc/CalcGraphScene.cpp applications/user/calc/CalcPlotApp.cpp applications/user/calc/CalcGraphSampling.cpp
    applications/user/calc/CalcGraphViews.cpp applications/user/calc/CalcWorkspaceActions.cpp
    applications/user/calc/CalcNaturalView.cpp
    applications/user/calc/CalcGridInput.cpp applications/user/calc/CalcPopupUi.cpp
    applications/user/calc/CalcWorkbookMenu.cpp applications/user/calc/CalcGraphKeys.cpp
    applications/user/calc/CalcGraphStore.cpp applications/user/calc/CalcPickerUi.cpp
    applications/user/calc/CalcPageInput.cpp applications/user/calc/CalcWorkbookInput.cpp
    applications/user/calc/CalcViews.cpp applications/user/calc/CalcGraphMenu.cpp applications/user/calc/CalcPretty.cpp
    applications/user/calc/CalcHistoryCodec.cpp
    applications/user/calc/CalcTraceLine.cpp applications/user/calc/GraphForm.cpp applications/user/calc/CalcStorage.cpp
    applications/user/calc/CalcCsvInspect.cpp applications/user/calc/CalcLabCsv.cpp applications/user/calc/VerifiedCsv.cpp applications/user/calc/CalcResponseBridge.cpp
    applications/user/calc/CalcWorkbenchSession.cpp applications/user/calc/CalcSession.cpp
    applications/user/calc/CalcDataPreview.cpp applications/user/calc/CalcPlotPaper.cpp
    applications/user/calc/CalcPySciBridge.cpp)
  foreach(_s IN LISTS _hp39_services)
    get_filename_component(_name "${_s}" NAME_WE)
    set_property(SOURCE "${_s}" APPEND PROPERTY COMPILE_OPTIONS -flto -fno-fat-lto-objects -fconserve-stack -fmerge-all-constants "-frandom-seed=hp39-${_name}")
    if(CMAKE_CXX_COMPILER_VERSION VERSION_LESS "11")
      set_property(SOURCE "${_s}" APPEND PROPERTY COMPILE_OPTIONS -fno-ipa-icf)
    else()
      set_property(SOURCE "${_s}" APPEND PROPERTY COMPILE_OPTIONS -fipa-icf -Oz)
    endif()
  endforeach()
  if(CMAKE_CXX_COMPILER_VERSION VERSION_GREATER_EQUAL "12")
    set_property(SOURCE
      applications/user/calc/CalcWorkbookStudy.cpp
      applications/user/workbench/WorkbenchEvaluate.cpp
      applications/user/calc/CalcEditorActions.cpp
      applications/user/calc/CalcApp.cpp
      applications/user/calc/CalcHistoryInk.cpp
      applications/user/calc/CalcStatusChrome.cpp
      applications/user/calc/CalcHistoryStore.cpp
      applications/user/calc/CalcNaturalEdit.cpp
      applications/user/calc/CalcSpectrumApp.cpp
      applications/user/surface/SurfaceApp.cpp
      graphics/UICore.cpp
      APPEND PROPERTY COMPILE_OPTIONS -Oz -fconserve-stack)
  endif()
endif()

if(_hp39_giac_ipo)
    # Keep the normal linker multilib and -T script.
    target_link_options(sys.elf PRIVATE -flto=4 -Os -fno-strict-aliasing -fno-exceptions -fno-rtti -fconserve-stack -ffunction-sections -fdata-sections)
    if(CMAKE_CXX_COMPILER_VERSION VERSION_LESS "11")
        target_link_options(sys.elf PRIVATE -fno-ipa-icf)
    else()
        target_link_options(sys.elf PRIVATE -fipa-icf -Oz)
    endif()
endif()
target_compile_definitions(sys.elf PRIVATE EXISTOS_UI_ZH=1 HP39_WORKBENCH_SPLIT=1 HP39_SHARED_NUMERIC_KERNELS=1)
target_compile_definitions(calc_engine PRIVATE HP39_SHARED_NUMERIC_KERNELS=1)
if(_hp39_profile_known)
    # Stamp intended metadata explicitly for these measured GNU ARM linkers.
    target_link_options(sys.elf PRIVATE "LINKER:-z,noexecstack")
endif()

option(HP39_TIMING_CARD "Expose last successful Calc worker milliseconds in Apps Info (diagnostic build only)" OFF)
if(HP39_TIMING_CARD)
    target_compile_definitions(sys.elf PRIVATE HP39_TIMING_CARD=1)
endif()
if(EXISTOS_FAST_SYSTEM_MEMSET)
    target_compile_definitions(sys.elf PRIVATE HP39_FAST_PAINT_ROWS=1)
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
# Opt-in independently reversible application UI co-use cluster. Lists were
# derived once from frozen UI training, never from the held-out workflows.
option(HP39_PROFILE_UI_COACCESS "Use the separated measured application UI co-use cluster" OFF)
option(HP39_PROFILE_LOCALITY "Overlay combined UI, boot and CAS measured order on LCD profile" OFF)
option(HP39_PROFILE_LCD_HOT "Place measured keyboard/paint code and read-only glyphs together; no pin-budget change" ${HP39_PROFILE_UI_COACCESS})
option(HP39_PROFILE_WORKFLOW_UI "Place the bounded Workflow R2 shared UI leaves together" OFF)
if(HP39_PROFILE_WORKFLOW_UI AND (NOT _hp39_profile_known OR NOT HP39_PROFILE_VROM
   OR NOT HP39_PROFILE_LOCALITY OR NOT HP39_PROFILE_LCD_HOT OR HP39_PROFILE_VROM_OPT55))
    message(FATAL_ERROR "Workflow UI leaves require the audited balanced locality profile")
endif()
if(HP39_PROFILE_UI_COACCESS AND (NOT HP39_PROFILE_VROM OR HP39_PROFILE_VROM_OPT55))
    message(FATAL_ERROR "HP39_PROFILE_UI_COACCESS needs the balanced VROM profile (not opt55)")
endif()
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
        if(HP39_PROFILE_LOCALITY AND HP39_PROFILE_LCD_HOT AND NOT HP39_PROFILE_VROM_OPT55)
            # Files: directory enumeration, sort and visible list are used
            # together. Leave search, mutations and viewer on their cold path.
            set(_files "${CMAKE_SOURCE_DIR}/Script/locality-files.ld")
            set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_files}")
            file(READ "${_files}" _directory_order)
            set(_directory_anchor "        *(.text._ZNK8filefind6Search5countEv.isra.0)")
            string(FIND "${_profile}" "${_directory_anchor}" _dir_pos)
            if(_dir_pos LESS 0)
                message(FATAL_ERROR "Directory VROM profile anchor changed")
            endif()
            string(REPLACE "${_directory_anchor}" "${_directory_order}${_directory_anchor}" _profile "${_profile}")
        endif()
        if(_hp39_giac_ipo AND HP39_GIAC_COLD_PROFILE STREQUAL "COACCESS")
            if(HP39_PROFILE_VROM_OPT55)
                message(FATAL_ERROR "Giac cold coaccess was audited on the normal profile, not OPT55")
            endif()
            set(_giac_selectors "${CMAKE_SOURCE_DIR}/Script/giac-cold-gcc${_profile_gcc}.ld")
            if(_profile_gcc STREQUAL "10")
                set(_giac_after ".text._ZNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEE13_S_copy_charsEPcS5_S5_")
            else()
                set(_giac_after ".text.strchr")
            endif()
            set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_giac_selectors}")
            file(READ "${_giac_selectors}" _giac_rows)
            set(_giac_anchor "        *(${_giac_after})\n")
            string(FIND "${_profile}" "${_giac_anchor}" _giac_pos)
            if(_giac_pos LESS 0)
                message(FATAL_ERROR "Normal VROM profile lost its Giac cold insertion anchor")
            endif()
            string(REPLACE "${_giac_anchor}" "${_giac_anchor}${_giac_rows}" _profile "${_profile}")
        endif()
        if(HP39_PROFILE_UI_COACCESS)
            set(_ui_file "${CMAKE_SOURCE_DIR}/Script/ui-coaccess-gcc${_profile_gcc}.ld")
            set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_ui_file}")
            file(READ "${_ui_file}" _ui_profile)
            file(STRINGS "${_ui_file}" _ui_lines REGEX "[.]text[.]")
            set(_ui_names "")
            set(_ui_owners CalcPopupUi.cpp.obj CalcPickerUi.cpp.obj CalcWorkbookMenu.cpp.obj CalcWorkbookStudy.cpp.obj CalcSpectrumApp.cpp.obj CalcWorkbenchSession.cpp.obj CalcSession.cpp.obj DatumChrome.cpp.obj DatumRaster.cpp.obj DatumNavigation.cpp.obj DatumMenu.cpp.obj DatumForm.cpp.obj CalcWorkbookInput.cpp.obj CalcDataPreview.cpp.obj CalcHistoryStore.cpp.obj CalcApp.cpp.obj CalcPlotApp.cpp.obj CalcPlotCanvas.cpp.obj CalcGraphStore.cpp.obj CalcDataApp.cpp.obj CalcGraphMenu.cpp.obj CalcViews.cpp.obj WorkbenchRef.cpp.obj WorkbenchSolver.cpp.obj WorkbenchProbSys.cpp.obj CalcNaturalEdit.cpp.obj CalcNaturalView.cpp.obj CalcPretty.cpp.obj UICore.cpp.obj UIFont.cpp.obj SystemConfig.c.obj SystemUI.c.obj CalcStorage.cpp.obj)
            list(APPEND _ui_owners CalcStatusChrome.cpp.obj CalcHistoryInk.cpp.obj CalcEditorActions.cpp.obj CalcPageInput.cpp.obj)
            list(APPEND _ui_owners CalcGraphSampling.cpp.obj CalcGraphScene.cpp.obj CalcGraphKeys.cpp.obj CalcGraphViews.cpp.obj)
            foreach(_ui_line IN LISTS _ui_lines)
                string(STRIP "${_ui_line}" _ui_line)
                string(REGEX MATCH "^[*]([A-Za-z0-9_.]+[.]obj)[(]([.]text[.][A-Za-z0-9_.$]+)[)]$" _ui_match "${_ui_line}")
                if(_ui_match STREQUAL "")
                    message(FATAL_ERROR "Invalid UI coaccess selector: ${_ui_line}")
                endif()
                set(_ui_owner "${CMAKE_MATCH_1}")
                set(_ui_name "${CMAKE_MATCH_2}")
                list(FIND _ui_owners "${_ui_owner}" _ui_owner_index)
                list(FIND _ui_names "${_ui_name}" _ui_duplicate)
                if(_ui_owner_index LESS 0 OR _ui_duplicate GREATER_EQUAL 0)
                    message(FATAL_ERROR "Unexpected owner or duplicate UI coaccess section: ${_ui_line}")
                endif()
                list(APPEND _ui_names "${_ui_name}")
                # Remove only an exact, individually listed selector. No
                # wildcards, CAS entries, or original profile file edits.
                string(REPLACE "        *(${_ui_name})\n" "" _profile "${_profile}")
            endforeach()
            # Shared Chrome helpers must not retain duplicate individual
            # generic selectors from the previous object owners. The chosen
            # R8 UI profile keeps their explicit selectors contiguous. Exact
            # suppression also makes the alternative natural-order A/B safe.
            foreach(_chrome_local
                _ZN9UI_Chrome8topBadgeEP10UI_DisplayiiPKc
                _ZN9UI_Chrome6topBarEP10UI_Display
                _ZN9UI_Chrome5indexEP10UI_Displayiic
                _ZN9UI_Chrome11browseFocusEP10UI_Displayiiiibi)
                string(REPLACE "        *(.text.${_chrome_local})\n" "" _profile "${_profile}")
            endforeach()
            list(LENGTH _ui_names _ui_count)
            set(_ui_anchor "\t\t*UICore.cpp.obj(.text .text.*)")
            string(FIND "${_script}" "${_ui_anchor}" _ui_index)
            if(_ui_index LESS 0 OR _ui_profile STREQUAL "")
                message(FATAL_ERROR "UI coaccess insertion anchor changed")
            endif()
            string(REPLACE "${_ui_anchor}" "${_ui_profile}${_ui_anchor}" _script "${_script}")
            message(STATUS "Application UI .text coaccess: ${_ui_file} (${_ui_count} selectors)")
        endif()
        if(HP39_PROFILE_WORKFLOW_UI)
            # Fixed independent training; never collect or tune traces at build time.
            # The selected inputs stay inside the existing ordinary text section.
            set(_wf_file "${CMAKE_SOURCE_DIR}/Script/workflow-ui-r2-gcc${_profile_gcc}.ld")
            set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_wf_file}")
            file(READ "${_wf_file}" _wf_rows)
            set(_wf_pivot "\t\t/* Keep UI hot code together in domain-clustered order after math core:")
            string(FIND "${_script}" "${_wf_pivot}" _wf_pos)
            if(_wf_pos LESS 0 OR _wf_rows STREQUAL "")
                message(FATAL_ERROR "Workflow UI leaves lost their insertion anchor")
            endif()
            string(REPLACE "${_wf_pivot}" "${_wf_rows}\n${_wf_pivot}" _script "${_script}")
        endif()
        set(_anchor "/* High-frequency small")
        string(FIND "${_script}" "${_anchor}" _index)
        if(_index LESS 0 OR _profile STREQUAL "")
            message(FATAL_ERROR "Update the VROM layout profile and check the pinned area")
        endif()
        string(REPLACE "${_anchor}" "${_profile}${_anchor}" _script "${_script}")
        message(STATUS "System .text profile: ${_profile_file}")
        if(HP39_PROFILE_LCD_HOT AND NOT HP39_PROFILE_VROM_OPT55)
            # The old first-priority region includes all platform/libgcc code;
            # its size can exceed 16 KiB. The MMU still pins exactly the
            # original first sixteen pages, NOT the whole .text.platform.
            set(_hot_pivot "\t\t*(.vfp11_veneer .v4_bx)\n")
            string(FIND "${_script}" "${_hot_pivot}" _hot_ix)
            if(_hot_ix LESS 0)
                message(FATAL_ERROR "Platform/keyboard hot-section anchor changed")
            endif()
            foreach(_kind text rodata)
                set(_f "${CMAKE_SOURCE_DIR}/Script/lcd-hot-${_kind}-gcc${_profile_gcc}.ld")
                set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_f}")
                file(READ "${_f}" _lcd_${_kind})
                if(HP39_PROFILE_LOCALITY)
                    set(_order "${CMAKE_SOURCE_DIR}/Script/locality-${_kind}-gcc${_profile_gcc}.ld")
                    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_order}")
                    file(READ "${_order}" _first)
                    string(PREPEND _lcd_${_kind} "${_first}")
                    # Keep shared CAS/platform locality stable when screen-only
                    # functions change. Preserve the original trained relative
                    # order within both domains, including broad math/runtime
                    # selectors and the original LCD/UI order. The extra
                    # alignment is only virtual ROM; no new pinned pages or
                    # permanent RAM. Two-chain actual value replay qualified
                    # this partition, not a single expression's benchmark.
                    set(_local_owners
                        CalcApp.cpp.obj DatumChrome.cpp.obj CalcHistoryInk.cpp.obj
                        UICore.cpp.obj CalcNaturalEdit.cpp.obj SystemConfig.c.obj
                        CalcEditorActions.cpp.obj CalcStatusChrome.cpp.obj
                        CalcPlotCanvas.cpp.obj CalcHistoryStore.cpp.obj
                        UIFont.cpp.obj DatumRaster.cpp.obj SystemUI.c.obj vgafont.c.obj)
                    string(REGEX MATCHALL "[^
]+" _hot_lines "${_lcd_${_kind}}")
                    set(_shared_hot "")
                    set(_ui_hot "")
                    foreach(_hot_line IN LISTS _hot_lines)
                        string(REGEX MATCH "^[ 	]*[*]([A-Za-z0-9_.]+[.]obj)[(]" _hot_match "${_hot_line}")
                        if(_hot_match)
                            list(FIND _local_owners "${CMAKE_MATCH_1}" _hot_owner)
                        else()
                            set(_hot_owner -1)
                        endif()
                        if(_hot_owner LESS 0)
                            string(APPEND _shared_hot "${_hot_line}
")
                        else()
                            string(APPEND _ui_hot "${_hot_line}
")
                        endif()
                    endforeach()
                    if(_ui_hot STREQUAL "" OR _shared_hot STREQUAL "")
                        message(FATAL_ERROR "Missing shared/UI locality selector domain")
                    endif()
                    set(_desktop_file "${CMAKE_SOURCE_DIR}/Script/desktop-${_kind}.ld")
                    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_desktop_file}")
                    file(READ "${_desktop_file}" _desktop_hot)
                    set(_lcd_${_kind} "${_shared_hot}        . = ALIGN(1024);
        /* Stable UI-only hot region */
${_desktop_hot}${_ui_hot}")
                endif()
            endforeach()
            string(REPLACE "\t.text :\n" "\t.text.platform :\n" _script "${_script}")
            string(REPLACE "${_hot_pivot}" "${_hot_pivot}\n  } >vmROM :code\n  .text.hot : {\n${_lcd_text}  } >vmROM :code\n  .rodata.hot : {\n${_lcd_rodata}  } >vmROM :code\n  .text : {\n" _script "${_script}")
        endif()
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
        set(_vm_anchor "EXCLUDE_FILE (*Sheet*.cpp.obj) *(.text .text.* .gnu.linkonce.t.*)")
        string(FIND "${_script}" "${_vm_anchor}" _vm_index)
        if(_vm_index LESS 0 OR _vm_profile STREQUAL "")
            message(FATAL_ERROR "Update Python VROM selectors or set HP39_PROFILE_VM=OFF")
        endif()
        string(REPLACE "${_vm_anchor}"
               "EXCLUDE_FILE (*Sheet*.cpp.obj *libmicropython_hp39.a:*) *(.text .text.* .gnu.linkonce.t.*)\n${_vm_profile}        EXCLUDE_FILE (*Sheet*.cpp.obj) *(.text .text.* .gnu.linkonce.t.*)"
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
    # On-device text using floating input is parsed by strtod. No scanf-family
    # callers remain after the strict lexer octal escape conversion.
    "LINKER:-u,_printf_float")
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

# Keep the pixel painter at -O2 ARM (annotated in CalcPretty.cpp). The larger
# typesetter parser/cold layout cases use compact Thumb-1 -Os/-Oz code via sys.elf / LTO.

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
    -fmerge-all-constants
    -fno-exceptions
    $<$<COMPILE_LANGUAGE:CXX>:-fno-rtti>
    $<$<COMPILE_LANGUAGE:CXX>:-fno-use-cxa-atexit>
)

# R6 opt-in: select only the same toolchain's code-dense Thumb-1 nano C/C++
# runtimes. Do not modify target/link architecture flags, libm, or libgcc.
option(HP39_NANO_THUMB_RUNTIME "Use audited Thumb-1 nano C/C++ runtime archives" OFF)
set(_hp39_nanocxx -lstdc++_nano)
set(_hp39_nanoc -lc_nano)
if(HP39_NANO_THUMB_RUNTIME)
    if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR NOT _hp39_sqrt_audited)
        message(FATAL_ERROR "Thumb nano runtime requires the tested GNU toolchain and audited original libm")
    endif()
    if(CMAKE_CXX_COMPILER_VERSION VERSION_EQUAL "10.3.1")
        set(_hp39_runtime_hashes
            b9d61a1589b1227a40363bbaa72e44e81490aa701a9e21f1e6bca967cf5c342b
            bf22d5b54ac060d96204bbd96940f9747d76e46347a9f60e2ea96e20107868c8
            cb6b95f46fa9c81018c5dbc3f77748e8dfb516195c272eae07d16bfaa9fa5567
            c627451989e51a183f5d92f4b42a02cc26c0dbf257cf00f16e5e88660dec87e9)
    elseif(CMAKE_CXX_COMPILER_VERSION VERSION_EQUAL "14.2.1")
        set(_hp39_runtime_hashes
            c56649cc2441a0da48ea368600164c4deebd791d40533500669a66f56a0ed008
            891fc87c8eb6440ef1f86816a64050414553161f0d508f6aa60ebbcc200ce2b0
            76b07f749a700a8aa696b65f35ce730e4528ec076dcaee92490b26eac3ee358a
            dd0bd3c77af2a4a9dd6d9d7a72bef7275bba8af50d89fc1aacc832a49bccc32d)
    else()
        message(FATAL_ERROR "Thumb nano runtime not verified on this compiler")
    endif()
    set(_hp39_runtime_paths)
    set(_hp39_runtime_i 0)
    foreach(_archive IN ITEMS libstdc++_nano.a libc_nano.a libm.a libgcc.a)
        set(_hp39_arch)
        if(_hp39_runtime_i LESS 2)
            set(_hp39_arch -mthumb -mcpu=arm926ej-s -mfloat-abi=soft)
        endif()
        execute_process(COMMAND "${CMAKE_CXX_COMPILER}" --specs=nano.specs
                        ${_hp39_arch} "-print-file-name=${_archive}"
                        RESULT_VARIABLE _status OUTPUT_VARIABLE _path
                        OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
        if(NOT _status EQUAL 0 OR NOT IS_ABSOLUTE "${_path}" OR NOT EXISTS "${_path}")
            message(FATAL_ERROR "Unable to locate audited runtime archive ${_archive}")
        endif()
        get_filename_component(_path "${_path}" REALPATH)
        file(SHA256 "${_path}" _actual)
        list(GET _hp39_runtime_hashes ${_hp39_runtime_i} _expected)
        if(NOT _actual STREQUAL _expected)
            message(FATAL_ERROR "Unexpected Thumb nano runtime archive SHA for ${_archive}; opt out or revalidate")
        endif()
        list(APPEND _hp39_runtime_paths "${_path}")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_path}")
        math(EXPR _hp39_runtime_i "${_hp39_runtime_i}+1")
    endforeach()
    list(GET _hp39_runtime_paths 0 _hp39_nanocxx)
    list(GET _hp39_runtime_paths 1 _hp39_nanoc)
endif()
target_link_libraries(sys.elf
    -Wl,--start-group
    giac_cas
    tommath_hp39
    micropython_hp39
    ${_hp39_nanocxx}
    ${_hp39_nanoc}
    -lm
    -lgcc
    -Wl,--end-group
)

if(HP39_NANO_THUMB_RUNTIME)
    add_custom_command(TARGET sys.elf POST_BUILD
        COMMAND "${CMAKE_COMMAND}" "-DEXPECTED_PATHS=${_hp39_runtime_paths}"
                "-DEXPECTED_HASHES=${_hp39_runtime_hashes}"
                "-DLINK_MAP=${CMAKE_CURRENT_BINARY_DIR}/sys.map"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/VerifyNanoRuntime.cmake"
        VERBATIM)
endif()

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
