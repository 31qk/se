#!/usr/bin/env bash
# Build + run the headless core tests (no GPU needed). Works with native g++ on
# Linux/macOS and with MinGW g++ on Windows (Git Bash / MSYS).
set -e
cd "$(dirname "$0")"
g++ -std=c++20 -O2 -Wall -Wextra -Isrc tools/test_core.cpp \
    src/scene/scenegraph.cpp src/universe/orbit.cpp src/universe/system.cpp \
    src/universe/galaxy.cpp src/universe/star_octree.cpp src/universe/universe.cpp \
    src/universe/gasgiant.cpp src/gfx/camera.cpp src/procedural/noise.cpp \
    src/procedural/blackbody.cpp -o test_core
./test_core
