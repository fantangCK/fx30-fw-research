package com.fx30.ramfx

import org.junit.Assert.*
import org.junit.Test

class InstallGuideTest {
    private fun pair(ap: String = "baseline", cp: String = "baseline") = listOf(false,true).map { isCp ->
        val state = if (isCp) cp else ap
        CheckReport(isCp,state,"hash",if (ap == "patched") "current" else "absent", if (isCp) "clear" else "zero",
            mapOf("RESULT" to "OK", "mode" to "check", "window_mask" to (if (state=="baseline") "0x0" else if (isCp) "0x3" else "0xf"), "state" to state, "previous_ap" to "absent", "usr_mount" to "ro", "wbi_backup" to "absent", "legacy_dso" to "absent"))
    }
    @Test fun recognizedPriorCoreCanBeRemovedButNeverSubstitutesForNewInstall() {
        val installed = pair("patched").map { it.copy(dso="prior") }
        val restored = pair().map { it.copy(dso="prior") }
        assertEquals(PilotChoice.STOP, PilotGuide.choose(PilotStep.START, installed))
        assertEquals(PilotChoice.REMOVE_AP, PilotGuide.choose(PilotStep.REMOVE, installed))
        assertEquals(PilotChoice.REMOVE_CP, PilotGuide.choose(PilotStep.REMOVE, pair("patched","patched").map { it.copy(dso="prior") }))
        assertEquals(PilotChoice.PURGE, PilotGuide.choose(PilotStep.AP_RESTORED, restored))
        assertEquals(PilotChoice.STOP, PilotGuide.choose(PilotStep.REMOVE, restored))
        assertEquals(PilotChoice.STOP, PilotGuide.choose(PilotStep.AP_RESTORED, restored.map { it.copy(dso="other") }))
        assertEquals(PilotChoice.STOP, PilotGuide.choose(PilotStep.REMOVE, installed.map { it.copy(fields=it.fields+("usr_mount" to "rw")) }))
    }
    @Test fun onlyVerifiedOldCoreCanUpdate() {
        val prior = pair("patched").map { it.copy(dso="prior") }
        assertTrue(PilotGuide.canUpdate(prior))
        assertFalse(PilotGuide.canUpdate(pair("patched")))
        assertFalse(PilotGuide.canUpdate(prior.take(1)))
        for (key in listOf("occupied","legacy_dso","usr_mount","previous_ap","window_mask","wbi_backup")) {
            assertFalse(PilotGuide.canUpdate(prior.map { it.copy(fields=it.fields+(key to "unexpected")) }))
        }
        assertEquals(PilotChoice.STOP, PilotGuide.choose(PilotStep.START, pair().map { it.copy(fields=it.fields+("wbi_backup" to "present")) }))
    }
    @Test fun uninstallSkipsStockAndRestoresCpFirst() {
        assertEquals(PilotChoice.STOCK, PilotGuide.choose(PilotStep.REMOVE, pair()))
        assertEquals(PilotChoice.REMOVE_CP, PilotGuide.choose(PilotStep.REMOVE, pair("patched","patched")))
        assertEquals(PilotChoice.REMOVE_AP, PilotGuide.choose(PilotStep.REMOVE, pair("patched")))
        assertEquals(PilotChoice.REMOVE_AP, PilotGuide.choose(PilotStep.CP_REMOVED, pair("patched")))
        assertEquals(PilotChoice.STOCK, PilotGuide.choose(PilotStep.AP_REMOVED, pair()))
    }
    @Test fun uninstallNeverRepeatsOrAcceptsUnexpectedState() {
        assertEquals(PilotChoice.STOP, PilotGuide.choose(PilotStep.CP_REMOVED, pair("patched","patched")))
        assertEquals(PilotChoice.STOP, PilotGuide.choose(PilotStep.AP_REMOVED, pair("patched")))
        assertEquals(PilotChoice.STOP, PilotGuide.choose(PilotStep.REMOVE, pair(cp="patched")))
        assertEquals(PilotChoice.STOP, PilotGuide.choose(PilotStep.REMOVE, pair("patched").take(1)))
        assertEquals(PilotChoice.STOP, PilotGuide.choose(PilotStep.AP_REMOVED, pair().map { it.copy(fields=it.fields+("wbi_backup" to "present")) }))
        for (field in listOf("occupied" to "file", "legacy_dso" to "legacy", "usr_mount" to "rw", "previous_ap" to "do_not_reboot")) {
            assertEquals(PilotChoice.STOP,PilotGuide.choose(PilotStep.REMOVE,pair("patched").map { it.copy(fields=it.fields+field) }))
        }
    }
    @Test fun startsAtFirstMissingComponent() {
        assertEquals(PilotChoice.AP, PilotGuide.choose(PilotStep.START,pair()))
        assertEquals(PilotChoice.OPTIONAL_CP, PilotGuide.choose(PilotStep.AFTER_AP,pair("patched")))
        assertEquals(PilotChoice.CARD, PilotGuide.choose(PilotStep.AFTER_CP,pair("patched","patched")))
    }
    @Test fun recheckNeverOffersRepeatWrite() {
        assertEquals(PilotChoice.STOP, PilotGuide.choose(PilotStep.AFTER_AP,pair()))
        assertEquals(PilotChoice.STOP, PilotGuide.choose(PilotStep.AFTER_CP,pair("patched")))
        assertEquals(PilotChoice.STOP, PilotGuide.choose(PilotStep.START,pair(cp="patched")))
    }
    @Test fun incompleteOrUnsafeEvidenceStops() {
        assertEquals(PilotChoice.STOP, PilotGuide.choose(PilotStep.START,pair().take(1)))
        for ((key,value) in mapOf("usr_mount" to "unknown", "previous_ap" to "do_not_reboot", "legacy_dso" to "other", "occupied" to "staged", "wbi_backup" to "invalid")) {
            val reports = pair().map { it.copy(fields=it.fields+(key to value)) }
            assertEquals(PilotChoice.STOP, PilotGuide.choose(PilotStep.START,reports))
        }
        assertEquals(PilotChoice.STOP, PilotGuide.choose(PilotStep.AFTER_AP,pair("patched").map { it.copy(wbi="wbi2") }))
    }
    @Test fun missingOrWrongWindowStopsEitherInstall() {
        for (index in 0..1) for (base in listOf(pair(),pair("patched"))) {
            for (key in listOf("mode","RESULT","window_mask")) {
                val bad=base.toMutableList()
                bad[index]=bad[index].copy(fields=bad[index].fields-key)
                assertEquals(PilotChoice.STOP,PilotGuide.choose(PilotStep.START,bad))
            }
            val wrong=base.toMutableList()
            wrong[index]=wrong[index].copy(fields=wrong[index].fields+("window_mask" to "0x1"))
            assertEquals(PilotChoice.STOP,PilotGuide.choose(PilotStep.START,wrong))
        }
    }
    @Test fun actionColorsSeparateDestructiveOperations() {
        assertEquals(5,listOf("all-check","ap-install","ap-restore","ap-full-uninstall","ap-purge").mapNotNull(ActionTone::forAction).distinct().size)
        assertEquals(ActionTone.DELETE,ActionTone.forAction("clean"))
        assertEquals(ActionTone.UNINSTALL,ActionTone.forAction("restore"))
    }
    @Test fun ramfxRequiresFinalResultAndResidency() {
        val trigger = "install TRIGGER_OK\n== done\n"
        val module = "install INCOMPLETE\ninstall PUBLISHED\npin self-reference+nodelete\npuremem 0\n== done\n"
        assertTrue(RamfxResult.verified(trigger,module))
        assertFalse(RamfxResult.verified("",module))
        for (bad in listOf(module.dropLast(3),module.replace("PUBLISHED","FAIL"),module.replace("puremem 0","puremem -1"),module.replace("self-reference+nodelete","none")))
            assertFalse(RamfxResult.verified(trigger,bad))
    }
    @Test fun purgeRequiresFreshRestoredPair() {
        val restored = pair().map { it.copy(dso="current") }
        assertEquals(PilotChoice.PURGE, PilotGuide.choose(PilotStep.AP_RESTORED, restored))
        for (step in PilotStep.values().filterNot { it == PilotStep.AP_RESTORED })
            assertEquals(PilotChoice.STOP, PilotGuide.choose(step, restored))
        for (field in listOf("occupied" to "files", "usr_mount" to "unknown", "previous_ap" to "purge_remount_ro", "legacy_dso" to "legacy", "state" to "patched")) {
            val bad = restored.map { it.copy(fields=it.fields+field) }
            assertEquals(PilotChoice.STOP, PilotGuide.choose(PilotStep.AP_RESTORED, bad))
        }
        assertEquals(PilotChoice.STOP, PilotGuide.choose(PilotStep.AP_RESTORED, pair()))
        assertEquals(PilotChoice.STOP, PilotGuide.choose(PilotStep.AP_RESTORED, restored.map { it.copy(wbi="wbi2") }))
    }
    @Test fun failedPurgeIsNotStockOrPermissionToClean() {
        val failed = pair().map { it.copy(fields=it.fields+mapOf("previous_ap" to "purge_remount_ro", "usr_mount" to "unknown", "occupied" to "files")) }
        for (step in PilotStep.values()) assertEquals(PilotChoice.STOP, PilotGuide.choose(step, failed))
        assertFalse(PilotChecks.coldBootRecovery(failed))
        val recoverable = failed.map { it.copy(dso="absent", fields=it.fields+mapOf("local_purge_receipt" to "true", "wbi_backup" to "absent", "legacy_dso" to "absent")) }
        assertTrue(PilotChecks.coldBootRecovery(recoverable))
        assertTrue(PilotChecks.issue(recoverable[0])!!.contains("冷启动") || PilotChecks.issue(recoverable[0])!!.contains("cold boot"))
        for (field in listOf("local_purge_receipt" to "false", "wbi_backup" to "present", "legacy_dso" to "legacy", "usr_mount" to "ro"))
            assertFalse(PilotChecks.coldBootRecovery(recoverable.map { it.copy(fields=it.fields+field) }))
        for (mount in listOf("unknown", "rw")) assertTrue(runCatching { PilotDiagnostics.requireRecoveryEvidence(true,mount) }.isFailure)
        assertTrue(runCatching { PilotDiagnostics.requireRecoveryEvidence(false,"ro") }.isFailure)
        PilotDiagnostics.requireRecoveryEvidence(true,"ro")
    }
    @Test fun mountDiagnosticDistinguishesMissingEmptyAndPartial() {
        assertEquals("unavailable", PilotDiagnostics.mountDiagnostic(null))
        assertEquals("empty", PilotDiagnostics.mountDiagnostic(byteArrayOf()))
        assertEquals("incomplete", PilotDiagnostics.mountDiagnostic("123".toByteArray()))
    }

