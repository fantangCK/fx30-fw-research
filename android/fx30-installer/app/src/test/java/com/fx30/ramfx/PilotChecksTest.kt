package com.fx30.ramfx

import org.junit.Assert.*
import org.junit.Test

class PilotChecksTest {
    @Test fun oneTapAndIndividualChecks() {
        assertEquals(listOf(false,true), PilotChecks.components("all-check"))
        assertEquals(listOf(false), PilotChecks.components("ap-check"))
        assertEquals(listOf(true), PilotChecks.components("cp-check"))
        for (id in listOf("ap-install","cp-restore","doctor","unknown-check")) assertTrue(PilotChecks.components(id).isEmpty())
    }
    @Test fun fx30MscMatchesAndroidAttachFilter() {
        val xml = java.io.File("src/main/res/xml/device_filter.xml")
        val nodes = javax.xml.parsers.DocumentBuilderFactory.newInstance().newDocumentBuilder().parse(xml).getElementsByTagName("usb-device")
        val registered = (0 until nodes.length).map { nodes.item(it) as org.w3c.dom.Element }
            .filter { it.getAttribute("vendor-id").toInt() == 0x054C }.map { it.getAttribute("product-id").toInt() }
        for (pid in listOf(0x0E0E, 0x0E76)) {
            assertTrue(pid in registered)
            assertTrue(PilotChecks.ready(listOf(pid), false))
            assertTrue(PilotChecks.ready(listOf(pid), true))
        }
        assertThrows(IllegalArgumentException::class.java) { PilotChecks.ready(listOf(0x0E0E,0x0E76),false) }
    }
    @Test fun waitsForMscAndRejectsMultipleCameras() {
        assertFalse(PilotChecks.ready(emptyList(),false))
        assertFalse(PilotChecks.ready(listOf(0x336),false))
        assertFalse(PilotChecks.ready(listOf(0x1234),false))
        assertTrue(PilotChecks.ready(listOf(0xE76),false))
        assertThrows(IllegalArgumentException::class.java) { PilotChecks.ready(listOf(0xE76,0x336),false) }
    }
    private val stock = CheckReport(false,"baseline","hash","absent","zero",mapOf("state" to "baseline"))
    @Test fun incompleteResultsAreNotSuccess() {
        assertNull(PilotChecks.issue(stock))
        assertNull(PilotChecks.issue(stock.copy(cp=true,wbi="clear")))
        assertNotNull(PilotChecks.issue(stock.copy(fields=mapOf("occupied" to "result"))))
        assertNotNull(PilotChecks.issue(stock.copy(wbi="")))
        assertNotNull(PilotChecks.issue(stock.copy(dso="other")))
        assertNotNull(PilotChecks.issue(stock.copy(state="patched")))
        assertNotNull(PilotChecks.issue(stock.copy(state="foreign")))
    }
    @Test fun legacyDsoSurfacedOnlyOnApReport() {
        val legacy = stock.copy(fields=stock.fields+("legacy_dso" to "legacy"))
        assertNotNull(PilotChecks.issue(legacy))
        assertNotNull(PilotChecks.issue(legacy.copy(fields=legacy.fields+("legacy_dso" to "other"))))
        assertNull(PilotChecks.issue(legacy.copy(fields=legacy.fields+("legacy_dso" to "absent"))))
        assertNull(PilotChecks.issue(legacy.copy(cp=true,wbi="clear")))
    }
}
