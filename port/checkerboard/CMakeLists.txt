# SPDX-License-Identifier: MIT
# Standalone fullscreen 1:1 pixel test, separate from the game build:
#   cmake -S port/checkerboard -B build/checkerboard && cmake --build build/checkerboard
cmake_minimum_required(VERSION 3.20)
project(checkerboard LANGUAGES C)
find_package(SDL2 REQUIRED)
add_executable(checkerboard checkerboard.c)
target_link_libraries(checkerboard PRIVATE SDL2::SDL2)
