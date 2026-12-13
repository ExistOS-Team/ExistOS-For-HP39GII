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
target_link_libraries(micropython_hp39 PUBLIC m)
