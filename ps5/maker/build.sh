#!/bin/bash
# build.sh <app folder> [out]: the player's download, in Git Bash. Needs MinGW's gcc, Rust and Python 3.13 (its own files go
# in the download, so that players need none). <app folder> is link-split.sh's app, which holds nothing of the game.
set -e
app=$(cd "${1:?the app folder from link-split.sh}" && pwd); cd "$(dirname "$0")"; me=$PWD; repo=$(cd ../.. && pwd); out=${2:-$me/out}; mkdir -p "$out" obj; out=$(cd "$out" && pwd)
[ -f ps5-native-tool.exe ] || { for f in zlib/*.c; do gcc -O2 -c "$f" -o "obj/$(basename "$f" .c).o"; done; g++ -std=c++20 -O2 -static -s -I zlib native/*.cpp obj/*.o -o ps5-native-tool.exe; }
home=$(cygpath -w "$HOME")
RUSTFLAGS="--remap-path-prefix=$home\\.cargo=/cargo --remap-path-prefix=$home=/home" cargo build --release -j 3 --target-dir "${TARGET:-target}"
cp "${TARGET:-target}/release/Make-LittleBigPlanet-PS5.exe" "$out/"
F="$out/files"; [ ! -d "$F" ] || rm -r "$F"; B="$F/build"; mkdir -p "$B/tools" "$B/ps5" "$B/src/port" "$B/ps3recomp"
cp relift.py levels_list130.py ../../tools/{add_fn_trace,ppu_fast,spu_locals,extract_iso,levels_fetch}.py "$B/tools/"
cp -r pylib "$B/"
R="$repo/ps3recomp"; cp -r "$R/tools" "$B/ps3recomp/tools"; (cd "$R"; find include runtime/{ppu,spu,memory,syscalls,platform} libs -name '*.h' -not -path '*/tests/*' | tar cf - -T -) | tar xf - -C "$B/ps3recomp"
cp "$repo"/src/port/*.h "$B/src/port/"; cp ../{ps5_compat.h,split.h,split_module.c,gen_slots.py,port-names.txt,library.ld} ps5-native-tool.exe "$B/ps5/"
find "$B" -name __pycache__ -prune -exec rm -r {} +
cp -r "$app" "$F/app"
P=$(py -3.13 -c "import sys;print(sys.base_prefix)"); P=$(cygpath "$P"); mkdir -p "$F/python/DLLs"
cp "$P"/{python.exe,python3.dll,python313.dll,vcruntime140.dll,vcruntime140_1.dll,LICENSE.txt} "$F/python/"
cp "$P"/DLLs/{_bz2,_ctypes,_hashlib,_lzma,_multiprocessing,_queue,_socket,_sqlite3,_ssl,_decimal,_overlapped,_asyncio,select,unicodedata}.pyd "$P"/DLLs/{libcrypto-3,libffi-8,libssl-3,sqlite3}.dll "$F/python/DLLs/"
(cd "$P"; tar cf - --exclude=__pycache__ --exclude=Lib/site-packages --exclude=Lib/test --exclude=Lib/idlelib --exclude=Lib/tkinter --exclude=Lib/turtledemo --exclude=Lib/ensurepip --exclude=Lib/lib2to3 --exclude=Lib/pydoc_data Lib) | tar xf - -C "$F/python"
(cd "$B"; find . -type f | sort | xargs cat | sha256sum | cut -c1-16) > "$out/v.tmp"; mv "$out/v.tmp" "$B/version.txt"
du -sh "$out" "$F"/*
