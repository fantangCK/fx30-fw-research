package com.fx30.ramfx

/** Only the complete FX30 AP staging set left after a verified stock recovery. */
internal object ApScratch {
    val paths = listOf(SonyUsbSession.TRIGGER_PATH, SonyUsbSession.PILOT_AP_STAGED,
        SonyUsbSession.PILOT_AP_MODE, SonyUsbSession.PILOT_AP_PLAN, SonyUsbSession.PILOT_AP_RESULT)

    /** Trigger and staged writer must be the same recognized build. ap-legacy-purge stages
     *  the upstream-default writer instead of the FX30 one, and an interrupted run of either
     *  action leaves a scene this recovery path must still recognize. */
    private fun writerMatches(data: ByteArray?, assets: PilotAssets) =
        data != null && (data.contentEquals(assets.apWriter) || data.contentEquals(assets.legacyWriter))

    private fun checkWriters(files: Map<String,ByteArray>, assets: PilotAssets) {
        check(writerMatches(files[paths[0]], assets) && files[paths[0]].contentEquals(files.getValue(paths[1])) &&
            files[paths[3]].contentEquals(assets.apPlan)) { "Unrecognized AP writer or plan" }
    }

    fun validate(files: Map<String,ByteArray>, assets: PilotAssets, ap: String, cp: String, hasDso: Boolean) {
        check(ap == "baseline" && cp == "baseline" && !hasDso) { "Requires stock AP + CP and absent DSO" }
        check(files.keys == paths.toSet()) { "Incomplete or foreign staging set" }
        checkWriters(files, assets)
        val mode = files.getValue(SonyUsbSession.PILOT_AP_MODE).decodeToString().removeSuffix("\n")
        check(mode in setOf("check", "restore", "purge") && files[paths[2]].contentEquals("$mode\n".toByteArray())) { "Unexpected AP mode" }
        val fields = PilotGuard.result(files.getValue(SonyUsbSession.PILOT_AP_RESULT), false, mode)
        check(fields["state"] == "baseline" && "reason" !in fields && "rollback" !in fields && "usr_was_rw" !in fields) { "Unsafe AP result" }
        when (mode) {
            "check" -> check(fields["window_mask"] == "0x0" && fields["usr_statfs_stage"] == "0" &&
                fields["usr_magic"] == "0xef53" && fields["usr_flags"]?.removePrefix("0x")?.toLongOrNull(16)?.and(1L) == 1L)
            "purge" -> check(fields["wbi"] == "already_clear")
            "restore" -> check(fields["already"] == "1" || (fields["windows"] == "4" && fields["fsync"] == "0"))
        }
    }

    fun canClearUpdate(raw: ByteArray, ap: String, cp: String, recognized: Boolean, legacy: Boolean, mount: String) =
        PilotDiagnostics.isUpdate(raw) && ap == "patched" && cp in setOf("baseline", "patched") &&
            recognized && !legacy && mount == "ro"

    // A desktop DSO update stages the DSO instead of an AP patch plan.
    val updatePaths = paths.map { if (it == SonyUsbSession.PILOT_AP_PLAN) SonyUsbSession.PILOT_AP_PILOT else it }

    fun validateUpdate(files: Map<String, ByteArray>, assets: PilotAssets, installed: ByteArray,
                       ap: String, cp: String, legacy: Boolean, mount: String) {
        check(files.keys == updatePaths.toSet()) { "Incomplete or unexpected update staging" }
        val recognized = installed.contentEquals(assets.pilotDso) || PilotGuard.priorDso(ElfVerifier.sha256Hex(installed))
        check(canClearUpdate(files.getValue(SonyUsbSession.PILOT_AP_RESULT), ap, cp, recognized, legacy, mount)) {
            "Unverified images, DSO, receipt or /usr; files preserved"
        }
        check(files[SonyUsbSession.TRIGGER_PATH].contentEquals(assets.apWriter) &&
            files[SonyUsbSession.PILOT_AP_STAGED].contentEquals(assets.apWriter) &&
            files[SonyUsbSession.PILOT_AP_MODE].contentEquals("pilot\n".toByteArray()) &&
            files[SonyUsbSession.PILOT_AP_PILOT].contentEquals(installed)) { "Update files do not match the installed core" }
    }

    // Android five-file staging is distinct from desktop single-result recovery.
    fun validatePurgeFailure(files: Map<String,ByteArray>, assets: PilotAssets, ap: String, cp: String,
                             hasDso: Boolean, hasWbi: Boolean, localReceipt: Boolean) {
        check(localReceipt) { "Missing original purge receipt" }
        check(ap == "baseline" && cp == "baseline" && !hasDso && !hasWbi) { "Requires stock AP + CP, absent DSO and WBI backup" }
        check(files.keys == paths.toSet()) { "Incomplete or foreign staging set" }
        checkWriters(files, assets)
        check(files[paths[2]].contentEquals("purge\n".toByteArray())) { "Unexpected AP mode" }
        check(PilotDiagnostics.isPurgeRemountFailure(files[paths[4]])) { "Unexpected AP result" }
    }
}
