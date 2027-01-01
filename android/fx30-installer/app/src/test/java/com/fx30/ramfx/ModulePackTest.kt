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
        assertTrue(ModulePack.plan(pack,ModulePack.merge(pack, emptyMap())).changes.isEmpty())
    }
    @Test fun existingCardGetsOptionalSdbWithoutChangingLoadOrder() {
        val old = pack - "pilot_sdb.so"
        val updated = ModulePack.merge(pack, old)
        assertArrayEquals(pack["pilot_sdb.so"], updated["pilot_sdb.so"])
        assertArrayEquals(old["modules.json"], updated["modules.json"])
        assertTrue(ModulePack.plan(pack, old + ("pilot_sdb.so" to byteArrayOf(1))).blocked)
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

    private fun manifest(items: List<String>) = org.json.JSONObject().put("modules",org.json.JSONArray(items)).toString().toByteArray()
    private fun withHashes(data: Map<String,ByteArray>): Map<String,ByteArray> {
        val hashes = (data - "SHA256SUMS").map { (k,v) -> "${ElfVerifier.sha256Hex(v)}  $k\n" }.joinToString("")
        return data + ("SHA256SUMS" to hashes.toByteArray())
    }
    @Test fun manageWithoutZipAndRestoreOrder() {
        val previous = ModulePack.names(pack.getValue("modules.json"))
        val active = previous - "pilot_raw.so"
        val only = pack.filterKeys { it in setOf("modules.json","modules.meta.json") }
        val off = ModulePack.plan(only,pack,emptySet(),active.toSet())
        assertTrue(off.changes.all { it in setOf("modules.json","modules.meta.json","SHA256SUMS") })
        assertEquals(active,off.active)
        assertTrue(ModulePack.plan(pack,off.target).active == active)
        val on = ModulePack.plan(off.target.filterKeys { it in only },off.target,emptySet(),previous.toSet())
        assertEquals(previous,on.active)
        assertThrows(IllegalArgumentException::class.java) { ModulePack.plan(only,pack,emptySet(),active.drop(1).toSet()) }
    }
    @Test fun arbitraryPartialPackAndUnknownOptIn() {
        val ids = listOf("fn","precapture","flash","pplut_still","sdb","fx30","third_party").map { "pilot_$it.so" }
        val partial = ids.associateWith { pack.getValue("pilot_raw.so") } + mapOf("modules.json" to manifest(ids),
            "modules.meta.json" to """{"format":2,"device":"FX30-6.01"}""".toByteArray())
        val imported = ModulePack.unpack(archive(withHashes(partial)))
        val choices = ModuleChoices(imported,pack)
        assertFalse("pilot_sdb.so" in choices.selected)
        val plan = ModulePack.plan(imported,pack,choices.selected,choices.enabled)
        assertFalse(plan.blocked)
        assertArrayEquals(pack["pilot_sdb.so"],plan.target["pilot_sdb.so"])
        assertTrue("pilot_pplut_still.so" in plan.active)
        choices.select("pilot_sdb.so",true)
        val next = ModulePack.plan(imported,pack,choices.selected,choices.enabled)
        assertFalse(next.blocked)
        assertArrayEquals(imported["pilot_sdb.so"],next.target["pilot_sdb.so"])
        assertFalse("pilot_sdb.so" in next.active)
        assertThrows(IllegalArgumentException::class.java) { ModulePack.plan(imported,emptyMap()) }
    }
    @Test fun mergeNestedDefaultsAndLayoutOrKeepAndReset() {
        val path = "modules/pilot_menu_layout/layout.json"
        val orig = """{"settings":{"x":1,"y":2},"photo_items":["raw","burst"]}""".toByteArray()
        val personal = """{"settings":{"x":7,"y":2},"photo_items":["burst","raw"]}""".toByteArray()
        val update = """{"settings":{"x":3,"y":5,"z":9},"photo_items":["raw","burst","flash"]}""".toByteArray()
        val old = ModulePack.merge(pack + (path to orig),emptyMap()) + (path to personal)
        val incoming = pack + (path to update)
        val merged = ModulePack.plan(incoming,old)
        val x = org.json.JSONObject(merged.target.getValue(path).decodeToString())
        assertEquals(7,x.getJSONObject("settings").getInt("x"))
        assertEquals(5,x.getJSONObject("settings").getInt("y"))
        assertEquals(9,x.getJSONObject("settings").getInt("z"))
        assertEquals("""["burst","raw","flash"]""",x.getJSONArray("photo_items").toString())
        assertTrue(ModulePack.plan(incoming,merged.target).changes.isEmpty())
        fun choose(policy: ModulePack.Policy) = ModulePack.plan(incoming,old,policies=mapOf("pilot_menu_layout.so" to policy)).target[path]
        assertArrayEquals(personal,choose(ModulePack.Policy.KEEP))
        assertArrayEquals(update,choose(ModulePack.Policy.RESET))
    }
    @Test fun capacityAndOptionalReadOnlyCardFixture() {
        val names = (1..32).map { "pilot_extra$it.so" }
        val extra = names.associateWith { pack.getValue("pilot_raw.so") }
        assertThrows(IllegalArgumentException::class.java) { ModulePack.plan(pack + extra,pack,enabled=(names + "pilot_menu_ui.so").toSet()) }
        val root = System.getenv("FX30_READ_ONLY_CARD_FIXTURE")?.let(::File) ?: return
        val old = root.walkTopDown().filter { it.isFile }.associate { it.relativeTo(root).invariantSeparatorsPath to it.readBytes() }
        val only = old.filterKeys { it == "modules.json" || it == "modules.meta.json" }
        val draft = ModuleChoices(only,old)
        assertEquals(18,draft.enabled.size)
        assertEquals(19,draft.installed.size)
        assertTrue(ModulePack.plan(only,old,emptySet(),draft.enabled).changes.isEmpty())
        val off = ModulePack.plan(only,old,emptySet(),draft.enabled - "pilot_sdb.so")
        assertEquals(17,off.active.size)
        val on = ModulePack.plan(off.target.filterKeys { it in only },off.target,emptySet(),draft.enabled)
        assertEquals(ModulePack.names(old.getValue("modules.json")),on.active)
        assertTrue(on.changes.all { it in setOf("modules.json","modules.meta.json","SHA256SUMS") })
        val zip = ModuleChoices(pack,old)
        val preview = ModulePack.plan(pack,old,zip.selected,zip.enabled)
        assertEquals(on.active,preview.active)
        println("Read-only: ${draft.installed.size} binary files, ${draft.enabled.size} active, SDB off/on order restored")
    }

    @Test fun scanAndRepairWithoutZip() {
        val old = (pack - "pilot_raw.so" - "modules.meta.json" - "SHA256SUMS") +
            ("pilot_new.so" to pack.getValue("pilot_raw.so"))
        val local = ModulePack.cardCatalog(old)
        val draft = ModuleChoices(local,old)
        assertEquals(listOf("pilot_raw.so"),draft.missing)
        assertFalse("pilot_new.so" in draft.enabled)
        draft.enabled.add("pilot_new.so")
        val plan = ModulePack.plan(local,old,draft.selected,draft.enabled)
        assertEquals(ModulePack.names(old.getValue("modules.json")) - "pilot_raw.so" + "pilot_new.so",plan.active)
        assertEquals(setOf("modules.meta.json","modules.json","SHA256SUMS"),plan.changes.toSet())
        for ((key,value) in old) if (key != "modules.json") assertArrayEquals(value,plan.target[key])
        val again = ModulePack.cardCatalog(plan.target)
        assertTrue(ModulePack.plan(again,plan.target,emptySet(),draft.enabled).changes.isEmpty())
    }
    @Test fun looseFilesAndRebuildMissingList() {
        val ui = "pilot_menu_ui.so"; val layout = "pilot_menu_layout.so"
        val old = listOf(layout,ui).associateWith { pack.getValue(it) }
        val names = listOf("pilot_grid.so","pilot_raw.so")
        val loose = ModulePack.readLocal(names) { pack.getValue(names[it]).inputStream() }.files
        val draft = ModuleChoices(loose,old)
        assertEquals(setOf(ui,layout),draft.enabled)
        assertEquals(names.toSet(),draft.selected)
        draft.enabled.add(names.first())
        val result = ModulePack.plan(loose,old,draft.selected,draft.enabled)
        assertEquals(listOf(ui,layout,names.first()),result.active)
        assertTrue(names.all { it in result.target })
        assertThrows(IllegalArgumentException::class.java) { ModulePack.readLocal(listOf(ui,ui)) { error("duplicate") } }
        assertThrows(IllegalArgumentException::class.java) { ModulePack.readLocal(listOf("../pilot_raw.so")) { error("path") } }
        assertThrows(IllegalArgumentException::class.java) { ModulePack.readLocal(listOf(ui)) { pack.getValue(ui).take(64).toByteArray().inputStream() } }
        assertThrows(IllegalArgumentException::class.java) { ModulePack.plan(ModulePack.cardCatalog(pack),pack-layout,emptySet(),ModulePack.names(pack.getValue("modules.json")).toSet()-layout) }
    }
}
