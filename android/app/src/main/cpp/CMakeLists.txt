# Capsule for Android's native side: Core/ (the two PokeDaisy cores as shared libraries, lr_bridge, pkcore, coop) and
# the JNI glue the Kotlin app calls (capsule_jni.c).
cmake_minimum_required(VERSION 3.18)
project(CapsuleAndroid C CXX)

get_filename_component(CAPSULE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../../../.." ABSOLUTE)
# Bionic has threads in libc and no libpthread: the cores' "pthread" is an empty library here.
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/pthread_stub.c" "void capsule_pthread_stub(void) {}\n")
add_library(pthread STATIC "${CMAKE_CURRENT_BINARY_DIR}/pthread_stub.c")
add_subdirectory("${CAPSULE_ROOT}/Core" core)

add_library(capsulejni SHARED capsule_jni.c pk_jni.c coop_jni.c)
target_link_libraries(capsulejni PRIVATE capsulecore android log dl m)
target_include_directories(capsulejni PRIVATE "${CAPSULE_ROOT}/Core/bridge" "${CAPSULE_ROOT}/Core/pkcore" "${CAPSULE_ROOT}/Core/coop")

# Android installs only "lib*.so" files out of the APK: the cores get the prefix libretro builds leave out.
set_target_properties(pokedaisy_gbc_libretro pokedaisy_ds_libretro PROPERTIES PREFIX "lib")
