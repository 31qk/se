@echo off
REM Dev build for Windows: compiles every .cpp under src\ with MinGW g++.
setlocal enabledelayedexpansion
cd /d "%~dp0"
set SOURCES=
for /r src %%f in (*.cpp) do set SOURCES=!SOURCES! "%%f"
REM -static bundles libgcc/libstdc++/winpthread into the exe (no DLLs to ship).
g++ -std=c++20 -O2 -Wall -Wextra -Wno-cast-function-type -Isrc %SOURCES% -o se.exe -static -static-libgcc -static-libstdc++ -lopengl32 -lgdi32 -luser32
if %errorlevel%==0 (echo Built se.exe) else (echo Build failed & exit /b 1)
