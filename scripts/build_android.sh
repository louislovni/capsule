#!/bin/sh
# Capsule for Android: android/ - the iPhone app's interface rebuilt natively (Kotlin, Jetpack Compose) on the same C
# side (Core/: PokeDaisy's two cores, lr_bridge, pkcore, coop), package app.capsule.android.
#   scripts/build_android.sh [version] [code] -> build/Capsule.apk
# Needs JDK 17, Gradle 8.14 and the Android SDK (ANDROID_HOME) with platform 35, NDK 28.2.13676358 and CMake 3.22.1.
# Signing: Capsule's key (PKCS12, alias capsule) - never in the repository: ANDROID_KEYSTORE_BASE64 (the .p12 in base64,
# a GitHub secret) is written to android/capsule-android.p12 (git-ignored), its password in ANDROID_KEYSTORE_PASSWORD;
# without them the APK is signed with the debug key (a test build).
set -eu

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
VERSION="${1:-2.0.0}"
CODE="${2:-2000}"

sh "$ROOT/scripts/build_core.sh" android

# The 3DS core (Azahar, .github/workflows/core3ds.yml's release core-3ds), packed beside the others when there is one.
JNI="$ROOT/android/app/src/main/jniLibs/arm64-v8a"
mkdir -p "$JNI"
if curl -fsSL "https://github.com/louislovni/capsule/releases/download/core-3ds/azahar_libretro_android_arm64.so" -o "$JNI/libcapsule_3ds.so"; then
	ls -l "$JNI/libcapsule_3ds.so"
else
	rm -f "$JNI/libcapsule_3ds.so"
	echo "no 3DS core yet (release core-3ds)"
fi

rm -f "$ROOT/android/keystore.properties"
if [ -n "${ANDROID_KEYSTORE_BASE64:-}" ]; then
	printf '%s' "$ANDROID_KEYSTORE_BASE64" | base64 -d > "$ROOT/android/capsule-android.p12"
fi
if [ -n "${ANDROID_KEYSTORE_PASSWORD:-}" ] && [ -s "$ROOT/android/capsule-android.p12" ]; then
	{
		echo "storeFile=$ROOT/android/capsule-android.p12"
		echo "storePassword=$ANDROID_KEYSTORE_PASSWORD"
		echo "keyAlias=capsule"
		echo "keyPassword=$ANDROID_KEYSTORE_PASSWORD"
	} > "$ROOT/android/keystore.properties"
	echo "signing: Capsule's key"
else
	echo "signing: debug key (no ANDROID_KEYSTORE_BASE64 / ANDROID_KEYSTORE_PASSWORD)"
fi

(cd "$ROOT/android" && gradle --no-daemon -q :app:assembleRelease \
	-Pcapsule.versionName="$VERSION" -Pcapsule.versionCode="$CODE")
rm -f "$ROOT/android/keystore.properties"
APK="$(find "$ROOT/android/app/build/outputs/apk/release" -name '*.apk' | head -n 1)"
mkdir -p "$ROOT/build"
cp "$APK" "$ROOT/build/Capsule.apk"
ls -l "$ROOT/build/Capsule.apk"
