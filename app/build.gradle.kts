plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
    id("org.jetbrains.kotlin.plugin.compose")
}

android {
    namespace = "com.coddily.ubuntu"
    compileSdk = 36

    defaultConfig {
        applicationId = "com.coddily.ubuntu"
        minSdk = 26
        targetSdk = 35
        versionCode = 13
        versionName = "0.1.12"
        ndk { abiFilters += "arm64-v8a" }
    }

    // Firma de release: la clave vive fuera del repo y se pasa por variables de entorno
    // (KEYSTORE_PATH, KEYSTORE_ALIAS, KEYSTORE_PASSWORD). Sin ellas el release sale sin firmar.
    val keystore = System.getenv("KEYSTORE_PATH")
    signingConfigs {
        if (keystore != null) create("release") {
            storeFile = file(keystore)
            storePassword = System.getenv("KEYSTORE_PASSWORD")
            keyAlias = System.getenv("KEYSTORE_ALIAS")
            keyPassword = System.getenv("KEYSTORE_PASSWORD")
        }
    }
    buildTypes {
        release {
            isMinifyEnabled = false // termux-x11 usa JNI y reflexión: sin ofuscar
            if (keystore != null) signingConfig = signingConfigs.getByName("release")
        }
    }

    packaging {
        // proot y co. viven como libXXX.so: deben extraerse a disco para poder ejecutarse
        jniLibs.useLegacyPackaging = true
        jniLibs.keepDebugSymbols += "**/*.so"
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    buildFeatures {
        compose = true
        buildConfig = true
    }
}

kotlin { compilerOptions { jvmTarget.set(org.jetbrains.kotlin.gradle.dsl.JvmTarget.JVM_17) } }

dependencies {
    implementation(platform("androidx.compose:compose-bom:2026.02.01"))
    implementation("androidx.compose.material3:material3")
    implementation("androidx.activity:activity-compose:1.13.0")
    implementation("androidx.core:core-ktx:1.18.0")
    implementation("org.apache.commons:commons-compress:1.27.1")
    implementation("org.tukaani:xz:1.10") // .tar.xz (sistema base de Kali) para commons-compress
    implementation(project(":lorie")) // servidor X + pantalla de termux-x11 (GPL-3)
    // Para ver la pantalla de termux-x11 como Activity (cerrarla al detener); ya viaja dentro de :lorie
    compileOnly("androidx.preference:preference:1.2.1")
}
