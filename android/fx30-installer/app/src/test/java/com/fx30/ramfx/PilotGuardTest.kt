package com.fx30.ramfx

import java.io.File
import org.json.JSONObject
import org.junit.Assert.*
import org.junit.Test

class PilotGuardTest {
    private val dir = File("build/generated/formalAssets/pilot")
    @Test fun firstInstallRequiresBothDsoPathsAbsent() {
        val paths = mutableListOf<String>()
        PilotGuard.requireNoInstalledDso { path -> paths.add(path); null }
        assertEquals(listOf(SonyUsbSession.PILOT_DSO_PATH, SonyUsbSession.PILOT_DSO_LEGACY_PATH), paths)
        for (path in paths) {
            for (bytes in listOf(byteArrayOf(), byteArrayOf(1, 2, 3))) {
                assertThrows(IllegalStateException::class.java) {
                    PilotGuard.requireNoInstalledDso { if (it == path) bytes else null }
                }
            }
            assertThrows(java.io.IOException::class.java) {
                PilotGuard.requireNoInstalledDso { if (it == path) throw java.io.IOException("USB") else null }
            }
        }
        assertThrows(IllegalStateException::class.java) { PilotGuard.requireNoInstalledDso { byteArrayOf(1) } }
    }
    @Test fun firstInstallDoesNotCacheAnEarlierCleanCheck() {
        val files = mutableMapOf<String, ByteArray>()
        PilotGuard.requireNoInstalledDso(files::get)
        files[SonyUsbSession.PILOT_DSO_LEGACY_PATH] = byteArrayOf(1)
        assertThrows(IllegalStateException::class.java) { PilotGuard.requireNoInstalledDso(files::get) }
    }
    @Test fun bundledMapAndTargets() {
        val a = PilotAssets { File(dir, it).readBytes() }
        assertEquals(79032104, a.ap.size)
        assertEquals(17220776, a.cp.size)
        assertEquals("9171fdfede62979f8acaabefa3528e3466cb1d45b484d297ea6727db648ace83", a.cp.patched)
        assertEquals("/usr/lib/pilot_fx30.so", a.map.getJSONObject("runtime").getString("dso_path"))
        assertTrue(a.apPlan.toString(Charsets.ISO_8859_1).endsWith("FX30PILOTFLASH\n"))
    }
    @Test fun legacyWriterTargetsDefaultBootstrapPath() {
        // ap-legacy-purge relies on the upstream-default build whose compiled-in
        // bootstrap path is /usr/lib/pilot.so; pinning the FX30 writer here would
        // delete the wrong file or nothing at all.
        val a = PilotAssets { File(dir, it).readBytes() }
        assertEquals(24856, a.legacyWriter.size)
        val text = a.legacyWriter.toString(Charsets.ISO_8859_1)
        assertTrue(text.contains("/usr/lib/pilot.so"))
        assertFalse(text.contains("pilot_fx30.so"))
    }
    @Test fun corruptAssetsRejected() {
        for (name in dir.list()!!.filterNot { it == "NOTICE" }) {
            assertThrows(IllegalArgumentException::class.java) {
                // legacyWriter is lazy; touching it forces verification of every asset.
                PilotAssets { File(dir, it).readBytes().apply { if (it == name) this[0] = (this[0].toInt() xor 1).toByte() } }.legacyWriter
            }
        }
    }
    @Test fun classifyWithoutMutatingBackup() {
        val stock = byteArrayOf(1,2,3,4)
        val patched = byteArrayOf(1,5,6,4)
        val spec = ImageSpec(JSONObject("""{"target":{"size_bytes":4,"sha256":"${ElfVerifier.sha256Hex(stock)}","patched_sha256":"${ElfVerifier.sha256Hex(patched)}"},"patches":[{"offset":1,"before":"0203"}]}"""), true)
        assertEquals("baseline", spec.classify(stock))
        assertEquals("patched", spec.classify(patched))
        val mixed = byteArrayOf(1,5,3,4)
        assertEquals("windows-only", spec.classify(mixed))
        assertArrayEquals(byteArrayOf(1,5,3,4), mixed)
        assertEquals("foreign", spec.classify(byteArrayOf(9,5,3,4)))
        assertThrows(IllegalArgumentException::class.java) { spec.classify(ByteArray(3)) }
    }
    @Test fun wbiIdentityAndSize() {
        PilotGuard.wbi("WBI2".toByteArray() + ByteArray(508))
        for (bad in listOf(ByteArray(512), "WBI2".toByteArray())) assertThrows(IllegalArgumentException::class.java) { PilotGuard.wbi(bad) }
    }
    @Test fun rejectFalseSuccessAndStaleResults() {
        val good = "FX30PILOTFLASH\nRESULT=OK\nmode=check\nstate=baseline\n"
        assertEquals("baseline", PilotGuard.result(good.toByteArray(),false,"check")["state"])
        for (bad in listOf(good.dropLast(1),good+"RESULT=FAIL\n",good.replace("RESULT", "NOT_RESULT"),good.replace("check", "restore"),good.replace("FX30", "A6700"),good+"recovery=do_not_reboot\n")) {
            assertThrows(RuntimeException::class.java) { PilotGuard.result(bad.toByteArray(),false,"check") }
        }
    }
    @Test fun vacuousRemountSuccessRejected() {
        // /usr already rw before the writer ran: remount_ro=0 then proves nothing,
        // so a result carrying usr_was_rw is never a clean restore.
        val purge = "FX30PILOTFLASH\nRESULT=OK\nmode=purge\nstate=baseline\nbootstrap_removed=1\nwbi_bak_removed=1\nwbi=already_clear\nverify=enoent\nremount_ro=0\n"
        PilotGuard.result(purge.toByteArray(),false,"purge")
        assertThrows(RuntimeException::class.java) { PilotGuard.result((purge+"usr_was_rw=1\n").toByteArray(),false,"purge") }
    }
    @Test fun noPurgeAfterIncompleteRestore() {
        val raw = "FX30PILOTFLASH\nRESULT=OK\nmode=restore\nstate=baseline\n"
        assertThrows(IllegalStateException::class.java) { PilotGuard.result(raw.toByteArray(),false,"restore") }
        PilotGuard.result((raw+"barrier=2stage\nreadback=OK\nwbi=cleared\nremount_ro=0\n").toByteArray(),false,"restore")
    }
    @Test fun cpAndStandaloneWbiHeaders() {
        PilotGuard.result("A6700CPFLASH\nRESULT=OK\nmode=apply\nstate=patched\nbarrier=2stage\nreadback=OK\n".toByteArray(),true,"apply")
        PilotGuard.result("A6700PILOTFLASH\nRESULT=OK\nmode=clear-wbi\nwbi=already_clear\nremount_ro=0\n".toByteArray(),false,"clear-wbi")
    }
}
