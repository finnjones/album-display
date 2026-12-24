import java.util.Properties

plugins {
    alias(libs.plugins.android.application)
    alias(libs.plugins.kotlin.android)
    alias(libs.plugins.kotlin.compose)
    alias(libs.plugins.kotlin.serialization)
    alias(libs.plugins.paparazzi)
}

// local.properties is never committed. SPOTIFY_CLIENT_ID is optional: an absent key gives an empty string.
val localProps = Properties().apply {
    val f = rootProject.file("local.properties")
    if (f.exists()) f.inputStream().use { load(it) }
}
val spotifyClientId: String = localProps.getProperty("SPOTIFY_CLIENT_ID", "").trim()

// Optional release signing: a keystore.properties file kept outside the repo (storeFile, storePassword,
// keyAlias, keyPassword), named by local.properties RELEASE_KEYSTORE_PROPS or env ALBUM_KEYSTORE_PROPS.
// Without it the release type is simply unsigned and debug builds are unaffected.
val keystoreProps: Properties? = (localProps.getProperty("RELEASE_KEYSTORE_PROPS")?.trim()?.takeIf { it.isNotEmpty() }
    ?: System.getenv("ALBUM_KEYSTORE_PROPS")?.trim()?.takeIf { it.isNotEmpty() })
    ?.let { file(it) }
    ?.takeIf { it.exists() }
    ?.let { f -> Properties().apply { f.inputStream().use { load(it) } } }

android {
    namespace = "com.albumdisplay.app"
    compileSdk = 35

    defaultConfig {
        applicationId = "com.albumdisplay.app"
        minSdk = 29
        targetSdk = 35
        versionCode = 13
        versionName = "0.8.0"
        manifestPlaceholders["appAuthRedirectScheme"] = "albumdisplay"
        buildConfigField("String", "SPOTIFY_CLIENT_ID", "\"$spotifyClientId\"")
        buildConfigField("String", "UPDATE_REPO", "\"finnjones/album-display\"")
    }

    signingConfigs {
        create("release") {
            keystoreProps?.let { p ->
                storeFile = file(p.getProperty("storeFile"))
                storePassword = p.getProperty("storePassword")
                keyAlias = p.getProperty("keyAlias")
                keyPassword = p.getProperty("keyPassword")
            }
        }
    }

    buildTypes {
        debug {
            applicationIdSuffix = ".debug"
        }
        release {
            isMinifyEnabled = false
            if (keystoreProps != null) signingConfig = signingConfigs.getByName("release")
        }
    }

    buildFeatures {
        compose = true
        buildConfig = true
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }

    testOptions {
        unitTests.isReturnDefaultValues = true
    }
}

kotlin {
    compilerOptions {
        jvmTarget.set(org.jetbrains.kotlin.gradle.dsl.JvmTarget.JVM_17)
    }
}

dependencies {
    implementation(platform(libs.compose.bom))
    implementation(libs.compose.ui)
    implementation(libs.compose.ui.tooling.preview)
    implementation(libs.compose.material3)
    implementation(libs.compose.material.icons.core)
    implementation(libs.compose.ui.text.google.fonts)
    implementation(libs.androidx.core.ktx)
    implementation(libs.androidx.activity.compose)
    implementation(libs.androidx.lifecycle.viewmodel.compose)
    implementation(libs.androidx.lifecycle.runtime.compose)
    implementation(libs.androidx.navigation.compose)
    implementation(libs.kotlinx.serialization.json)
    implementation(libs.kotlinx.coroutines.android)
    implementation(libs.okhttp)
    implementation(libs.androidx.datastore.preferences)
    implementation(libs.appauth)
    implementation(libs.esp.provisioning)
    implementation(libs.play.services.code.scanner)
    implementation("org.greenrobot:eventbus:3.3.1") // the Espressif library reports connection results on it
    debugImplementation(libs.compose.ui.tooling)

    testImplementation(libs.junit)
    testImplementation(libs.kotlinx.coroutines.test)
    testImplementation(libs.okhttp.mockwebserver)
    testImplementation(libs.turbine)
}

// A release app without a Spotify client id cannot link Spotify, so refuse to build one. Debug builds, unit tests
// and Paparazzi do not depend on preReleaseBuild and keep working without an id.
tasks.configureEach {
    if (name == "preReleaseBuild") {
        doFirst {
            if (spotifyClientId.isBlank()) {
                throw GradleException("SPOTIFY_CLIENT_ID is blank in local.properties; a release app could not link Spotify. Set it and build again.")
            }
        }
    }
}
