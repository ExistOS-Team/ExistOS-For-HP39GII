include_directories(.)
include_directories(./include)
AUX_SOURCE_DIRECTORY(. DIR_KERNEL_SRCS)
AUX_SOURCE_DIRECTORY(./porting DIR_KERNEL_SRCS)

ADD_LIBRARY(kernel ${DIR_KERNEL_SRCS})



# Keep assertion file names and line numbers without embedding build paths in SRAM.
target_compile_options(kernel PRIVATE "-fmacro-prefix-map=${CMAKE_CURRENT_SOURCE_DIR}/=")
set_source_files_properties(
    ${CMAKE_CURRENT_SOURCE_DIR}/timers.c
    ${CMAKE_CURRENT_SOURCE_DIR}/event_groups.c
    ${CMAKE_CURRENT_SOURCE_DIR}/list.c
    PROPERTIES COMPILE_OPTIONS "-mthumb;-mthumb-interwork"
)
