package com.fx30.ramfx

import org.json.JSONObject

/** Per-file lineage, oldest first. No module payloads or global package version comparison. */
object ModuleUpdates {
    // Original 14-module release, Build 21 and Build 22. Only changed files need entries.
    private val legacy = mapOf(
        "modules/pilot_fan/config.json" to listOf(
            "efcdda6c32c76d5fce2da2152798e71531e771ebe0f609918a85b9ed657dee18",
            "b40a69cd38ecb602935cb441f2f53e661ded359b707ca41534e4c4c91b4a4d53"
        ),
        "modules/pilot_menu_layout/layout.json" to listOf(
            "436a2357dfe3b2748ae982a5cdbcc9266eff48ebba8a26f1ebbde3e43474356c",
            "1fb20f171bf2707ae7fae5434eaf18e1c79f869927991cdb1adb25884ac31161",
            "5e07c787e92bd1375e4f904d31161a88e041fdf2adc3c641607f69fa8cc3790e"
        ),
        "pilot_menu_ui.so" to listOf(
            "7cc714065f21db7bc86b13a23b32b3a8083676382ab049d37b10c07301d25669",
            "2e5cfbd8fc086baf521d50893eb3b7504eaa6339c5a1becda3cfd66b7975e131"
        ),
        "pilot_checks.so" to listOf(
            "0d0b616dc2f65a6fe5d36888dd4c4aad13d21642cd4e602fd813030521dd1aca",
            "1f31b6237651d7af73533ecccb8d5d9efe44729b2d88d98f9188c74126c00408",
            "c9126297c59212d2d881bbd9d21f902f0ad42837f7096a84afe75b7cfbf34fb5"
        ),
        "pilot_videomodel.so" to listOf(
            "4bf90c5b7b20a1e5c73427b64da2de1a3dd98bd52a02dc189c1b213d79fd0d5a",
            "534001b60afbf23cb733706b8a5b4252899ce6462bdbbc49d15f73d25af399d9"
        ),
        "pilot_looks.so" to listOf(
            "bf43f1b376951e800568469803add8c866b16654f0f5fa491692e6a87d276374",
            "028473fb2646c015748167be1faf8e83d910e5a8ae2d42061ca67e0a8f244946"
        ),
        "pilot_fan.so" to listOf(
            "5c2136cf1ab97fcffad272b6cbbc341cec3ad2d72a8a7daf61e89e30b2a25770",
            "0c34c6f621129b4321507bc92c7d2afbced9925c45e3d95537760981da2c04ab"
        ),
        "pilot_canvas.so" to listOf(
            "79d6584712740ba712156e99a42dba9d55a3622c2be2b89d65c3ac32af16f107",
            "bb93d7b63abdc5628662e42fcad6d172ed87b561173762109773b6014a88d2d7"
        ),
        "pilot_usbssd.so" to listOf(
            "8e716d06db630e3bcaceff4d8363a59e25424eb6f26fdfd83293f64a3d87a034",
            "5abaeb8a4d7ed7d25f780ad919b2c297299754e1c3fe17f26a41ed21167e514d"
        ),
        "pilot_menu_layout.so" to listOf(
            "edeccf9944b9012ffa108f27272560d407b61c27f7892f70046b9493d58221ca",
            "a63571dca006a337796d20d6663b618b248bd68c51bf204e62fbbcc7b3ba3553"
        )
    )
    enum class State(val zh: String, val en: String) {
        SAME("一致", "Same"), ADD("新增", "Add"), UPDATE("可更新", "Update"),
        NEWER("卡上较新", "Card newer"), UNKNOWN("版本未知", "Unknown version"),
        CUSTOM("保留自定义", "Keep custom"), MERGED("合并新增字段", "Merged defaults")
    }
    data class Row(val path: String, val binary: State, val configs: Map<String,State>) {
        val downgrade get() = binary == State.NEWER || State.NEWER in configs.values
        val blocked get() = binary == State.UNKNOWN || downgrade
        val changed get() = binary != State.SAME || configs.values.any { it != State.SAME }
        fun label(): String = buildString {
            append(path.removePrefix("pilot_").removeSuffix(".so"))
            append(" · " + I18n.t(binary.zh, binary.en))
            for ((file, state) in configs) {
                append("\n    " + file.substringAfterLast('/') + " · " + I18n.t(state.zh, state.en))
            }
        }
    }

    // Future ZIPs may include per-path SHA-256 arrays ending in their own file digest.
    private fun lineage(meta: JSONObject?, path: String, current: String, other: String): Boolean {
        val hashes = meta?.optJSONObject("history")?.optJSONArray(path) ?: return false
        return hashes.length() > 1 && hashes.optString(hashes.length()-1) == current &&
            (0 until hashes.length()-1).any { hashes.optString(it) == other }
    }
    fun compare(pack: Map<String,ByteArray>, old: Map<String,ByteArray>, preserved: List<String>): List<Row> {
        val incoming = JSONObject(pack.getValue("modules.meta.json").decodeToString())
        val installed = old["modules.meta.json"]?.let { JSONObject(it.decodeToString()) }
        fun state(path: String): State {
            val current = old[path] ?: return State.ADD
            val next = pack.getValue(path)
            if (current.contentEquals(next)) return State.SAME
            if (path in preserved) return State.CUSTOM
            val a = ElfVerifier.sha256Hex(current)
            val b = ElfVerifier.sha256Hex(next)
            val known = legacy[path].orEmpty()
            if (a in known && b in known) return if (known.indexOf(a) < known.indexOf(b)) State.UPDATE else State.NEWER
            if (lineage(installed,path,a,b)) return State.NEWER
            if (lineage(incoming,path,b,a)) return State.UPDATE
            return if (path.endsWith(".so")) State.UNKNOWN else State.UPDATE
        }
        return pack.keys.filter { it.endsWith(".so") }.map { path ->
            val prefix = "modules/${path.removeSuffix(".so")}/"
            Row(path, state(path), pack.keys.filter { it.startsWith(prefix) }.associateWith(::state))
        }.sortedByDescending { it.changed }
    }
}
