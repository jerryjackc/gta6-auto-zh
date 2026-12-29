cmake_minimum_required(VERSION 3.21)
project(GTA6AutoZh CXX)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "GTA6 Auto-ZH is x64 only")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(VICEHOOK_SDK "${CMAKE_SOURCE_DIR}/sdk/vicehook-0.27.0" CACHE PATH "ViceHook SDK folder (inc/ and lib/)")
set(KEROSENE_ADDON "${CMAKE_SOURCE_DIR}/sdk/kerosene-addon-1.3" CACHE PATH "Folder with kerosene_addon.h")

add_library(GTA6AutoZh SHARED src/plugin.cpp src/json.hpp)
set_target_properties(GTA6AutoZh PROPERTIES SUFFIX ".asi")
target_include_directories(GTA6AutoZh PRIVATE "${VICEHOOK_SDK}/inc" "${KEROSENE_ADDON}" "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(GTA6AutoZh PRIVATE "${VICEHOOK_SDK}/lib/ViceHook.lib" winhttp shell32)
target_compile_definitions(GTA6AutoZh PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)
target_compile_options(GTA6AutoZh PRIVATE /W4 /utf-8)

option(VICEHOOK_SIM "Build vhsim, the plugin simulator" ON)
if(VICEHOOK_SIM AND EXISTS "${VICEHOOK_SDK}/sim/CMakeLists.txt")
  add_subdirectory("${VICEHOOK_SDK}/sim" vhsim-build)
endif()
