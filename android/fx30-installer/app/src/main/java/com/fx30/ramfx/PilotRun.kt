package com.fx30.ramfx

import java.io.File
import java.security.MessageDigest

object PilotGuard {
    internal fun priorDso(hash: String) = hash == "ca5e38bc1a68a6e74a14306fe493e240305865b42956eb6639d5e4202281f131" ||
        hash == "9319cfd889c10ceb5b00b26af54ea60ef2c9dbbcfce898f7231f39625ec3e0de" ||
        hash == "9785c8de0d84a4d3787835ea924079d1d80857441d6d57f688f772dfeabcc92f"
    // Only an explicit missing-file response is null. Never accept empty files or USB errors.
    internal fun requireNoInstalledDso(read: (String) -> ByteArray?) {
        for (path in listOf(SonyUsbSession.PILOT_DSO_PATH, SonyUsbSession.PILOT_DSO_LEGACY_PATH)) {
            check(read(path) == null) {
                val name = path.substringAfterLast('/')
                I18n.t("检测到 $name，已停止首次安装，未删除文件。请重新一键检测。",
                    "Found $name. First install blocked; no files removed. Run AP + CP check again.")
            }
        }
    }

    fun wbi(data: ByteArray) = require(data.size == 512 && data.copyOf(4).contentEquals("WBI2".toByteArray())) { "Invalid WBI2 backup" }

    fun result(raw: ByteArray, cp: Boolean, mode: String): Map<String,String> {
        require(raw.size in 1..512 && raw.last() == 10.toByte()) { "Incomplete writer result" }
        val lines = raw.toString(Charsets.US_ASCII).dropLast(1).split('\n')
        // Only modes loading the AP plan use its FX30 header. Other modes retain the compiled default.
        val header = when {
            cp -> "A6700CPFLASH"
            mode in setOf("pilot", "clear-wbi", "restore-wbi") -> "A6700PILOTFLASH"
            else -> "FX30PILOTFLASH"
        }
        require(lines.first() == header) { "Wrong writer header" }
        val fields = mutableMapOf<String,String>()
        for (line in lines.drop(1)) {
            val pair = line.split('=', limit = 2)
            require(pair.size == 2 && pair[0].isNotEmpty() && fields.put(pair[0], pair[1]) == null) { "Malformed writer result" }
        }
        if (!cp && mode == "purge" && PilotDiagnostics.isPurgeRemountFailure(raw)) {
            error(I18n.t("purge: remount_ro 失败。文件可能已删除，但 /usr 未确认只读。保持供电，勿重启或重试。",
                "purge: remount_ro failed. Files may be gone but /usr is unverified. Keep power on; do not reboot or retry."))
        }
        // usr_was_rw means /usr was already writable before the writer ran: remount_ro=0
        // is then vacuous (remount_usr_ro returns success without touching the mount) and
        // the camera is still rw. Never accept such a result as a clean restore.
        check(fields["RESULT"] == "OK" && fields["mode"] == mode && "recovery" !in fields && "usr_was_rw" !in fields) { "Writer refused $mode: $fields" }
        when (mode) {
            "apply", "write", "restore", "force-restore" -> {
                val expected = if (mode.endsWith("restore")) "baseline" else "patched"
                val alreadyRestored = !cp && mode == "restore" && fields["already"] == "1" &&
                    fields.keys == setOf("RESULT", "mode", "state", "already", "wbi", "remount_ro")
                check(fields["state"] == expected && (alreadyRestored ||
                    (fields["readback"] == "OK" && fields["barrier"] == "2stage")))
                if (!cp) check(fields["wbi"] in setOf("cleared", "already_clear") && fields["remount_ro"] == "0")
            }
            "purge" -> check(fields["state"] == "baseline" && fields["verify"] == "enoent" && fields["bootstrap_removed"] == "1" && fields["wbi_bak_removed"] == "1" && fields["remount_ro"] == "0")
            "pilot" -> check(fields["atomic"] == "1" && fields["readback"] == "OK" &&
                (fields["remount_ro"] == "0" || (fields["remount_ro"] == "ebusy_in_use" && fields["fsync"] == "1")))
            "clear-wbi" -> check(fields["wbi"] in setOf("cleared", "already_clear") && fields["remount_ro"] == "0")
            "restore-wbi" -> check(fields["wbi"] == "restored")
            "check" -> check(!fields["state"].isNullOrBlank())
            else -> error("Unsupported mode")
        }
        return fields
    }
}

