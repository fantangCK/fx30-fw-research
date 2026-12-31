package com.fx30.ramfx

import org.junit.Assert.*
import org.junit.Test

class InstallerLogTest {
    @Test fun checksAndWritesAreSeparate() {
        assertEquals(1, LogLine(0, "[OK] ap-check").type)
        assertEquals(2, LogLine(0, "[OK] cp-install").type)
        assertEquals(2, LogLine(0, "mode=clear-wbi").type)
    }
    @Test fun failureTakesPriority() {
        val line = LogLine(0, "[失败] Pilot ap-check: hash mismatch")
        assertEquals(3, line.type)
        assertFalse(line.success)
        assertEquals(3, LogLine(0, "RESULT=FAIL\nmode=apply").type)
    }
    @Test fun exportKeepsMultilineDetails() {
        val line = LogLine(0, "RESULT=OK\nmode=check\nstate=baseline")
        assertTrue(line.success)
        assertTrue(line.full().endsWith(line.message))
    }
}
