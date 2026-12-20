# SPDX-License-Identifier: MIT
# Native macOS (Apple Silicon) build of gamemd on SDL2. The matching VC6 build and the modern
# MSVC build are driven by tools/ and never read this file.
cmake_minimum_required(VERSION 3.20)
project(ra2_gamemd LANGUAGES C CXX)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT APPLE)
  message(FATAL_ERROR "This CMake project builds the macOS port; Windows builds use tools/modern/build.py")
endif()

set(TIBSUN_CODE "${CMAKE_SOURCE_DIR}/reference/tibsun/code")
if(NOT IS_DIRECTORY "${TIBSUN_CODE}")
  message(FATAL_ERROR "The TibSun archive is missing at reference/tibsun: run tools/setup_toolchain.sh or clone it at the commit that script pins")
endif()

find_package(SDL2 REQUIRED)
find_package(ZLIB REQUIRED)

# One header directory, as the checker builds it: the archive's headers with include/ over them,
# so a quoted #include inside an archive header still finds this tree's version.
set(HDR "${CMAKE_BINARY_DIR}/hdr")
file(REMOVE_RECURSE "${HDR}")
foreach(base IN ITEMS "${TIBSUN_CODE}" "${CMAKE_SOURCE_DIR}/include")
  file(GLOB_RECURSE headers RELATIVE "${base}" CONFIGURE_DEPENDS
       "${base}/*.h" "${base}/*.H" "${base}/*.hh" "${base}/*.hpp" "${base}/*.inl")
  foreach(h IN LISTS headers)
    configure_file("${base}/${h}" "${HDR}/${h}" COPYONLY)
  endforeach()
endforeach()

file(GLOB_RECURSE GAME_SOURCES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/src/*.cpp")
file(GLOB_RECURSE PORT_SOURCES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/port/sdl/*.cpp")

add_executable(gamemd ${GAME_SOURCES} ${PORT_SOURCES})

# The Win32 layer works with the host's types; everything that sees game structures gets the
# 32-bit long the game was written for (see port/sdl/prefix.h).
set(SHIM_SOURCES advapi32 asset_folder com_storage com_stream com_wolapi_guids crt dev_bink kernel32 ole winmm winsock)
set(LONG32_SOURCES ${GAME_SOURCES} ${PORT_SOURCES})
foreach(name IN LISTS SHIM_SOURCES)
  list(REMOVE_ITEM LONG32_SOURCES "${CMAKE_SOURCE_DIR}/port/sdl/${name}.cpp")
endforeach()
set_source_files_properties(${LONG32_SOURCES} PROPERTIES COMPILE_DEFINITIONS RA2_LONG32)
# The asset folder loader rebuilds thousands of pictures at start, so it is optimised in every build.
set_source_files_properties("${CMAKE_SOURCE_DIR}/port/sdl/asset_folder.cpp" PROPERTIES COMPILE_OPTIONS "-O2")
set_target_properties(gamemd PROPERTIES CXX_STANDARD 14 CXX_EXTENSIONS ON)
target_include_directories(gamemd PRIVATE
  "${HDR}" "${HDR}/vqalib"
  "${CMAKE_SOURCE_DIR}/port/win32/include" "${CMAKE_SOURCE_DIR}/port/sdl")
target_compile_definitions(gamemd PRIVATE RA2_SDL=1 WIN32 NDEBUG _ALLOW_KEYWORD_MACROS NO_BLOWFISH_DLL)
target_compile_options(gamemd PRIVATE
  -include "${CMAKE_SOURCE_DIR}/port/sdl/prefix.h"
  -fms-extensions -fms-compatibility -fms-compatibility-version=19 -fdelayed-template-parsing -fshort-wchar -Xclang -fno-wchar -fno-strict-aliasing
  -fno-exceptions
  -fno-builtin-wcslen -fno-builtin-wcscpy -fno-builtin-wcsncpy -fno-builtin-wcscmp -fno-builtin-wcsncmp -fno-builtin-wcschr -fno-builtin-wcsrchr -fno-builtin-wcscat -fno-builtin-wmemcpy -fno-builtin-wmemset -fno-builtin-wmemcmp -fno-builtin-wmemchr -fno-builtin-wmemmove
  -Wno-everything)
add_library(ra2inspect STATIC "${CMAKE_SOURCE_DIR}/port/inspect/inspect_server.c")
# Metal presentation, built apart so the game's compile flags never reach Objective-C++.
enable_language(OBJCXX)
file(GLOB_RECURSE GPU_SOURCES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/port/sdl/*.mm")
add_library(ra2gpu STATIC ${GPU_SOURCES})
target_compile_options(ra2gpu PRIVATE -fobjc-arc)
target_link_libraries(ra2gpu PRIVATE SDL2::SDL2 "-framework Metal" "-framework QuartzCore" "-framework Foundation")
target_link_libraries(gamemd PRIVATE SDL2::SDL2 ZLIB::ZLIB ra2inspect ra2gpu)