    @Test fun apUninstallNeverPurgesInTheSameBootSession() {
        val source = java.io.File("src/main/java/com/fx30/ramfx/PilotRun.kt").readText()
        assertFalse(source.contains("if (action == \"ap-full-uninstall\") writer(\"purge\")"))
        assertTrue(source.contains("AP restored and verified. DSO and camera backup not purged."))
    }

    @Test fun pilotWriterDisarmsServiceTriggerBeforeResultValidation() {
        val source = java.io.File("src/main/java/com/fx30/ramfx/SonyUsbProtocol.kt").readText()
        val disarm = source.indexOf("val executionFiles = linkedMapOf(TRIGGER_PATH to writer) + inputs")
        val validate = source.indexOf("val fields = PilotGuard.result(raw, cp, mode)")
        assertTrue(disarm >= 0 && validate > disarm)
        assertTrue(source.contains("disarmError?.let { throw it }"))
    }

    @Test fun purgeScratchDisarmsBeforeReadOnlyMountVerification() {
        val source = java.io.File("src/main/java/com/fx30/ramfx/PilotRun.kt").readText()
        val remove = source.indexOf("usb.removeVerifiedApScratch(files)")
        val verify = source.indexOf("usb.pilotWriter(assets, false, \"check\")", remove)
        assertTrue(remove >= 0 && verify > remove)
    }
}
