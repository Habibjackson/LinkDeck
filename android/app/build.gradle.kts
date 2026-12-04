plugins {
    id("com.android.application")
}

System.getenv("LINKDECK_ANDROID_BUILD_DIR")?.let { layout.buildDirectory.set(file(it)) }

android {
    namespace = "org.linkdeck.app"
    compileSdk = 37

    defaultConfig {
        applicationId = "org.linkdeck.app"
        minSdk = 29
        targetSdk = 37
        versionCode = 1
        versionName = "0.1.0"
        testInstrumentationRunner = "androidx.test.runner.AndroidJUnitRunner"
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }

    testOptions {
        unitTests.isReturnDefaultValues = false
    }

    sourceSets.getByName("test").resources.srcDir("../../protocol/fixtures")
}

dependencies {
    implementation("androidx.core:core:1.19.1")
    implementation("com.journeyapps:zxing-android-embedded:4.3.0")
    implementation("com.google.zxing:core:3.5.4")
    testImplementation("junit:junit:4.13.2")
    testImplementation("org.json:json:20250517")
}
