@echo off
REM Build + run the headless core tests (no GPU needed) with MinGW g++.
cd /d "%~dp0"
g++ -std=c++20 -O2 -Wall -Wextra -Isrc tools/test_core.cpp ^
    src/scene/scenegraph.cpp src/universe/orbit.cpp src/universe/system.cpp ^
    src/universe/galaxy.cpp src/universe/star_octree.cpp src/universe/universe.cpp ^
    src/universe/gasgiant.cpp src/gfx/camera.cpp src/procedural/noise.cpp ^
    src/procedural/blackbody.cpp -o test_core.exe
if not %errorlevel%==0 (echo Test build failed & exit /b 1)
test_core.exe
