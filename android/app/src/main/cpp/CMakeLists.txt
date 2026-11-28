# Capsule for Android's native side: Core/ (the two PokeDaisy cores as shared libraries, lr_bridge, pkcore, coop) and
# the JNI glue the Kotlin app calls (capsule_jni.c).
cmake_minimum_required(VERSION 3.18)
project(CapsuleAndroid C CXX)

get_filename_component(CAPSULE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../../../.." ABSOLUTE)
add_subdirectory("${CAPSULE_ROOT}/Core" core)

add_library(capsulejni SHARED capsule_jni.c)
target_link_libraries(capsulejni PRIVATE capsulecore android log dl m)
target_include_directories(capsulejni PRIVATE "${CAPSULE_ROOT}/Core/bridge" "${CAPSULE_ROOT}/Core/pkcore")
