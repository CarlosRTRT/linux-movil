plugins {
    id("com.android.application") version "8.13.2" apply false
    id("com.android.library") version "8.13.2" apply false
    id("org.jetbrains.kotlin.android") version "2.3.21" apply false
    id("org.jetbrains.kotlin.plugin.compose") version "2.3.21" apply false
}

// Nuestros cambios a termux-x11 (submódulo oficial) viven como parches: se aplican si aún no lo están
fileTree("third_party/patches/termux-x11").files.sorted().forEach { patch ->
    fun git(vararg args: String) = providers.exec {
        commandLine("git", "-C", "third_party/termux-x11", *args, patch.absolutePath)
        isIgnoreExitValue = true
    }.result.get().exitValue
    when {
        git("apply", "--reverse", "--check") == 0 -> {} // ya aplicado
        git("apply", "--check") == 0 -> check(git("apply") == 0) { "No se pudo aplicar ${patch.name}" }
        // Submódulo con cambios en curso (se está editando el parche): se compila tal cual
        else -> logger.warn("termux-x11 tiene cambios que no coinciden con ${patch.name}; regenera el parche")
    }
}

// termux-x11 compila su servidor X para todas las ABIs; aquí solo necesitamos arm64
subprojects {
    // termux-x11 pide lifecycle 2.11, que exige AGP 9.1+/compileSdk 37; con 2.10 le basta
    configurations.all {
        resolutionStrategy.eachDependency {
            if (requested.group == "androidx.lifecycle") useVersion("2.10.0")
            // y kotlin-stdlib 2.4 (es Java puro): nuestro compilador Kotlin 2.3 no lee esa versión
            if (requested.group == "org.jetbrains.kotlin" && requested.name.startsWith("kotlin-stdlib"))
                useVersion("2.3.21")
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
