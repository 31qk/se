@echo off
REM Dev build for Windows: compiles every .cpp under src\ with MinGW g++.
REM "build.bat release" also passes -mwindows (exe opens without a console).
REM Plain expansion + `call set` so paths containing ! are not corrupted.
setlocal
cd /d "%~dp0"
set LINKEXTRA=
if /i "%~1"=="release" set LINKEXTRA=-mwindows
set SOURCES=
for /r src %%f in (*.cpp) do call set SOURCES=%%SOURCES%% "%%f"
REM -static bundles libgcc/libstdc++/winpthread into the exe (no DLLs to ship).
g++ -std=c++20 -O2 -Wall -Wextra -Wno-cast-function-type -Isrc %SOURCES% -o se.exe -static -static-libgcc -static-libstdc++ -lopengl32 -lgdi32 -luser32 %LINKEXTRA%
if %errorlevel%==0 (echo Built se.exe) else (echo Build failed & exit /b 1)
