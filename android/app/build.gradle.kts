plugins {
    id("com.android.application")
}

android {
    namespace = "org.n2t.android"
    compileSdk = 36
    ndkVersion = "28.2.13676358"

    defaultConfig {
        applicationId = "org.n2t.android"
        minSdk = 28
        targetSdk = 36
        versionCode = 1
        versionName = "0.1-alpha"
        ndk {
            abiFilters += "arm64-v8a"
        }
    }

    externalNativeBuild {
        cmake {
            path = file("src/main/cpp/CMakeLists.txt")
            version = "3.22.1"
        }
    }

    buildTypes {
        debug {
            isMinifyEnabled = false
        }
    }
}

dependencies {
    implementation("androidx.core:core:1.17.0")
    implementation("com.github.mwiede:jsch:2.28.10")
    implementation("com.journeyapps:zxing-android-embedded:4.3.0")
    implementation("org.bouncycastle:bcprov-jdk18on:1.87")
    testImplementation("junit:junit:4.13.2")
    testImplementation("org.json:json:20240303")
}
