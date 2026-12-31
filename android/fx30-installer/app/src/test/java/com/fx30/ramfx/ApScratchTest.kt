package com.fx30.ramfx

import java.io.File
import org.junit.Test
import org.junit.Assert.assertThrows

class ApScratchTest {
    private val assets = PilotAssets { File("build/generated/formalAssets/pilot", it).readBytes() }
    private val receipt = "FX30PILOTFLASH\nRESULT=OK\nmode=restore\nstate=baseline\nalready=1\nwbi=already_clear\nremount_ro=0\n"
    private val files = ApScratch.paths.zip(listOf(assets.apWriter,assets.apWriter,"restore\n".toByteArray(),assets.apPlan,receipt.toByteArray())).toMap()
    private fun verify(data: Map<String,ByteArray>) = ApScratch.validate(data,assets,"baseline","baseline",false)
    @Test fun verifiedStockRestore() {
        verify(files)
        verify(files + (SonyUsbSession.PILOT_AP_RESULT to receipt.replace("already=1","windows=4\nbarrier=2stage\nfsync=0\nreadback=OK").toByteArray()))
    }
    @Test fun failedOrIncompleteReceipt() {
        for (text in listOf(receipt.replace("OK","FAIL"),receipt+"recovery=do_not_reboot\n",receipt.dropLast(1),receipt.replace("restore","purge"),receipt.replace("already=1","already=0"))) {
            assertThrows(RuntimeException::class.java) { verify(files + (SonyUsbSession.PILOT_AP_RESULT to text.toByteArray())) }
        }
    }
    @Test fun unknownOrMissingFiles() {
        for (path in files.keys) {
            assertThrows(RuntimeException::class.java) { verify(files - path) }
            assertThrows(RuntimeException::class.java) { verify(files + (path to byteArrayOf(0))) }
        }
        assertThrows(RuntimeException::class.java) { verify(files + (SonyUsbSession.WBI_TEMP to ByteArray(512))) }
    }
    @Test fun onlyStockAndNoDso() {
        assertThrows(RuntimeException::class.java) { ApScratch.validate(files,assets,"baseline","patched",false) }
        assertThrows(RuntimeException::class.java) { ApScratch.validate(files,assets,"foreign","baseline",false) }
        assertThrows(RuntimeException::class.java) { ApScratch.validate(files,assets,"baseline","baseline",true) }
    }
    private val purgeFailure = "FX30PILOTFLASH\nRESULT=FAIL\nreason=remount_ro\nmode=purge\nrecovery=do_not_reboot\n"
    private val purgeFiles = ApScratch.paths.zip(listOf(assets.apWriter,assets.apWriter,"purge\n".toByteArray(),assets.apPlan,purgeFailure.toByteArray())).toMap()
    private fun verifyPurge(data: Map<String,ByteArray>, ap: String = "baseline", cp: String = "baseline", dso: Boolean = false, wbi: Boolean = false) =
        ApScratch.validatePurgeFailure(data,assets,ap,cp,dso,wbi,true)
    @Test fun purgeNeedsLocalReceiptButNotPrecleanMountProof() {
        ApScratch.validatePurgeFailure(purgeFiles,assets,"baseline","baseline",false,false,true)
        assertThrows(IllegalStateException::class.java) {
            ApScratch.validatePurgeFailure(purgeFiles,assets,"baseline","baseline",false,false,false)
        }
    }
    @Test fun purgeRemountFailureCleanup() {
        verifyPurge(purgeFiles)
    }
    @Test fun legacyWriterSceneRecognized() {
        // An interrupted ap-legacy-purge leaves the upstream-default writer in staging;
        // the recovery path must recognize it exactly like the FX30 writer.
        val legacyFiles = ApScratch.paths.zip(listOf(assets.legacyWriter,assets.legacyWriter,"purge\n".toByteArray(),assets.apPlan,purgeFailure.toByteArray())).toMap()
        verifyPurge(legacyFiles)
        val legacyRestore = ApScratch.paths.zip(listOf(assets.legacyWriter,assets.legacyWriter,"restore\n".toByteArray(),assets.apPlan,receipt.toByteArray())).toMap()
        verify(legacyRestore)
    }
    @Test fun mixedWritersRejected() {
        // Trigger and staged writer must be the same build; a mixed scene is foreign.
        assertThrows(RuntimeException::class.java) {
            verifyPurge(purgeFiles + (SonyUsbSession.PILOT_AP_STAGED to assets.legacyWriter))
        }
        assertThrows(RuntimeException::class.java) {
            verifyPurge(purgeFiles + (SonyUsbSession.TRIGGER_PATH to assets.legacyWriter))
        }
    }
    @Test fun purgeFailureRejectsForeignScene() {
        for (path in purgeFiles.keys) {
            assertThrows(RuntimeException::class.java) { verifyPurge(purgeFiles - path) }
            assertThrows(RuntimeException::class.java) { verifyPurge(purgeFiles + (path to byteArrayOf(0))) }
        }
        assertThrows(RuntimeException::class.java) { verifyPurge(purgeFiles + (SonyUsbSession.PILOT_AP_MODE to "restore\n".toByteArray())) }
        assertThrows(RuntimeException::class.java) { verifyPurge(purgeFiles + (SonyUsbSession.PILOT_AP_RESULT to purgeFailure.replace("FAIL","OK").toByteArray())) }
        assertThrows(RuntimeException::class.java) { verifyPurge(purgeFiles + (SonyUsbSession.PILOT_AP_RESULT to (purgeFailure + "x\n").toByteArray())) }
        assertThrows(RuntimeException::class.java) { verifyPurge(purgeFiles, ap = "patched") }
        assertThrows(RuntimeException::class.java) { verifyPurge(purgeFiles, cp = "patched") }
        assertThrows(RuntimeException::class.java) { verifyPurge(purgeFiles, dso = true) }
        assertThrows(RuntimeException::class.java) { verifyPurge(purgeFiles, wbi = true) }
    }
}
