# LittleBigRecomp -- LittleBigPlanet (BCES00141, v02.00) statically recompiled
# onto the ps3recomp runtime (git submodule in ps3recomp/).
#
#   python tools/relift.py              # lift game/EBOOT.elf -> src/recomp, src/gen
#   cmake -S . -B build -G Ninja && cmake --build build        (Linux, Mac)
#   tools\build.bat, or oneclick\Build LittleBigPlanet.bat    (Windows: clang-cl and Visual Studio's libraries)
#   ./build/LittleBigRecomp vfs/PS3_GAME/USRDIR/EBOOT.elf
cmake_minimum_required(VERSION 3.20)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "build type" FORCE)
endif()

project(LittleBigRecomp C CXX)
# Windows builds with clang-cl (the options below are clang-cl's). A plain "cmake" in a
# shell finds LLVM's clang.exe instead and every file then fails with "no such file or
# directory: '/clang:-march=x86-64-v3'" (issue #3): stop at once and say what to run.
if(WIN32 AND NOT MSVC)
    message(FATAL_ERROR "LittleBigRecomp builds on Windows with clang-cl, not ${CMAKE_C_COMPILER}. "
        "Use \"oneclick\\Build LittleBigPlanet.bat\" (or tools\\build.bat), and delete the build folder "
        "first: it remembers the compiler.")
endif()
set(CMAKE_C_STANDARD 17)
set(CMAKE_CXX_STANDARD 20)

