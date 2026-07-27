# CMake minimum required version
cmake_minimum_required(VERSION 3.12)

# Set board
set(BOARD_NAME W5500_EVB_PICO)

add_compile_options(-Wno-error=implicit-function-declaration)

# CMake's imports
include(pico_sdk_import.cmake)

# Set project name and informations
project(pico_vrts_examples C CXX ASM)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)

# Initialize the SDK
pico_sdk_init()

if(PICO_SDK_VERSION_STRING VERSION_LESS "2.2.0")
    message(FATAL_ERROR "Pico SDK 2.2.0 or newer is required, found: ${PICO_SDK_VERSION_STRING}")
endif()

# Add it as a library
add_library(${PROJECT_NAME} INTERFACE)

# Override SDK includes to override default tight_loop_contents implementation!
add_compile_options(-I${CMAKE_CURRENT_SOURCE_DIR}/vrts/sdk_overrides)
# add_compile_options(-DPICO_TIME_DEFAULT_ALARM_POOL_DISABLED=1)

# Add libraries in subdirectories
add_subdirectory(vrts) # VRTOS lib


# Examples
add_subdirectory(examples)

# Define public header files
target_include_directories(${PROJECT_NAME} INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/vrts/src/
    # current project
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}
)

# Link libraries
target_link_libraries(${PROJECT_NAME} INTERFACE
    # ioLibrary_Driver
    vrts

    # port
    pico_stdlib
    hardware_pio
    hardware_spi
    hardware_dma
    hardware_clocks

    #last 3 bytes copied to the end of default mac address
    pico_unique_id

    # vrts
    hardware_exception
    pico_multicore
    )

# Set compile options
add_compile_options(
    -Wall
    -Wno-format          # int != int32_t as far as the compiler is concerned because gcc has int32_t as long int
    -Wno-unused-function # we have some for the docs that aren't called
    -Wno-maybe-uninitialized
    )
