# SPDX-License-Identifier: MIT
# Native macOS (Apple Silicon) build of gamemd on SDL2, and an iOS app with
# -DCMAKE_SYSTEM_NAME=iOS. The matching VC6 build and the modern MSVC build never read this file.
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

set(RA2_IOS OFF)
if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
  set(RA2_IOS ON)
endif()

if(RA2_IOS)
  # SDL2 built for the same SDK, found through SDL2_DIR.
  set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE BOTH)
  find_package(SDL2 REQUIRED CONFIG)
  set(RA2_SDL_LIBS SDL2::SDL2main SDL2::SDL2-static)
else()
  find_package(SDL2 REQUIRED)
  set(RA2_SDL_LIBS SDL2::SDL2)
endif()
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

if(RA2_IOS)
  # Each upload to App Store Connect needs a higher build number.
  set(RA2_BUILD_NUMBER "1" CACHE STRING "The iOS app's build number (CFBundleVersion)")
  add_executable(gamemd MACOSX_BUNDLE ${GAME_SOURCES} ${PORT_SOURCES})
  set_target_properties(gamemd PROPERTIES
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_SOURCE_DIR}/port/ios/Info.plist.in"
    MACOSX_BUNDLE_GUI_IDENTIFIER "org.ra2decomp.gamemd"
    MACOSX_BUNDLE_BUNDLE_NAME "Yuri's Revenge"
    MACOSX_BUNDLE_BUNDLE_VERSION "${RA2_BUILD_NUMBER}"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "1.001")
  target_compile_definitions(gamemd PRIVATE RA2_IOS=1)
  # An Xcode archive installs only the app, so it can be uploaded to App Store Connect.
  # It runs on iPhone and iPad.
  set_target_properties(gamemd PROPERTIES XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1,2" XCODE_ATTRIBUTE_SKIP_INSTALL NO XCODE_ATTRIBUTE_INSTALL_PATH "/Applications"
    XCODE_ATTRIBUTE_GCC_GENERATE_DEBUGGING_SYMBOLS YES XCODE_ATTRIBUTE_DEBUG_INFORMATION_FORMAT "dwarf-with-dsym")
  # The player's game folder, named by RA2_IOS_GAME_DATA, travels inside the app; without it the
  # player copies the game into the app's Documents folder.
  set(RA2_IOS_GAME_DATA "" CACHE PATH "The game folder to bundle into the iOS app")
  if(RA2_IOS_GAME_DATA)
    add_custom_command(TARGET gamemd POST_BUILD
      COMMAND sh "${CMAKE_SOURCE_DIR}/port/ios/add_game_data.sh" "${RA2_IOS_GAME_DATA}" "$<TARGET_BUNDLE_DIR:gamemd>"
      VERBATIM)
  endif()
  # The app icon comes from the player's RA2MD.ico, named by RA2_GAME_ICON; without it the app has none.
  set(RA2_GAME_ICON "" CACHE FILEPATH "The game's RA2MD.ico, for the iOS app icon")
  if(RA2_GAME_ICON)
    # Xcode signs the bundle itself after this step; other generators re-sign it here.
    set(RA2_ICON_RESIGN codesign --force --sign - "$<TARGET_BUNDLE_DIR:gamemd>")
    if(CMAKE_GENERATOR STREQUAL "Xcode")
      set(RA2_ICON_RESIGN true)
    endif()
    add_custom_command(TARGET gamemd POST_BUILD
      COMMAND python3 "${CMAKE_SOURCE_DIR}/port/ios/add_icon.py" "${RA2_GAME_ICON}" "$<TARGET_BUNDLE_DIR:gamemd>"
              "${CMAKE_OSX_SYSROOT}" "${CMAKE_OSX_DEPLOYMENT_TARGET}" "${CMAKE_CURRENT_BINARY_DIR}/icon"
      COMMAND ${RA2_ICON_RESIGN}
      VERBATIM)
  endif()
else()
  add_executable(gamemd ${GAME_SOURCES} ${PORT_SOURCES})
endif()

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
set(RA2_INTERNET_SERVER "" CACHE STRING "Game server of the Internet button: host, host:port, or a Supabase project's https address")
set(RA2_INTERNET_KEY "" CACHE STRING "Public key of the Supabase project")
target_compile_definitions(gamemd PRIVATE "RA2_INTERNET_SERVER=\"${RA2_INTERNET_SERVER}\"" "RA2_INTERNET_KEY=\"${RA2_INTERNET_KEY}\"" RA2_SDL=1 WIN32 NDEBUG _ALLOW_KEYWORD_MACROS NO_BLOWFISH_DLL)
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
target_include_directories(ra2gpu PRIVATE "${CMAKE_SOURCE_DIR}/port/sdl")
target_link_libraries(ra2gpu PRIVATE ${RA2_SDL_LIBS} "-framework Metal" "-framework QuartzCore" "-framework Foundation" "-framework Security")
target_link_libraries(gamemd PRIVATE ${RA2_SDL_LIBS} ZLIB::ZLIB ra2inspect ra2gpu)
