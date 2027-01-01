package com.fx30.ramfx

import org.junit.Assert.*
import org.junit.Test
import java.io.File
import java.net.ServerSocket
import java.net.InetAddress
import kotlin.concurrent.thread

class OnlineModulesTest {
    private val name = "FX30-Pilot-Modules-6.01-v2.0.0.zip"
    private val root = "https://github.com/${UpdateChecker.DEFAULT_REPO}/releases/"
    private fun release(tag: String, file: String, draft: Boolean = false) = """{"tag_name":"$tag","draft":$draft,"html_url":"${root}tag/$tag",
        "assets":[{"name":"$file","browser_download_url":"${root}download/$tag/$file","size":125}]}"""

    @Test fun independentReleasesAndFiltering() {
        val items = listOf(release("draft",name,true),release("module",name),release("v2.0.0","installer.apk"),
            release("other","FX30-Pilot-Modules-6.00-v1.zip"),release("test","source.zip"))
        val releases = UpdateChecker.stableReleases(items.joinToString(",","[","]"))
        assertEquals("v2.0.0",UpdateChecker.latestInstaller(releases).tagName)
        assertEquals(name,OnlineModules.list(releases).single().asset.name)
        assertTrue(OnlineModules.list(releases.drop(1)).isEmpty())
    }

    @Test fun requireMatchingChecksum() {
        val hash = "b".repeat(64)
        val base = UpdateChecker.parseRelease(release("modules",name))
        fun pack(checksum: String) = OnlineModules.list(listOf(base.copy(assets=base.assets + UpdateAsset(checksum,"url",128)))).single()
        val sums = pack("SHA256SUMS.txt")
        assertEquals(hash,OnlineModules.expected(sums) { "$hash  $name" })
        assertEquals(hash,OnlineModules.expected(pack("$name.sha256")) { hash })
        for (text in listOf(hash,"$hash  installer.apk","bad")) assertTrue(runCatching { OnlineModules.expected(sums) { text } }.isFailure)
    }

    @Test fun downloadVerifyAndPreviewNoWrites() {
        val fixture = File("../module-assets/fx30-modules.zip")
        org.junit.Assume.assumeTrue("Private module fixture not supplied", fixture.isFile)
        val payload = fixture.readBytes()
        val sha = ElfVerifier.sha256Hex(payload)
        val cache = java.nio.file.Files.createTempDirectory("module-fetch-test").toFile()
        ServerSocket(0,2,InetAddress.getByName("127.0.0.1")).use { server ->
            val worker = thread(isDaemon=true) {
                repeat(2) {
                    server.accept().use { socket ->
                        val reader = socket.getInputStream().bufferedReader()
                        while (!reader.readLine().isNullOrEmpty()) Unit
                        val out = socket.getOutputStream()
                        out.write("HTTP/1.1 200 OK\r\nContent-Length: ${payload.size}\r\nConnection: close\r\n\r\n".toByteArray())
                        out.write(payload); out.flush()
                    }
                }
            }
            val release = UpdateChecker.parseRelease(release("test",name))
            fun fetch(hash: String) = OnlineModules.download(OnlineModules.Pack(release,
                UpdateAsset(name,"http://127.0.0.1:${server.localPort}/pack.zip",payload.size.toLong(),hash)),cache) { _,_ -> }
            val result = fetch(sha)
            val choices = ModuleChoices(result.files,emptyMap())
            val plan = ModulePack.plan(result.files,emptyMap(),choices.selected,choices.enabled)
            assertEquals(15,plan.active.size)
            assertFalse(plan.blocked)
            assertTrue(runCatching { fetch("0".repeat(64)) }.isFailure)
            worker.join(3000)
        }
        assertTrue(cache.listFiles()!!.isEmpty()); cache.delete()
    }
}
