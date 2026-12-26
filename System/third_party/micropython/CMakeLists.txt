# Pinned upstream sources, HP39 guards and generated headers in vendor/ (see vendor.sh).
file(GLOB MP_CORE "${CMAKE_CURRENT_SOURCE_DIR}/vendor/py/*.c")
add_library(micropython_hp39 STATIC hp39_mpy.c ${MP_CORE}
    vendor/shared/runtime/gchelper_generic.c)
target_include_directories(micropython_hp39 PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}"
    PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/vendor")
target_compile_definitions(micropython_hp39 PRIVATE NDEBUG mp_init=hp39_vm_init)
target_compile_options(micropython_hp39 PRIVATE
    -std=gnu99 -Os -mthumb -mthumb-interwork -mcpu=arm926ej-s -mlittle-endian
    -mfloat-abi=soft --specs=nano.specs -fomit-frame-pointer
    -ffunction-sections -fdata-sections)
if(CMAKE_C_COMPILER_VERSION VERSION_GREATER_EQUAL "12")
    target_compile_options(micropython_hp39 PRIVATE -Oz)
endif()
target_link_libraries(micropython_hp39 PUBLIC m)

# On ARM926, a variable access otherwise rehashes a qstr and uses a software
# division. Keep upstream control flow and hooks; specialise only these files.
option(HP39_FAST_VM "Use computed dispatch and checked qstr slot hints" ${_hp39_profile_known})
if(HP39_FAST_VM)
    set_property(SOURCE vendor/py/vm.c APPEND PROPERTY
        COMPILE_DEFINITIONS MICROPY_OPT_COMPUTED_GOTO=1)
    set_property(SOURCE vendor/py/map.c hp39_mpy.c APPEND PROPERTY
        COMPILE_DEFINITIONS HP39_VM_QSTR_HINT=1)
    # Per-unit string pooling: the lexer walks short keywords and the QSTR
    # table probes interned names. Merging them into unrelated Giac literals
    # scatters those sweeps over dozens of demand-paged 1 KiB ROM pages.
    # This does not change the words, their IDs, or VM dispatch.
    option(HP39_LOCAL_TOKENS "Keep lexer and QSTR literals in their own units" ${_hp39_profile_known})
    if(HP39_LOCAL_TOKENS AND CMAKE_C_COMPILER_ID STREQUAL "GNU")
        set_property(SOURCE vendor/py/qstr.c vendor/py/lexer.c APPEND PROPERTY
            COMPILE_OPTIONS -fno-merge-constants)
    endif()
    option(HP39_FAST_PARSE "Use direct parser descent and literal mismatch guards" ON)
    if(HP39_FAST_PARSE)
        set_property(SOURCE vendor/py/parse.c APPEND PROPERTY
            COMPILE_DEFINITIONS HP39_PARSE_DESCENT=1)
        set_property(SOURCE vendor/py/parse.c APPEND PROPERTY
            COMPILE_OPTIONS -marm -O2)
    endif()
endif()

# Broader, generated FIRST guards and VM shortcuts share one switch. With
# either prerequisite disabled the literal-only upstream path remains intact.
option(HP39_SCRIPT_CORE "Use audited first sets and checked VM shortcuts" ${_hp39_profile_known})
set(HP39_SCRIPT_CORE_ACTIVE OFF PARENT_SCOPE)
if(HP39_SCRIPT_CORE AND HP39_FAST_VM AND HP39_FAST_PARSE)
    if(NOT _hp39_profile_known)
        message(FATAL_ERROR "Disable HP39_SCRIPT_CORE or use GNU ARM 10/14")
    endif()
    function(hp39_require_source relative digest)
        set(p "${CMAKE_CURRENT_SOURCE_DIR}/${relative}")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${p}")
        file(SHA256 "${p}" actual)
        if(NOT actual STREQUAL digest)
            message(FATAL_ERROR "Review HP39 script core after changing ${relative}, or turn HP39_SCRIPT_CORE OFF")
        endif()
    endfunction()
    hp39_require_source(vendor/py/grammar.h 2bca240287eb0489481fb153dfbd804084af45dfa366ea0a5a6d164927e218e3)
    hp39_require_source(vendor/py/lexer.h e75f5540929c8c309d4baf6c51736b01c50922ddcfa775dce2cf923389d3a094)
    hp39_require_source(vendor/py/parse.c a463dbb380e9d06f4c22baabf0ac5c9153c17386e0f3f055152b86aac3470def)
    hp39_require_source(vendor/py/mpconfig.h a90d18d11c073db0b268064f3f3bcaf1f66416a9fc7767fd6b2d2b0a3173cc04)
    hp39_require_source(vendor/py/vm.c cdc465715e07475294968f477e81a64233a6c18bb96c6db30b6e33c71d208a17)
    hp39_require_source(vendor/py/runtime.c ebe66cdcc9f6e77569f8e81bc1fe3c39ad8b3ccb34d14a0ebaca8f62aed2e756)
    hp39_require_source(vendor/py/obj.h deda9df8b3ada653b3535927aee6258b7f9d53d74080740d615e0e54dbd5ec4c)
    hp39_require_source(vendor/py/smallint.h 50ff0297b9167a1d6ee19f2b273b641f0d20826c0c5ee8b4480373418e265201)
    hp39_require_source(vendor/py/map.c 06c6fc5e49dd778b1abb4cd989b3705d21e6f338a8eef0474815b717ee7e33a0)
    # R6 adds two ordinary port builtins. FIRST grammar/token masks and the
    # static QDEF0 ABI are unchanged; QDEF1's sorted intern pool carries
    # two independently computed hash/length/name entries.
    hp39_require_source(mpconfigport.h 39ee007320765907f6de9e19997e7994049e06614df697fb1abb591ccd2decad)
    hp39_require_source(vendor/genhdr/qstrdefs.generated.h bb307b186b7c722809be51dabd27094a67a8ef811bfaffeb4d0549835b25e511)
    hp39_require_source(hp39_first.inc 61b505ca6838b3f0d9a243d359ac086fa9fd2e2204e8b68647b83b1e868f238b)
    set_property(SOURCE vendor/py/parse.c APPEND PROPERTY
        COMPILE_DEFINITIONS HP39_FIRST_CODE=1)
    set_property(SOURCE vendor/py/vm.c APPEND PROPERTY COMPILE_DEFINITIONS
        MICROPY_OPT_LOAD_ATTR_FAST_PATH=1 HP39_VM_WORDS=1 HP39_VM_NAMES=1)
    set_property(SOURCE hp39_mpy.c APPEND PROPERTY COMPILE_DEFINITIONS HP39_VM_NAMES=1)
    set_property(SOURCE vendor/py/vm.c APPEND PROPERTY
        COMPILE_OPTIONS -marm -O2 -include "${CMAKE_CURRENT_SOURCE_DIR}/hp39_vm_fast.h")
    set(HP39_SCRIPT_CORE_ACTIVE ON PARENT_SCOPE)
endif()
