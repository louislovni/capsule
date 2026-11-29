cmake_minimum_required(VERSION 3.18)
project(pokedaisy_ds_libretro LANGUAGES C CXX)
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(ROOT ${CMAKE_CURRENT_SOURCE_DIR}/..)
set(LR ${ROOT}/third_party/dsperate-lr)
set(DS ${LR}/DSperate)
if(NOT EXISTS ${DS}/src/core/nds.h)
  message(FATAL_ERROR "Run git submodule update --init --recursive third_party/dsperate-lr")
endif()
include(${ROOT}/third_party/patches/apply_dsperate_patch.cmake)
foreach(feature DSPERATE_SDL DSPERATE_HEADLESS DSPERATE_TESTS DSPERATE_CHEEVOS DSPERATE_NET DSPERATE_VULKAN)
  set(${feature} OFF CACHE BOOL "" FORCE)
endforeach()
add_subdirectory(${DS} dsperate EXCLUDE_FROM_ALL)
# The TrimUI SDK has no lto1; this path deliberately uses no release PGO.
set_property(TARGET dsperate_core PROPERTY INTERPROCEDURAL_OPTIMIZATION FALSE)
set(APP ${ROOT}/native/nds)
# The DS tables (data_gen.h, guide_gen.h) are files in dsdata/: once generated from PokeDaisy's Android app, kept as they are.
file(GLOB PD_CORE CONFIGURE_DEPENDS ${ROOT}/ui/*.c)
add_library(pd_ds_presentation STATIC companion_ui.cpp layout.cpp battle_strip.cpp battle_style.cpp ${PD_CORE}
  ${ROOT}/shell/hud.c
  ${ROOT}/shell/quick_menu.c
  ${ROOT}/dsdata/companion.cpp
  ${ROOT}/dsdata/party_view.cpp
  ${ROOT}/dsdata/bag_view.cpp
  ${ROOT}/dsdata/dex_view.cpp
  ${ROOT}/dsdata/guide_view.cpp
  ${ROOT}/dsdata/map_art.cpp
  ${ROOT}/dsdata/map_view.cpp
  ${APP}/pk_nds_field.cpp
  ${ROOT}/gba/pd_dsweather.c
  ${ROOT}/gba/pd_nature.c
  ${ROOT}/gba/pd_bwsprite.c)
target_include_directories(pd_ds_presentation PUBLIC ${LR}/include
  ${ROOT}/ui ${ROOT}/dsdata ${APP} ${ROOT}/gba)
target_link_libraries(pd_ds_presentation PUBLIC m)

add_library(pokedaisy_ds_libretro SHARED pd_ds_libretro.cpp ${APP}/pk_nds_call.cpp)
set_target_properties(pokedaisy_ds_libretro PROPERTIES PREFIX "")
target_include_directories(pokedaisy_ds_libretro PRIVATE ${LR} ${DS}/src)
target_link_libraries(pokedaisy_ds_libretro PRIVATE pd_ds_presentation dsperate_core pthread ${CMAKE_DL_LIBS})
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 9)
  target_link_libraries(pokedaisy_ds_libretro PRIVATE stdc++fs)
endif()
if(NOT APPLE)
  target_link_options(pokedaisy_ds_libretro PRIVATE -Wl,--version-script=${LR}/src/link.T -Wl,--no-undefined)
endif()

# A self-contained pak should not depend on firmware C++ runtime versions.
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
  target_link_options(pokedaisy_ds_libretro PRIVATE -static-libstdc++ -static-libgcc)
endif()
