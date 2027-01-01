package com.fx30.ramfx

internal object PilotChecks {
    fun components(action: String) = when (action) {
        "all-check" -> listOf(false, true)
        "ap-check" -> listOf(false)
        "cp-check" -> listOf(true)
        else -> emptyList()
    }

    // A stale service interface is not evidence of a fresh MSC connection.
    fun ready(pids: List<Int>, allowService: Boolean): Boolean {
        val cameras = pids.filter { SonyUsbSession.isMscPid(it) || it == SonyUsbSession.SVC_PID }
        require(cameras.size <= 1) { I18n.t("请只连接一台相机", "Connect only one camera") }
        val pid = cameras.singleOrNull() ?: return false
        return SonyUsbSession.isMscPid(pid) || (allowService && pid == SonyUsbSession.SVC_PID)
    }

    fun issue(report: CheckReport): String? = issue(report, false)

    fun removalIssue(report: CheckReport): String? = issue(report, true)
    fun forRemoval(report: CheckReport, restored: Boolean): String? =
        if (restored || (report.state == "patched" && report.dso == "prior")) removalIssue(report) else issue(report)

    /** Exact post-purge state in which the persistent uninstall is verified stock,
     *  but the running /usr mount could not be remounted read-only. This is not
     *  write permission: the only next step is a controlled cold boot and recheck. */
    fun coldBootRecovery(report: CheckReport): Boolean =
        report.state == "baseline" && report.dso == "absent" &&
            report.fields["previous_ap"] == "purge_remount_ro" &&
            report.fields["local_purge_receipt"] == "true" &&
            report.fields["wbi_backup"] == "absent" &&
            report.fields["legacy_dso"] == "absent" &&
            report.fields.containsKey("occupied") &&
            report.fields["usr_mount"] in setOf("unknown", "rw")

    fun coldBootRecovery(reports: List<CheckReport>): Boolean =
        reports.map { it.cp } == listOf(false, true) && reports.all(::coldBootRecovery)

    private fun issue(report: CheckReport, afterRestore: Boolean): String? = when {
        report.state !in setOf("baseline", "patched") -> "Image: ${report.state}"
        !report.cp && report.state == "patched" && report.dso !in setOf("current", "prior") -> "DSO: ${report.dso}"
        !report.cp && report.state == "baseline" && report.dso != "absent" && !(afterRestore && report.dso in setOf("current", "prior")) -> I18n.t("原厂 AP 仍有 DSO", "DSO on stock AP")
        coldBootRecovery(report) ->
            I18n.t("卸载主体已完成：冷启动后执行「核验并清理 AP 临时文件」", "Uninstall is effectively complete: cold boot, then run Verify and clear AP staging")
        report.fields["previous_ap"] in setOf("purge_remount_ro", "do_not_reboot") ->
            I18n.t("历史卸载失败，保持供电，勿重启", "Previous failure. Keep power on; do not reboot")
        report.fields["usr_mount"] == "rw" -> I18n.t("/usr 可写，保持供电", "/usr writable; keep power on")
        report.fields["wbi_backup"] == "invalid" -> "Invalid WBI backup"
        report.fields["previous_ap"] == "pilot_update_ok" && report.fields["occupied"] == SonyUsbSession.PILOT_AP_RESULT ->
            I18n.t("检测到上次更新回执，冷启动后可核验并清理 AP 临时文件", "Previous update receipt: verify and clear AP staging after cold boot")
        report.fields["previous_ap"] == "pilot_update_ok" && report.fields["occupied"] == ApScratch.updatePaths.joinToString() ->
            I18n.t("发现 DSO 更新暂存文件。请使用「核验并清理 AP 临时文件」，不要重复安装。", "DSO update staging detected. Verify and clear AP staging before retrying.")
        report.fields.containsKey("occupied") -> I18n.t("保留残留文件，仅核验镜像", "Files preserved; image check only")
        !report.cp && report.fields["legacy_dso"] in setOf("legacy", "other") ->
            I18n.t("检测到 /usr/lib/pilot.so 残留", "/usr/lib/pilot.so leftover present")
        !report.cp && report.fields["usr_mount"] == "unknown" -> I18n.t("/usr 只读状态未确认", "/usr not verified")
        !report.cp && !afterRestore && report.dso == "prior" -> I18n.t("已识别旧版核心，请选择更新 Pilot 框架", "Known previous core: choose Update DSO")
        report.fields["state"] != report.state -> "Window mismatch"
        report.wbi !in (if (report.cp) setOf("clear", "wbi2") else setOf("zero", "wbi2")) -> "WBI: ${report.wbi.ifEmpty { "unknown" }}"
        else -> null
    }
}
