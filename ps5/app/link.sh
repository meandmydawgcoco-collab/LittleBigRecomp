#!/usr/bin/env bash
# link.sh <out>: in WSL, after compile.sh. Links its archive with the PS5 parts and PS5_Vulkan's RADV into a signed app
# folder, <out>. It holds nothing of the game.
set -euo pipefail
app=${1:?where the app folder goes}; here=$(cd "$(dirname "$0")" && pwd)
root=${PS5_VULKAN:-$HOME/ps5vk/PS5_Vulkan}; GLSLANG=${GLSLANG:-$HOME/lbp-ps5/deps/prefix}
WORK=${WORK:-$HOME/lbp-ps5/public}; src=$WORK/src; build=$WORK/build; work=$WORK/link
sdk_root=$root/.deps/native/ps5-payload-sdk
native=$root/tooling/native
archive=$root/.deps/native/radv-release/lib/libvulkan_radeon.ps5.a
mkdir -p "$work/obj" "$work/stubs"
cc() { PS5_PAYLOAD_SDK="$sdk_root" sh "$root/tooling/prospero-clang18" "$@"; }
tool=$root/build/host/ps5-native-tool
vk=$root/.deps/work/radv-src/include
def=-DLBP_V130
echo "== compile"
cc -std=c11 -O2 $def -ffile-prefix-map=$src=/lbp -I $src/ps5/sdl -I $vk -c $src/ps5/sdl_ps5.c -o "$work/obj/sdl_ps5.o"
cc -std=c11 -O2 $def -ffile-prefix-map=$src=/lbp -c $src/ps5/lbp_entry.c -o "$work/obj/lbp_entry.o"
cc -std=c11 -O2 -ffile-prefix-map=$src=/lbp -c $src/ps5/ps5_libc_extra.c -o "$work/obj/ps5_libc_extra.o"
cc -std=c11 -O2 -ffile-prefix-map=$src=/lbp -c $src/ps5/split_app.c -o "$work/obj/split_app.o"
python3 $src/ps5/gen_slots.py $src/ps5/port-names.txt app "$work/obj/slots.S"; cc -c "$work/obj/slots.S" -o "$work/obj/slots.o"
cc -std=c11 -O2 -ffile-prefix-map=$src=/lbp -c $src/ps5/emutls_fast.c -o "$work/obj/emutls_fast.o"
cc -std=c++20 -O2 -fno-exceptions -fno-rtti -c "$native/app_crt.cpp" -o "$work/obj/app_crt.o"
cc -std=c++20 -O2 -fno-exceptions -fno-rtti -c "$native/app_cpp_runtime.cpp" -o "$work/obj/app_cpp_runtime.o"
stub() {
    cc -std=c11 -O2 -fPIC -c "$root/$2" -o "$work/obj/$1_stub.o"
    "$sdk_root/bin/prospero-lld" --shared -soname "$1.prx" -o "$work/stubs/$1.so" "$work/obj/$1_stub.o"
}
stub libSceAgc vendor/ps5/sdk/stubs/agc_canary_link_stub.c
stub libSceAgcDriver vendor/ps5/sdk/stubs/agc_driver_canary_link_stub.c
echo "== link"
# boot_main.cpp's main is the game's; lbp_entry.c's main starts it
# and every thread the game's side starts goes through emutls_fast.c's lbp_pthread_create
llvm-objcopy --redefine-sym main=lbp_main --redefine-sym pthread_create=lbp_pthread_create "$build/LittleBigRecomp.a" "$work/game.a"
libs=""; mkdir -p "$work/libs"; n=0
for l in $(find $build -name '*.a' ! -name LittleBigRecomp.a); do n=$((n+1)); llvm-objcopy --redefine-sym pthread_create=lbp_pthread_create "$l" "$work/libs/$n.a"; libs="$libs $work/libs/$n.a"; done
glslang=$(ls $GLSLANG/lib/*.a | tr '\n' ' ')
source "$root/tools/radv-link.sh"
radv_link_recipe "$root" "$sdk_root" "$archive"
"$sdk_root/bin/prospero-lld" "${radv_linker_script[@]}" --eh-frame-hdr "${radv_link_flags[@]}" \
    --version-script "$here/app-symbols.map" --exclude-libs=ALL -e _start -o "$work/llvm-pie.elf" \
    "$work/obj/app_crt.o" "$work/obj/app_cpp_runtime.o" "$work/obj/lbp_entry.o" "$work/obj/sdl_ps5.o" "$work/obj/ps5_libc_extra.o" "$work/obj/emutls_fast.o" "$work/obj/split_app.o" "$work/obj/slots.o" --wrap=__emutls_get_address \
    --whole-archive "$work/game.a" --no-whole-archive --start-group $libs $glslang --end-group \
    "$work/stubs/libSceAgc.so" "$work/stubs/libSceAgcDriver.so" "${radv_link_inputs[@]}" \
    --as-needed "$sdk_root"/target/lib/*.so 2>&1 | tee "$work/link.log" | { grep -v "^warning" || true; } | head -60
[ -f "$work/llvm-pie.elf" ] || { echo "link failed"; exit 1; }
"$sdk_root/bin/llvm-strip" --strip-debug "$work/llvm-pie.elf" 2>/dev/null || true
"$tool" link --in "$work/llvm-pie.elf" --out "$work/eboot.elf" --stub-dir "$sdk_root/target/lib" \
    --stub "$work/stubs/libSceAgc.so" --stub "$work/stubs/libSceAgcDriver.so" \
    --module-sdk 0x02000009 --companion-sdk 0x08050001 --file-name eboot.elf
rm -rf "$app"; mkdir -p "$app/sce_sys" "$app/sce_module"
"$tool" self --sign --in "$work/eboot.elf" --out "$app/eboot.bin" --magic 0x1D3D154F
cp -r "$here"/sce_sys/. "$app/sce_sys/"
cp "$root/runtime/libc.prx" "$app/sce_module/libc.prx"
ls -la "$app" "$app/eboot.bin"
echo "== done"
