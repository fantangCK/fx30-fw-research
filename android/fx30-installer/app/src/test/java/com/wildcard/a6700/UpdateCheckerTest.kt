package com.fx30.ramfx

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File
import java.io.IOException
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
    fun rateLimitDetectionMatchesNestedMessages() {
        assertTrue(UpdateChecker.isRateLimitError(IOException("wrapper", IOException("API rate limit exceeded"))))
        assertTrue(UpdateChecker.isRateLimitError(IOException("Server returned HTTP response code: 403")))
        assertTrue(!UpdateChecker.isRateLimitError(IOException("network unreachable")))
    }

    @Test
    fun expandedAssetsParserExtractsRenamedAssetAndDigest() {
        val hash = "f".repeat(64)
        val html = """
            <li>
              <a href="/fantangCK/fx30-fw-research/releases/download/v1.0.7/renamed-installer.apk">
                <span class="text-bold">renamed-installer.apk</span>
              </a>
              <span>sha256:$hash</span>
            </li>
        """.trimIndent()
        val assets = UpdateChecker.parseExpandedAssets(html)
        assertEquals(1, assets.size)
        assertEquals("renamed-installer.apk", assets[0].name)
        assertEquals(hash, assets[0].digest)
        assertEquals(
            "https://github.com/fantangCK/fx30-fw-research/releases/download/v1.0.7/renamed-installer.apk",
            assets[0].downloadUrl
        )
    }

    @Test
    fun releaseBodyParserConvertsSimpleHtmlToText() {
        val text = UpdateChecker.parseReleaseBodyHtml(
            """<html><div class="markdown-body tmp-my-3"><h1>Title</h1><p>First<br/>second</p><ul><li>Item</li></ul></div></html>"""
        )
        assertTrue(text.contains("Title"))
        assertTrue(text.contains("First"))
        assertTrue(text.contains("second"))
        assertTrue(text.contains("Item"))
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
}
