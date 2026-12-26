#!/usr/bin/env bash
# compile.sh <lifted> [configure]: in WSL (Ubuntu). Compiles the port and the runtime for the PS5 into one archive,
# $WORK/build/LittleBigRecomp.a. Nothing of the game goes in: <lifted> is a folder with src/gen and src/recomp/ppu_recomp.h
# as ps5/maker/relift.py makes them from your own EBOOT.elf (its names and call numbers, no code).
set -euo pipefail
lifted=$(cd "${1:?folder with src/gen and src/recomp}" && pwd); repo=$(cd "$(dirname "$0")/../.." && pwd)
VK=${PS5_VULKAN:-$HOME/ps5vk/PS5_Vulkan}      # https://github.com/mihawk-99/PS5_Vulkan, built
GLSLANG=${GLSLANG:-$HOME/lbp-ps5/deps/prefix}  # glslang 16.2.0 built with prospero-cmake
WORK=${WORK:-$HOME/lbp-ps5/public}; src=$WORK/src; build=$WORK/build; S=$VK/.deps/native/ps5-payload-sdk; mkdir -p "$src"
rsync -a --delete --exclude .git --exclude /src/recomp --exclude /src/gen --exclude /src/spu_gen --exclude '/build*' --exclude /hdd --exclude /disc --exclude /game --exclude /gamedata \
    --exclude /levels --exclude /run --exclude /analysis --exclude /ps5/maker "$repo"/ "$src"/
mkdir -p "$src/src/recomp" "$src/src/gen"; rsync -a "$lifted"/src/gen/*.cpp "$src/src/gen/"; rsync -a "$lifted/src/recomp/ppu_recomp.h" "$src/src/recomp/"
[ -f "$src/src/recomp/none.cpp" ] || echo '/* the game is a file of its own */' > "$src/src/recomp/none.cpp"
flags="-DLBP_PS5=1 -march=znver2 -include $src/ps5/ps5_compat.h -ffile-prefix-map=$src=/lbp -Wno-error=implicit-function-declaration"
# SPU code runs with MXCSR rounding toward zero (spu_float_mode_enter), so its single-precision ops are the host's own
flags="$flags -DSPU_X86_RZ=1 -ffp-contract=off"
if [ "${2:-}" = configure ] || [ ! -f "$build/build.ninja" ]; then
  rm -rf "$build"
  "$S/bin/prospero-cmake" -G Ninja -S "$src" -B "$build" -DCMAKE_BUILD_TYPE=Release -DLBP_X86_V3=OFF -DLBP_V130=ON -DLBP_GAME_FILE=ON \
    -DPS3RECOMP_RSX_VULKAN=ON -DPS3RECOMP_VULKAN_INCLUDE_DIR="$VK/.deps/work/radv-src/include" \
    -DSDL2_DIR="$src/ps5/cmake" -Dglslang_DIR="$GLSLANG/lib/cmake/glslang" \
    "-DCMAKE_CXX_LINK_EXECUTABLE=<CMAKE_AR> qcS <TARGET>.a <OBJECTS>" "-DCMAKE_C_LINK_EXECUTABLE=<CMAKE_AR> qcS <TARGET>.a <OBJECTS>" \
    -DCMAKE_C_FLAGS="$flags" -DCMAKE_CXX_FLAGS="$flags" > "$WORK/configure.log" 2>&1 || { tail -30 "$WORK/configure.log"; exit 1; }
fi
rm -f "$build/LittleBigRecomp.a"   # the archive "link" appends, so each build writes a fresh one
ninja -C "$build" -j"${JOBS:-3}" LittleBigRecomp > "$WORK/build.log" 2>&1 && echo "build ok" || { grep 'error:' "$WORK/build.log" | sort | uniq -c | head -30; tail -5 "$WORK/build.log"; exit 1; }
