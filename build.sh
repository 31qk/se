#!/usr/bin/env bash
# Dev build: compiles every .cpp under src/ with MinGW g++, one job per core
# (a full recompile every time, so it can never go stale — just parallel).
# "./build.sh release" also passes -mwindows so se.exe opens without a console.
set -e
cd "$(dirname "$0")"

CXX=${CXX:-g++}
FLAGS="-std=c++20 -O2 -Wall -Wextra -Wno-cast-function-type -Isrc"
# -static bundles libgcc/libstdc++/winpthread into the exe (no DLLs to ship).
LINK="-static -static-libgcc -static-libstdc++ -lopengl32 -lgdi32 -luser32"
if [ "$1" = "release" ]; then LINK="$LINK -mwindows"; fi

OBJ=.build
JOBS=$(nproc 2>/dev/null || echo 4)
mkdir -p "$OBJ"
rm -f "$OBJ"/*.o   # a deleted source must not leave a stale object behind

SRC=$(find src -name '*.cpp')
echo "Compiling ($JOBS jobs):"; echo "$SRC" | sed 's/^/  /'
export CXX FLAGS OBJ
echo "$SRC" | xargs -P"$JOBS" -n1 sh -c \
    '$CXX $FLAGS -c "$1" -o "$OBJ/$(echo "$1" | tr "/." "__").o"' _

$CXX $FLAGS "$OBJ"/*.o -o se.exe $LINK
echo "Built se.exe"
