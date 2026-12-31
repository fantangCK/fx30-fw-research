package com.fx30.ramfx

import org.json.JSONObject
import java.util.zip.ZipInputStream

/** Frozen, checksummed FX30 6.01 SD distribution, independent of AP/CP payloads. */
object ModulePack {
    const val DIGEST = "5c33d1facba8cfb4e495411f3c74f1d0d51614a3ec3283e4d1363d054989345f"
    fun names(data: ByteArray): List<String> {
        val array = JSONObject(data.toString(Charsets.UTF_8)).getJSONArray("modules")
        return List(array.length()) { array.getString(it) }
    }
    fun unpack(zip: ByteArray): Map<String,ByteArray> {
        require(ElfVerifier.sha256Hex(zip) == DIGEST) { "Module package SHA-256 mismatch" }
        val files = linkedMapOf<String,ByteArray>()
        ZipInputStream(zip.inputStream()).use { input ->
            while (true) {
                val entry = input.nextEntry ?: break
                require(!entry.isDirectory && entry.name.split('/').all { it.matches(Regex("[A-Za-z0-9_][A-Za-z0-9_.-]*")) })
                require(files.put(entry.name, input.readBytes()) == null)
            }
        }
        val listed = files.getValue("SHA256SUMS").toString(Charsets.UTF_8).trimEnd().lines().map {
            val name = it.substringAfter("  ")
            require(ElfVerifier.sha256Hex(files.getValue(name)) == it.substringBefore("  ")) { "Invalid module: $name" }
            name
        }
        require(listed.toSet() == files.keys - "SHA256SUMS")
        require(JSONObject(files.getValue("modules.meta.json").toString(Charsets.UTF_8)).getString("device") == "FX30-6.01")
        val order = names(files.getValue("modules.json"))
        require(order.size == 14 && order.distinct().size == 14 && order.first() == "pilot_menu_ui.so")
        require("pilot_sdb.so" !in order)
        require(order.toSet() + "pilot_sdb.so" == files.keys.filter { it.endsWith(".so") }.toSet())
        return files
    }

    fun cardArchive(zip: ByteArray): ByteArray {
        val files = unpack(zip)
        val out = java.io.ByteArrayOutputStream()
        java.util.zip.ZipOutputStream(out).use { dest ->
            for ((name, bytes) in files) {
                dest.putNextEntry(java.util.zip.ZipEntry("pilot/$name"))
                dest.write(bytes)
                dest.closeEntry()
            }
        }
        return out.toByteArray()
    }

    fun merge(pack: Map<String,ByteArray>, old: Map<String,ByteArray>): Map<String,ByteArray> {
        if (old.isEmpty()) return pack
        val order = names(pack.getValue("modules.json"))
        val meta = old["modules.meta.json"] ?: error("Missing FX30 modules.meta.json")
        require(JSONObject(meta.toString(Charsets.UTF_8)).optString("device") == "FX30-6.01") { "Not FX30-6.01" }
        val oldSo = old.keys.filter { it.endsWith(".so", true) }.toSet()
        require(names(old.getValue("modules.json")) == order && oldSo - "pilot_sdb.so" == order.toSet() &&
            (old["pilot_sdb.so"]?.contentEquals(pack.getValue("pilot_sdb.so")) != false)) {
            "模块清单不同，已停止。请先在电脑上备份并迁移自定义模块。"
        }
        val result = old.toMutableMap()
        for ((path, data) in pack) {
            if (path !in old || path.endsWith(".so") || path == "README.txt" || path == "modules.meta.json") result[path] = data
        }
        require(result.keys.map { it.lowercase() }.distinct().size == result.size)
        result["SHA256SUMS"] = pack.keys.filterNot { it == "SHA256SUMS" }.joinToString("", transform = {
            "${ElfVerifier.sha256Hex(result.getValue(it))}  $it\n"
        }).toByteArray()
        return result
    }
}
