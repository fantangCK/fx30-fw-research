package com.fx30.ramfx

import java.io.File
import org.junit.Assert.*
import org.junit.Test

class ModulePackTest {
    companion object {
        private val fixture = File("../module-assets/fx30-modules.zip")
        @JvmStatic @org.junit.BeforeClass fun requirePrivateFixture() {
            org.junit.Assume.assumeTrue("Private module fixture not supplied", fixture.isFile)
        }
    }
    private val bytes = fixture.readBytes()
    private val pack = ModulePack.read(bytes.inputStream()).files
    private fun archive(data: Map<String,ByteArray>): ByteArray {
        val out = java.io.ByteArrayOutputStream()
        java.util.zip.ZipOutputStream(out).use { zip ->
            for ((path, content) in data) {
                zip.putNextEntry(java.util.zip.ZipEntry("pilot/$path"))
                zip.write(content)
                zip.closeEntry()
            }
        }
        return out.toByteArray()
    }
    @Test fun previewAndCustomSettings() {
        assertTrue(ModulePack.plan(pack, pack).changes.isEmpty())
        val path = "modules/pilot_grid/config.json"
        val old = (pack - "pilot_grid.so") + (path to "custom".toByteArray())
        val plan = ModulePack.plan(pack, old)
        assertEquals(listOf(path), plan.preserved)
        assertTrue("pilot_grid.so" in plan.changes)
        assertFalse(path in plan.changes)
        assertTrue(ModulePack.plan(pack, plan.target).changes.isEmpty())
    }
    @Test fun updateKnownDefaultAndKeepPersonalChanges() {
        val path = "modules/pilot_menu_layout/layout.json"
        val changed = pack + (path to "{}".toByteArray())
        assertTrue(path in ModulePack.plan(changed,pack).changes)
        assertTrue(path in ModulePack.plan(changed,pack + (path to "custom".toByteArray())).preserved)
    }
    @Test fun rejectInvalidPathsAndMismatchedHashes() {
        for (path in listOf("../outside", "pilot/abc", "modules/../../x", "pilot_grid.so")) {
            assertThrows(RuntimeException::class.java) { ModulePack.unpack(archive(pack + (path to byteArrayOf(1)))) }
        }
        assertThrows(RuntimeException::class.java) { ModulePack.unpack(archive(pack - "pilot_checks.so")) }
        assertThrows(RuntimeException::class.java) { ModulePack.unpack(archive(mapOf("README.txt" to ByteArray(131073)))) }
    }
    @Test fun publishedUpgradeFixtures() {
        // Distribution archives are optional on a clean checkout.
        val root = File("../../../dist/fx30-installer-2.0.0")
        for (dir in listOf(root, File(root, "build_21"))) {
            val zip = File(dir, "FX30-Pilot-Modules-6.01-v2.0.0.zip")
            if (!zip.exists()) continue
            val old = java.util.zip.ZipFile(zip).use { z ->
                z.entries().asSequence().associate { it.name.removePrefix("pilot/") to z.getInputStream(it).readBytes() }
            }
            val plan = ModulePack.plan(pack, old)
            assertFalse(plan.blocked)
            assertEquals(if (dir == root) 8 else 1, plan.rows.count { it.binary == ModuleUpdates.State.UPDATE })
            assertTrue(plan.preserved.isEmpty())
            assertTrue("modules/pilot_menu_layout/layout.json" in plan.changes)
            if (dir == root) {
                assertTrue("modules/pilot_fan/config.json" in plan.changes)
                assertTrue("pilot_lcdcal.so" in plan.changes)
            } else {
                assertEquals(listOf("pilot_checks.so"),plan.changes.filter { it.endsWith(".so") })
                val layout = plan.rows.single { it.path == "pilot_menu_layout.so" }
                assertEquals(ModuleUpdates.State.SAME, layout.binary)
                assertEquals(ModuleUpdates.State.UPDATE,layout.configs["modules/pilot_menu_layout/layout.json"])
                assertTrue(ModulePack.plan(old,pack).blocked)
                assertThrows(IllegalArgumentException::class.java) { ModulePack.unpack(zip.readBytes()) }
            }
            assertTrue(ModulePack.plan(pack,plan.target).changes.isEmpty())
            println("${dir.name}: ${plan.changes}")
        }
    }
    @Test fun unknownBinaryBlocksAndPersonalConfigIsSeparate() {
        val path = "modules/pilot_grid/config.json"
        val old = pack + ("pilot_grid.so" to byteArrayOf(1)) + (path to "custom".toByteArray())
        val plan = ModulePack.plan(pack, old)
        assertTrue(plan.blocked)
        val row = plan.rows.first()
        assertEquals(ModuleUpdates.State.UNKNOWN, row.binary)
        assertEquals(ModuleUpdates.State.CUSTOM,row.configs[path])
        assertEquals(16,plan.rows.size)
        assertFalse(ModulePack.plan(pack, pack).rows.any { it.changed })
    }
    @Test fun futureLineageIsPerModuleAndRequiresBothHashes() {
        val path = "pilot_grid.so"
        val next = pack.getValue(path) + byteArrayOf(1)
        val history = org.json.JSONArray(listOf(ElfVerifier.sha256Hex(pack.getValue(path)), ElfVerifier.sha256Hex(next)))
        val meta = org.json.JSONObject(pack.getValue("modules.meta.json").decodeToString())
            .put("history",org.json.JSONObject().put(path, history))
        val future = pack + (path to next) + ("modules.meta.json" to meta.toString().toByteArray())
        assertFalse(ModulePack.plan(future,pack).blocked)
        assertEquals(ModuleUpdates.State.UPDATE,ModulePack.plan(future,pack).rows.first().binary)
        assertEquals(ModuleUpdates.State.NEWER,ModulePack.plan(pack,future).rows.first().binary)
        assertTrue(ModulePack.plan(future + (path to byteArrayOf(2)),pack).blocked)
    }
    @Test fun newCard() {
        assertEquals(15, ModulePack.names(pack.getValue("modules.json")).size)
        assertEquals(32, pack.size)
        assertFalse(pack.keys.any { "precapture" in it })
        for ((name, data) in pack) if (!name.endsWith(".so")) {
            assertFalse(name, data.decodeToString().contains("precapture", ignoreCase = true))
        }
        assertTrue(pack.containsKey("pilot_sdb.so"))
        assertFalse("pilot_sdb.so" in ModulePack.names(pack.getValue("modules.json")))
        val expected = ModulePack.names(pack.getValue("modules.json")).toSet() + "pilot_sdb.so"
        assertEquals(expected, pack.keys.filter { it.endsWith(".so") }.toSet())
        assertSame(pack,ModulePack.merge(pack, emptyMap()))
    }
    @Test fun existingCardGetsOptionalSdbWithoutChangingLoadOrder() {
        val old = pack - "pilot_sdb.so"
        val updated = ModulePack.merge(pack, old)
        assertArrayEquals(pack["pilot_sdb.so"], updated["pilot_sdb.so"])
        assertArrayEquals(old["modules.json"], updated["modules.json"])
        assertThrows(IllegalArgumentException::class.java) {
            ModulePack.merge(pack, old + ("pilot_sdb.so" to byteArrayOf(1)))
        }
    }
    @Test fun upgradePreviousProfileAndRejectCustomOrder() {
        val prev = ModulePack.names(pack.getValue("modules.json")) - "pilot_lcdcal.so"
        fun manifest(names: List<String>) = org.json.JSONObject().put("modules",org.json.JSONArray(names)).toString().toByteArray()
        val old = (pack - "pilot_lcdcal.so") + ("modules.json" to manifest(prev))
        val next = ModulePack.merge(pack, old)
        assertArrayEquals(pack["modules.json"], next["modules.json"])
        assertArrayEquals(pack["pilot_lcdcal.so"], next["pilot_lcdcal.so"])
        assertThrows(IllegalArgumentException::class.java) { ModulePack.merge(pack, old + ("modules.json" to manifest(prev.reversed()))) }
        assertFalse(pack.getValue("pilot_menu_ui.so").decodeToString().contains("PILOT_FN_FX"))
        assertEquals("5abaeb8a4d7ed7d25f780ad919b2c297299754e1c3fe17f26a41ed21167e514d", ElfVerifier.sha256Hex(pack.getValue("pilot_usbssd.so")))
    }
    @Test fun rejectCorruption() {
        bytes[0] = 0
        assertThrows(RuntimeException::class.java) { ModulePack.unpack(bytes) }
    }
    @Test fun preservePersonalSettings() {
        val path = "modules/pilot_grid/config.json"
        val old = pack + (path to "custom".toByteArray()) + ("pilot.conf" to "keep".toByteArray()) + ("pilot_grid.so" to byteArrayOf(0))
        val update = ModulePack.merge(pack,old)
        assertArrayEquals(pack["pilot_grid.so"],update["pilot_grid.so"])
        assertArrayEquals(old[path],update[path])
        assertArrayEquals(old["pilot.conf"],update["pilot.conf"])
        assertTrue(update.getValue("SHA256SUMS").decodeToString().contains(ElfVerifier.sha256Hex(old.getValue(path))))
    }
    @Test fun refuseForeignProfiles() {
        for (old in listOf(pack + ("foreign.so" to byteArrayOf()),pack - "modules.meta.json",pack + ("modules.json" to "{\"modules\":[]}".toByteArray()))) {
            assertThrows(RuntimeException::class.java) { ModulePack.merge(pack, old) }
        }
    }
}
