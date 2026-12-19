# Builds the C side of the app:
#   - PokeDaisy's two libretro cores, each a dynamic library of its own (they
#     share hundreds of internal names, so they can't live in one binary):
#       pokedaisy_gbc_libretro  Game Boy, Game Boy Color, Game Boy Advance (mGBA)
#       pokedaisy_ds_libretro   Nintendo DS (DSperate, without its JIT: iOS forbids one)
#     built from PokeDaisy's own CMake files; scripts/build_core.sh wraps them
#     as frameworks for the app.
#   - libcapsulecore.a: the host that loads a core (bridge/lr_bridge.c) and
#     pkcore, the save-file and creature helpers behind the bank.
# The app only ever sees lr_bridge.h and pkcore.h.
cmake_minimum_required(VERSION 3.18)
project(CapsuleCore C CXX)

set(ENGINE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../Engine" CACHE PATH "Capsule's engine (the two cores)")
if(NOT EXISTS "${ENGINE_DIR}/third_party/mgba/CMakeLists.txt")
	message(FATAL_ERROR "The engine's emulators aren't there: git submodule update --init --recursive Engine/third_party")
endif()
if(WIN32)
	# Windows: the few POSIX calls PokeDaisy's sources make (win/compat.h), and libraries with no "lib" prefix.
	add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX>:SHELL:-include ${CMAKE_CURRENT_SOURCE_DIR}/win/compat.h>")
	set(CMAKE_SHARED_LIBRARY_PREFIX "")
	# EXPAND's crash guard is POSIX signals; Windows does without it.
	add_compile_definitions(PK_WIDE_NO_GUARD)
	include_directories(BEFORE SYSTEM "${CMAKE_CURRENT_SOURCE_DIR}/win/include")
	# Self-contained DLLs: the C/C++ runtimes and threads linked in; files open in binary mode.
	set(CMAKE_SHARED_LINKER_FLAGS "${CMAKE_SHARED_LINKER_FLAGS} -static-libgcc -static-libstdc++ -Wl,-Bstatic,--whole-archive -lwinpthread -Wl,--no-whole-archive,-Bdynamic")
endif()
add_subdirectory("${ENGINE_DIR}/gba" engine-gba EXCLUDE_FROM_ALL)
set(DSPERATE_JIT OFF CACHE BOOL "" FORCE)
# No EGL / OpenGL ES on iOS: the DS core draws its 3D in software.
set(DSPERATE_GLES OFF CACHE BOOL "" FORCE)
set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
add_subdirectory("${ENGINE_DIR}/ds" engine-ds EXCLUDE_FROM_ALL)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

add_library(pkcore OBJECT
	pkcore/pk_text.c
	pkcore/pk_mon.c
	pkcore/pk_save.c
	pkcore/pk_live.c
	pkcore/pk_info.c
	pkcore/pk_gb.c
	pkcore/pk_gbdata_gen.c
	pkcore/pk_nds.c
	pkcore/pk_patch.c
	pkcore/pk_ndsdata_gen.c
	pkcore/pk_gen6_gen.c
	pkcore/pk_profiles_gen.c)
target_include_directories(pkcore PUBLIC pkcore)
target_compile_options(pkcore PRIVATE -Wall -Wextra)

# xdelta3's decoder and XZ Embedded's LZMA2, for compressed .xdelta patches (pk_patch.c); see third_party/xdelta3/README.capsule.
add_library(xdelta OBJECT
	third_party/xd3_capsule.c
	third_party/xz-shim/lzma_shim.c
	third_party/xz-embedded/xz_crc32.c
	third_party/xz-embedded/xz_dec_lzma2.c
	third_party/xz-embedded/xz_dec_stream.c)
target_include_directories(xdelta PRIVATE third_party/xz-shim third_party/xz-embedded)
target_compile_options(xdelta PRIVATE -w)

add_library(bridge OBJECT bridge/lr_bridge.c bridge/lr_gl.c bridge/lr_vk.c bridge/lr_3ds_save.c bridge/lr_3ds_assist.c bridge/lr_3ds_screen.c bridge/lr_3ds_ui.c)
target_include_directories(bridge PUBLIC bridge)
target_include_directories(bridge PRIVATE third_party/vulkan/include) # (Vulkan-Headers, libretro_vulkan.h: lr_vk.c)
target_include_directories(bridge PRIVATE "${ENGINE_DIR}/third_party/mgba/src/platform/libretro")
if(APPLE)
	enable_language(OBJC)
	target_sources(bridge PRIVATE bridge/lr_gl_apple.m)
	set_source_files_properties(bridge/lr_gl_apple.m PROPERTIES COMPILE_FLAGS "-fobjc-arc")
endif()
target_compile_options(bridge PRIVATE -Wall -Wextra)
set_target_properties(bridge PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
	# Capsule for Windows plays the games itself, as the phones do (Capsule.exe loads it: windows/launcher/core_windows.go).
	add_library(capsule_bridge SHARED EXCLUDE_FROM_ALL $<TARGET_OBJECTS:bridge>)
	target_link_libraries(capsule_bridge PRIVATE ${CMAKE_DL_LIBS})
	if(WIN32)
		# Its co-op too (JOUER ENSEMBLE in the window: windows/coop_pc.c, as pokedaisy.exe has it).
		set(WINDIR "${CMAKE_CURRENT_SOURCE_DIR}/../windows")
		target_sources(capsule_bridge PRIVATE ${WINDIR}/coop_pc.c ${WINDIR}/coop_bridge.c coop/coop_crypto.c coop/coop_noise.c
			coop/coop_wire.c coop/coop_host.c third_party/monocypher/monocypher.c pkcore/pk_text.c pkcore/pk_mon.c pkcore/pk_save.c)
		target_include_directories(capsule_bridge PRIVATE ${WINDIR} bridge coop pkcore third_party/monocypher third_party/mdns
			${WINDIR}/include-mdns)
		target_link_libraries(capsule_bridge PRIVATE ws2_32 bcrypt opengl32 gdi32)
	endif()
endif()

# Co-op (PokeDaisy's link, its bytes on the wire): crypto, Noise IK, the transport, pairing and the link; Monocypher's X25519.
add_library(coop OBJECT coop/coop_crypto.c coop/coop_noise.c coop/coop_wire.c coop/coop_host.c third_party/monocypher/monocypher.c)
target_include_directories(coop PUBLIC coop third_party/monocypher pkcore)
target_compile_options(coop PRIVATE -Wall)

add_library(capsulecore STATIC $<TARGET_OBJECTS:bridge> $<TARGET_OBJECTS:pkcore> $<TARGET_OBJECTS:xdelta> $<TARGET_OBJECTS:coop>)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
	enable_testing()
	add_executable(test_pkcore tests/test_pkcore.c)
	target_link_libraries(test_pkcore PRIVATE capsulecore m)
	target_include_directories(test_pkcore PRIVATE pkcore)
	add_test(NAME pkcore COMMAND test_pkcore)

	add_executable(test_pkgb tests/test_pkgb.c)
	target_link_libraries(test_pkgb PRIVATE capsulecore m)
	target_include_directories(test_pkgb PRIVATE pkcore)
	add_test(NAME pkgb COMMAND test_pkgb)

	add_executable(test_pknds tests/test_pknds.c)
	target_link_libraries(test_pknds PRIVATE capsulecore m)
	target_include_directories(test_pknds PRIVATE pkcore)
	target_compile_definitions(test_pknds PRIVATE TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/tests/data")
	add_test(NAME pknds COMMAND test_pknds)

	add_executable(test_pkpatch tests/test_pkpatch.c)
	target_link_libraries(test_pkpatch PRIVATE capsulecore m)
	target_include_directories(test_pkpatch PRIVATE pkcore)
	target_compile_definitions(test_pkpatch PRIVATE TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/tests/data")
	add_test(NAME pkpatch COMMAND test_pkpatch)

	add_executable(test_3dsscreen tests/test_3dsscreen.c bridge/lr_3ds_screen.c bridge/lr_3ds_ui.c bridge/lr_3ds_assist.c bridge/lr_3ds_save.c)
	target_link_libraries(test_3dsscreen PRIVATE m)
	add_test(NAME 3dsscreen COMMAND test_3dsscreen)

	add_executable(test_dsitems tests/test_dsitems.cpp)
	target_include_directories(test_dsitems PRIVATE ${ENGINE_DIR}/dsdata)
	set_target_properties(test_dsitems PROPERTIES CXX_STANDARD 17)
	add_test(NAME dsitems COMMAND test_dsitems)

	add_executable(test_coop tests/test_coop.c)
	target_link_libraries(test_coop PRIVATE capsulecore m)
	target_include_directories(test_coop PRIVATE coop third_party/monocypher pkcore tests)
	add_test(NAME coop COMMAND test_coop)

	add_executable(test_coophost tests/test_coophost.c)
	target_link_libraries(test_coophost PRIVATE capsulecore m)
	target_include_directories(test_coophost PRIVATE coop third_party/monocypher pkcore tests)
	add_test(NAME coophost COMMAND test_coophost)

	add_executable(test_bridge tests/test_bridge.c)
	target_link_libraries(test_bridge PRIVATE capsulecore m pthread ${CMAKE_DL_LIBS})
	target_include_directories(test_bridge PRIVATE bridge)
	target_compile_definitions(test_bridge PRIVATE
		GBC_CORE="$<TARGET_FILE:pokedaisy_gbc_libretro>" DS_CORE="$<TARGET_FILE:pokedaisy_ds_libretro>"
		DS_DIAGNOSTIC_SCRIPT="${ENGINE_DIR}/dsdata/make_diagnostic.py")
	add_dependencies(test_bridge pokedaisy_gbc_libretro pokedaisy_ds_libretro)
	add_test(NAME bridge COMMAND test_bridge)
endif()
