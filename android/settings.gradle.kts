pluginManagement {
    repositories {
        google()
        mavenCentral()
        gradlePluginPortal()
    }
}
dependencyResolutionManagement {
    repositoriesMode.set(RepositoriesMode.FAIL_ON_PROJECT_REPOS)
    repositories {
        google()
        mavenCentral()
        // Espressif provisioning library is published through JitPack only.
        maven("https://jitpack.io")
    }
}
rootProject.name = "AlbumDisplay"
include(":app")
