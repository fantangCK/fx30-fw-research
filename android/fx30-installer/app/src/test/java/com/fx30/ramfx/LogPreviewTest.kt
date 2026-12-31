package com.fx30.ramfx

import org.junit.Assert.*
import org.junit.Test

class LogPreviewTest {
    @Test fun shortenedHashDoesNotModifyOriginal() {
        val digest = "0123456789abcdef".repeat(4)
        val entry = LogLine(0, "CP: baseline · $digest")
        assertEquals("SHA-256  01234567…89abcdef",entry.preview().note)
        assertTrue(entry.full().endsWith(digest))
    }
    @Test fun writerFailureKeepsReason() {
        val line = LogLine(0,"A6700CPFLASH\nRESULT=FAIL\nmode=restore\nreason=wbi_not_clear\n")
        assertTrue(line.preview().note.contains("wbi_not_clear"))
        assertFalse(line.success)
        assertEquals(3,line.type)
    }
    @Test fun operationTitleAndDetails() {
        val entry = LogLine(0,"\n=== PILOT ap-restore (Android direct) ===")
        assertEquals(operationTitle("ap-restore"),entry.preview().title)
        val details = LogLine(0,"  [OK] /tmp/jiritsu/pilotflash.mode readback verified (6 B)")
        assertEquals("pilotflash.mode",details.preview().note)
        assertTrue(details.success)
    }
}
