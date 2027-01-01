package com.fx30.ramfx

import org.json.JSONObject
import java.io.ByteArrayOutputStream
import java.io.InputStream
import java.util.zip.ZipInputStream

/** Import only the SD distribution. Never use this data as an AP/CP payload. */
object ModulePack {
    private const val LIMIT = 16 * 1024 * 1024
    private const val LAYOUT = "modules/pilot_menu_layout/layout.json"
    private val baseOrder = listOf("menu_ui", "checks", "videomodel", "playback", "looks", "fwverify",
        "raw", "burst", "fan", "cardspeed", "canvas", "grid", "usbssd", "menu_layout").map { "pilot_$it.so" }
    private val module = Regex("pilot_[a-z0-9_]{1,64}[.]so")
    private val config = Regex("modules/(pilot_[a-z0-9_]{1,64})/(config|layout)[.]json")
    private val legacyDefaults = mapOf(
        LAYOUT to setOf("436a2357dfe3b2748ae982a5cdbcc9266eff48ebba8a26f1ebbde3e43474356c",
            "1fb20f171bf2707ae7fae5434eaf18e1c79f869927991cdb1adb25884ac31161"),
        "modules/pilot_fan/config.json" to setOf("efcdda6c32c76d5fce2da2152798e71531e771ebe0f609918a85b9ed657dee18")
    )
    fun names(data: ByteArray): List<String> {
        val array = JSONObject(data.decodeToString()).getJSONArray("modules")
        return List(array.length()) { array.getString(it) }
    }
    private fun bounded(input: InputStream, limit: Int): ByteArray {
        val out = ByteArrayOutputStream()
        val buffer = ByteArray(32768)
        while (true) {
            val n = input.read(buffer)
            if (n < 0) return out.toByteArray()
            require(n > 0 && n <= limit - out.size()) { "ZIP / pilot > 16 MiB or oversized entry" }
            out.write(buffer, 0, n)
        }
    }
    data class Imported(val files: Map<String,ByteArray>, val digest: String)
    fun read(input: InputStream): Imported {
        val bytes = bounded(input, LIMIT)
        return Imported(unpack(bytes), ElfVerifier.sha256Hex(bytes))
    }
    fun unpack(zip: ByteArray): Map<String,ByteArray> {
        val files = linkedMapOf<String,ByteArray>()
        var remaining = LIMIT
        ZipInputStream(zip.inputStream()).use { input ->
            while (true) {
                val entry = input.nextEntry ?: break
                require(files.size < 192 && entry.name.startsWith("pilot/")) { "需要含 pilot/ 的 FX30 模块 ZIP" }
                val path = entry.name.removePrefix("pilot/")
                val binary = module.matches(path)
                require(binary || config.matches(path) || path in setOf("SHA256SUMS", "README.txt", "modules.json", "modules.meta.json")) { "Unexpected file: $path" }
                require(path !in files) { "Duplicate: $path" }
                val data = bounded(input, if (binary) remaining else minOf(remaining, 128 * 1024))
                remaining -= data.size
                files[path] = data
            }
        }
        val listed = files.getValue("SHA256SUMS").decodeToString().trimEnd().lines().map {
            val name = it.substringAfter("  ")
            require(ElfVerifier.sha256Hex(files.getValue(name)) == it.substringBefore("  ")) { "SHA-256 mismatch: $name" }
            name
        }
        require(listed.size == listed.distinct().size && listed.toSet() == files.keys - "SHA256SUMS")
        val meta = JSONObject(files.getValue("modules.meta.json").decodeToString())
        require(meta.getString("device") == "FX30-6.01" && meta.getInt("format") == 1) { "Not FX30-6.01" }
        val order = names(files.getValue("modules.json"))
        require(order.firstOrNull() == "pilot_menu_ui.so" && order.distinct() == order && order.all(module::matches))
        require(order.filter { it in baseOrder } == baseOrder) { "Incomplete or reordered FX30 profile" }
        require(order.none { it in setOf("pilot_sdb.so", "pilot_precapture.so", "pilot_fn.so", "pilot_pplut_still.so", "pilot_fx30.so") })
        require(order.toSet() + "pilot_sdb.so" == files.keys.filter(module::matches).toSet())
        for ((path, data) in files) {
            if (module.matches(path)) {
                require(data.size >= 64 && data.take(7) == listOf<Byte>(127,69,76,70,2,1,1) &&
                    data[16].toInt() == 3 && data[17].toInt() == 0 && data[18].toInt() == -73 && data[19].toInt() == 0) { "Not AArch64 ELF: $path" }
            }
            val match = config.matchEntire(path) ?: continue
            require("${match.groupValues[1]}.so" in files)
            val json = JSONObject(data.decodeToString(throwOnInvalidSequence = true))
            if (path == LAYOUT) json.optJSONArray("modules")?.let { ids ->
                require((0 until ids.length()).none { ids.getString(it) == "lcdcal" }) { "旧布局无效，请导入修正版 ZIP" }
            }
            meta.optJSONObject("defaults")?.let { require(it.getString(path) == ElfVerifier.sha256Hex(data)) }
        }
        return files
    }

    fun merge(pack: Map<String,ByteArray>, old: Map<String,ByteArray>): Map<String,ByteArray> {
        if (old.isEmpty()) return pack
        val order = names(pack.getValue("modules.json"))
        val meta = JSONObject(old.getValue("modules.meta.json").decodeToString())
        require(meta.optString("device") == "FX30-6.01") { "Not FX30-6.01" }
        val existing = names(old.getValue("modules.json"))
        val oldSo = old.keys.filter { it.endsWith(".so", true) }.toSet() - "pilot_sdb.so"
        require((existing == order || existing == baseOrder || existing == order - "pilot_lcdcal.so") && existing.all { it in order } &&
            oldSo.all { it in existing } && old["pilot_sdb.so"]?.contentEquals(pack.getValue("pilot_sdb.so")) != false) {
            "模块顺序、额外模块或 SDB 冲突，请先在电脑备份并迁移。"
        }
        if (existing != order) require(JSONObject(old.getValue("modules.json").decodeToString()).length() == 1) {
            "自定义 modules.json，请手动合并"
        }
        val result = old.toMutableMap()
        for ((path, data) in pack) {
            val current = old[path]
            if (path == "SHA256SUMS") continue
            if (path == "modules.json" && existing == order) continue
            if (current != null && config.matches(path)) {
                val hash = ElfVerifier.sha256Hex(current)
                if (hash !in legacyDefaults[path].orEmpty() && hash != meta.optJSONObject("defaults")?.optString(path)) continue
            }
            result[path] = data
        }
        require(result.keys.map { it.lowercase() }.distinct().size == result.size)
        result["SHA256SUMS"] = pack.keys.filterNot { it == "SHA256SUMS" }.joinToString("") {
            "${ElfVerifier.sha256Hex(result.getValue(it))}  $it\n"
        }.toByteArray()
        return result
    }

    data class Plan(val target: Map<String,ByteArray>, val changes: List<String>, val preserved: List<String>, val rows: List<ModuleUpdates.Row>) {
        val blocked get() = rows.any { it.blocked }
    }
    fun plan(pack: Map<String,ByteArray>, old: Map<String,ByteArray>): Plan {
        val target = merge(pack, old)
        val changes = target.keys.filterNot { target.getValue(it).contentEquals(old[it]) }
        val preserved = pack.keys.filter { config.matches(it) && !pack.getValue(it).contentEquals(target[it]) }
        return Plan(target, changes, preserved, ModuleUpdates.compare(pack, old, preserved))
    }
}
