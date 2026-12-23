package com.fx30.ramfx

import org.json.JSONObject
import java.io.ByteArrayOutputStream

/** Offline file integrity only; never returns an executable USB payload. */
object FormalAssets {
    /** Chunk size used by the Windows release splitter (tools/fx30_parts.py). */
    const val PART_LIMIT = 61440

    /** One single service upload packet is bounded to 65520 bytes of payload. */
    const val TRIGGER_LIMIT = 65520

    data class Part(val name: String, val bytes: ByteArray, val sha256: String)

    data class Package(
        val parts: List<Part>,
        val trigger: ByteArray,
        val moduleSha256: String,
        val triggerSha256: String,
    )

    fun verify(read: (String) -> ByteArray, log: (String) -> Unit): Package {
        val root = "ramfx-parts/"
        val manifest = JSONObject(read(root + "manifest.json").decodeToString())
        require(manifest.getString("model") == "ILME-FX30" && manifest.getString("firmware") == "6.01") { "Wrong camera or firmware" }
        val parts = manifest.getJSONArray("parts")
        require(parts.length() in 1..100) { "Invalid part count" }
        val menu = ByteArrayOutputStream()
        val entries = ArrayList<Part>(parts.length())
        for (i in 0 until parts.length()) {
            val entry = parts.getJSONObject(i)
            val name = "ramfx-${i.toString().padStart(2, '0')}.part"
            require(entry.getString("name") == name) { "Expected $name" }
            val bytes = read(root + name)
            require(bytes.size in 1..PART_LIMIT && bytes.size == entry.getInt("bytes")) { "$name: invalid size" }
            val hash = ElfVerifier.sha256Hex(bytes)
            require(hash == entry.getString("sha256")) { "$name: SHA-256 mismatch" }
            menu.write(bytes)
            entries.add(Part(name, bytes, hash))
            log("[OK] $name: ${bytes.size} B, $hash")
        }
        fun checkFile(name: String, bytes: ByteArray, expected: String? = null): String {
            val hash = ElfVerifier.sha256Hex(bytes)
            require(expected == null || hash == expected) { "$name: manifest SHA-256 mismatch" }
            require(read("$name.sha256").decodeToString().trim() == "$hash  $name") { "$name: checksum mismatch" }
            require(bytes.size >= 64 && bytes.take(6) == listOf<Byte>(127, 69, 76, 70, 2, 1) &&
                bytes[16].toInt() == 3 && bytes[17].toInt() == 0 && bytes[18] == 183.toByte() && bytes[19].toInt() == 0) { "$name: expected AArch64 ELF64 LE shared object" }
            log("[OK] $name: ${bytes.size} B, $hash")
            return hash
        }
        val module = menu.toByteArray()
        require(module.size == manifest.getInt("bytes")) { "Menu size mismatch" }
        val moduleSha = checkFile("ramfx-menu.so", module, manifest.getString("sha256"))
        val trigger = read("ramfx-trigger.so")
        require(trigger.size in 64..TRIGGER_LIMIT) { "ramfx-trigger.so: invalid size ${trigger.size}" }
        val triggerSha = checkFile("ramfx-trigger.so", trigger)
        require(contains(trigger, hexBytes(moduleSha))) {
            "ramfx-trigger.so does not embed the ramfx-menu.so SHA-256"
        }
        return Package(entries, trigger, moduleSha, triggerSha)
    }

    private fun hexBytes(hex: String): ByteArray {
        require(hex.length % 2 == 0) { "Invalid hex length" }
        return ByteArray(hex.length / 2) { i -> hex.substring(i * 2, i * 2 + 2).toInt(16).toByte() }
    }

    private fun contains(haystack: ByteArray, needle: ByteArray): Boolean {
        if (needle.isEmpty() || haystack.size < needle.size) return false
        outer@ for (i in 0..(haystack.size - needle.size)) {
            for (j in needle.indices) {
                if (haystack[i + j] != needle[j]) continue@outer
            }
            return true
        }
        return false
    }
}
