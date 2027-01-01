package com.fx30.ramfx

import org.json.JSONArray
import org.json.JSONObject

/** Treat arrays as user data, except the ordered ID lists in Menu Layout. */
internal object ModuleConfig {
    fun merge(path: String, current: ByteArray, incoming: ByteArray, base: String?): ByteArray {
        val user = try { JSONObject(current.decodeToString(throwOnInvalidSequence = true)) }
            catch (_: Exception) { return current }
        val previous = base?.let { JSONObject(it) }
        val layout = path == "modules/pilot_menu_layout/layout.json"
        fun equal(a: Any?, b: Any?): Boolean = a?.javaClass == b?.javaClass && a.toString() == b.toString()
        fun combine(u: JSONObject, fresh: JSONObject, prior: JSONObject?, depth: Int): Boolean {
            require(depth < 32) { "Config too deep: $path" }
            var changed = false
            for (key in fresh.keys()) {
                val next = fresh.get(key)
                val value = u.opt(key)
                val old = prior?.opt(key)
                if (equal(value,next)) continue
                when {
                    value == null && old != null -> continue // intentional deletion
                    value == null || equal(value,old) -> { u.put(key,next); changed = true }
                    value is JSONObject && next is JSONObject ->
                        if (combine(value,next,old as? JSONObject,depth+1)) changed = true
                    layout && depth == 0 && (key in setOf("groups","modules") || key.endsWith("_items")) &&
                        value is JSONArray && next is JSONArray -> {
                        val seen = mutableSetOf<String>()
                        for (ids in listOfNotNull(value,old as? JSONArray))
                            for (i in 0 until ids.length()) seen.add(ids.getString(i))
                        for (i in 0 until next.length()) {
                            val id = next.getString(i)
                            if (seen.add(id)) { value.put(id); changed = true }
                        }
                    }
                }
            }
            return changed
        }
        return if (combine(user,JSONObject(incoming.decodeToString()),previous,0)) user.toString().toByteArray() else current
    }
}
