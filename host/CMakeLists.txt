cmake_minimum_required(VERSION 3.20)

# Host application for the N64Recomp output of Conker's Bad Fur Day (US).
# RecompiledFuncs/ must exist first (`python recomp/recompile.py`; build.cmd / build.sh run it).
#
# Windows (RT64 window, keyboard and controllers) with MSVC:
#   host\build_windows.cmd   (sets up MSVC, then configures and builds host/build-win)
# Linux/WSL and macOS (Metal; use Apple's clang, /usr/bin/clang):
#   cmake -S host -B host/build -G Ninja -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_BUILD_TYPE=RelWithDebInfo
#   cmake --build host/build

# Netplay (issue #126), off until it has been reviewed and tested. So far: the determinism harness
# (--record, --replay, --hash-log: src/netplay/harness.cpp) and the transport (src/netplay/net).
option(CONKER_NETPLAY "Build the netplay work in progress" OFF)
if (CONKER_NETPLAY)
    # On Windows, protobuf from vcpkg: set up before project().
    include("${CMAKE_CURRENT_SOURCE_DIR}/src/netplay/net/vcpkg.cmake")
endif()

project(ConkerRecomp C CXX)
if (APPLE)
    # RT64 and RecompFrontend have Objective-C++ sources (Metal, Cocoa); rt64 enables
    # the languages only in its own directory.
    enable_language(OBJC OBJCXX)
endif()

# Netplay runs the same game on every machine, so every compiler has to turn its floating-point code into the
# same arithmetic. Clang fuses a multiply and an add into one instruction (one rounding instead of two) where the
# processor has it, as ARM's always does (Apple Silicon); MSVC doesn't unless asked. So no fusing, for every
# target here (the recompiled game, the runtime, the host).
if (CONKER_NETPLAY AND NOT MSVC)
    add_compile_options(-ffp-contract=off)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED True)
set(CMAKE_CXX_EXTENSIONS OFF)
# MSVC compiles C as C89 unless told otherwise; o1heap needs C99.
set(CMAKE_C_STANDARD 11)

# OFF builds a headless host (null renderer, no input or sound), for tests.
option(CONKER_RT64 "Render with RT64 in an SDL window" ON)

