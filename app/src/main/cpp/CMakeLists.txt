cmake_minimum_required(VERSION 3.22.1)
project(enforcer_probe LANGUAGES CXX)

if(NOT ANDROID)
    message(FATAL_ERROR "enforcer_probe builds only for Android with the NDK toolchain.")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(ENFORCER_ABI_LIST "arm64-v8a" CACHE STRING "Comma-separated ABI list selected by Gradle")
string(REPLACE "," ";" _enforcer_abis "${ENFORCER_ABI_LIST}")
list(FIND _enforcer_abis "${ANDROID_ABI}" _enforcer_abi_index)
if(_enforcer_abi_index EQUAL -1)
    message(FATAL_ERROR "ANDROID_ABI='${ANDROID_ABI}' is not in ENFORCER_ABI_LIST='${ENFORCER_ABI_LIST}'. Set ABIs with -Penforcer.abis.")
endif()

add_library(enforcer_probe SHARED enforcer_probe.cpp)

target_compile_options(enforcer_probe PRIVATE -Wall -Wextra)
target_link_options(
    enforcer_probe
    PRIVATE
    "-Wl,-z,max-page-size=16384"
    "-Wl,--no-undefined"
)
target_link_libraries(enforcer_probe PRIVATE EGL GLESv2 log dl)

# Native level explorer + play mode: UE1 map/texture reader, play simulation,
# and EGL/GLES3 renderer.
add_library(enforcer_explorer SHARED explorer_jni.cpp ue1/ue1.cpp play/play.cpp)
target_include_directories(enforcer_explorer PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(enforcer_explorer PRIVATE -Wall -Wextra)
target_link_options(
    enforcer_explorer
    PRIVATE
    "-Wl,-z,max-page-size=16384"
    "-Wl,--no-undefined"
)
target_link_libraries(enforcer_explorer PRIVATE EGL GLESv3 android log)
