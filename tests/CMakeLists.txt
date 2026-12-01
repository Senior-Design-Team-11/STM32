# Laptop test build (native compiler, not the ARM toolchain).
# Builds the pure-logic code (Core/Src/dsp, protocol, loc) plus CMSIS-DSP from
# source, and runs every tests/test_*.c as a separate test.
#
# Run it with: tests/run_tests.sh

cmake_minimum_required(VERSION 3.22)
project(ctrlf_host_tests C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Debug)
endif()

set(REPO_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/..)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)   # lets clangd understand tests/ (see .clangd)

option(CTRLF_SANITIZE "Build tests with AddressSanitizer + UBSan (catches memory bugs)" ON)
if(CTRLF_SANITIZE)
    set(SANITIZE_FLAGS -fsanitize=address,undefined -fno-omit-frame-pointer)
endif()

enable_testing()

# ---- CMSIS-DSP, built from source in plain C --------------------------------
# ARM_MATH_CM0 selects the library's portable C code paths. host/ comes first on
# the include path so its core_cm0.h stand-in replaces the real CMSIS core header.
file(GLOB CMSIS_DSP_HOST_SRC CONFIGURE_DEPENDS
     ${REPO_ROOT}/ThirdParty/CMSIS-DSP/Source/*/*.c)
add_library(cmsis_dsp_host STATIC
    ${CMSIS_DSP_HOST_SRC}
    host/arm_bitreversal_host.c)
# SYSTEM: don't show warnings from the vendor headers in our builds.
target_include_directories(cmsis_dsp_host SYSTEM PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/host
    ${REPO_ROOT}/ThirdParty/CMSIS-DSP/Include)
target_compile_definitions(cmsis_dsp_host PUBLIC ARM_MATH_CM0 HOST_BUILD)
target_compile_options(cmsis_dsp_host PRIVATE -w)   # vendor code: silence warnings
target_link_libraries(cmsis_dsp_host PUBLIC m)

# ---- Our pure-logic code (no HAL allowed in these folders) ------------------
set(LOGIC_AREAS dsp protocol loc)
set(LOGIC_SOURCES "")
set(LOGIC_INCLUDE_DIRS "")
foreach(area IN LISTS LOGIC_AREAS)
    file(GLOB area_src CONFIGURE_DEPENDS ${REPO_ROOT}/Core/Src/${area}/*.c)
    list(APPEND LOGIC_SOURCES ${area_src})
    list(APPEND LOGIC_INCLUDE_DIRS ${REPO_ROOT}/Core/Inc/${area})
endforeach()

# rf/ is mostly hardware code, but the LMX2571 register math is pure C.
list(APPEND LOGIC_SOURCES ${REPO_ROOT}/Core/Src/rf/lmx2571_regs.c)
list(APPEND LOGIC_INCLUDE_DIRS ${REPO_ROOT}/Core/Inc/rf)

if(LOGIC_SOURCES)
    add_library(ctrlf_logic STATIC ${LOGIC_SOURCES})
    set(LOGIC_SCOPE PUBLIC)
    target_compile_options(ctrlf_logic PRIVATE -Wall -Wextra ${SANITIZE_FLAGS})
else()
    add_library(ctrlf_logic INTERFACE)   # no logic code yet
    set(LOGIC_SCOPE INTERFACE)
endif()
target_include_directories(ctrlf_logic ${LOGIC_SCOPE} ${LOGIC_INCLUDE_DIRS})
target_link_libraries(ctrlf_logic ${LOGIC_SCOPE} cmsis_dsp_host)

# ---- Test-only helpers (tests/support): fake receiver signal, etc. ----------
file(GLOB TEST_SUPPORT_SRC CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/support/*.c)
add_library(test_support STATIC ${TEST_SUPPORT_SRC})
target_include_directories(test_support PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/support)
target_compile_options(test_support PRIVATE -Wall -Wextra ${SANITIZE_FLAGS})
target_link_libraries(test_support PUBLIC ctrlf_logic)

# ---- One executable per tests/test_*.c --------------------------------------
file(GLOB TEST_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/test_*.c)
foreach(test_src IN LISTS TEST_SOURCES)
    get_filename_component(test_name ${test_src} NAME_WE)
    add_executable(${test_name} ${test_src})
    target_include_directories(${test_name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_options(${test_name} PRIVATE -Wall -Wextra ${SANITIZE_FLAGS})
    target_link_options(${test_name} PRIVATE ${SANITIZE_FLAGS})
    target_link_libraries(${test_name} PRIVATE test_support ctrlf_logic)
    add_test(NAME ${test_name} COMMAND ${test_name})
endforeach()

# ---- Laptop tools (tools/*.c): capture replay and simulated captures --------
# Built next to the tests: build/host-tests/ctrlf_replay, ctrlf_simcap.
foreach(tool replay simcap)
    add_executable(ctrlf_${tool} ${REPO_ROOT}/tools/${tool}.c)
    target_compile_options(ctrlf_${tool} PRIVATE -Wall -Wextra ${SANITIZE_FLAGS})
    target_link_options(ctrlf_${tool} PRIVATE ${SANITIZE_FLAGS})
    target_link_libraries(ctrlf_${tool} PRIVATE test_support ctrlf_logic)
endforeach()

# Smoke test of the whole capture path: simulate a capture file, replay it
# through the DSP, and check the distance that comes out.
# Same, shaped like the firmware's `sweep` command (20 hops spread over the band, short
# settled blocks), with a large internal delay to catch phase wrap-around.
add_test(NAME tools_simcap_replay_fw_sweep
         COMMAND sh -c "$<TARGET_FILE:ctrlf_simcap> fw_sweep.bin --range 2.5 --sweeps 3 --hops 20 --pairs 1628 --sys-ns 1300 \
                     && $<TARGET_FILE:ctrlf_replay> fw_sweep.bin --cal-ns 1300 --expect-range 2.5 --tol 0.05"
         WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME tools_simcap_replay
         COMMAND sh -c "$<TARGET_FILE:ctrlf_simcap> smoke.bin --range 4.2 --sweeps 2 \
                     && $<TARGET_FILE:ctrlf_replay> smoke.bin --cal-ns 50 --expect-range 4.2 --tol 0.05"
         WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
