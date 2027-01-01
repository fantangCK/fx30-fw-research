package com.fx30.ramfx

import org.json.JSONObject
import org.json.JSONArray
import java.io.ByteArrayOutputStream
import java.io.InputStream
import java.util.zip.ZipInputStream

/** Import only the SD distribution. Never use this data as an AP/CP payload. */
object ModulePack {
    private const val LIMIT = 16 * 1024 * 1024
    private const val LAYOUT = "modules/pilot_menu_layout/layout.json"
    private val module = Regex("pilot_[a-zA-Z0-9_-]{1,55}[.]so")
    private val config = Regex("modules/(pilot_[a-zA-Z0-9_-]{1,55})/(config|layout)[.]json")
    private val legacyDefaults = mapOf(
        LAYOUT to setOf("436a2357dfe3b2748ae982a5cdbcc9266eff48ebba8a26f1ebbde3e43474356c",
            "1fb20f171bf2707ae7fae5434eaf18e1c79f869927991cdb1adb25884ac31161"),
        "modules/pilot_fan/config.json" to setOf("efcdda6c32c76d5fce2da2152798e71531e771ebe0f609918a85b9ed657dee18")
    )
    private const val MENU = "pilot_menu_ui.so"
    private const val META = "modules.meta.json"
    private const val MANIFEST = "modules.json"
    fun binaries(files: Map<String,ByteArray>) = files.keys.filter(module::matches)
    private fun owner(path: String) = config.matchEntire(path)?.let { it.groupValues[1] + ".so" } ?: path
    private fun catalog(data: ByteArray): Map<String,Boolean> {
        require(data.size < 8192)
        val root = JSONObject(data.decodeToString(throwOnInvalidSequence = true))
        require(root.length() == 1) { "Unsupported modules.json" }
        val entries = linkedMapOf<String,Boolean>()
        fun add(name: String, enabled: Boolean) {
            require(module.matches(name) && entries.put(name,enabled) == null) { "Invalid module: $name" }
        }
        when (val items = root.get("modules")) {
            is JSONArray -> for (i in 0 until items.length()) when (val item = items.get(i)) {
                is String -> add(item,true)
                is JSONObject -> {
                    require(item.keys().asSequence().all { it == "name" || it == "enabled" })
                    add(item.getString("name"),if (item.has("enabled")) item.get("enabled") as Boolean else true)
                }
                else -> error("Invalid module entry")
            }
            is JSONObject -> for (name in items.keys()) add(name,items.get(name) as Boolean)
            else -> error("Invalid modules.json")
        }
        require(entries.keys.map { it.lowercase() }.distinct().size == entries.size && entries.size <= 64)
        return entries
    }
    fun names(data: ByteArray) = catalog(data).filterValues { it }.keys.toList()
    private fun checkMeta(meta: JSONObject) {
        require(meta.getString("device") == "FX30-6.01" && meta.getInt("format") in 1..2) { "Not FX30-6.01" }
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
    private fun localMeta() = """{"device":"FX30-6.01","format":2}""".toByteArray()
    private fun manifest(names: Collection<String>) = JSONObject().put("modules",JSONArray(names)).toString().toByteArray()

    // Local candidates are not a verified release ZIP. Only the fixed menu pair is
    // proposed on a fresh card. Other binaries need explicit startup approval.
    internal fun cardCatalog(old: Map<String,ByteArray>): Map<String,ByteArray> = mapOf(
        META to (old[META] ?: localMeta()),
        MANIFEST to (old[MANIFEST] ?: manifest(listOf(MENU,"pilot_menu_layout.so").filter { it in old }))
    )
    internal fun readLocal(names: List<String>, open: (Int) -> InputStream): Imported {
        require(names.size in 1..64 && names.map { it.lowercase() }.distinct().size == names.size)
        if (names.size == 1 && names.first().endsWith(".zip",true)) return open(0).use(::read)
        require(names.all(module::matches)) { "请选择一个 ZIP 或多个 pilot_*.so / Select one ZIP or pilot_*.so files" }
        var remaining = LIMIT
        val files = linkedMapOf<String,ByteArray>()
        for ((i,name) in names.withIndex()) {
            val data = open(i).use { bounded(it,minOf(remaining,2*1024*1024)) }
            validateCandidate(name,data)
            files[name] = data
            remaining -= data.size
        }
        val digests = files.entries.joinToString("\n") { (name,data) -> "$name: ${ElfVerifier.sha256Hex(data)}" }
        return Imported(files + cardCatalog(files),digests)
    }
    private fun validateCandidate(name:String, data:ByteArray) {
        validateElf(name,data)
        require(data.size <= 2*1024*1024)
        val strings = data.toString(Charsets.ISO_8859_1)
        require("pilot_module_model_fx30\u0000" in strings && "pilot_module_init\u0000" in strings) {
            "缺少 FX30 模块标记 / Missing FX30 module markers: $name"
        }
    }
    fun read(input: InputStream): Imported {
        val bytes = bounded(input, LIMIT)
        return Imported(unpack(bytes), ElfVerifier.sha256Hex(bytes))
    }
    fun unpack(zip: ByteArray): Map<String,ByteArray> {
        val files = linkedMapOf<String,ByteArray>()
        var remaining = LIMIT
        var count = 0
        ZipInputStream(zip.inputStream()).use { input ->
            while (true) {
                val entry = input.nextEntry ?: break
                require(++count <= 320 && entry.name.startsWith("pilot/")) { "需要含 pilot/ 的 FX30 模块 ZIP" }
                val path = entry.name.removePrefix("pilot/")
                if (entry.isDirectory) {
                    require(path == "" || path == "modules/" || config.matches(path + "config.json"))
                    require(input.read() == -1)
                    continue
                }
                val binary = module.matches(path)
                require(binary || config.matches(path) || path in setOf("SHA256SUMS", "README.txt", "modules.json", "modules.meta.json")) { "Unexpected file: $path" }
                require(path !in files) { "Duplicate: $path" }
                val data = bounded(input, if (binary || path == META) minOf(remaining, 2 * 1024 * 1024) else minOf(remaining, 128 * 1024))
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
        checkMeta(meta)
        val entries = catalog(files.getValue(MANIFEST))
        val available = binaries(files)
        require(available.size in 1..64 && entries.keys.all { it in available }) { "Missing module or invalid catalog" }
        require(files.keys.map { it.lowercase() }.distinct().size == files.size)
        for ((path, data) in files) {
            if (module.matches(path)) {
                validateElf(path,data)
            }
            val match = config.matchEntire(path) ?: continue
            require("${match.groupValues[1]}.so" in files)
            val json = JSONObject(data.decodeToString(throwOnInvalidSequence = true))
            if (path == LAYOUT) json.optJSONArray("modules")?.let { ids ->
                require((0 until ids.length()).none { ids.getString(it) == "lcdcal" }) { "旧布局无效，请导入修正版 ZIP" }
            }
            meta.optJSONObject("defaults")?.takeIf { it.has(path) }?.let { require(it.getString(path) == ElfVerifier.sha256Hex(data)) }
        }
        return files
    }

    private fun validateElf(path: String,data: ByteArray) {
        require(data.size >= 64 && data.take(7) == listOf<Byte>(127,69,76,70,2,1,1) &&
                    data[16].toInt() == 3 && data[17].toInt() == 0 && data[18].toInt() == -73 && data[19].toInt() == 0) { "Not AArch64 ELF: $path" }
    }
    enum class Policy { MERGE, KEEP, RESET }
    data class Plan(val target: Map<String,ByteArray>, val changes: List<String>, val preserved: List<String>,
                    val rows: List<ModuleUpdates.Row>, val blocked: Boolean, val active: List<String>,
                    val selected: Set<String>, val invalid: List<String>)

    fun merge(pack: Map<String,ByteArray>, old: Map<String,ByteArray>): Map<String,ByteArray> = plan(pack,old).target

    /** Empty selection is valid: change only the startup list. Explicit choices acknowledge unknown builds, not downgrades. */
    fun plan(pack: Map<String,ByteArray>, old: Map<String,ByteArray>, selection: Set<String>? = null,
             enabled: Set<String>? = null, policies: Map<String,Policy> = emptyMap()): Plan {
        val incoming = JSONObject(pack.getValue(META).decodeToString()).also(::checkMeta)
        val interactive = selection != null && enabled != null
        val prior = if (old.isEmpty()) JSONObject() else JSONObject((old[META] ?: run {
            require(interactive) { "Missing FX30 metadata" }; localMeta()
        }).decodeToString()).also(::checkMeta)
        val existing = if (old.isEmpty() || interactive && MANIFEST !in old) emptyMap() else catalog(old.getValue(MANIFEST))
        val requested = catalog(pack.getValue(MANIFEST))
        require(old.isEmpty() || interactive && MANIFEST !in old || existing.filterValues { it }.keys.firstOrNull() == MENU) { "Card must start with Menu UI" }
        require(old.keys.none { it.endsWith(".so",true) && !module.matches(it) }) { "Unexpected library on card" }
        val offered = binaries(pack).toSet()
        val selected = selection ?: offered
        require(offered.containsAll(selected))
        val result = old.toMutableMap()
        val saved = mutableListOf<String>()
        val invalid = mutableListOf<String>()
        val defaults = prior.optJSONObject("defaults") ?: JSONObject()
        val snapshots = prior.optJSONObject("defaultText") ?: JSONObject()
        val history = prior.optJSONObject("history") ?: JSONObject()
        var metaChanged = false
        for ((path,data) in pack) {
            if (owner(path) !in selected) continue
            val current = old[path]
            var value = data
            if (config.matches(path)) {
                val policy = policies[owner(path)] ?: Policy.MERGE
                val hash = current?.let(ElfVerifier::sha256Hex)
                val baseHash = defaults.optString(path)
                if (current != null && !current.contentEquals(data) && policy != Policy.RESET &&
                    (policy == Policy.KEEP || hash != baseHash && hash !in legacyDefaults[path].orEmpty())) {
                    val base = snapshots.optString(path).takeIf { it.isNotEmpty() && ElfVerifier.sha256Hex(it.toByteArray()) == baseHash }
                    value = if (policy == Policy.KEEP) current else ModuleConfig.merge(path,current,data,base)
                    if (!value.contentEquals(data)) saved.add(path)
                    if (runCatching { JSONObject(current.decodeToString(throwOnInvalidSequence = true)) }.isFailure) invalid.add(path)
                }
                if (policy != Policy.KEEP && !current.contentEquals(data) && (baseHash != ElfVerifier.sha256Hex(data) || !snapshots.has(path))) {
                    defaults.put(path,ElfVerifier.sha256Hex(data))
                    snapshots.put(path,data.decodeToString())
                    metaChanged = true
                }
            }
            result[path] = value
            if (!current.contentEquals(value)) {
                val lineage = incoming.optJSONObject("history")?.optJSONArray(path)
                if (lineage != null) history.put(path,lineage) else history.remove(path)
                metaChanged = true
            }
        }
        val available = binaries(result)
        val initial = existing.filterValues { it }.keys + requested.filterValues { it }.keys.filter { it in selected && it !in old && it !in existing }
        val activeSet = enabled ?: initial
        val inOrder = existing.keys.toList() == requested.keys.filter { it in existing }
        // Remember positions of disabled files, but never reorder a hand-edited card.
        val memory = prior.optJSONArray("installer_order")
        val remembered = if (memory == null) emptyList() else List(memory.length()) { memory.getString(it) }
        val order = when {
            interactive && MANIFEST !in old -> setOf(MENU) + requested.keys + available
            remembered.isNotEmpty() && remembered.filter { it in existing } == existing.keys.toList() ->
                (remembered.filter { it in available } + requested.keys).toSet()
            inOrder -> requested.keys + existing.keys
            else -> existing.keys + requested.keys
        }
        val active = (order + available).filter { it in activeSet }
        require(active.firstOrNull() == MENU && active.size == activeSet.size && active.all { it in available }) {
            "需要完整的 Menu UI 启动项，单模块包请在已安装的卡上更新 / Missing active module or Menu UI"
        }
        if (interactive && existing["pilot_menu_layout.so"] == true) {
            require("pilot_menu_layout.so" in active) { "缺少菜单布局，请补装 pilot_menu_layout.so / Restore Menu Layout first" }
        }
        if (selection != null) active.forEach {
            if (interactive && existing[it] != true) validateCandidate(it,result.getValue(it))
            else validateElf(it,result.getValue(it))
        }
        require(available.size <= 64 && active.size <= 32 && active.sumOf { result.getValue(it).size.toLong() } <= 8L*1024*1024 &&
            active.all { result.getValue(it).size <= 2*1024*1024 }) { "FX30: 64 modules / 32 active / 2 MiB each / 8 MiB active" }
        val manifest = when {
            MANIFEST in old && active == names(old.getValue(MANIFEST)) -> old.getValue(MANIFEST)
            active == names(pack.getValue(MANIFEST)) && selected == offered && requested.keys.containsAll(existing.keys) -> pack.getValue(MANIFEST)
            else -> JSONObject().put("modules",JSONArray(active)).toString().toByteArray()
        }
        result[MANIFEST] = manifest
        if (old.isEmpty() || selected == offered && offered.containsAll(binaries(old))) pack["README.txt"]?.let { result["README.txt"] = it }
        val full = selected == offered && available.toSet() == offered && active == names(pack.getValue(MANIFEST))
        if (full && old.keys == pack.keys && pack.all { (k,v) -> old[k].contentEquals(v) } && manifest.contentEquals(old[MANIFEST])) {
            val rows = ModuleUpdates.compare(pack,old,saved)
            return Plan(pack,emptyList(),saved,rows,false,active,selected,invalid)
        }
        if (META !in old || metaChanged || !manifest.contentEquals(old[MANIFEST]) || (selected.isNotEmpty() && prior.has("startup_modules") && prior.optJSONArray("startup_modules")?.toString() != JSONArray(active).toString())) {
            val meta = if (old.isEmpty()) incoming else prior
            if (full) for (key in listOf("groups","notes")) if (incoming.has(key)) meta.put(key,incoming.get(key))
            meta.put("defaults",defaults).put("defaultText",snapshots).put("history",history)
                .put("installer_order",JSONArray((order + available).filter { it in available }))
                .put("startup_modules",JSONArray(active)).put("not_autostarted",JSONArray(available - active.toSet()))
            result[META] = meta.toString().toByteArray()
        }
        require(result.keys.map { it.lowercase() }.distinct().size == result.size)
        if ((interactive && "SHA256SUMS" !in old) || result.any { (path,v) -> !v.contentEquals(old[path]) }) {
            val paths = result.keys.filter { module.matches(it) || config.matches(it) || it in setOf(MANIFEST,META,"README.txt") }
            result["SHA256SUMS"] = paths.sorted().joinToString("") { "${ElfVerifier.sha256Hex(result.getValue(it))}  $it\n" }.toByteArray()
        }
        val changes = result.keys.filter { !result.getValue(it).contentEquals(old[it]) }
        val rows = ModuleUpdates.compare(pack,old,saved).map { row ->
            row.copy(configs = row.configs.mapValues { (path,state) ->
                if (state == ModuleUpdates.State.CUSTOM && path in changes) ModuleUpdates.State.MERGED else state
            })
        }
        val blocked = rows.any { it.path in selected && (it.downgrade || selection == null && it.blocked) }
        return Plan(result,changes,saved,rows,blocked,active,selected,invalid)
    }
}
