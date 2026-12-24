import org.gradle.api.GradleException

plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
}

val allowedAbis = setOf("arm64-v8a", "armeabi-v7a")
val requestedAbis = (providers.gradleProperty("enforcer.abis").orNull ?: "arm64-v8a")
    .split(',', ';')
    .map { it.trim() }
    .filter { it.isNotEmpty() }
    .distinct()
val unknownAbis = requestedAbis.filterNot { it in allowedAbis }
val allowArmeabiV7a = providers.gradleProperty("enforcer.allowArmeabiV7a").orNull == "true"

if (requestedAbis.isEmpty()) {
    throw GradleException("enforcer.abis is empty. Use arm64-v8a.")
}
if ("arm64-v8a" !in requestedAbis) {
    throw GradleException("arm64-v8a is required. Use arm64-v8a or arm64-v8a,armeabi-v7a.")
}
if (unknownAbis.isNotEmpty()) {
    throw GradleException(
        "Unsupported ABI(s): ${unknownAbis.joinToString()}. Allowed: ${allowedAbis.joinToString()}."
    )
}
if ("armeabi-v7a" in requestedAbis && !allowArmeabiV7a) {
    throw GradleException(
        "armeabi-v7a is gated. First check that every prebuilt runtime .so has an armeabi-v7a slice. " +
            "Then pass -Penforcer.allowArmeabiV7a=true."
    )
}

android {
    namespace = "dev.enforcer.shell"
    compileSdk = 36
    buildToolsVersion = "35.0.0"
    ndkVersion = "27.0.12077973"

    defaultConfig {
        applicationId = "dev.enforcer.shell"
        minSdk = 26
        targetSdk = 36
        versionCode = 4
        versionName = "0.4.0"

        ndk {
            abiFilters.addAll(requestedAbis)
        }

        externalNativeBuild {
            cmake {
                arguments.add("-DANDROID_STL=c++_static")
                arguments.add("-DENFORCER_ABI_LIST=${requestedAbis.joinToString(",")}")
                cppFlags.add("-std=c++17")
                cppFlags.add("-Wall")
                cppFlags.add("-Wextra")
            }
        }
    }

    buildTypes {
        getByName("release") {
            isMinifyEnabled = false
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }

    kotlin {
        compilerOptions {
            jvmTarget.set(org.jetbrains.kotlin.gradle.dsl.JvmTarget.JVM_17)
        }
    }

    externalNativeBuild {
        cmake {
            path = file("src/main/cpp/CMakeLists.txt")
            version = "3.22.1"
        }
    }

    packaging {
        jniLibs {
            useLegacyPackaging = true
        }
    }
}

dependencies {
    implementation("androidx.documentfile:documentfile:1.0.1")
}