class PilotRun(private val usb: SonyUsbSession, private val assets: PilotAssets, root: File,
               private val log: (String) -> Unit,
               private val onCheck: (CheckReport) -> Unit = {}) {
    private var lastImageHash = ""
    private val dir = File(root, "pilot/${System.currentTimeMillis()}").apply { check(mkdirs()) }
    private fun save(name: String, data: ByteArray) {
        val file = File(dir, name)
        check(file.createNewFile())
        file.outputStream().use { it.write(data); it.fd.sync() }
        val digest = MessageDigest.getInstance("SHA-256")
        file.inputStream().buffered().use { input ->
            val buf = ByteArray(65536)
            while (true) {
                val n = input.read(buf)
                if (n < 0) break
                digest.update(buf, 0, n)
            }
        }
        val hash = ElfVerifier.sha256Hex(data)
        check(digest.digest().joinToString("") { "%02x".format(it) } == hash) { "Local backup mismatch: $name" }
        File(dir, "sha256.txt").appendText("$hash  $name\n")
    }

    private fun image(cp: Boolean, backup: Boolean = false): String {
        val spec = if (cp) assets.cp else assets.ap
        val name = if (cp) "CP" else "AP"
        check(Runtime.getRuntime().maxMemory() > 2L * spec.size + 48L * 1024 * 1024) { "Insufficient heap for $name verification" }
        log("$name · SHA-256 …")
        val bytes = requireNotNull(usb.readAbsolute(if (cp) SonyUsbSession.PILOT_CP_PATH else SonyUsbSession.PILOT_AP_PATH))
        val state = spec.classify(bytes)
        lastImageHash = ElfVerifier.sha256Hex(bytes)
        log("$name: $state · $lastImageHash")
        if (backup) save("$name.before", bytes)
        return state
    }

    private fun dso() = usb.readAbsolute(SonyUsbSession.PILOT_DSO_PATH, true)
    private fun coreState(bytes: ByteArray?) = when {
        bytes == null -> "absent"
        bytes.contentEquals(assets.pilotDso) -> "current"
        PilotGuard.priorDso(ElfVerifier.sha256Hex(bytes)) -> "prior"
        else -> "other"
    }
    private fun wbi() = usb.readAbsolute(SonyUsbSession.WBI_BACKUP, true)?.also { PilotGuard.wbi(it) }
    private fun previousResult(occupied: List<String>): String {
        if (SonyUsbSession.PILOT_AP_RESULT !in occupied) return "absent"
        val raw = requireNotNull(usb.readAbsolute(SonyUsbSession.PILOT_AP_RESULT))
        if (raw.size !in 1..512 || (!PilotDiagnostics.isUpdate(raw) && !raw.decodeToString().startsWith("FX30PILOTFLASH\n"))) {
            log("[WARN] Unknown AP result: ${raw.size} B · ${ElfVerifier.sha256Hex(raw)}")
            return PilotDiagnostics.previous(raw)
        }
        save("previous.result", raw)
        log("[WARN] " + I18n.t("上次 AP 结果（非本次检测）", "Previous AP result, not current") + "\n" + raw.decodeToString().trim())
        if (raw.decodeToString().contains("do_not_reboot")) log("[WARN] 保持供电，不要重启 · DO NOT REBOOT")
        return PilotDiagnostics.previous(raw)
    }

    private suspend fun cleanApScratch() {
        val occupied = usb.pilotOccupancy()
        if (occupied.isEmpty()) { log("[OK] 无临时残留 / No staging files"); return }
        check(SonyUsbSession.BUSY_PATH !in occupied) { "Camera busy" }
        val previous = previousResult(occupied)
        if (previous == "pilot_update_ok" && occupied == listOf(SonyUsbSession.PILOT_AP_RESULT)) {
            val saved = File(dir, "previous.result").readBytes()
            check(ApScratch.canClearUpdate(saved, image(false), image(true), coreState(dso()) in setOf("current", "prior"),
                usb.readAbsolute(SonyUsbSession.PILOT_DSO_LEGACY_PATH, true) != null, usb.inspectUsrMount())) {
                I18n.t("镜像、DSO 或 /usr 只读状态未确认，已保留回执。", "Images, DSO or read-only /usr not verified; receipt preserved.")
            }
            usb.clearUpdateReceipt(saved)
            log(I18n.t("[OK] 仅清理了已备份的更新回执，请重新一键检测。", "[OK] Cleared only the archived update receipt. Run checks again."))
            return
        }
        if (previous == "pilot_update_ok" && occupied.toSet() == ApScratch.updatePaths.toSet()) {
            val files = ApScratch.updatePaths.associateWith { path ->
                requireNotNull(usb.readAbsolute(path)).also { save(path.substringAfterLast('/'), it) }
            }
            check(files[SonyUsbSession.PILOT_AP_RESULT].contentEquals(File(dir, "previous.result").readBytes()))
            val installed = requireNotNull(dso())
            ApScratch.validateUpdate(files, assets, installed, image(false), image(true),
                usb.readAbsolute(SonyUsbSession.PILOT_DSO_LEGACY_PATH, true) != null, usb.inspectUsrMount())
            usb.removeVerifiedApScratch(files)
            check(installed.contentEquals(dso()) && usb.inspectUsrMount() == "ro") { "Post-cleanup state changed; stop" }
            log(I18n.t("[OK] 已备份并清理上次 DSO 更新的 5 个暂存文件，常驻核心未变。请重新检测。",
                "[OK] Archived and cleared five DSO update files. Installed core unchanged. Recheck before updating."))
            return
        }
        check(occupied.toSet() == ApScratch.paths.toSet()) { "保留现场 / Unexpected staging: $occupied" }
        val files = ApScratch.paths.associateWith { path ->
            val bytes = requireNotNull(usb.readAbsolute(path))
            save(path.substringAfterLast('/'), bytes)
            bytes
        }
        val ap = image(false)
        val cp = image(true)
        check(usb.readAbsolute(SonyUsbSession.PILOT_DSO_LEGACY_PATH, true) == null) { "Legacy DSO present; staging preserved" }
        val receipt = PilotDiagnostics.previous(files[SonyUsbSession.PILOT_AP_RESULT])
        val purgeFailure = receipt == "purge_remount_ro" || receipt == "do_not_reboot"
        if (purgeFailure) {
            val mount = usb.inspectUsrMount()
            val local = receipt == "purge_remount_ro" && PilotDiagnostics.matchingReceipt(requireNotNull(dir.parentFile))
            log("Local purge receipt: $local")
            log("/usr: ${PilotDiagnostics.mountLabel(mount)} · $mount")
            ApScratch.validatePurgeFailure(files, assets, ap, cp, dso() != null, wbi() != null, local)
            log(I18n.t("[OK] 现场与已知 purge 失败一致；先解除暂存武装，再用 writer 复核 /usr。",
                "[OK] Scene matches the known purge failure. Disarming staging, then verifying /usr with the writer."))
        } else {
            ApScratch.validate(files, assets, ap, cp, dso() != null)
        }
        log("[OK] SHA-256 · $dir")
        usb.removeVerifiedApScratch(files)
        if (purgeFailure) {
            log(I18n.t("[OK] 已删除旧触发器和暂存输入，执行只读 writer 复核…", "[OK] Old trigger and inputs removed. Running read-only writer verification…"))
            val post = usb.pilotWriter(assets, false, "check") { file, data -> save("post.$file", data) }
            check(post["state"] == "baseline" && post["window_mask"] == "0x0" && post["wbi_status"] == "zero") { "Post-cleanup writer check failed" }
            val postMount = PilotDiagnostics.writerMount(post)
            log("/usr: ${PilotDiagnostics.mountLabel(postMount)} · $postMount")
            check(postMount == "ro") { I18n.t("暂存已清除，但 /usr 仍未确认只读。执行断电冷启动后重新一键检测。", "Staging cleared, but /usr is not verified read-only. Cold boot and run AP + CP check again.") }
        }
        log(I18n.t("[OK] 临时文件已清理并复核，请重新一键检测。", "[OK] Staging cleared and verified. Run AP + CP check again."))
    }

    /** Removes the legacy /usr/lib/pilot.so leftover with the upstream-default
     *  writer build (assets.legacyWriter), whose compiled-in bootstrap path is
     *  that file. The pinned FX30 writer only knows pilot_fx30.so. The writer
     *  re-verifies the appFw baseline windows and WBI state before deleting. */
    private suspend fun legacyDsoPurge() {
        usb.pilotPreflight()
        check(image(false, true) == "baseline") { "Requires stock AP firmware" }
        check(dso() == null) { "pilot_fx30.so present; use the standard purge flow" }
        check(wbi() == null) { "WBI backup present; resolve it before legacy purge" }
        val legacy = usb.readAbsolute(SonyUsbSession.PILOT_DSO_LEGACY_PATH, true)
            ?: error("No legacy DSO at /usr/lib/pilot.so; nothing to purge")
        check(ElfVerifier.sha256Hex(legacy) == "9785c8de0d84a4d3787835ea924079d1d80857441d6d57f688f772dfeabcc92f") { "Unrecognized legacy DSO; refuse removal" }
        save("legacy-dso.before", legacy)
        val probe = usb.pilotWriter(assets, false, "check") { file, data -> save("AP.$file", data) }
        check(probe["state"] == "baseline") { "Window mismatch" }
        check(probe["wbi_status"] == "zero") { "WBI: ${probe["wbi_status"]}" }
        val mount = PilotDiagnostics.writerMount(probe)
        log("/usr: ${PilotDiagnostics.mountLabel(mount)} · $mount")
        // Refuse to start from an abnormal mount state: with /usr already rw the writer
        // preserves it and remount_ro=0 proves nothing. Cold boot restores read-only.
        check(mount == "ro") { I18n.t("/usr 不是只读，拒绝写入；保持供电排查或确认安全后冷启动恢复。", "/usr not read-only; keep power on, investigate or cold boot before retry.") }
        usb.pilotWriter(assets, false, "purge", assets.legacyWriter, ::save)
        // Independent post-purge mount verification; the purge receipt alone is insufficient.
        val post = usb.pilotWriter(assets, false, "check") { file, data -> save("AP.post.$file", data) }
        val postMount = PilotDiagnostics.writerMount(post)
        log("/usr: ${PilotDiagnostics.mountLabel(postMount)} · $postMount")
        check(postMount == "ro") { I18n.t("/usr 清理后仍未确认只读，保持供电，勿重启。", "/usr not verified read-only after purge. Keep power on; do not reboot.") }
        check(usb.readAbsolute(SonyUsbSession.PILOT_DSO_LEGACY_PATH, true) == null) { "Legacy DSO still present" }
        check(image(false) == "baseline") { "AP readback mismatch" }
        check(dso() == null && wbi() == null) { "Purge incomplete" }
        save("verified.txt", "baseline".toByteArray())
    }

    private suspend fun inspect(parts: List<Boolean>, publish: (CheckReport) -> Unit = onCheck) {
        val occupied = usb.pilotOccupancy()
        check(SonyUsbSession.BUSY_PATH !in occupied) { "Camera busy: ${SonyUsbSession.BUSY_PATH}" }
        val previous = previousResult(occupied)
        if (occupied.isNotEmpty()) log("[WARN] " + I18n.t("保留现场，不触发检查程序：", "Preserved; writer checks skipped: ") + occupied.joinToString())
        val old = dso()
        val dsoState = coreState(old)
        log("DSO: $dsoState · " + (old?.let { ElfVerifier.sha256Hex(it) } ?: "—"))
        // The current-path DSO being absent says nothing about the legacy /usr/lib/pilot.so;
        // an inert leftover there is still a non-stock file and must be reported separately.
        val legacyBytes = usb.readAbsolute(SonyUsbSession.PILOT_DSO_LEGACY_PATH, true)
        val legacyState = when {
            legacyBytes == null -> "absent"
            ElfVerifier.sha256Hex(legacyBytes) == "9785c8de0d84a4d3787835ea924079d1d80857441d6d57f688f772dfeabcc92f" -> "legacy"
            else -> "other"
        }
        log("Legacy DSO: $legacyState · " + (legacyBytes?.let { ElfVerifier.sha256Hex(it) } ?: "—"))
        if (legacyState != "absent") log("[WARN] " + I18n.t("检测到 /usr/lib/pilot.so 残留，可在「安装与恢复」中清理", "/usr/lib/pilot.so leftover present; use Remove legacy pilot.so in Install & recovery"))
        val images = parts.map { cp ->
            val state = image(cp)
            CheckReport(cp, state, lastImageHash, dsoState, "", emptyMap())
        }
        val backup = PilotDiagnostics.backup(usb.readAbsolute(SonyUsbSession.WBI_BACKUP, true))
        log("WBI backup: $backup")
        val receipt = if (previous == "purge_remount_ro") {
            val match = PilotDiagnostics.matchingReceipt(requireNotNull(dir.parentFile))
            log("Local purge receipt: $match")
            match.toString()
        } else "n/a"
        val passive = if (occupied.isNotEmpty()) usb.inspectUsrMount() else "unknown"
        var apMount = "unknown"
        for (image in images) {
            val name = if (image.cp) "CP" else "AP"
            val fields = if (occupied.isNotEmpty()) mapOf("occupied" to occupied.joinToString())
                else usb.pilotWriter(assets, image.cp, "check") { file, data -> save("$name.$file", data) }
            if (!image.cp) apMount = PilotDiagnostics.writerMount(fields)
            val mount = if (occupied.isNotEmpty()) passive else apMount
            val details = fields + mapOf("local_purge_receipt" to receipt, "wbi_backup" to backup, "previous_ap" to previous, "usr_mount" to mount, "legacy_dso" to legacyState)
            if (!image.cp || parts.size == 1) log("/usr: ${PilotDiagnostics.mountLabel(mount)} · $mount")
            save("$name.diagnostic.txt", ("sha256=${image.digest}\ndso=$dsoState\n" +
                details.entries.joinToString("\n") { "${it.key}=${it.value}" }).toByteArray())
            val report = image.copy(wbi = fields["wbi_status"].orEmpty(), fields = details)
            publish(report)
            PilotChecks.issue(report)?.let { log("[WARN] $name · $it") }
        }
    }

    internal suspend fun run(action: String, guide: PilotStep? = null) {
        log("${dir.absolutePath} · $action")
        save("action.txt", action.toByteArray())
        if (action == "ap-scratch") return cleanApScratch()
        if (action == "ap-legacy-purge") return legacyDsoPurge()
        val parts = PilotChecks.components(action)
        if (parts.isNotEmpty()) return inspect(parts)
        require(!action.endsWith("-check"))
        usb.pilotPreflight()
        val cp = action.startsWith("cp-")
        if (guide?.removing == true) {
            val expected = when (action) {
                "cp-restore" -> PilotChoice.REMOVE_CP
                "ap-full-uninstall" -> PilotChoice.REMOVE_AP
                "ap-purge" -> PilotChoice.PURGE
                else -> error("Not an uninstall action")
            }
            val fresh = mutableListOf<CheckReport>()
            inspect(PilotChecks.components("all-check")) { fresh.add(it) }
            check(PilotGuide.choose(guide, fresh) == expected) {
                I18n.t("卸载前复核未通过，已停止。请保留日志。", "Uninstall recheck failed. Stopped; keep logs.")
            }
        }
        if (action == "ap-install" || action == "cp-install") {
            log(I18n.t("安装前复核 AP、CP、DSO、WBI、/usr 和残留文件…", "Rechecking AP, CP, DSO, WBI, /usr and staging…"))
            val fresh = mutableListOf<CheckReport>()
            inspect(PilotChecks.components("all-check")) { fresh.add(it) }
            val expected = if (cp) PilotChoice.OPTIONAL_CP else PilotChoice.AP
            check(PilotGuide.choose(PilotStep.START, fresh) == expected) {
                I18n.t("联合核验未通过或相机状态已变化，未开始固件写入。请保留日志。", "Combined check failed or state changed. No firmware write started. Keep logs.")
            }
        }
        if (action == "ap-update-pilot") {
            val fresh = mutableListOf<CheckReport>()
            inspect(PilotChecks.components("all-check")) { fresh.add(it) }
            check(PilotGuide.canUpdate(fresh)) { I18n.t("仅适用于已核验的旧版核心。若已是新版，无需重复更新。", "Requires a verified previous core. Do not reinstall the current version.") }
        }
        if (action == "ap-install") usb.requireNoInstalledDso()
        val state = image(cp, true)
        val old = dso()
        val current = old.contentEquals(assets.pilotDso)
        log("DSO: " + (old?.let { ElfVerifier.sha256Hex(it) } ?: "absent"))
        old?.let { save("dso.before", it) }
        wbi()?.let { save("wbi.before", it) }
        suspend fun writer(mode: String) = usb.pilotWriter(assets, cp, mode, archive = ::save)
        val start = android.os.SystemClock.elapsedRealtime()
        val probe = writer("check")
        if (state == "baseline" || state == "patched") check(probe["state"] == state) { "Window mismatch" }
        if (action == "ap-install" || action == "cp-install") {
            PilotDiagnostics.requireInstallProbe(probe, cp, if (cp) assets.cp.size else assets.ap.size)
        }
        val status = probe["wbi_status"]
        if (cp && action != "cp-repair-restore") check(status == "clear") { "WBI: $status" }
        if (!cp) check(status in setOf("zero", "wbi2")) { "WBI: $status" }
        // Every AP write remounts /usr. Starting from an already-writable mount makes the
        // final remount_ro=0 vacuous (the writer preserves the state it found), so only the
        // normal read-only state is an acceptable precondition. Cold boot restores it.
        if (!cp) {
            val mount = PilotDiagnostics.writerMount(probe)
            check(mount == "ro") { I18n.t("/usr 不是只读（$mount），拒绝写入；保持供电排查或确认安全后冷启动恢复。", "/usr not read-only ($mount); keep power on, investigate or cold boot before retry.") }
        }
        if (guide?.removing == true) {
            check(state == (if (action == "ap-purge") "baseline" else "patched") && coreState(old) in setOf("current", "prior") && status == (if (cp) "clear" else "zero"))
            check(usb.readAbsolute(SonyUsbSession.PILOT_DSO_LEGACY_PATH, true) == null)
        }
        val mode = when (action) {
            "ap-install" -> { check(state == "baseline" && old == null); "write" }
            "ap-restore", "ap-full-uninstall" -> { check(state == "patched" || state == "windows-only"); "restore" }
            "ap-purge" -> {
                check(state == "baseline" && status == "zero" && probe["window_mask"] == "0x0")
                check(usb.readAbsolute(SonyUsbSession.PILOT_DSO_LEGACY_PATH, true) == null) { "Legacy DSO present" }
                check(image(true) == "baseline") { "CP not stock" }
                check(old != null || wbi() != null) { "No DSO or camera backup to purge" }
                "purge"
            }
            "ap-update-pilot" -> {
                check(state == "patched" && status == "zero" && old != null && !current) { "Requires patched AP, cleared WBI and a previous DSO" }
                check(probe["window_mask"] == "0xf" && usb.readAbsolute(SonyUsbSession.PILOT_DSO_LEGACY_PATH, true) == null) { "AP windows or legacy DSO mismatch" }
                check(PilotGuard.priorDso(ElfVerifier.sha256Hex(old))) { "Unrecognized prior DSO" }
                "pilot"
            }
            "cp-install" -> { check(state == "baseline" && current && image(false) == "patched"); "apply" }
            "cp-restore" -> { check(state == "patched"); "restore" }
            "cp-repair-restore" -> { check(state == "windows-only"); "force-restore" }
            "wbi-clear" -> { check(state in setOf("baseline", "patched")); "clear-wbi" }
            "wbi-restore" -> { check(state == "baseline" && image(true) == "baseline" && status == "zero" && wbi() != null); "restore-wbi" }
            else -> error("Unsupported action: $action")
        }
        check(android.os.SystemClock.elapsedRealtime() - start < 1_800_000L) { "Preflight expired" }
        if (action == "ap-full-uninstall" || action == "ap-purge") {
            check(old == null || current || PilotGuard.priorDso(ElfVerifier.sha256Hex(old))) { "Unknown DSO; refuse removal" }
        }
        val result = writer(mode)
        if (mode == "force-restore" && result["wbi_status"] != "clear") {
            log("[WARN] CP repair: WBI not clear; verify CP before WBI recovery")
        }
        if (result["wbi"] == "cleared") save("cleared.wbi", requireNotNull(wbi()))
        val target = when (mode) {
            "write", "apply", "pilot" -> "patched"
            "clear-wbi" -> state
            else -> "baseline"
        }
        check(image(cp) == target) { "Full image readback mismatch" }
        if (mode == "write" || mode == "pilot") check(dso().contentEquals(assets.pilotDso)) { "DSO readback mismatch" }
        if (action == "ap-full-uninstall") {
            val post = usb.pilotWriter(assets, false, "check") { file, data -> save("restore.post.$file", data) }
            PilotDiagnostics.requireInstallProbe(post, false, assets.ap.size)
            check(post["wbi_status"] == "zero" && dso().contentEquals(old)) { "AP restore post-check failed; do not reboot" }
            log(I18n.t("AP 已还原并复核，尚未删除 DSO 或机内备份。", "AP restored and verified. DSO and camera backup not purged."))
        }
        if (mode == "purge") {
            check(dso() == null && wbi() == null) { "Purge incomplete" }
            // Independent post-purge mount verification: the purge receipt alone cannot
            // prove /usr is read-only again. Uses a distinct archive prefix; the preflight
            // probe already owns check.result.
            val post = usb.pilotWriter(assets, false, "check") { file, data -> save("post.$file", data) }
            if (guide?.removing == true) {
                check(post["state"] == "baseline" && post["window_mask"] == "0x0" && post["wbi_status"] == "zero")
                usb.requireNoInstalledDso()
            }
            val postMount = PilotDiagnostics.writerMount(post)
            log("/usr: ${PilotDiagnostics.mountLabel(postMount)} · $postMount")
            check(postMount == "ro") { I18n.t("/usr 清理后仍未确认只读，保持供电，勿重启。", "/usr not verified read-only after purge. Keep power on; do not reboot.") }
        }
        if (mode == "force-restore") check(result["wbi_status"] == "clear") { "CP baseline verified; WBI recovery required before restart" }
        save("verified.txt", target.toByteArray())
    }
}
