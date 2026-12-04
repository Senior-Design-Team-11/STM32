cmake_minimum_required(VERSION 3.22)

#
# This file is generated only once,
# and is not re-generated if converter is called multiple times.
#
# User is free to modify the file as much as necessary
#

# Setup compiler settings
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)


# Define the build type
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE "Debug")
endif()

# Set the project name
set(CMAKE_PROJECT_NAME SeniorDesign)

# Enable compile command to ease indexing with e.g. clangd
set(CMAKE_EXPORT_COMPILE_COMMANDS TRUE)

# Core project settings
project(${CMAKE_PROJECT_NAME})
message("Build type: " ${CMAKE_BUILD_TYPE})

# Enable CMake support for ASM and C languages
enable_language(C ASM)

# Create an executable object type
add_executable(${CMAKE_PROJECT_NAME})

# Add STM32CubeMX generated sources
add_subdirectory(cmake/stm32cubemx)

# Link directories setup
target_link_directories(${CMAKE_PROJECT_NAME} PRIVATE
    # Add user defined library search paths
)

# ---- Application code -------------------------------------------------------
# Our own code lives in one folder per area. CubeMX-generated files (main.c,
# stm32f7xx_it.c, ...) stay directly in Core/Src and Core/Inc.
#
#   drivers/   chip and board drivers (display, touch, IMU, timers/DMA, RF chips, ADC)
#   app/       UI screens and app logic
#   rf/        radio control: tuning, power, hopping
#   dsp/       signal processing             -- pure C, no HAL (unit tested on laptop)
#   protocol/  tag command/reply formats     -- pure C, no HAL (unit tested on laptop)
#   loc/       localization: range, direction -- pure C, no HAL (unit tested on laptop)
#
# New .c files in these folders are picked up automatically.
set(APP_AREAS drivers app rf dsp protocol loc)

set(APP_SOURCES "")
set(APP_INCLUDE_DIRS "")
foreach(area IN LISTS APP_AREAS)
    file(GLOB area_src CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/Core/Src/${area}/*.c)
    list(APPEND APP_SOURCES ${area_src})
    list(APPEND APP_INCLUDE_DIRS ${CMAKE_CURRENT_SOURCE_DIR}/Core/Inc/${area})
endforeach()

target_sources(${CMAKE_PROJECT_NAME} PRIVATE ${APP_SOURCES})

target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE ${APP_INCLUDE_DIRS})

# ---- CMSIS-DSP (ARM math library) ------------------------------------------
# Precompiled for Cortex-M7, single-precision hard float (matches our compiler flags).
# Include it through dsp_math.h, not arm_math.h directly. See ThirdParty/CMSIS-DSP/README.md.
set(CMSIS_DSP_DIR ${CMAKE_CURRENT_SOURCE_DIR}/ThirdParty/CMSIS-DSP)
target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE ${CMSIS_DSP_DIR}/Include)

# Add project symbols (macros)
target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE
    ARM_MATH_CM7    # tells arm_math.h which core it is building for
)

# The standalone IMU console prints floating-point data. The packaged scanner
# uses integer formatting and can omit the newlib float formatter.
option(CTRL_RF_FLOAT_PRINTF "Include floating-point printf for IMU console tests" ON)
if(CTRL_RF_FLOAT_PRINTF)
    target_link_options(${CMAKE_PROJECT_NAME} PRIVATE -u _printf_float)
endif()

# Remove wrong libob.a library dependency when using cpp files
list(REMOVE_ITEM CMAKE_C_IMPLICIT_LINK_LIBRARIES ob)

# Add linked libraries
target_link_libraries(${CMAKE_PROJECT_NAME}
    stm32cubemx

    # Add user defined libraries
    ${CMSIS_DSP_DIR}/Lib/GCC/libarm_cortexM7lfsp_math.a
    m
)
