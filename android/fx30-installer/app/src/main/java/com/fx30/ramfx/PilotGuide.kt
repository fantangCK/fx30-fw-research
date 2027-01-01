package com.fx30.ramfx

// Each transition is a suggestion, never permission to write.
internal enum class PilotStep(val removing: Boolean = false) {
    START, AFTER_AP, AFTER_CP, REMOVE(true), CP_REMOVED(true), AP_RESTORED(true), AP_REMOVED(true)
}
internal enum class PilotChoice { AP, OPTIONAL_CP, CARD, REMOVE_CP, REMOVE_AP, PURGE, STOCK, STOP }
internal object PilotGuide {
    fun canUpdate(reports: List<CheckReport>): Boolean {
        if (reports.map { it.cp } != listOf(false, true)) return false
        val (ap, cp) = reports
        return ap.state == "patched" && ap.wbi == "zero" && cp.wbi == "clear" &&
            ap.fields["wbi_backup"] == cp.fields["wbi_backup"] && reports.all {
                it.dso == "prior" && PilotChecks.removalIssue(it) == null &&
                    it.fields["mode"] == "check" && it.fields["RESULT"] == "OK" &&
                    it.fields["window_mask"] == (if (!it.cp) "0xf" else if (it.state == "patched") "0x3" else "0x0") &&
                    it.fields["usr_mount"] == "ro" && it.fields["previous_ap"] == "absent" &&
                    it.fields["legacy_dso"] == "absent" && it.fields["wbi_backup"] in setOf("absent", "present")
            }
    }

    fun choose(step: PilotStep, reports: List<CheckReport>): PilotChoice {
        if (reports.map { it.cp } != listOf(false, true)) return PilotChoice.STOP
        val (ap, cp) = reports
        if (reports.any { report ->
                val mask = when { report.state == "baseline" -> "0x0"; report.cp -> "0x3"; else -> "0xf" }
                report.fields["window_mask"] != mask || report.fields["mode"] != "check" || report.fields["RESULT"] != "OK"
            }) return PilotChoice.STOP
        val restored = step == PilotStep.AP_RESTORED
        val issues = if (step.removing) reports.mapNotNull { PilotChecks.forRemoval(it, restored) } else reports.mapNotNull(PilotChecks::issue)
        if (issues.isNotEmpty() || reports.any { it.fields["usr_mount"] != "ro" ||
                it.fields["legacy_dso"] != "absent" || it.fields["previous_ap"] != "absent" ||
                it.fields["wbi_backup"] !in setOf("absent", "present") } || ap.dso != cp.dso) return PilotChoice.STOP
        if (step.removing) {
            if (ap.fields["wbi_backup"] != cp.fields["wbi_backup"]) return PilotChoice.STOP
            val clear = ap.wbi == "zero" && cp.wbi == "clear"
            if (restored) return if (clear && ap.state == "baseline" && cp.state == "baseline" && ap.dso in setOf("current", "prior"))
                PilotChoice.PURGE else PilotChoice.STOP
            if (ap.state == "baseline") {
                val normalStock = clear || (step == PilotStep.REMOVE && ap.wbi == "wbi2" && cp.wbi == "wbi2")
                return if (normalStock && step != PilotStep.CP_REMOVED && cp.state == "baseline" &&
                    ap.fields["wbi_backup"] == "absent") PilotChoice.STOCK else PilotChoice.STOP
            }
            if (step == PilotStep.AP_REMOVED || !clear) return PilotChoice.STOP
            if (cp.state == "patched") return if (step == PilotStep.REMOVE) PilotChoice.REMOVE_CP else PilotChoice.STOP
            return PilotChoice.REMOVE_AP
        }
        if (ap.state == "baseline" && reports.any { it.fields["wbi_backup"] != "absent" }) return PilotChoice.STOP
        if (ap.state == "baseline") return if (step == PilotStep.START && cp.state == "baseline" &&
            (ap.wbi == "zero" && cp.wbi == "clear" || ap.wbi == "wbi2" && cp.wbi == "wbi2")) PilotChoice.AP else PilotChoice.STOP
        if (ap.wbi != "zero" || cp.wbi != "clear") return PilotChoice.STOP
        return when {
            cp.state == "patched" -> PilotChoice.CARD
            step == PilotStep.AFTER_CP -> PilotChoice.STOP
            else -> PilotChoice.OPTIONAL_CP
        }
    }
}
