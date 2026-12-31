package com.fx30.ramfx

internal object RamfxResult {
    /* the camera-side protocol is last-key-wins: the result file starts with
     * "install INCOMPLETE" at the constructor checkpoint and the final
     * outcome is appended later (see menu-service.c). */
    fun field(text: String, key: String): String? =
        text.lineSequence().map { it.trim() }.lastOrNull { it.startsWith("$key ") }
            ?.substring(key.length + 1)?.trim()

    fun verified(trigger: String, module: String): Boolean =
        trigger.trimEnd().lineSequence().last() == "== done" && module.trimEnd().lineSequence().last() == "== done" &&
            field(trigger, "install") == "TRIGGER_OK" && field(module, "install") == "PUBLISHED" &&
            field(module, "pin") in setOf("self-reference", "self-reference+nodelete") && field(module, "puremem") == "0"
}
