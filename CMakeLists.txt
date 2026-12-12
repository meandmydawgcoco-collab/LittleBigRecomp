# LittleBigRecomp -- LittleBigPlanet (BCES00141, v02.00) statically recompiled
# onto the ps3recomp runtime (git submodule in ps3recomp/).
#
#   python tools/relift.py              # lift game/EBOOT.elf -> src/recomp, src/gen
#   cmake -S . -B build -G Ninja && cmake --build build        (Windows: tools\build.bat)
#   ./build/LittleBigRecomp vfs/PS3_GAME/USRDIR/EBOOT.elf
cmake_minimum_required(VERSION 3.20)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "build type" FORCE)
endif()

project(LittleBigRecomp C CXX)
set(CMAKE_C_STANDARD 17)
set(CMAKE_CXX_STANDARD 20)

set(PS3RECOMP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/ps3recomp")

# Windows renders with Vulkan when LunarG's SDK is there to build with: that
# is the draw engine the Mac version uses. Without it, Direct3D 12.
if(WIN32)
    file(TO_CMAKE_PATH "$ENV{VULKAN_SDK}" VULKAN_SDKS)
    if(NOT VULKAN_SDKS)
        file(GLOB VULKAN_SDKS "C:/VulkanSDK/*")
    endif()
    if(VULKAN_SDKS)
        list(SORT VULKAN_SDKS COMPARE NATURAL ORDER DESCENDING)
        list(GET VULKAN_SDKS 0 VULKAN_SDK_DIR)
        if(EXISTS "${VULKAN_SDK_DIR}/Include/vulkan/vulkan.h")
            option(PS3RECOMP_RSX_VULKAN "Build the Vulkan RSX backend" ON)
            set(PS3RECOMP_VULKAN_INCLUDE_DIR "${VULKAN_SDK_DIR}/Include" CACHE PATH "Vulkan headers")
        endif()
    endif()
    if(NOT PS3RECOMP_RSX_VULKAN)
        message(STATUS "No Vulkan SDK (https://vulkan.lunarg.com): building with Direct3D 12 only")
    endif()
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
set_source_files_properties(${RECOMP_SOURCES} PROPERTIES COMPILE_OPTIONS "-w")
if(SPU_SOURCES)
    set_source_files_properties(${SPU_SOURCES} PROPERTIES
        INCLUDE_DIRECTORIES "${PS3RECOMP_DIR}/runtime/spu;${PS3RECOMP_DIR}/include"
        COMPILE_DEFINITIONS SPU_USE_DISPATCH_MT
        COMPILE_OPTIONS "-w;-O2")
endif()
