package com.fx30.ramfx

import java.io.File
import org.junit.Assert.*
import org.junit.Test

class ModulePackTest {
    private val bytes = File("build/generated/formalAssets/modules/fx30-modules.zip").readBytes()
    private val pack = ModulePack.unpack(bytes)
    @Test fun exportedCardArchiveHasOnePilotRoot() {
        val pending = pack.toMutableMap()
        java.util.zip.ZipInputStream(ModulePack.cardArchive(bytes).inputStream()).use { input ->
            while (true) {
                val name = input.nextEntry?.name ?: break
                assertTrue(name.startsWith("pilot/"))
                assertArrayEquals(requireNotNull(pending.remove(name.removePrefix("pilot/"))), input.readBytes())
            }
        }
        assertTrue(pending.isEmpty())
        assertThrows(IllegalArgumentException::class.java) { ModulePack.cardArchive(byteArrayOf(1)) }
    }
    @Test fun newCard() {
        assertEquals(14, ModulePack.names(pack.getValue("modules.json")).size)
        assertEquals(30, pack.size)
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
    @Test fun rejectCorruption() {
        bytes[7] = (bytes[7].toInt() xor 1).toByte()
        assertThrows(IllegalArgumentException::class.java) { ModulePack.unpack(bytes) }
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