set(REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/..")
set(RT64_DIR "${REPO_ROOT}/tools/rt64")

add_subdirectory("${REPO_ROOT}/tools/N64ModernRuntime" "${CMAKE_CURRENT_BINARY_DIR}/N64ModernRuntime")
if (MSVC)
    # MSVC 14.51 hits an internal compiler error optimising librecomp's flash.cpp.
    set_source_files_properties("${REPO_ROOT}/tools/N64ModernRuntime/librecomp/src/flash.cpp"
        DIRECTORY "${REPO_ROOT}/tools/N64ModernRuntime/librecomp"
        PROPERTIES COMPILE_OPTIONS "/Od")
endif()

# The recompiled game code. recomp/recompile.py records hashes of the files that shape it; stop if
# any has changed since, as the build would otherwise quietly use stale code.
function(check_recomp_inputs folder)
    set(stamp "${REPO_ROOT}/${folder}/inputs.sha256")
    if (NOT EXISTS "${stamp}")
        message(FATAL_ERROR "${folder}/ is missing or predates input tracking: run build.cmd / build.sh, or `python recomp/recompile.py`.")
    endif()
    file(READ "${stamp}" stamp_text)
    set(expected "")
    foreach(input ${ARGN})
        file(READ "${REPO_ROOT}/${input}" input_text)
        string(REPLACE "\r" "" input_text "${input_text}")
        string(SHA256 input_hash "${input_text}")
        string(APPEND expected "${input_hash} ${input}\n")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${REPO_ROOT}/${input}")
    endforeach()
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${stamp}")
    if (NOT stamp_text STREQUAL expected)
        message(FATAL_ERROR "${folder}/ is out of date (${ARGN} changed since it was generated): run build.cmd / build.sh, or `python recomp/recompile.py`, then build again.")
    endif()
endfunction()
set(RECOMP_INPUTS conker.toml recomp/conker.us.syms.toml recomp/code_rewrites.txt recomp/n64recomp.patch recomp/unpack_rom.py recomp/emit_tlb_pages.py recomp/audio_ucode.toml)
check_recomp_inputs(RecompiledFuncs ${RECOMP_INPUTS})
# The EU version's (recompile.py makes it when the European ROM is at conker/baserom.eu.z64): the game
# then plays either ROM.
set(RECOMP_EU_INPUTS ${RECOMP_INPUTS} recomp/conker.eu.syms.toml recomp/eu_code_rewrites.txt recomp/eu_config.py recomp/make_eu_syms.py recomp/eu_patches.toml recomp/eu_mod_map.py recomp/make_eu_addresses.py)
set(CONKER_EU OFF)
if (EXISTS "${REPO_ROOT}/RecompiledFuncsEU/inputs.sha256")
    check_recomp_inputs(RecompiledFuncsEU ${RECOMP_EU_INPUTS})
    set(CONKER_EU ON)
endif()
file(GLOB RECOMPILED_FUNCS CONFIGURE_DEPENDS "${REPO_ROOT}/RecompiledFuncs/funcs_*.c")
add_library(RecompiledFuncs STATIC ${RECOMPILED_FUNCS} "${REPO_ROOT}/RecompiledFuncs/tlb_pages.c")
target_include_directories(RecompiledFuncs PRIVATE
    "${REPO_ROOT}/tools/N64ModernRuntime/N64Recomp/include"
    "${REPO_ROOT}/RecompiledFuncs"
)
# funcs.h does not declare the libultra functions N64Recomp skips (the runtime
# provides them), and the generated code has many unused labels and variables.
# setjmp.h is for conker.toml's hooks on the script interpreter's abort (func_150AE280).
function(recompiled_code_options target)
    if (MSVC)
        target_compile_options(${target} PRIVATE /W0 /bigobj /FIsetjmp.h)
    else()
        target_compile_options(${target} PRIVATE
            -include setjmp.h
            -Wno-implicit-function-declaration
            -Wno-unused-label
            -Wno-unused-variable
            -Wno-unused-but-set-variable
            -fno-strict-aliasing
        )
    endif()
endfunction()
recompiled_code_options(RecompiledFuncs)
if (CONKER_EU)
    file(GLOB RECOMPILED_FUNCS_EU CONFIGURE_DEPENDS "${REPO_ROOT}/RecompiledFuncsEU/funcs_*.c")
    add_library(RecompiledFuncsEU STATIC ${RECOMPILED_FUNCS_EU} "${REPO_ROOT}/RecompiledFuncsEU/tlb_pages.c")
    target_include_directories(RecompiledFuncsEU PRIVATE
        "${REPO_ROOT}/tools/N64ModernRuntime/N64Recomp/include"
        "${REPO_ROOT}/RecompiledFuncsEU"
    )
    recompiled_code_options(RecompiledFuncsEU)
endif()

add_executable(ConkerRecomp
    src/main.cpp
    src/log_file.cpp
    src/null_renderer.cpp
    src/overlays.cpp
    src/ultra_extras.cpp
    src/host_state.cpp
    src/audio_clock.cpp
    src/mod_api.cpp
    src/rom_versions.cpp
    src/widescreen.cpp
    src/cutscene_aspect.cpp
    src/grey_frame.cpp
    src/windy_effects.cpp
    src/field_of_view.cpp
    src/interpolation.cpp
    src/model_detail.cpp
    src/shadow_smoothing.cpp
    src/render_fixes.cpp
    src/more_bots.cpp
    src/look_aim.cpp
    src/mouse_camera.cpp
    src/sound_volumes.cpp
    src/cheat_codes.cpp
    # The audio microcode, recompiled by RSPRecomp (recomp/audio_ucode.toml, run by recomp/recompile.py).
    "${REPO_ROOT}/RecompiledFuncs/rsp/audio_ucode.cpp"
)
if (MSVC)
    set_source_files_properties("${REPO_ROOT}/RecompiledFuncs/rsp/audio_ucode.cpp" PROPERTIES COMPILE_OPTIONS "/W0;/bigobj")
endif()
target_include_directories(ConkerRecomp PRIVATE
    "${REPO_ROOT}/tools/N64ModernRuntime/N64Recomp/include"
    "${REPO_ROOT}/RecompiledFuncs"
)
if (CONKER_EU)
    # Before librecomp, which it calls: Linux's linker takes from a library only what's been asked for so far.
    target_link_libraries(ConkerRecomp PRIVATE RecompiledFuncsEU)
    # overlays_eu.cpp includes RecompiledFuncsEU/recomp_overlays.inl (whose funcs.h is found beside it), and
    # eu_mods.cpp its mod_map.inl.
    target_sources(ConkerRecomp PRIVATE src/overlays_eu.cpp src/eu_mods.cpp)
    target_compile_definitions(ConkerRecomp PRIVATE CONKER_EU)
    message(STATUS "The EU version is built in (RecompiledFuncsEU/)")
endif()
target_link_libraries(ConkerRecomp PRIVATE RecompiledFuncs librecomp ultramodern)

if (CONKER_NETPLAY)
    target_sources(ConkerRecomp PRIVATE src/netplay/harness.cpp src/netplay/profile.cpp src/netplay/hello.cpp
        src/netplay/lockstep.cpp src/netplay/motion.cpp)
    target_compile_definitions(ConkerRecomp PRIVATE CONKER_NETPLAY)
    # The build id for the handshake (src/netplay/hello.cpp), from git at every build.
    set(CONKER_BUILD_ID_CPP "${CMAKE_CURRENT_BINARY_DIR}/netplay_build_id.cpp")
    add_custom_target(conker_build_id
        COMMAND "${CMAKE_COMMAND}" -DSOURCE_DIR=${REPO_ROOT} -DOUT=${CONKER_BUILD_ID_CPP}
            -P "${CMAKE_CURRENT_SOURCE_DIR}/src/netplay/build_id.cmake"
        BYPRODUCTS "${CONKER_BUILD_ID_CPP}")
    target_sources(ConkerRecomp PRIVATE "${CONKER_BUILD_ID_CPP}")
    add_dependencies(ConkerRecomp conker_build_id)
    # The transport (src/netplay/net): GameNetworkingSockets, which needs protobuf (on Windows from
    # vcpkg) and, but on Windows, OpenSSL.
    add_subdirectory(src/netplay/net)
    target_link_libraries(ConkerRecomp PRIVATE conker_netplay_net)
endif()

if (CONKER_RT64)
    set(RT64_STATIC ON CACHE BOOL "" FORCE)
    # RT64 only needs zstd's library. Its programs also copy man pages with a shell
    # command that breaks on a path with an apostrophe.
    set(ZSTD_BUILD_PROGRAMS OFF CACHE BOOL "" FORCE)
    if (NOT WIN32 AND NOT APPLE)
        # On Linux, RT64 renders with Vulkan into an SDL window (as in
        # Banjo: Recompiled): the window is created with SDL_WINDOW_VULKAN.
        # On macOS it renders with Metal into the window's CAMetalLayer.
        set(RT64_SDL_WINDOW_VULKAN ON CACHE BOOL "" FORCE)
        add_compile_definitions(PLUME_SDL_VULKAN_ENABLED RT64_SDL_WINDOW_VULKAN)
        # The file dialogs (Load ROM, mods) ask the desktop for its own through
        # xdg-desktop-portal (D-Bus) instead of opening a GTK one in the game: GTK
        # crashed building its dialog, which the launcher opens from its own thread,
        # not the one GTK started on.
        set(NFD_PORTAL ON CACHE BOOL "" FORCE)
    endif()
    add_subdirectory("${RT64_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/rt64")

    # RecompFrontend: the launcher, config and mod menus (recompui, on RmlUi) and
    # remappable input (recompinput). tools/RecompFrontend is an untracked checkout.
    if (WIN32)
        set(sdl2_SOURCE_DIR "${RT64_DIR}/src/contrib/mupen64plus-win32-deps/SDL2-2.26.3")
    else()
        # The system SDL2; RecompFrontend takes its headers from SDL2_INCLUDE_DIRS.
        find_package(SDL2 REQUIRED)
    endif()
    set(RECOMP_FRONTEND_N64MODERNRUNTIME_PATH "${REPO_ROOT}/tools/N64ModernRuntime")
    set(RECOMP_FRONTEND_RT64_PATH "${RT64_DIR}")
    # recompui compiles its shaders with rt64's build_*_shader functions, which use
    # these variables from rt64's own directory scope: repeat them here.
    set(DXC_COMMON_OPTS "-I${RT64_DIR}/src")
    set(DXC_DXIL_OPTS "-Wno-ignored-attributes")
    set(DXC_SPV_OPTS "-spirv" "-fspv-target-env=vulkan1.0" "-fvk-use-dx-layout")
    set(DXC_PS_OPTS "${DXC_COMMON_OPTS}" "-E" "PSMain" "-T ps_6_0" "-D DYNAMIC_RENDER_PARAMS")
    set(DXC_VS_OPTS "${DXC_COMMON_OPTS}" "-E" "VSMain" "-T vs_6_0" "-D DYNAMIC_RENDER_PARAMS" "-fvk-invert-y")
    if (CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
        set(DXC_ARCH x64)
    else()
        set(DXC_ARCH arm64)
    endif()
    if (WIN32)
        set(DXC "${RT64_DIR}/src/contrib/dxc/bin/x64/dxc.exe")
    elseif (APPLE)
        # recompui's shaders also go through spirv_cross_msl (rt64's target) and xcrun metal.
        set(DXC "DYLD_LIBRARY_PATH=${RT64_DIR}/src/contrib/dxc/lib/${DXC_ARCH}" "${RT64_DIR}/src/contrib/dxc/bin/${DXC_ARCH}/dxc-macos")
    else()
        set(DXC "LD_LIBRARY_PATH=${RT64_DIR}/src/contrib/dxc/lib/${DXC_ARCH}" "${RT64_DIR}/src/contrib/dxc/bin/${DXC_ARCH}/dxc-linux")
    endif()
    add_subdirectory("${REPO_ROOT}/tools/RecompFrontend" "${CMAKE_CURRENT_BINARY_DIR}/RecompFrontend")
    if (MSVC)
        # Their GCC-style -Wno-unused-parameter is an error for cl.
        set_property(TARGET recompui recompinput PROPERTY COMPILE_OPTIONS "")
    endif()
    target_link_libraries(ConkerRecomp PRIVATE recompui recompinput nfd)
    # recompui loads its fonts, icons and style sheet from assets/ next to the executable.
    add_custom_command(TARGET ConkerRecomp POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/assets" "$<TARGET_FILE_DIR:ConkerRecomp>/assets")

    target_sources(ConkerRecomp PRIVATE src/frontend.cpp src/conker_config.cpp src/audio_output.cpp src/rumble.cpp src/fps_counter.cpp src/reticle.cpp src/pad_mappings.cpp src/texture_packs.cpp src/gliden64_packs.cpp src/notices.cpp src/local_achievements.cpp src/achievement_play.cpp src/save_states.cpp src/console_window.cpp)

    # CONKER_RT64 selects the window build; the rest are what rt64 compiles its own headers with.
    target_compile_definitions(ConkerRecomp PRIVATE CONKER_RT64 HLSL_CPU)
    if (CONKER_NETPLAY)
        # The launcher's Netplay menu, "my view only", and the match's status on screen.
        target_sources(ConkerRecomp PRIVATE src/netplay/menu.cpp src/netplay/view.cpp src/netplay/status.cpp)
        # Desync recovery compresses the host's game with RT64's zstd (lockstep.cpp).
        target_link_libraries(ConkerRecomp PRIVATE libzstd_static)
        target_include_directories(ConkerRecomp PRIVATE "${RT64_DIR}/src/contrib/zstd/lib")
    endif()
    if (WIN32)
        target_compile_definitions(ConkerRecomp PRIVATE NOMINMAX)
    endif()
    # rt64 sets its include paths per directory, so repeat the ones its headers need.
    target_include_directories(ConkerRecomp PRIVATE
        "${RT64_DIR}/src"
        "${RT64_DIR}/src/contrib"
        "${RT64_DIR}/src/contrib/plume"
        "${RT64_DIR}/src/contrib/imgui"
        "${RT64_DIR}/src/contrib/hlslpp/include"
        "${RT64_DIR}/src/contrib/mupen64plus-core/src/api"
        "${RT64_DIR}/src/contrib/nativefiledialog-extended/src/include"
    )
    target_link_libraries(ConkerRecomp PRIVATE rt64)

    if (WIN32)
        set(SDL2_DIR "${RT64_DIR}/src/contrib/mupen64plus-win32-deps/SDL2-2.26.3")
        target_include_directories(ConkerRecomp PRIVATE "${SDL2_DIR}/include" "${RT64_DIR}/src/contrib/dxc/inc")
        target_link_directories(ConkerRecomp PRIVATE "${SDL2_DIR}/lib/x64")
        target_link_libraries(ConkerRecomp PRIVATE SDL2)
        # Runtime DLLs next to the executable: SDL2, and DXC which RT64 loads at startup.
        add_custom_command(TARGET ConkerRecomp POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${SDL2_DIR}/lib/x64/SDL2.dll"
                "${RT64_DIR}/src/contrib/dxc/bin/x64/dxcompiler.dll"
                "${RT64_DIR}/src/contrib/dxc/bin/x64/dxil.dll"
                "$<TARGET_FILE_DIR:ConkerRecomp>")
    else()
        target_include_directories(ConkerRecomp PRIVATE ${SDL2_INCLUDE_DIRS})
        target_link_libraries(ConkerRecomp PRIVATE ${SDL2_LIBRARIES})
    endif()
endif()

if (NOT MSVC AND CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
    # The recompiled audio microcode's vector unit uses SSSE3 and SSE4.1 intrinsics,
    # which GCC and Clang only allow when targeting them (MSVC always does).
    target_compile_options(ConkerRecomp PRIVATE -msse4.1)
endif()

if (UNIX)
    # Exported symbols let the crash handler's backtrace name recompiled functions.
    target_link_options(ConkerRecomp PRIVATE -rdynamic)
elseif (WIN32)
    # The crash handler symbolises the stack with DbgHelp.
    target_link_libraries(ConkerRecomp PRIVATE DbgHelp)
    # Mods replace recompiled functions by patching their machine code, so identical
    # functions must not be folded into one, nor linked incrementally (issue #178): RelWithDebInfo
    # links with /INCREMENTAL, which points every function pointer at a 5-byte jmp thunk in a table
    # of them, and a mod's 12-byte patch there overwrote the next two thunks, so calling those
    # functions crashed (the left stick's, for one hook).
    target_link_options(ConkerRecomp PRIVATE /OPT:NOICF /INCREMENTAL:NO)
    # A GUI app, so no console window opens beside the game's (issue #128), still entered at main
    # (main.cpp's attach_parent_console keeps the output going to a terminal it's started from).
    set_target_properties(ConkerRecomp PROPERTIES WIN32_EXECUTABLE TRUE)
    target_link_options(ConkerRecomp PRIVATE /ENTRY:mainCRTStartup)
endif()
if (APPLE)
    # Mods patch the recompiled functions' machine code, which needs __TEXT's maximum protection
    # to allow writing; Apple's linker caps it at r-x, so a wrapper raises it after linking
    # (host/macos/ld64; without it macOS killed the game as soon as a mod was enabled, issue #81).
    target_link_options(ConkerRecomp PRIVATE "-fuse-ld=${CMAKE_CURRENT_SOURCE_DIR}/macos/ld64")
endif()
