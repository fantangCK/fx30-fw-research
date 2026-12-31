plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
}

// Opt in explicitly: a local test APK must not replace the published payload.
val lab108 = providers.gradleProperty("ramfxLab108").map { it.toBooleanStrict() }.orElse(false).get()
val payloadDir = rootProject.file(if (lab108) "../../dist/fx30-ramfx-1.0.8/payload"
    else "../../ramfx/release/fx30-6.01-ramfx-formal")
if (lab108) {
    require(payloadDir.resolve("ramfx-parts/manifest.json").isFile) {
        "Build the camera package first: $payloadDir"
    }
}

val ramfxVersion = if (lab108) "1.0.8" else {
    val title = providers.fileContents(layout.file(providers.provider { payloadDir.resolve("RELEASE.md") })).asText.get().lineSequence().first()
    requireNotNull(Regex("""^# RAMFX v([0-9]+[.][0-9]+[.][0-9]+) """).find(title)) {
        "Missing RAMFX version in RELEASE.md"
    }.groupValues[1]
}

android {
    namespace = "com.fx30.ramfx"
    compileSdk = 34

    defaultConfig {
        applicationId = "com.fx30.ramfx"
        minSdk = 26
        targetSdk = 34
        versionCode = if (lab108) 15 else 19
        versionName = if (lab108) "1.0.8" else "2.0.0"
        buildConfigField("String", "RAMFX_VERSION", "\"$ramfxVersion\"")
        buildConfigField("boolean", "RAMFX_LAB", lab108.toString())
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
    from(payloadDir) {
        include("ramfx-parts/manifest.json", "ramfx-parts/*.part", "ramfx-trigger.so", "ramfx-*.so.sha256")
        into("payloads")
    }
    from(rootProject.file("module-assets")) {
        include("fx30-modules.zip")
        into("modules")
    }
    from(rootProject.file("pilot-assets")) {
        into("pilot")
    }
    into(layout.buildDirectory.dir("generated/formalAssets"))
}
android.sourceSets["main"].assets.setSrcDirs(listOf(formalAssets))

tasks.withType<Test>().configureEach { inputs.files(formalAssets) }
tasks.named("preBuild") { dependsOn(formalAssets) }