set(PS3RECOMP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/ps3recomp")

# Windows renders with Vulkan, the draw engine the Mac version uses, and needs
# LunarG's SDK to build it. Looked up on every configure and forced: a build
# folder first configured without the SDK remembered "no Vulkan" for good, and
# the build then failed at its last step (#14).
if(WIN32)
    file(TO_CMAKE_PATH "$ENV{VULKAN_SDK}" VULKAN_SDKS)
    file(GLOB VULKAN_SDKS_INSTALLED "C:/VulkanSDK/*")
    list(SORT VULKAN_SDKS_INSTALLED COMPARE NATURAL ORDER DESCENDING)
    set(VULKAN_SDK_DIR "")
    foreach(sdk IN LISTS VULKAN_SDKS VULKAN_SDKS_INSTALLED)
        # an install that did not finish leaves a folder without the headers
        if(NOT VULKAN_SDK_DIR AND EXISTS "${sdk}/Include/vulkan/vulkan.h")
            set(VULKAN_SDK_DIR "${sdk}")
        endif()
    endforeach()
    if(NOT VULKAN_SDK_DIR)
        message(FATAL_ERROR "The Vulkan SDK isn't there (looked in VULKAN_SDK \"$ENV{VULKAN_SDK}\" and C:/VulkanSDK). "
            "Install it from https://vulkan.lunarg.com/sdk/home#windows, then build again.")
    endif()
    message(STATUS "Vulkan SDK: ${VULKAN_SDK_DIR}")
    set(PS3RECOMP_RSX_VULKAN ON CACHE BOOL "Build the Vulkan RSX backend" FORCE)
    set(PS3RECOMP_VULKAN_INCLUDE_DIR "${VULKAN_SDK_DIR}/Include" CACHE PATH "Vulkan headers" FORCE)
endif()
# x86: AVX2, FMA and BMI2 (any PC processor since about 2015). The SPU's shifts,
# conversions and floats are a few instructions with them and loops over the
# lanes without, and a guest fmadd is one instruction instead of a library call.
option(LBP_X86_V3 "Build for x86-64-v3 processors (AVX2, FMA)" ON)
if(LBP_X86_V3 AND WIN32 AND CMAKE_SYSTEM_PROCESSOR MATCHES "AMD64|x86_64")
    add_compile_options("/clang:-march=x86-64-v3" "/clang:-ffp-contract=off")
    # SPU code runs with the processor rounding toward zero, as the SPU does.
    add_compile_definitions(SPU_X86_RZ=1)
endif()
# Profile-guided build (steps in docs/WINDOWS.md): gen counts what runs while
# the game is played, use compiles for those counts. The counts are made from
# the player's own game and stay on the PC, like the lifted code itself.
set(LBP_PGO "" CACHE STRING "Profile-guided build: empty, gen or use")
set(LBP_PGO_DATA "" CACHE FILEPATH "The merged counts, for LBP_PGO=use")
if(LBP_PGO STREQUAL "gen")
    add_compile_options(-fprofile-generate)
    add_compile_definitions(LBP_PGO_GEN=1)
    get_filename_component(_llvm "${CMAKE_CXX_COMPILER}" DIRECTORY)
    file(GLOB _clang_rt "${_llvm}/../lib/clang/*/lib/windows")
    add_link_options("/LIBPATH:${_clang_rt}" clang_rt.profile-x86_64.lib)
elseif(LBP_PGO STREQUAL "use")
    file(TO_CMAKE_PATH "${LBP_PGO_DATA}" LBP_PGO_DATA)
    add_compile_options("-fprofile-use=${LBP_PGO_DATA}" -Wno-profile-instr-unprofiled
        -Wno-profile-instr-out-of-date -Wno-backend-plugin)
endif()
add_subdirectory("${PS3RECOMP_DIR}" "${CMAKE_BINARY_DIR}/ps3recomp_sdk" EXCLUDE_FROM_ALL)

file(GLOB RECOMP_SOURCES "src/recomp/*.cpp")
file(GLOB GEN_SOURCES    "src/gen/*.cpp" "src/gen/*.c")
file(GLOB_RECURSE SPU_SOURCES "src/spu_gen/*.c")
if(SPU_SOURCES)
    # musttail indirect-branch fast path; must be built here, by clang.
    list(APPEND SPU_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/ps3recomp/runtime/spu/spu_dispatch_mt.c")
endif()
file(GLOB PORT_SOURCES   "src/port/*.cpp" "src/port/*.c")
if(NOT RECOMP_SOURCES)
    message(FATAL_ERROR "src/recomp/ is empty -- run tools/relift.py first")
endif()

# The PS5's app holds none of the game's code: that is lbp.ps5.prx, which the
# player's PC tool makes (ps5/maker, ps5/split.h).
option(LBP_GAME_FILE "Leave the lifted code out: it comes in a file of its own (PS5)" OFF)
if(LBP_GAME_FILE)
    set(RECOMP_SOURCES "")
    set(SPU_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/ps3recomp/runtime/spu/spu_dispatch_mt.c")
endif()

add_executable(LittleBigRecomp
    "${PS3RECOMP_DIR}/runtime/ppu/tests/boot_main.cpp"
    "${PS3RECOMP_DIR}/runtime/ppu/ppu_loader.cpp"
    "${PS3RECOMP_DIR}/runtime/ppu/ppu_hle.cpp"
    "${PS3RECOMP_DIR}/runtime/ppu/ppu_sysprx.cpp"
    "${PS3RECOMP_DIR}/runtime/ppu/ppu_fs.cpp"
    ${PORT_SOURCES}
    ${GEN_SOURCES}
    ${SPU_SOURCES}
    ${RECOMP_SOURCES}
)

target_include_directories(LittleBigRecomp PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src/recomp"
    "${PS3RECOMP_DIR}/include"
    "${PS3RECOMP_DIR}/runtime/ppu"
    "${PS3RECOMP_DIR}/runtime/spu"
    "${PS3RECOMP_DIR}/runtime/memory"
    "${PS3RECOMP_DIR}/runtime/syscalls"
    "${PS3RECOMP_DIR}/runtime/platform"
    "${PS3RECOMP_DIR}/libs/video"
)
target_link_libraries(LittleBigRecomp PRIVATE ps3recomp_runtime)
set_target_properties(LittleBigRecomp PROPERTIES LINKER_LANGUAGE CXX)

if(WIN32)
    if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        message(FATAL_ERROR "The lifted code needs clang-cl: use tools\\build.bat, or add "
            "-DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl")
    endif()
    # dbghelp names crash addresses, winmm is the 1 ms timer, the rest is the
    # window and the Direct3D 12 renderer.
    target_link_libraries(LittleBigRecomp PRIVATE
        dbghelp user32 gdi32 winmm d3d12 dxgi d3dcompiler dxguid uuid ws2_32 ole32 bcrypt)
    # Every guest call is a host call, and the guest's main thread runs on the
    # program's own: the same 512 MB of stack it gets on macOS. It's reserved,
    # not used, until the calls go that deep.
    target_link_options(LittleBigRecomp PRIVATE /STACK:536870912 /DEBUG)
    target_compile_definitions(LittleBigRecomp PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX)
endif()

# Lifted code type-puns guest memory, relies on wrapping signed arithmetic and
# must not grow FMAs the PPU did not have. clang-cl takes clang's own options
# after /clang:, and drops the ones it doesn't know with only a warning.
set(LIFT_OPTIONS -fno-strict-aliasing -fwrapv -ffp-contract=off)
if(MSVC)
    list(TRANSFORM LIFT_OPTIONS PREPEND "/clang:")
endif()
target_compile_options(LittleBigRecomp PRIVATE ${LIFT_OPTIONS})
# Guest memory has types of its own in these files (tools/ppu_fast.py), which is
# what lets registers stay in registers. PPU_FAST_FP: which of two NaNs comes
# out of an addition makes no difference to this game.
if(MSVC)
    set(RECOMP_OPTIONS "-w;/clang:-fstrict-aliasing;/GS-")
else()
    set(RECOMP_OPTIONS "-w;-fstrict-aliasing")
endif()
if(RECOMP_SOURCES)
set_source_files_properties(${RECOMP_SOURCES} PROPERTIES COMPILE_OPTIONS "${RECOMP_OPTIONS}"
    COMPILE_DEFINITIONS "PPU_PLAY=1;PPU_FAST_FP=1")
endif()
# Records every function the game enters, for the FN_* diagnostics and the stall
# reports: a store and an exception scope in each, so not in a build to play.
option(LBP_FN_TRACE "Record the game's function calls (diagnostics)" OFF)
if(LBP_FN_TRACE)
    set_property(SOURCE ${RECOMP_SOURCES} APPEND PROPERTY COMPILE_DEFINITIONS LBP_FN_TRACE=1)
endif()
if(SPU_SOURCES)
    set_source_files_properties(${SPU_SOURCES} PROPERTIES
        INCLUDE_DIRECTORIES "${PS3RECOMP_DIR}/runtime/spu;${PS3RECOMP_DIR}/include"
        COMPILE_DEFINITIONS "SPU_USE_DISPATCH_MT;SPU_LS_PROBES=0"
        COMPILE_OPTIONS "-w;-O2")
endif()

option(LBP_V130 "The lifted code is the 1.30 update's, not the disc's" OFF)
if(LBP_V130)
    target_compile_definitions(LittleBigRecomp PRIVATE LBP_V130=1)
endif()

# What a player double-clicks: next to build/, without any of the game's code.
if(WIN32)
    enable_language(RC)
    add_executable(Launcher WIN32 src/launcher/launcher.c src/launcher/launcher.rc)
    target_compile_definitions(Launcher PRIVATE UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)
    target_link_libraries(Launcher PRIVATE user32 shell32 ole32)
    set_target_properties(Launcher PROPERTIES OUTPUT_NAME "Play LittleBigPlanet"
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/launcher")
endif()
