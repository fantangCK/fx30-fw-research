package com.fx30.ramfx

/** A previous writer receipt is not evidence of the current mount state. */
internal object PilotDiagnostics {
    private const val PURGE_FAILURE = "FX30PILOTFLASH\nRESULT=FAIL\nreason=remount_ro\nmode=purge\nrecovery=do_not_reboot\n"
    private const val UPDATE = "A6700PILOTFLASH\nRESULT=OK\nmode=pilot\natomic=1\n"
    fun isUpdate(raw: ByteArray) = raw.contentEquals((UPDATE + "fsync=1\nreadback=OK\nremount_ro=ebusy_in_use\n").toByteArray()) ||
        raw.contentEquals((UPDATE + "fsync=0\nreadback=OK\nremount_ro=0\n").toByteArray())
    fun previous(raw: ByteArray?): String = when {
        raw == null -> "absent"
        isUpdate(raw) -> "pilot_update_ok"
        isPurgeRemountFailure(raw) -> "purge_remount_ro"
        raw.size !in 1..512 -> "unknown"
        raw.decodeToString().contains("do_not_reboot") -> "do_not_reboot"
        else -> "other"
    }

    /** Exact writer receipt for the purge remount_ro failure; other do_not_reboot
     *  receipts (write/restore) describe different on-camera states and must keep
     *  their staging preserved. */
    fun isPurgeRemountFailure(raw: ByteArray?): Boolean =
        raw != null && raw.contentEquals(PURGE_FAILURE.toByteArray())

    // A check copied from the camera is never a local write receipt.
    // Only the most recent run that produced a purge result can testify: an older
    // matching record may describe a different camera or an already-resolved failure,
    // while runs that never reached the writer (no purge.result) carry no evidence.
    // The receipt cannot cryptographically bind to the camera body — DeviceInfo is
    // model-level — so this is a recency-scoped byte-exact match, not proof of origin.
    fun matchingReceipt(root: java.io.File): Boolean {
        val expected = PURGE_FAILURE.toByteArray()
        val hash = ElfVerifier.sha256Hex(expected)
        val runs = root.listFiles().orEmpty().filter { it.isDirectory && it.name.toLongOrNull() != null }
        val run = runs.filter { it.resolve("purge.result").isFile }.maxByOrNull { it.name.toLong() } ?: return false
        val result = run.resolve("purge.result")
        val action = run.resolve("action.txt")
        val index = run.resolve("sha256.txt")
        return action.isFile && action.length() in 1L..32L && index.length() in 1L..65536L &&
            action.readText() in setOf("ap-purge", "ap-full-uninstall", "ap-legacy-purge") &&
            result.length() == expected.size.toLong() && result.readBytes().contentEquals(expected) &&
            index.readLines().filter { it.endsWith("  purge.result") } == listOf("$hash  purge.result")
    }

    fun backup(data: ByteArray?): String = when {
        data == null -> "absent"
        data.size == 512 && data.copyOf(4).contentEquals("WBI2".toByteArray()) -> "present"
        else -> "invalid"
    }

    fun requireRecoveryEvidence(local: Boolean, mount: String) {
        check(local) { I18n.t("原始 purge 回执不匹配，保留现场，保持供电，勿重启。", "Original purge receipt mismatch. Keep power on; do not reboot.") }
        check(mount == "ro") { I18n.t("回执匹配，但 /usr 未确认只读 ($mount)。未删除，保持供电，勿重启。", "Receipt matched but /usr not verified read-only ($mount). Nothing deleted. Keep power on; do not reboot.") }
    }

    fun mountDiagnostic(data: ByteArray?): String = when {
        data == null -> "unavailable"
        data.isEmpty() -> "empty"
        data.size > 65536 -> "oversize"
        data.last() != 10.toByte() -> "incomplete"
        else -> "invalid or ambiguous mount records"
    }

    fun mountInfo(data: ByteArray?): String {
        if (data == null || data.size !in 1..65536 || data.last() != 10.toByte()) return "unknown"
        val lines = data.decodeToString().dropLast(1).split('\n').map { it.split(' ') }
        val device = Regex("[0-9]+:[0-9]+")
        if (lines.any { it.size < 10 || it.indexOf("-") != it.size - 4 || it.any(String::isEmpty) ||
                it[0].toUIntOrNull() == null || it[1].toUIntOrNull() == null || !device.matches(it[2]) ||
                !it[3].startsWith('/') || !it[4].startsWith('/') }) return "unknown"
        val usr = lines.singleOrNull { it[4] == "/usr" } ?: return "unknown"
        if (usr[3] != "/" || usr[usr.size-3] !in setOf("ext2","ext3","ext4")) return "unknown"
        if (lines.any { it[4] == "/usr/lib" || it[4] == "/usr/lib/appFw.so" }) return "unknown"
        fun access(options: String) = options.split(',').singleOrNull { it == "ro" || it == "rw" }
        val mount = access(usr[5]) ?: return "unknown"
        val fs = access(usr.last()) ?: return "unknown"
        return if (mount == fs) mount else "unknown"
    }

    fun writerMount(fields: Map<String,String>): String {
        val flags = fields["usr_flags"] ?: return "unknown"
        if (fields["usr_statfs_stage"] != "0" || fields["usr_magic"] != "0xef53" ||
            !flags.matches(Regex("0x[0-9a-fA-F]{1,16}"))) return "unknown"
        return if (flags.last().digitToInt(16) and 1 == 1) "ro" else "rw"
    }

    fun mountLabel(value: String?) = when(value) {
        "ro" -> I18n.t("只读", "Read-only")
        "rw" -> I18n.t("可写，保持供电", "Writable; keep power on")
        else -> I18n.t("未确认", "Unverified")
    }

    fun requireInstallProbe(fields: Map<String,String>, cp: Boolean, size: Int) {
        check(fields["mode"] == "check" && fields["RESULT"] == "OK" && fields["state"] == "baseline" &&
            fields["window_mask"] == "0x0") { "Invalid baseline writer check" }
        if (cp) check(fields["cp_size"] == size.toString() && fields["cp_statfs_rc"] == "0" &&
            fields["cp_magic"] == "0x4d44" && fields["cp_ro"] == "0" && fields["wbi_status"] == "clear") { "CP preflight mismatch" }
        else check(writerMount(fields) == "ro") { "/usr: ${mountLabel(writerMount(fields))}" }
    }
}
