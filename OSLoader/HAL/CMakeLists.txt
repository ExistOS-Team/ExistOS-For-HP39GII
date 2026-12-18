include_directories(.)
include_directories(../drivers)
include_directories(../drivers/display)
include_directories(../drivers/input)
include_directories(../drivers/timer)
include_directories(./Hardware/registers)

AUX_SOURCE_DIRECTORY(. DIR_hal_SRCS)
AUX_SOURCE_DIRECTORY(./Hardware DIR_hal_SRCS)  # Old Hardware directory

# New drivers directory structure
AUX_SOURCE_DIRECTORY(../drivers DIR_drivers_SRCS)
AUX_SOURCE_DIRECTORY(../drivers/display DIR_display_SRCS)
AUX_SOURCE_DIRECTORY(../drivers/input DIR_input_SRCS)
AUX_SOURCE_DIRECTORY(../drivers/timer DIR_timer_SRCS)

ADD_LIBRARY(hal ${DIR_hal_SRCS})
ADD_LIBRARY(drivers ${DIR_drivers_SRCS})
ADD_LIBRARY(display ${DIR_display_SRCS})
set(HP39_LCD_STRIPS "OFF" CACHE STRING "4bpp display pipeline: OFF, PACK or WIDE")
set_property(CACHE HP39_LCD_STRIPS PROPERTY STRINGS OFF PACK WIDE)
if(NOT HP39_LCD_STRIPS MATCHES "^(OFF|PACK|WIDE)$")
    message(FATAL_ERROR "HP39_LCD_STRIPS must be OFF, PACK or WIDE")
endif()
if(HP39_LCD_STRIPS STREQUAL "PACK")
    target_compile_definitions(display PRIVATE HP39_LCD_STRIPS=1)
elseif(HP39_LCD_STRIPS STREQUAL "WIDE")
    target_compile_definitions(display PRIVATE HP39_LCD_STRIPS=2)
endif()

option(HP39_FTL_META "Cache read-only Dhara metadata slices in MTD task padding" OFF)
if(HP39_FTL_META)
    target_compile_definitions(hal PRIVATE HP39_FTL_META=1)
    target_compile_definitions(display PRIVATE HP39_FTL_META=1)
endif()

ADD_LIBRARY(input ${DIR_input_SRCS})
ADD_LIBRARY(timer ${DIR_timer_SRCS})


option(HP39_MTD_READCOPY132 "Offline research: fast aligned 132-byte read-side ordinary memory copy" OFF)
if(HP39_MTD_READCOPY132)
    set(HP39_MTD_COPY_BYTE "0" CACHE STRING "Offline research single read-copy byte (0 or 1)")
    if(NOT HP39_MTD_COPY_BYTE MATCHES "^[01]$")
        message(FATAL_ERROR "HP39_MTD_COPY_BYTE must be 0 or 1")
    endif()
    target_compile_definitions(hal PRIVATE HP39_MTD_READCOPY132=1 HP39_MTD_COPY_BYTE=${HP39_MTD_COPY_BYTE})
endif()
