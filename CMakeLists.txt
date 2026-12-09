cmake_minimum_required(VERSION 3.16)

include(ExternalProject)

set(CMAKE_TOOLCHAIN_FILE toolchain.cmake)
project(ExistOS-for-HP39gii VERSION 0.1.0 LANGUAGES C CXX ASM)

option(EXISTOS_ENABLE_USB_CHARGING "Enable experimental USB NiMH battery charging (do NOT enable with alkaline cells)" OFF)
if(EXISTOS_ENABLE_USB_CHARGING)
    add_compile_definitions(CONFIG_ENABLE_USB_CHARGING=1)
else()
    add_compile_definitions(CONFIG_ENABLE_USB_CHARGING=0)
endif()

set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_SHARED_LIBRARY_LINK_C_FLAGS "")
set(CMAKE_SHARED_LIBRARY_LINK_CXX_FLAGS "")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_C_STANDARD 11)


SET(BUILD_SHARED_LIBRARIES OFF)


include_directories(./)

add_subdirectory(System)
add_subdirectory(OSLoader)

