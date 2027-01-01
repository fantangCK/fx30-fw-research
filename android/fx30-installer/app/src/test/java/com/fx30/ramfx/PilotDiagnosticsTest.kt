package com.fx30.ramfx

import org.junit.Assert.*
import org.junit.Test
import org.junit.Rule
import org.junit.rules.TemporaryFolder

class PilotDiagnosticsTest {
    @get:Rule val temp = TemporaryFolder()
    private val failed = "FX30PILOTFLASH\nRESULT=FAIL\nreason=remount_ro\nmode=purge\nrecovery=do_not_reboot\n".toByteArray()
    private val mount = "24 11 8:1 / /usr ro,noatime - ext4 /dev/test ro,data=ordered\n"
    @Test fun desktopUpdateIsExactAndBoundToInstalledCore() {
        val receipt = "A6700PILOTFLASH\nRESULT=OK\nmode=pilot\natomic=1\nfsync=1\nreadback=OK\nremount_ro=ebusy_in_use\n"
        fun allow(s:String=receipt, ap:String="patched", cp:String="baseline", current:Boolean=true, legacy:Boolean=false, mount:String="ro") =
            ApScratch.canClearUpdate(s.toByteArray(), ap, cp, current, legacy, mount)
        assertTrue(allow()); assertTrue(allow(cp="patched"))
        assertTrue(allow(receipt.replace("fsync=1", "fsync=0").replace("ebusy_in_use", "0")))
        for (bad in listOf(receipt.dropLast(1), receipt+"reason=error\n",receipt.replace("fsync=1","fsync=0"),receipt.replace("OK","FAIL"),receipt.replace("A6700","FX30"))) assertFalse(allow(bad))
        assertFalse(allow(ap="baseline")); assertFalse(allow(cp="foreign")); assertFalse(allow(current=false)); assertFalse(allow(legacy=true))
        assertFalse(allow(mount="unknown")); assertFalse(allow(mount="rw"))
        assertTrue(PilotGuard.priorDso("9319cfd889c10ceb5b00b26af54ea60ef2c9dbbcfce898f7231f39625ec3e0de")); assertTrue(PilotGuard.priorDso("ca5e38bc1a68a6e74a14306fe493e240305865b42956eb6639d5e4202281f131"))
        assertFalse(PilotGuard.priorDso("ff5a57f517c053a8949ca0fb273cf76caa9d5d8f48cbaaf574cc9fb845716a35"))
        assertFalse(PilotGuard.priorDso("unknown"))
    }
    @Test fun previousIsNotLive() {
        assertEquals("purge_remount_ro", PilotDiagnostics.previous(failed))
        assertEquals("do_not_reboot", PilotDiagnostics.previous(failed + byteArrayOf(10)))
        assertTrue(PilotDiagnostics.isPurgeRemountFailure(failed))
        assertFalse(PilotDiagnostics.isPurgeRemountFailure(failed + byteArrayOf(10)))
        assertFalse(PilotDiagnostics.isPurgeRemountFailure(null))
        assertFalse(PilotDiagnostics.isPurgeRemountFailure("FX30PILOTFLASH\nRESULT=FAIL\nreason=remount_ro\nstate=patched\nrecovery=do_not_reboot\n".toByteArray()))
        assertEquals("unknown", PilotDiagnostics.mountInfo(null))
        assertEquals("absent", PilotDiagnostics.backup(null))
        assertEquals("invalid", PilotDiagnostics.backup(ByteArray(512)))
        assertEquals("present", PilotDiagnostics.backup("WBI2".toByteArray()+ByteArray(508)))
    }
    @Test fun mountEvidence() {
        assertEquals("ro", PilotDiagnostics.mountInfo(mount.toByteArray()))
        assertEquals("rw", PilotDiagnostics.mountInfo(mount.replace(" ro,"," rw,").toByteArray()))
        for (bad in listOf("", mount.dropLast(1), mount+mount, mount.replace("/usr ","/usr2 "), mount.replace("ro,data","rw,data"),mount.replace("ext4","overlay")))
            assertEquals("unknown", PilotDiagnostics.mountInfo(bad.toByteArray()))
    }
    @Test fun malformedMountIdentifiersAreNotReadOnlyEvidence() {
        for (bad in listOf("x 11 8:1", "24 -1 8:1", "24 11 invalid", "24 11 8:")) {
            assertEquals("unknown", PilotDiagnostics.mountInfo(mount.replace("24 11 8:1",bad).toByteArray()))
        }
    }
    @Test fun receiptNeedsOriginalActionAndDigest() {
        val run = temp.newFolder("12345")
        run.resolve("previous.result").writeBytes(failed)
        run.resolve("action.txt").writeText("all-check")
        assertFalse(PilotDiagnostics.matchingReceipt(temp.root))
        run.resolve("purge.result").writeBytes(failed)
        run.resolve("sha256.txt").writeText("${ElfVerifier.sha256Hex(failed)}  purge.result\n")
        assertFalse(PilotDiagnostics.matchingReceipt(temp.root))
        run.resolve("action.txt").writeText("ap-full-uninstall")
        assertTrue(PilotDiagnostics.matchingReceipt(temp.root))
        run.resolve("action.txt").writeText("ap-legacy-purge")
        assertTrue(PilotDiagnostics.matchingReceipt(temp.root))
        run.resolve("sha256.txt").writeText("bad  purge.result\n")
        assertFalse(PilotDiagnostics.matchingReceipt(temp.root))
    }
    private fun purgeRun(name: String, result: ByteArray?, action: String = "ap-purge"): java.io.File {
        val run = temp.newFolder(name)
        run.resolve("action.txt").writeText(action)
        if (result != null) {
            run.resolve("purge.result").writeBytes(result)
            run.resolve("sha256.txt").writeText("${ElfVerifier.sha256Hex(result)}  purge.result\n")
        }
        return run
    }
    @Test fun onlyLatestPurgeEvidenceTestifies() {
        // An older valid receipt must not outlive newer purge evidence:
        // it may describe another camera or an already-resolved failure.
        purgeRun("1000", failed)
        assertTrue(PilotDiagnostics.matchingReceipt(temp.root))
        // A newer successful purge invalidates the older failure receipt.
        purgeRun("2000", "FX30PILOTFLASH\nRESULT=OK\nmode=purge\nstate=baseline\n".toByteArray())
        assertFalse(PilotDiagnostics.matchingReceipt(temp.root))
    }
    @Test fun preflightBlockedRunKeepsReceipt() {
        // A run that never reached the writer (no purge.result) carries no evidence
        // and must not invalidate the genuine receipt.
        purgeRun("1000", failed)
        purgeRun("2000", null)
        assertTrue(PilotDiagnostics.matchingReceipt(temp.root))
        // Same for unrelated later checks.
        purgeRun("3000", null, "all-check")
        assertTrue(PilotDiagnostics.matchingReceipt(temp.root))
    }
    @Test fun desktopInstallGuards() {
        val base = mapOf("mode" to "check", "RESULT" to "OK", "state" to "baseline", "window_mask" to "0x0")
        val ap = base + mapOf("usr_statfs_stage" to "0", "usr_magic" to "0xef53", "usr_flags" to "0x401")
        val cp = base + mapOf("cp_size" to "17220776", "cp_statfs_rc" to "0", "cp_magic" to "0x4d44", "cp_ro" to "0", "wbi_status" to "clear")
        for ((isCp,fields) in listOf(false to ap,true to cp)) {
            PilotDiagnostics.requireInstallProbe(fields,isCp,17220776)
            for(key in fields.keys) assertThrows(IllegalStateException::class.java) { PilotDiagnostics.requireInstallProbe(fields-key,isCp,17220776) }
        }
        assertEquals("rw",PilotDiagnostics.writerMount(ap + ("usr_flags" to "0x400")))
    }
}
