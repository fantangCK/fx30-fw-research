plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
}

android {
    namespace = "com.fx30.ramfx"
    compileSdk = 34

    defaultConfig {
        applicationId = "com.fx30.ramfx"
        minSdk = 26
        targetSdk = 34
        versionCode = 12
        versionName = "1.0.7"
    }

    buildTypes {
        release {
            isMinifyEnabled = false
        }
    }

    buildFeatures {
        buildConfig = true
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }

    kotlinOptions {
        jvmTarget = "17"
    }
}

dependencies {
    implementation("androidx.core:core-ktx:1.13.1")
    implementation("androidx.appcompat:appcompat:1.7.0")
    implementation("androidx.lifecycle:lifecycle-runtime-ktx:2.8.4")
    implementation("com.google.android.material:material:1.12.0")
    implementation("org.jetbrains.kotlinx:kotlinx-coroutines-android:1.8.1")
    implementation("org.kohsuke:github-api:1.330")
    implementation("com.squareup.okhttp3:okhttp:4.12.0")

    testImplementation("org.json:json:20240303")
    testImplementation("junit:junit:4.13.2")
}

// Keep the Windows release as the single source of packaged resources.
val formalAssets = tasks.register<Sync>("formalAssets") {
    from(rootProject.file("../../ramfx/release/fx30-6.01-ramfx-formal")) {
        include("ramfx-parts/manifest.json", "ramfx-parts/*.part", "ramfx-trigger.so", "ramfx-*.so.sha256")
        into("payloads")
    }
    into(layout.buildDirectory.dir("generated/formalAssets"))
}
android.sourceSets["main"].assets.setSrcDirs(listOf(formalAssets))

tasks.withType<Test>().configureEach { inputs.files(formalAssets) }
tasks.named("preBuild") { dependsOn(formalAssets) }


