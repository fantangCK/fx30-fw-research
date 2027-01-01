package com.fx30.ramfx

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File
import java.net.InetAddress
import java.net.ServerSocket
import java.nio.file.Files
import java.security.MessageDigest
import kotlin.concurrent.thread

class UpdateCheckerTest {

    @Test
    fun versionComparisonHandlesTagsAndNumericWidths() {
        assertEquals(0, UpdateChecker.compareVersions("v1.0.7", "1.0.7"))
        assertEquals(1, UpdateChecker.compareVersions("v1.0.10", "1.0.9"))
        assertEquals(-1, UpdateChecker.compareVersions("1.0.6", "v1.0.7"))
        assertEquals(1, UpdateChecker.compareVersions("1.1", "1.0.99"))
        assertEquals(0, UpdateChecker.compareVersions("1.0.7", "1.0.7-beta"))
    }

    @Test
    fun singleApkIsSelectedEvenWhenNameChanges() {
        val assets = listOf(
            UpdateAsset("notes.txt", "https://example.test/notes", 1),
            UpdateAsset("renamed-installer-binary.apk", "https://example.test/app.apk", 5_803_450)
        )
        assertEquals("renamed-installer-binary.apk", UpdateChecker.selectApkAsset(assets)?.name)
    }

    @Test
    fun apkContentTypeIsAcceptedEvenWithoutApkExtension() {
        val assets = listOf(
            UpdateAsset("installer-binary", "https://example.test/download", 20, contentType = "application/vnd.android.package-archive")
        )
        assertEquals("installer-binary", UpdateChecker.selectApkAsset(assets)?.name)
    }

    @Test
    fun multipleApksPreferRamfxDebugButNeverRequireExactName() {
        val assets = listOf(
            UpdateAsset("camera-tool.apk", "https://example.test/a.apk", 10),
            UpdateAsset("RAMFX-android-debug-build.apk", "https://example.test/b.apk", 20)
        )
        assertEquals("RAMFX-android-debug-build.apk", UpdateChecker.selectApkAsset(assets)?.name)
    }

    @Test
    fun checksumAssetDoesNotRequireSha256SumsTxtName() {
        val assets = listOf(
            UpdateAsset("renamed-installer-binary.apk", "https://example.test/app.apk", 20),
            UpdateAsset("release-checksums.txt", "https://example.test/checksums", 5)
        )
        assertEquals("release-checksums.txt", UpdateChecker.selectChecksumAsset(assets)?.name)
    }

    @Test
    fun sha256SumsParserMatchesExactFileName() {
        val hash = "a".repeat(64)
        val text = "$hash  ramfx-prebuilt-debug.apk\n" + "b".repeat(64) + "  other.apk\n"
        assertEquals(hash, UpdateChecker.parseSha256Sums(text, "ramfx-prebuilt-debug.apk"))
        assertNull(UpdateChecker.parseSha256Sums(text, "missing.apk"))
    }

    @Test
    fun sha256SumsParserAcceptsBsdStyleLines() {
        val hash = "e".repeat(64)
        assertEquals(hash, UpdateChecker.parseSha256Sums("SHA256 (renamed.apk) = $hash", "renamed.apk"))
    }

    @Test
    fun sha256SumsParserAcceptsSingleHashWithoutFileName() {
        val hash = "c".repeat(64)
        assertEquals(hash, UpdateChecker.parseSha256Sums("$hash\n", "anything.apk"))
        assertNull(UpdateChecker.parseSha256Sums("$hash  one.apk\n" + "d".repeat(64) + "  two.apk\n", "anything.apk"))
    }

    @Test
    fun safeFileNameRemovesPathsAndUnsafeCharacters() {
        assertEquals("update.apk", UpdateChecker.safeFileName("../update.apk"))
        assertEquals("my_installer.apk", UpdateChecker.safeFileName("my installer.apk"))
        assertEquals("update.apk", UpdateChecker.safeFileName(""))
    }

    @Test
    fun downloadAssetWritesBytesAndReturnsSha256() {
        val payload = ByteArray(150_000) { (it % 251).toByte() }
        val server = ServerSocket(0, 1, InetAddress.getByName("127.0.0.1"))
        val worker = thread {
            try {
                server.accept().use { socket ->
                    val input = socket.getInputStream().bufferedReader()
                    while (true) {
                        val line = input.readLine() ?: break
                        if (line.isEmpty()) break
                    }
                    val output = socket.getOutputStream()
                    output.write(
                        "HTTP/1.1 200 OK\r\nContent-Length: ${payload.size}\r\nConnection: close\r\n\r\n"
                            .toByteArray(Charsets.US_ASCII)
                    )
                    output.write(payload)
                    output.flush()
                }
            } finally {
                server.close()
            }
        }
        try {
            val url = "http://127.0.0.1:${server.localPort}/app.apk"
            val out = File(Files.createTempDirectory("update-checker-test").toFile(), "renamed-installer-binary.apk")
            var progressCalls = 0
            val asset = UpdateAsset("renamed-installer-binary.apk", url, payload.size.toLong())
            val actual = UpdateChecker.downloadAsset(asset, out) { _, _ -> progressCalls++ }
            val expected = MessageDigest.getInstance("SHA-256").digest(payload).joinToString("") { "%02x".format(it) }
            assertEquals(expected, actual)
            assertTrue(out.readBytes().contentEquals(payload))
            assertTrue(progressCalls > 1)
        } finally {
            worker.join(5_000)
            if (!server.isClosed) server.close()
        }
    }
    @Test fun sameTagComparesInstallerBuild() {
        fun compare(tag: String, title: String) = UpdateChecker.compareRelease(UpdateRelease(tag,title,"","",emptyList()),"2.0.0",25)
        assertEquals(-1,compare("v2.0.0","FX30 Installer v2.0.0 · Build 23"))
        assertEquals(0,compare("v2.0.0","Build 25"))
        assertEquals(1,compare("v2.0.0","Build 26"))
        assertEquals(1,compare("v2.0.0-build.26",""))
        assertEquals(0,compare("v2.0.0","FX30 Installer"))
        assertEquals(1,compare("v2.0.1","Build 1"))
        assertEquals(-1,compare("v1.0.7","Build 99"))
        assertTrue(runCatching { compare("modules-fx30-6.01","Build 99") }.isFailure)
    }

    @Test fun stableReleaseOnlyAndDigest() {
        val root = "https://github.com/${UpdateChecker.DEFAULT_REPO}/releases/"
        val hash = "a".repeat(64)
        val data = """{"tag_name":"v2.0.0","name":"Build 26","draft":false,"prerelease":false,"html_url":"${root}tag/v2.0.0",
            "assets":[{"name":"Installer.apk","size":123,"browser_download_url":"${root}download/v2.0.0/Installer.apk","digest":"sha256:$hash"}]}"""
        assertEquals(hash,UpdateChecker.parseRelease(data).apkAsset()?.digest)
        assertTrue(runCatching { UpdateChecker.parseRelease(data.replace("false","true")) }.isFailure)
        assertTrue(runCatching { UpdateChecker.parseRelease(data.replace("github.com","example.org")) }.isFailure)
        assertTrue(UpdateChecker.parseRelease(data.replace("Installer.apk","Modules.zip")).apkAssets().isEmpty())
    }
}
