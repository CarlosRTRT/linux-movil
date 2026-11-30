pluginManagement {
    repositories {
        google()
        mavenCentral()
        gradlePluginPortal()
    }
}
dependencyResolutionManagement {
    repositories {
        google()
        mavenCentral()
    }
}
rootProject.name = "UbuntuMovil"
include(":app")

// Servidor X de termux-x11 (GPL-3) integrado como biblioteca: una sola app, sin instalar Termux:X11
include(":lorie", ":shell-loader:stub")
project(":lorie").projectDir = file("third_party/termux-x11/lorie")
project(":shell-loader:stub").projectDir = file("third_party/termux-x11/shell-loader/stub")
