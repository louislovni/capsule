// Capsule for Android: the iPhone app's interface rebuilt natively (Kotlin, Jetpack Compose), on the same C side -
// PokeDaisy's two libretro cores and Core/ (lr_bridge, pkcore, coop) built by CMake from the repository's own sources.
import java.util.Properties

plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
    id("org.jetbrains.kotlin.plugin.compose")
}

val keystore = Properties().apply {
    val f = rootProject.file("keystore.properties")
    if (f.exists()) f.inputStream().use { load(it) }
}

android {
    namespace = "app.capsule.android"
    compileSdk = 35
    ndkVersion = "28.2.13676358"

    defaultConfig {
        applicationId = "app.capsule.android"
        minSdk = 28
        targetSdk = 35
        versionCode = (project.findProperty("capsule.versionCode") as String?)?.toInt() ?: 1
        versionName = (project.findProperty("capsule.versionName") as String?) ?: "2.0.0"
        ndk { abiFilters += listOf("arm64-v8a") }
        // The cloud's sign-in: Google's "Desktop app" client (the PC's), from the build's environment; without it the
        // build plays offline only.
        buildConfigField("String", "GOOGLE_CLIENT_ID", "\"${System.getenv("GOOGLE_DESKTOP_CLIENT_ID") ?: ""}\"")
        buildConfigField("String", "GOOGLE_CLIENT_SECRET", "\"${System.getenv("GOOGLE_DESKTOP_CLIENT_SECRET") ?: ""}\"")
        externalNativeBuild {
            cmake {
                arguments += listOf("-DANDROID_STL=c++_shared", "-DCMAKE_BUILD_TYPE=Release")
                targets += listOf("capsulejni", "pokedaisy_gbc_libretro", "pokedaisy_ds_libretro")
            }
        }
    }

    signingConfigs {
        if (keystore.isNotEmpty()) {
            create("capsule") {
                storeFile = file(keystore.getProperty("storeFile"))
                storePassword = keystore.getProperty("storePassword")
                keyAlias = keystore.getProperty("keyAlias")
                keyPassword = keystore.getProperty("keyPassword")
                storeType = "pkcs12"
            }
        }
    }

    buildTypes {
        release {
            isMinifyEnabled = false
            signingConfig = if (keystore.isNotEmpty()) signingConfigs.getByName("capsule") else signingConfigs.getByName("debug")
        }
    }

    externalNativeBuild {
        cmake {
            path = file("src/main/cpp/CMakeLists.txt")
            version = "3.22.1"
        }
    }

    // The cores are opened by path (dlopen, as on iPhone): they stay files in the app's library folder.
    packaging { jniLibs { useLegacyPackaging = true } }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    kotlinOptions { jvmTarget = "17" }
    buildFeatures { compose = true; buildConfig = true }

    sourceSets["main"].assets.srcDirs("src/main/assets", "build/generated/capsuleAssets")
}

// The compatible-games list is the iPhone app's own (App/Library/compat.json).
val copyCompat by tasks.registering(Copy::class) {
    from(rootProject.file("../App/Library/compat.json"))
    into(layout.buildDirectory.dir("generated/capsuleAssets"))
}
tasks.named("preBuild") { dependsOn(copyCompat) }

dependencies {
    val compose = platform("androidx.compose:compose-bom:2024.10.01")
    implementation(compose)
    implementation("androidx.core:core-ktx:1.13.1")
    implementation("androidx.activity:activity-compose:1.9.3")
    implementation("androidx.lifecycle:lifecycle-runtime-ktx:2.8.7")
    implementation("androidx.compose.ui:ui")
    implementation("androidx.compose.foundation:foundation")
    implementation("androidx.compose.material3:material3")
    implementation("androidx.compose.material:material-icons-extended")
    implementation("androidx.browser:browser:1.8.0")
    implementation("com.squareup.okhttp3:okhttp:4.12.0") // the co-op relay's WebSockets
}
