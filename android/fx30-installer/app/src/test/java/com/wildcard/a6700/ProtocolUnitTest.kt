package com.fx30.ramfx

import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File
import java.io.FileNotFoundException

class ProtocolUnitTest {

    private val formalDir = File("build/generated/formalAssets/payloads")
    private val moduleSha = if (BuildConfig.RAMFX_LAB)
        "ce8fbf08b3a9c778f96a9b34488ac653ea99972b620face1b87ed0fc2b067a09"
    else "0101b10a874f8670a75be8abfb3459c61de30b0090a3b41dfefd2e32e373472a"
    private val triggerSha = if (BuildConfig.RAMFX_LAB)
        "6fc0014d3f13801bed9ed6966c4af3386ab9385009ae8131b0a8155c8f8a8736"
    else "e4b7476695758abd21558d8aeff81f5c949df431482db2fd9b59c14d16f798c8"

    @Test
    fun senserKeysMatchPmcaReExactly() {
        assertEquals(3, SonySenserCrypto.senserKeysSha1.size)
        assertEquals(3, SonySenserCrypto.senserKeysSha256.size)
        SonySenserCrypto.senserKeysSha1.forEach { assertEquals(512, it.size) }
        SonySenserCrypto.senserKeysSha256.forEach { assertEquals(512, it.size) }

        val allSha1 = SonySenserCrypto.senserKeysSha1.reduce { a, b -> a + b }
        val allSha256 = SonySenserCrypto.senserKeysSha256.reduce { a, b -> a + b }
        assertEquals("ea06a29298bd3a0ea8e28367d157a557c0be067b6162da1e42d441de898ddf94", ElfVerifier.sha256Hex(allSha1))
        assertEquals("d58fd038c022536d9abc496ec32156cc1fd0fad274de25192b5ebc49a95caa1f", ElfVerifier.sha256Hex(allSha256))
    }

    @Test
    fun sha1FaultyMatchesPmcaReVectors() {
        val d4 = SonySenserCrypto.sha1Faulty(byteArrayOf(1, 2, 3, 4))
        assertEquals("12dada1fff4d4787ade3333147202c3b443e376f", d4.joinToString("") { "%02x".format(it) })

        val chal = ByteArray(512) { (it and 0xFF).toByte() }
        val d1024 = SonySenserCrypto.sha1Faulty(chal + SonySenserCrypto.senserKeysSha1[0])
        assertEquals("51a0e204b4ef83536e323fd0fc3abfa94db41b86", d1024.joinToString("") { "%02x".format(it) })

        val s256 = SonySenserCrypto.sha256(chal + SonySenserCrypto.senserKeysSha256[0])
        assertEquals("de3a9fe3811f4b70288c064b748eabd0f690ab80a2aca1cd87ad38bc61629c70", s256.joinToString("") { "%02x".format(it) })
    }

    @Test
    fun authPacketAndSenserHeaderRoundTrip() {
        val pkt = SonySenserCrypto.packAuthPacket(1, byteArrayOf(0xAA.toByte()))
        assertEquals(516, pkt.size)
        assertEquals(0xFF.toByte(), pkt[0])
        assertEquals(0xFE.toByte(), pkt[1])
        val (ret, payload) = SonySenserCrypto.unpackAuthPacket(pkt)
        assertEquals(1, ret)
        assertEquals(512, payload.size)
        assertEquals(0xAA.toByte(), payload[0])

        val sh = SonyUsbSession.packSenserHeader(0x12345, 0x40, 7)
        val dec = SonyUsbSession.unpackSenserHeader(sh)
        assertEquals(0x12345, dec.size)
        assertEquals(0x40, dec.pFunc)
        assertEquals(7, dec.sequence)
        assertEquals(0, dec.response)
    }

    @Test
    fun formalResourcesMatchAndRejectCorruption() {
        val read = { name: String -> File(formalDir, name).readBytes() }
        val results = mutableListOf<String>()
        val pkg = FormalAssets.verify(read) { results.add(it) }
        assertEquals(5, results.size)
        assertEquals(3, pkg.parts.size)
        assertEquals("ramfx-00.part", pkg.parts[0].name)
        assertEquals(61440, pkg.parts[0].bytes.size)
        assertEquals(if (BuildConfig.RAMFX_LAB) 39912 else 31640, pkg.parts[2].bytes.size)
        assertEquals(moduleSha, pkg.moduleSha256)
        assertEquals(triggerSha, pkg.triggerSha256)
        for (target in listOf("ramfx-parts/ramfx-01.part", "ramfx-trigger.so", "ramfx-menu.so.sha256")) {
            org.junit.Assert.assertThrows(IllegalArgumentException::class.java) {
                FormalAssets.verify({ name -> read(name).also {
                    if (name == target) it[0] = (it[0].toInt() xor 1).toByte()
                } }) {}
            }
        }
    }

    @Test
    fun missingPartIsRejected() {
        val read = { name: String ->
            if (name == "ramfx-parts/ramfx-02.part") throw FileNotFoundException(name)
            File(formalDir, name).readBytes()
        }
        org.junit.Assert.assertThrows(FileNotFoundException::class.java) {
            FormalAssets.verify(read) {}
        }
    }

    @Test
    fun shuffledManifestOrderIsRejected() {
        val read = { name: String ->
            if (name == "ramfx-parts/manifest.json") {
                val manifest = JSONObject(File(formalDir, name).readText())
                val parts = manifest.getJSONArray("parts")
                val first = parts.getJSONObject(0).getString("name")
                parts.getJSONObject(0).put("name", parts.getJSONObject(1).getString("name"))
                parts.getJSONObject(1).put("name", first)
                manifest.toString().toByteArray(Charsets.UTF_8)
            } else {
                File(formalDir, name).readBytes()
            }
        }
        val error = org.junit.Assert.assertThrows(IllegalArgumentException::class.java) {
            FormalAssets.verify(read) {}
        }
        assertEquals("Expected ramfx-00.part", error.message)
    }

    @Test
    fun triggerWithoutEmbeddedModuleDigestIsRejected() {
        val digest = ByteArray(32) { i -> moduleSha.substring(i * 2, i * 2 + 2).toInt(16).toByte() }
        val trigger = File(formalDir, "ramfx-trigger.so").readBytes()
        val at = indexOf(trigger, digest)
        assertTrue("trigger must embed the module SHA-256", at >= 0)
        val changed = trigger.copyOf()
        changed[at] = (changed[at].toInt() xor 1).toByte()
        val changedSha = ElfVerifier.sha256Hex(changed)
        val read = { name: String ->
            when (name) {
                "ramfx-trigger.so" -> changed
                "ramfx-trigger.so.sha256" -> "$changedSha  ramfx-trigger.so".toByteArray()
                else -> File(formalDir, name).readBytes()
            }
        }
        val error = org.junit.Assert.assertThrows(IllegalArgumentException::class.java) {
            FormalAssets.verify(read) {}
        }
        assertTrue(error.message!!.contains("does not embed"))
    }

    private fun indexOf(haystack: ByteArray, needle: ByteArray): Int {
        outer@ for (i in 0..(haystack.size - needle.size)) {
            for (j in needle.indices) {
                if (haystack[i + j] != needle[j]) continue@outer
            }
            return i
        }
        return -1
    }
}


