plugins {
    id("com.android.application") version "8.13.2" apply false
    id("com.android.library") version "8.13.2" apply false
    id("org.jetbrains.kotlin.android") version "2.3.21" apply false
    id("org.jetbrains.kotlin.plugin.compose") version "2.3.21" apply false
}

// termux-x11 compila su servidor X para todas las ABIs; aquí solo necesitamos arm64
subprojects {
    // termux-x11 pide lifecycle 2.11, que exige AGP 9.1+/compileSdk 37; con 2.10 le basta
    configurations.all {
        resolutionStrategy.eachDependency {
            if (requested.group == "androidx.lifecycle") useVersion("2.10.0")
        }
    }
    plugins.withId("com.android.library") {
        extensions.configure<com.android.build.gradle.LibraryExtension> {
            defaultConfig.ndk.abiFilters += "arm64-v8a"
            // Compilar en Windows (sin mayúsculas/minúsculas): ver build-support/windows/bionic-xlocale.h
            if (System.getProperty("os.name").startsWith("Windows")) {
                val fix = rootProject.file("build-support/windows/bionic-xlocale.h").invariantSeparatorsPath
                defaultConfig.externalNativeBuild.cmake.cFlags += "-include $fix"
            }
        }
    }
}
