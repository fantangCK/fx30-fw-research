package com.fx30.ramfx

import android.app.PendingIntent
import android.content.res.Configuration
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.hardware.usb.UsbDevice
import android.hardware.usb.UsbManager
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.provider.Settings
import android.view.WindowManager
import androidx.appcompat.app.AppCompatActivity
import androidx.activity.result.contract.ActivityResultContracts
import androidx.core.content.ContextCompat
import androidx.core.content.FileProvider
import androidx.lifecycle.lifecycleScope
import com.google.android.material.dialog.MaterialAlertDialogBuilder
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.async
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import kotlinx.coroutines.withTimeoutOrNull
import java.io.File
import java.io.IOException

class MainActivity : AppCompatActivity() {

    companion object {
        // One request per cold process. No Activity is retained across recreation.
        private val startupRelease by lazy {
            CoroutineScope(Dispatchers.IO).async { runCatching { UpdateChecker.fetchLatestRelease() } }
        }
        private var startupHandled = false // main thread only
        private const val ACTION_USB_PERMISSION = "com.fx30.ramfx.USB_PERMISSION"
    }

    private lateinit var usbManager: UsbManager
    private lateinit var ui: InstallerUi
    private var busy = false
    private var operation: OperationDialog? = null

    private fun showOperation(id: String) {
        operation?.dismiss()
        operation = OperationDialog(ui, operationTitle(id)).also { it.show() }
    }

    private fun finishOperation(success: Boolean, summary: String? = null, next: (() -> Unit)? = null) {
        runOnUiThread {
            operation?.finish(success, summary, next)
            setBusy(false)
        }
    }
    private var pendingPermDeviceId: Int? = null
    private var pendingPermDeferred: CompletableDeferred<Boolean>? = null
    private var pendingInstallPath: String? = null

    private val usbReceiver = object : BroadcastReceiver() {
        override fun onReceive(context: Context, intent: Intent) {
            when (intent.action) {
                ACTION_USB_PERMISSION -> {
                    val dev = extractUsbDevice(intent)
                    val granted = intent.getBooleanExtra(UsbManager.EXTRA_PERMISSION_GRANTED, false)
                    val wanted = pendingPermDeviceId
                    if (wanted != null && (dev == null || dev.deviceId == wanted)) {
                        pendingPermDeferred?.complete(granted)
                        pendingPermDeferred = null
                        pendingPermDeviceId = null
                    }
                    refreshUsbStatus()
                }
                UsbManager.ACTION_USB_DEVICE_ATTACHED,
                UsbManager.ACTION_USB_DEVICE_DETACHED -> {
                    refreshUsbStatus()
                }
            }
        }
    }

    @Suppress("DEPRECATION")
    private fun extractUsbDevice(intent: Intent): UsbDevice? {
        return if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            intent.getParcelableExtra(UsbManager.EXTRA_DEVICE, UsbDevice::class.java)
        } else {
            intent.getParcelableExtra(UsbManager.EXTRA_DEVICE)
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        delegate.localNightMode = getSharedPreferences("appearance",0).getInt("night",-1)
        super.onCreate(savedInstanceState)
        setContentView(R.layout.activity_main)

        usbManager = getSystemService(Context.USB_SERVICE) as UsbManager
        ui = InstallerUi(this, ::dispatchUi)
        if (!startupHandled) checkStartupRelease()
        val filter = IntentFilter().apply {
            addAction(ACTION_USB_PERMISSION)
            addAction(UsbManager.ACTION_USB_DEVICE_ATTACHED)
            addAction(UsbManager.ACTION_USB_DEVICE_DETACHED)
        }
        ContextCompat.registerReceiver(this, usbReceiver, filter, ContextCompat.RECEIVER_NOT_EXPORTED)

        appendLog("FX30 Installer ${BuildConfig.VERSION_NAME} (Android USB-OTG)")
        if (BuildConfig.RAMFX_LAB) {
            appendLog(I18n.t("本地测试版 · Still Fan + HS50 4:2:2 · 未经真机验收", "Local test build: Still Fan + HS50 4:2:2. Not camera-validated."))
        }
        appendLog(I18n.t("RAMFX v${BuildConfig.RAMFX_VERSION} 临时加载 · Pilot 持久写入 · FX30 6.01", "RAMFX v${BuildConfig.RAMFX_VERSION} temporary · Pilot persistent · FX30 6.01"))
        appendLog("--------------------------------------------------")
        refreshUsbStatus()
    }


    override fun onConfigurationChanged(newConfig: Configuration) {
        super.onConfigurationChanged(newConfig)
        if (::ui.isInitialized) ui.draw()
        operation?.redraw()
    }

    override fun onStop() {
        if (::ui.isInitialized) ui.saveHistory()
        super.onStop()
    }

    private fun dispatchUi(action: String) {
        if (action == "refresh") { refreshUsbStatus(); return }
        if (busy) return
        when (action) {
            "load" -> MaterialAlertDialogBuilder(this)
                .setTitle(I18n.t("一键安装 RAMFX · 临时加载", "Install RAMFX temporarily"))
                .setMessage(I18n.t("仅适用于 FX30 6.01，不写固件。\n\n1. 保持电池电量充足，关闭 USB 供电，用 OTG 数据线连接一台相机。\n2. 选择海量存储（MSC），手机每次弹出 USB 授权都点允许。\n3. 核验通过后自动临时加载。请勿拔线，等待最终结果。\n\n如已安装 Pilot 或上次恢复未完成，请取消并先检测 Pilot。", "FX30 6.01 only. RAM only, no firmware writes. Use a charged battery, disable USB power, connect one camera via OTG and select MSC. Allow each USB prompt. Loading starts after checks. Stay connected until the final result. If Pilot is installed or recovery is pending, cancel and check Pilot first."))
                .setNegativeButton(android.R.string.cancel,null)
                .setPositiveButton(I18n.t("开始临时加载", "Start temporary load")) { _, _ -> runLoadRamfx() }.show()
            "self" -> runOfflineSelfTest()
            "clean" -> runCleanScratch()
            "restore" -> runRestoreLooks()
            "update" -> runCheckUpdates()
            "msc" -> chooseMsc()
            "module-download" -> onlineModules()
            "guide" -> showPilotGuideDialog()
            "pilot-guide" -> startPilotGuide()
            "pilot-remove" -> MaterialAlertDialogBuilder(this)
                .setTitle(I18n.t("一键卸载 Pilot", "Uninstall Pilot"))
                .setMessage(I18n.t("请连接同一台 FX30 6.01，选择 MSC 并保持供电。先检测 AP、CP、两处 DSO、WBI 和 /usr。\n\n如已安装 CP，先还原 CP 并冷启动复检；再还原 AP。还原成功后需冷启动复检，另行确认删除框架和机内 WBI 备份。每一步均需确认。不会删除 SD 卡模块或手机备份。遇到异常保留现场。", "Connect the same FX30 6.01 in MSC and keep it powered. Check AP, CP, both DSOs, WBI and /usr first. Restore installed CP and recheck after a cold boot, then restore AP, cold boot, recheck and separately confirm removal of the framework and camera WBI backup. Each write requires confirmation. Card modules and phone backups are preserved."))
                .setNegativeButton(android.R.string.cancel,null)
                .setPositiveButton(I18n.t("先检测", "Check first")) { _, _ -> runPilotAction("all-check",PilotStep.REMOVE) }.show()
            "all-check", "ap-check", "cp-check", "doctor" -> runPilotAction(action)
            "ap-scratch", "ap-install", "cp-install", "ap-restore", "ap-purge", "ap-full-uninstall",
            "ap-legacy-purge", "ap-update-pilot", "wbi-clear", "wbi-restore", "cp-restore", "cp-repair-restore" -> confirmPilotWrite(action)
        }
    }

    private fun showPilotGuideDialog() {
        MaterialAlertDialogBuilder(this)
            .setTitle("Pilot · FX30 6.01")
            .setMessage(I18n.t(
                "测试版，未完成真机验收。保持供电，USB 设为 MSC。先离线核验并检查 AP，仅原厂且无 DSO 时首次安装。写入前自动备份至应用私有目录，卸载应用会删除备份。\n\nAP 成功后关机拔电池至少 10 秒，冷启动后重新检查 AP 和 DSO。需要 CP 时再检查 CP，WBI 非零时先按提示清理。CP 写后再次冷启动并复核。AP 卸载不还原 CP。\n\n异常时保持供电，保留日志，不要盲目重试。",
                "Experimental. Keep power connected and use MSC. Verify offline, then check AP. Install only on stock AP without DSO. App-private backups are deleted on uninstall. After success cold boot (battery out 10s), then verify AP and DSO before optional CP. Check WBI before CP; cold boot and recheck afterwards. AP removal does not restore CP. On failure preserve power and logs; do not retry blindly."))
            .setPositiveButton(I18n.t("我已了解", "I understand"), null)
            .show()
    }

    private var manageOnly = false
    private val mscPicker = registerForActivityResult(ActivityResultContracts.OpenDocumentTree()) { uri ->
        if (uri != null && !busy) inspectMsc(uri)
    }

    private fun cardProblem(e: Exception) {
        appendLog("[SD] ${e.message}")
        if (isFinishing || isDestroyed) return
        MaterialAlertDialogBuilder(this).setTitle(I18n.t("未开始部署", "Deployment not started"))
            .setMessage(e.message.orEmpty() + I18n.t("\n\n请确认读卡器已接入手机，选择含 DCIM 的 SD 卡根目录。遇到残留或备份冲突，请保留文件并查看日志。", "\n\nConnect the reader and select the SD card root containing DCIM. Preserve existing files on conflicts and review logs."))
            .setPositiveButton(android.R.string.ok, null).show()
    }

    private var imported: ModulePack.Imported? = null
    private val moduleImport = registerForActivityResult(ActivityResultContracts.OpenMultipleDocuments()) { uris ->
        if (uris.isEmpty() || busy) return@registerForActivityResult
        imported = null
        setBusy(true)
        lifecycleScope.launch {
            try {
                imported = withContext(Dispatchers.IO) {
                    require(uris.size <= 64)
                    val column = android.provider.OpenableColumns.DISPLAY_NAME
                    val names = uris.map { uri ->
                        requireNotNull(contentResolver.query(uri,arrayOf(column),null,null,null)).use {
                            require(it.moveToFirst()); requireNotNull(it.getString(it.getColumnIndexOrThrow(column)))
                        }
                    }
                    ModulePack.readLocal(names) { requireNotNull(contentResolver.openInputStream(uris[it])) }
                }
                appendLog("[SD] SHA-256: ${imported?.digest}")
            } catch (e: Exception) {
                ui.details(I18n.t("模块导入失败，未写卡", "Import failed. No card writes."), e.message.orEmpty())
            } finally { setBusy(false) }
            if (imported != null) chooseMsc()
        }
    }

    private fun onlineModules() {
        if (busy) return
        setBusy(true)
        lifecycleScope.launch {
            try {
                val packs = withContext(Dispatchers.IO) { OnlineModules.list(UpdateChecker.releases()) }
                if (packs.isEmpty()) {
                    MaterialAlertDialogBuilder(this@MainActivity)
                        .setTitle(I18n.t("暂无在线模块包", "No online module packs"))
                        .setMessage(I18n.t("最近 30 条 GitHub 发布中未找到 FX30 6.01 正式模块 ZIP。仍可导入本地包。", "No stable FX30 6.01 module ZIP in the last 30 releases. You can still import a local ZIP."))
                        .setPositiveButton(I18n.t("模组管理", "Manage modules")) { _,_ -> chooseMsc() }
                        .setNegativeButton(android.R.string.cancel,null).show()
                } else {
                    val labels = packs.map { "${it.release.name.ifBlank { it.release.tagName }}\n${it.asset.name} · ${(it.asset.size+1023)/1024} KiB" }
                    MaterialAlertDialogBuilder(this@MainActivity)
                        .setTitle(I18n.t("选择模块包 · FX30 6.01", "Choose modules · FX30 6.01"))
                        .setItems(labels.toTypedArray()) { _,i -> downloadModules(packs[i]) }
                        .setNegativeButton(android.R.string.cancel,null).show()
                }
            } catch (e: kotlinx.coroutines.CancellationException) { throw e }
            catch (e: Exception) { ui.details(I18n.t("GitHub 查询失败，未写卡", "GitHub unavailable, no writes"),e.message.orEmpty()) }
            finally { setBusy(false) }
        }
    }

    private fun downloadModules(pack: OnlineModules.Pack) {
        if (busy) return
        setBusy(true)
        imported = null
        val dialog = MaterialAlertDialogBuilder(this).setTitle(I18n.t("下载并校验模块包", "Downloading and verifying"))
            .setMessage(pack.asset.name).setCancelable(false).show()
        lifecycleScope.launch {
            try {
                val verified = withContext(Dispatchers.IO) {
                    var last = -1
                    OnlineModules.download(pack,cacheDir) { bytes,total ->
                        val percent = (bytes*100/total).toInt()
                        if (percent != last) {
                            last = percent
                            runOnUiThread { if (dialog.isShowing) dialog.setMessage("${pack.asset.name}\n$percent%") }
                        }
                    }
                }
                imported = verified
                appendLog("[GitHub] ${pack.asset.name} · SHA-256 ${verified.digest}")
            } catch (e: kotlinx.coroutines.CancellationException) { throw e }
            catch (e: Exception) { ui.details(I18n.t("模块下载或校验失败，未写卡", "Module download or verification failed, no writes"),e.message.orEmpty()) }
            finally { dialog.dismiss(); setBusy(false) }
            if (imported != null && !isFinishing && !isDestroyed) chooseMsc()
        }
    }

    private fun chooseMsc() {
        if (busy) return
        val volumes = MscModules.mountedCards(this)
        val rw = volumes.count { it.state == android.os.Environment.MEDIA_MOUNTED }
        val ro = volumes.count { it.state == android.os.Environment.MEDIA_MOUNTED_READ_ONLY }
        val status = I18n.t("可写移动卷：$rw · 只读：$ro", "Writable removable volumes: $rw · Read-only: $ro")
        val hint = I18n.t(
            "固件操作完成且无恢复警告后，关闭相机，取出 SD 卡，插入读卡器并通过 OTG 接入手机。无需连接相机。",
            "After firmware work finishes with no recovery warning, power off the camera. Insert its SD card into an OTG reader connected to this phone. No camera connection required.") + "\n\n" + when {
            rw > 0 -> I18n.t("选择含 DCIM 的 SD 卡根目录。确认后同步 /pilot/，备份旧目录并读回核验。", "Select the card root containing DCIM. Confirm to sync /pilot/, back up the old folder and verify by reading back.")
            ro > 0 -> I18n.t("仅检测到只读卷。检查 SD 卡锁定开关和读卡器，再重新检测。", "Only read-only storage found. Check the card lock and reader, then refresh.")
            else -> I18n.t("等系统文件管理器显示 SD 卡后点重新检测。若提示格式化，请取消。", "Refresh once Android Files shows the card. Cancel any format prompt.")
        }
        appendLog("[SD] $status · ${volumes.map { it.state }}")
        val pack = imported
        val info = if (pack == null) I18n.t("直接复制或删除 .so 后，先扫描 SD 卡，确认启动清单再开机。", "After copying or deleting .so files, scan and apply startup changes before boot.") else
            "FX30 6.01 · ${ModulePack.binaries(pack.files).size} modules\nSHA-256: ${pack.digest}\n" +
            I18n.t("请核对来源与发布摘要，预览前不会写入。", "Check source and digest before proceeding.")
        fun pick(only: Boolean) {
            manageOnly = only
            try { mscPicker.launch(null) } catch (e: Exception) { cardProblem(e) }
        }
        MaterialAlertDialogBuilder(this).setTitle(I18n.t("模块管理 · OTG 读卡器", "Modules · OTG reader"))
            .setMessage("$info\n\n$status\n\n$hint")
            .setNegativeButton(I18n.t("扫描 SD 卡", "Scan card")) { _,_ -> pick(true) }
            .setNeutralButton(I18n.t("导入 SO / ZIP","SO / ZIP")) { _, _ ->
                try { moduleImport.launch(arrayOf("*/*")) }
                catch (e: Exception) { cardProblem(e) }
            }
            .setPositiveButton(if (pack == null) I18n.t("重新检测", "Refresh") else I18n.t("对比更新", "Compare")) { _, _ ->
                if (pack == null) chooseMsc() else pick(false)
            }.show()
    }

    private fun inspectMsc(uri: Uri) {
        setBusy(true)
        lifecycleScope.launch {
            try {
                val card = MscModules(this@MainActivity, uri, ::appendLog)
                val pack = if (manageOnly) null else requireNotNull(imported).files
                val draft = withContext(Dispatchers.IO) { card.inspect(pack) }
                showModuleChoices(draft) { reviewModules(card,draft) }
            } catch (e: Exception) { cardProblem(e) }
            finally { setBusy(false) }
        }
    }

    private fun reviewModules(card: MscModules, draft: ModuleChoices) {
        setBusy(true)
        lifecycleScope.launch {
            try {
                val summary = withContext(Dispatchers.IO) { card.preview(draft) }
                appendLog(summary)
                val dialog = MaterialAlertDialogBuilder(this@MainActivity)
                    .setTitle(if (card.hasChanges) I18n.t("确认模组变更", "Review changes") else I18n.t("未写入", "No writes"))
                    .setMessage(summary + I18n.t("\n\n仅用于已安装 Pilot 的 FX30 6.01。写入时请勿拔卡。", "\n\nFX30 6.01 with Pilot only. Keep the card connected."))
                    .setNegativeButton(android.R.string.cancel,null)
                    .setNeutralButton(I18n.t("返回调整","Edit")) { _,_ -> showModuleChoices(draft) { reviewModules(card,draft) } }
                if (card.hasChanges) dialog.setPositiveButton(I18n.t("备份并应用", "Back up & apply")) { _,_ -> deployMsc(card) }
                dialog.show()
            } catch (e: Exception) { cardProblem(e) }
            finally { setBusy(false) }
        }
    }

    private fun deployMsc(card: MscModules) {
        if (busy) return
        showOperation("msc")
        setBusy(true)
        lifecycleScope.launch {
            var ok = false
            var result: String? = null
            try {
                withContext(Dispatchers.IO) { card.deploy() }
                ok = true
                result = I18n.t("模块读回通过。请在手机上安全弹出 SD 卡，装回关机的相机，再开机检查 Pilot 菜单。", "Modules verified. Safely eject the card and insert it into the powered-off camera. Start it and check Pilot.")
                appendLog(I18n.t("请先在手机上安全弹出 SD 卡，装回关机的相机，再开机检查 Pilot 菜单。", "Safely eject, insert into the powered-off camera and check Pilot at startup."))
            } catch (e: Exception) {
                result = I18n.t("请检查暂存目录与备份，勿盲目重试", "Inspect staging and backup before retrying")
                appendLog("[SD] ${e.message} · $result")
            } finally { finishOperation(ok, result) }
        }
    }

    private fun startPilotGuide() {
        MaterialAlertDialogBuilder(this).setTitle(I18n.t("一键安装 Pilot · FX30 6.01", "Install Pilot · FX30 6.01"))
            .setMessage(I18n.t("1. 保持供电，用 OTG 数据线连接一台相机，USB 选择海量存储（MSC）。\n2. 每次弹出 USB 授权都点允许。先核验安装包和 AP、CP，再决定下一步。\n3. AP 和可选 CP 分别确认写入，成功后按提示冷启动并复检。最后用 OTG 读卡器将 SD 卡接入手机，导入独立模块 ZIP 并分析差异。\n\n测试版。出现异常请保持供电，不要拔线或重试。",
                "Keep one FX30 powered and connect by OTG in MSC mode. Allow each USB prompt. Verify the package and camera first. AP and optional CP require separate confirmation and cold-boot checks, then import the module ZIP and analyze the card using an OTG reader. Experimental: on errors keep power and USB connected; do not retry."))
            .setNegativeButton(android.R.string.cancel,null)
            .setPositiveButton(I18n.t("开始检测", "Start checks")) { _, _ -> runPilotAction("all-check", PilotStep.START) }.show()
    }

    private fun guideNext(choice: PilotChoice, step: PilotStep) {
        if (busy || isFinishing || isDestroyed) return
        when (choice) {
            PilotChoice.AP -> confirmPilotWrite("ap-install", step)
            PilotChoice.CARD -> chooseMsc()
            PilotChoice.OPTIONAL_CP -> MaterialAlertDialogBuilder(this)
                .setTitle(I18n.t("AP 和框架已核验", "AP and framework verified"))
                .setMessage(I18n.t("CP 仍为原厂。仅在需要 CP 功能且已完成 AP 冷启动时选择安装，否则可跳过，改用手机读卡器部署模块。", "CP is stock. Install only if needed and after an AP cold boot, or skip to card modules."))
                .setNegativeButton(android.R.string.cancel,null)
                .setNeutralButton(I18n.t("跳过 CP", "Skip CP")) { _, _ -> chooseMsc() }
                .setPositiveButton(I18n.t("安装 CP", "Install CP")) { _, _ -> confirmPilotWrite("cp-install", step) }.show()
            PilotChoice.REMOVE_CP -> confirmPilotWrite("cp-restore", step)
            PilotChoice.PURGE -> confirmPilotWrite("ap-purge", step)
            PilotChoice.REMOVE_AP -> confirmPilotWrite("ap-full-uninstall", step)
            PilotChoice.STOCK, PilotChoice.STOP -> Unit
        }
    }

    private fun guideRecheck(step: PilotStep) {
        if (busy || isFinishing || isDestroyed) return
        MaterialAlertDialogBuilder(this).setTitle(I18n.t("冷启动后复检", "Cold boot and verify"))
            .setMessage(I18n.t("本阶段写入和读回成功。请断开 USB、关机，取出电池至少 10 秒，再装回开机。将同一台相机重新连接 MSC 后点复检。手机无法自动判断是否已冷启动。", "Write and readback succeeded. Disconnect USB, power off, remove the battery for at least 10 seconds, then power up and reconnect the same camera in MSC. Confirm only after this manual cold boot."))
            .setNegativeButton(I18n.t("稍后复检", "Later"), null)
            .setPositiveButton(I18n.t("已冷启动，复检", "Recheck now")) { _, _ -> runPilotAction("all-check",step) }.show()
    }

    private fun confirmPilotWrite(action: String, guide: PilotStep? = null) {
        val text = when (action) {
            "cp-restore" -> I18n.t("将还原 CP 原厂镜像，不修改 AP。保持供电和 USB 连接。成功后需冷启动并复检。", "Restore stock CP without changing AP. Keep power and USB connected. Cold boot and recheck after success.")
            "cp-repair-restore" -> I18n.t("仅用于 CP 窗口损坏。紧急修复可能在 WBI 未清除时执行；必须先核对 CP 读回和 WBI，不能盲目断电。", "Emergency CP window repair can run with uncleared WBI. Verify CP and WBI before power-off.")
            "wbi-restore" -> I18n.t("将恢复机身保存的 WBI2 头。仅当 AP、CP 均为原厂且备份属于当前固件时继续。", "Restore the on-camera WBI2 header only for matching stock AP and CP.")
            "ap-install" -> I18n.t("这将直接写入 FX30 6.01 AP 固件并清理 WBI2。写入期间不要断开 USB 或关机。", "This directly writes FX30 6.01 AP firmware and clears WBI2. Do not disconnect USB or power off during the write.")
            "cp-install" -> I18n.t("这将直接写入 FX30 6.01 CP 固件。写入期间不要断开 USB 或关机。", "This directly writes FX30 6.01 CP firmware. Do not disconnect USB or power off during the write.")
            "ap-full-uninstall" -> I18n.t("此步只还原 AP，不删除 DSO 或备份。成功后需冷启动复检，再单独确认清理。确认已有备份且相机保持供电。", "Restore AP only. After success, cold boot and recheck before confirming purge separately. Confirm backups exist and keep the camera powered.")
            "ap-scratch" -> I18n.t("先备份再核验。更新残留仅接受单独成功回执或完整 5 件套，须确认 AP、CP、已安装核心和 /usr 只读。卸载残留仅在恢复原厂且无常驻核心后处理。未知文件保留。不会删除常驻 DSO、机内备份或卡上模块。", "Archive and verify first. For updates, only a success receipt or its exact five-file set is eligible after image, core and read-only mount checks. Removal cleanup requires stock images and no core. Unknown files, installed DSO, backups and card modules are preserved.")
            "ap-purge" -> I18n.t("这将删除 Pilot 持久化 DSO 和设备端备份，不还原 AP 窗口。仅在还原成功后已冷启动、无失败警告且 AP、CP 均为原厂时确认。", "This removes the persistent Pilot DSO and device backup without restoring AP windows. Confirm a successful restore, a subsequent cold boot, no failure warnings and stock AP and CP.")
            "ap-legacy-purge" -> I18n.t("仅用于原厂 AP、无常驻 DSO、机内 WBI 备份不存在，且 /usr/lib/pilot.so 为已识别旧版 Pilot 残留的相机。将用上游默认路径 writer 执行 purge：先核验镜像与 WBI，再删除该文件并恢复 /usr 只读；不改 appFw 窗口。", "Only for stock AP with no resident DSO, no on-camera WBI backup, and a recognized legacy /usr/lib/pilot.so. Runs the upstream default-path writer purge: verifies image and WBI, deletes the file and restores /usr read-only. appFw windows are not modified.")
            "ap-update-pilot" -> I18n.t("这将只更新 /usr/lib/pilot_fx30.so，不重写 appFw.so 窗口。确认 AP 已安装且相机保持供电。", "This updates only /usr/lib/pilot_fx30.so without rewriting appFw.so windows. Confirm AP is installed and keep the camera powered.")
            else -> I18n.t("这是 Pilot 恢复/WBI 操作。保持 USB 连接，完成后按日志要求冷启动并再次检查。", "This is a Pilot restore/WBI operation. Keep USB connected, then cold boot and re-check as instructed.")
        }
        MaterialAlertDialogBuilder(this)
            .setTitle(if (action == "ap-scratch") operationTitle(action) else I18n.t("确认 Pilot 持久化写入", "Confirm persistent Pilot write"))
            .setMessage(text)
            .setNegativeButton(I18n.t("取消", "Cancel"), null)
            .setPositiveButton(if (action == "ap-scratch") I18n.t("核验并清理", "Verify and clear") else I18n.t("继续写入", "Write now")) { _, _ -> runPilotAction(action, guide) }
            .show()
    }

    private fun guideFailure(e: Exception): String {
        val detail = e.message.orEmpty()
        val hint = when {
            detail.startsWith("等待 MSC 超时") || detail.startsWith("MSC timeout") -> I18n.t("本步未连接。请检查 OTG 数据线，并将相机 USB 设为海量存储。", "Not connected. Check OTG and choose mass storage on the camera.")
            detail.contains("权限被拒绝") || detail.contains("USB permission denied") -> I18n.t("请在手机上允许相机的 USB 授权。服务模式可能需要第二次授权。", "Allow USB access. Service mode may request a second permission.")
            else -> I18n.t("已停止。保持供电，勿重启或重复操作。请复制日志。", "Stopped. Keep power on. Do not reboot or retry. Copy logs.")
        }
        return hint + "\n" + detail.take(145)
    }

    private suspend fun awaitCheckDevice(): Int? = withContext(Dispatchers.Main) {
        var cancelled = false
        val deadline = android.os.SystemClock.elapsedRealtime() + 90_000L
        var shown = -1
        var previous = ""
        try {
            while (!cancelled) {
                val devices = usbManager.deviceList.values
                val cameras = devices.filter { it.vendorId == SonyUsbSession.SONY_VID }
                val inventory = devices.map { "%04X:%04X".format(it.vendorId, it.productId) }.sorted().joinToString().ifEmpty {
                    I18n.t("Android 未枚举到 USB 设备，请检查手机 OTG、数据线及相机 USB 模式", "No USB device. Check OTG, data cable and USB mode.")
                }
                if (inventory != previous) {
                    appendLog("[USB] $inventory")
                    previous = inventory
                    refreshUsbStatus()
                }
                if (PilotChecks.ready(cameras.map { it.productId }, allowService = false)) {
                    return@withContext cameras.single { SonyUsbSession.isMscPid(it.productId) }.deviceId
                }
                val left = ((deadline - android.os.SystemClock.elapsedRealtime() + 999) / 1000).toInt()
                check(left > 0) { I18n.t("等待 MSC 超时，请确认 USB 连接模式和 OTG 线", "MSC timeout. Check USB mode and OTG cable.") }
                if (shown != left) {
                    if (shown < 0) appendLog(I18n.t("等待相机进入 MSC，连接后自动检测…", "Waiting for MSC before checking…"))
                    operation?.waitingForMsc(I18n.t("等待相机进入 MSC · 剩余 $left 秒", "Waiting for MSC · $left s")) { cancelled = true }
                    shown = left
                }
                kotlinx.coroutines.delay(350)
            }
            null
        } finally { operation?.waitingForMsc() }
    }

    private fun runPilotAction(action: String, guide: PilotStep? = null) {
        if (busy) return
        ui.begin(action)
        showOperation(action)
        var next: (() -> Unit)? = null
        setBusy(true)
        lifecycleScope.launch(Dispatchers.IO) {
            var success = false
            var summary: String? = null
            val session = SonyUsbSession(usbManager, ::requestUsbPermissionAwait, ::appendLog)
            try {
                appendLog("\n=== PILOT $action (Android direct) ===")
                val assets = PilotAssets(this@MainActivity)
                appendLog("[OK] FX30 6.01 · AP/CP writers + plans + map + DSO SHA-256")
                if (action == "doctor") { success = true; return@launch }
                val checks = PilotChecks.components(action)
                val reports = mutableListOf<CheckReport>()
                if (guide != null) appendLog(I18n.t("请在手机上允许 USB 访问；连接切换期间请勿拔线。", "Allow USB access on the phone. Stay connected during mode changes."))
                if (checks.isNotEmpty() || action in setOf("ap-scratch", "ap-update-pilot") || guide != null) {
                    val device = awaitCheckDevice()
                    if (device == null) {
                        summary = I18n.t("已取消等待，未连接相机", "Cancelled before connecting")
                        appendLog(summary)
                        return@launch
                    }
                    session.connect(checkDeviceId = device)
                } else session.connect()
                PilotRun(session, assets, noBackupFilesDir, ::appendLog) { report ->
                    reports.add(report)
                    runOnUiThread { ui.checked(report) }
                }.run(action, guide)
                if (checks.isNotEmpty()) {
                    check(reports.map { it.cp } == checks)
                    val states = reports.joinToString(" · ") {
                        val part = if (it.cp) "CP" else "AP"
                        val state = when (it.state) {
                            "patched" -> I18n.t("已安装", "Installed")
                            "baseline" -> I18n.t("原厂", "Stock")
                            else -> it.state
                        }
                        "$part $state"
                    }
                    val issues = if (guide?.removing == true)
                        reports.mapNotNull { PilotChecks.forRemoval(it, guide == PilotStep.AP_RESTORED) }.distinct()
                    else reports.mapNotNull(PilotChecks::issue).distinct()
                    summary = if (issues.isEmpty()) states else "$states · ${issues.joinToString()}"
                    if (guide != null) {
                        val choice = PilotGuide.choose(guide, reports)
                        val coldBootRecovery = PilotChecks.coldBootRecovery(reports)
                        val hint = if (guide == PilotStep.START && PilotGuide.canUpdate(reports))
                            I18n.t("已安装旧版核心。请在 AP 中选择「更新 Pilot 框架」，无需重新安装。", "Previous core detected. Select Update DSO under AP instead of reinstalling.")
                        else if (coldBootRecovery) I18n.t("卸载主体已完成。不要再重复一键检测：残留的 libJit.so 可能在每次进入服务模式时重复执行 purge。先正常关机并取电池冷启动；再连接相机，在「安装与恢复」执行「核验并清理 AP 临时文件」。不要在开机状态拔电池。", "Uninstall is effectively complete. Do not repeat checks: leftover libJit.so may rerun purge whenever service mode starts. Power off normally and cold boot with the battery removed; then reconnect and run Verify and clear AP staging. Never remove the battery while powered on.") else when (choice) {
                            PilotChoice.AP -> I18n.t("下一步：确认安装 AP", "Next: confirm AP installation")
                            PilotChoice.OPTIONAL_CP -> I18n.t("下一步：选择是否安装 CP", "Next: choose optional CP")
                            PilotChoice.CARD -> I18n.t("无需重复写入。下一步：OTG 读卡器部署", "No firmware write needed. Next: card modules")
                            PilotChoice.REMOVE_CP -> I18n.t("下一步：确认还原 CP。AP 暂不变。", "Next: confirm CP restore. AP remains installed.")
                            PilotChoice.REMOVE_AP -> I18n.t("CP 已是原厂。下一步：确认卸载 AP。", "CP is stock. Next: confirm AP removal.")
                            PilotChoice.PURGE -> I18n.t("AP、CP 已复检，下一步：确认删除 DSO 和机内备份。", "AP and CP verified. Next: confirm DSO and backup removal.")
                            PilotChoice.STOCK -> I18n.t("已核验原厂镜像，无 Pilot 框架残留。SD 卡和手机备份未改动。", "Stock images verified. No Pilot framework found. Card and phone backups unchanged.")
                            PilotChoice.STOP -> I18n.t("状态不符或核验不完整。保持供电，勿重启，复制日志排查。", "Unexpected or incomplete state. Keep power on, do not reboot. Copy logs.")
                        }
                        summary = "$summary\n$hint"
                        if (choice == PilotChoice.STOP) { appendLog("[WARN] $summary"); return@launch }
                        if (choice != PilotChoice.STOCK) next = { guideNext(choice, guide) }
                    }
                    if (issues.isNotEmpty()) { appendLog("[WARN] $summary"); return@launch }
                } else if (guide != null) {
                    val stage = when (action) {
                        "ap-install" -> PilotStep.AFTER_AP
                        "cp-install" -> PilotStep.AFTER_CP
                        "cp-restore" -> PilotStep.CP_REMOVED
                        "ap-full-uninstall" -> PilotStep.AP_RESTORED
                        "ap-purge" -> PilotStep.AP_REMOVED
                        else -> error("Unknown guide step")
                    }
                    summary = if (stage == PilotStep.AP_RESTORED) I18n.t("AP 已还原，卸载未完成。冷启动复检后再确认清理。", "AP restored; removal incomplete. Cold boot and recheck before purge.") else I18n.t("写入和读回成功。下一步：冷启动并复检。", "Readback verified. Next: cold boot and recheck.")
                    next = { guideRecheck(stage) }
                }
                appendLog("[OK] $action")
                if (guide == null && action != "ap-scratch" && action != "ap-legacy-purge" && !action.endsWith("-check")) appendLog(I18n.t("请断开 USB、关机拔电池至少 10 秒，冷启动后重新检查。", "Disconnect, power off, remove battery for 10s, cold boot and check again."))
                success = true
            } catch (e: Exception) {
                summary = if (guide == null) null else guideFailure(e)
                runOnUiThread { ui.failed(action, e.message ?: action) }
                appendLog(I18n.t("[失败] Pilot $action：${e.message}。若写入状态不明，请保持供电并保留日志。", "[FAIL] Pilot $action: ${e.message}"))
            } finally {
                try { session.close() } catch (e: Exception) {
                    success = false
                    summary = guideFailure(e)
                    appendLog("[FAIL] USB: ${e.message}")
                }
                finishOperation(success, summary, next)
                runOnUiThread { refreshUsbStatus() }
            }
        }
    }

    override fun onResume() {
        super.onResume()
        refreshUsbStatus()
        val prefs = getSharedPreferences("update_install", Context.MODE_PRIVATE)
        val path = pendingInstallPath ?: prefs.getString("pendingInstallPath", null)
        if (path != null && (Build.VERSION.SDK_INT < Build.VERSION_CODES.O || packageManager.canRequestPackageInstalls())) {
            pendingInstallPath = null
            prefs.edit().remove("pendingInstallPath").apply()
            val file = File(path)
            if (file.exists()) promptInstall(file)
        }
    }

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        refreshUsbStatus()
    }

    override fun onDestroy() {
        operation?.dismiss()
        operation = null
        super.onDestroy()
        try {
            unregisterReceiver(usbReceiver)
        } catch (_: Exception) {
        }
    }

    private fun refreshUsbStatus() {
        val sony = usbManager.deviceList.values.filter { it.vendorId == SonyUsbSession.SONY_VID }
        val svc = sony.firstOrNull { it.productId == SonyUsbSession.SVC_PID }
        val msc = sony.firstOrNull { SonyUsbSession.isMscPid(it.productId) }
        ui.connection(when {
            svc != null -> "USB · Service"
            msc != null -> "MSC · %04X".format(msc.productId)
            sony.isNotEmpty() -> "Sony · %04X".format(sony.first().productId)
            else -> ""
        }, (svc ?: msc)?.deviceId)
    }

    private fun appendLog(line: String) {
        runOnUiThread {
            ui.append(line); operation?.append(line)
            if (line.matches(Regex("^\\[[1-5]/5].*"))) operation?.stage(line)
        }
    }

    private fun setBusy(active: Boolean) {
        runOnUiThread {
            busy = active
            ui.busy(active)
            if (active) {
                window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
            } else {
                window.clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
                window.decorView.post { maybePromptUpdate() }
            }
        }
    }

    private suspend fun requestUsbPermissionAwait(device: UsbDevice): Boolean {
        if (usbManager.hasPermission(device)) return true
        val deferred = CompletableDeferred<Boolean>()
        withContext(Dispatchers.Main) {
            pendingPermDeviceId = device.deviceId
            pendingPermDeferred = deferred
            val intent = Intent(ACTION_USB_PERMISSION).setPackage(packageName)
            val flags = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
                PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_MUTABLE
            } else {
                PendingIntent.FLAG_UPDATE_CURRENT
            }
            val pi = PendingIntent.getBroadcast(this@MainActivity, device.deviceId, intent, flags)
            usbManager.requestPermission(device, pi)
        }
        return withTimeoutOrNull(35_000L) { deferred.await() } ?: false
    }

    private fun runOfflineSelfTest() {
        if (busy) return
        showOperation("self")
        setBusy(true)
        lifecycleScope.launch(Dispatchers.IO) {
            var success = false
            try {
                appendLog("\n" + I18n.t("=== 离线自检（无 USB 操作） ===", "=== OFFLINE SELF-TEST (0 USB CALLS) ==="))
                val pkg = loadFormalPackage(verbose = true)
                appendLog(
                    I18n.t(
                        "[OK] 分包完整：${pkg.parts.size} 分块 + 触发库，与 Windows 发布版一致",
                        "[OK] package intact: ${pkg.parts.size} parts + trigger, matching the Windows release"
                    )
                )
                val h = SonySenserCrypto.sha1Faulty("test".toByteArray(Charsets.US_ASCII))
                appendLog(
                    I18n.t(
                        "[OK] 认证加密组件就绪（sha1Faulty=${h.size}B，密钥 3x512B SHA1 + 3x512B SHA256）",
                        "[OK] Senser crypto ready (sha1Faulty=${h.size}B, keys 3x512B SHA1 + 3x512B SHA256)"
                    )
                )
                appendLog(I18n.t("=== 自检通过 ===", "=== SELF-TEST PASSED ==="))
                success = true
            } catch (e: Exception) {
                appendLog(I18n.t("[失败] 自检未通过：${e.message}", "[FAIL] self-test failed: ${e.message}"))
            } finally {
                finishOperation(success)
            }
        }
    }

    private val installedVersion get() = "${BuildConfig.VERSION_NAME} · Build ${BuildConfig.VERSION_CODE}"
    private fun releaseLabel(release: UpdateRelease) = release.tagName +
        (UpdateChecker.remoteBuild(release)?.let { " · Build $it" } ?: "")

    private var pendingRelease: UpdateRelease? = null
    private fun checkStartupRelease() {
        lifecycleScope.launch {
            val result = startupRelease.await()
            if (startupHandled || isDestroyed || isFinishing) return@launch
            val release = result.getOrNull()
            val newer = release != null && release.apkAssets().isNotEmpty() && runCatching {
                UpdateChecker.compareRelease(release,BuildConfig.VERSION_NAME,BuildConfig.VERSION_CODE) > 0
            }.getOrDefault(false)
            if (release != null && newer) {
                pendingRelease = release
                maybePromptUpdate()
            } else {
                startupHandled = true
                val status = if (release == null) I18n.t("暂时无法检查，可手动重试", "Unavailable, retry manually")
                    else releaseLabel(release)
                if (!busy) appendLog("[GitHub] $installedVersion → $status")
            }
        }
    }

    override fun onWindowFocusChanged(hasFocus: Boolean) {
        super.onWindowFocusChanged(hasFocus)
        if (hasFocus) maybePromptUpdate()
    }

    private fun maybePromptUpdate() {
        val release = pendingRelease ?: return
        if (startupHandled || busy || isFinishing || isDestroyed || !hasWindowFocus() ||
            !lifecycle.currentState.isAtLeast(androidx.lifecycle.Lifecycle.State.RESUMED) ||
            pendingInstallPath != null) return
        pendingRelease = null
        startupHandled = true
        showUpdateDialog(release,1)
    }

    private fun runCheckUpdates() {
        if (busy) return
        startupHandled = true
        pendingRelease = null
        val inFlight = startupRelease.takeUnless { it.isCompleted }
        setBusy(true)
        lifecycleScope.launch(Dispatchers.IO) {
            try {
                appendLog("\n" + I18n.t("=== 检查 GitHub 更新 ===", "=== CHECKING GITHUB UPDATES ==="))
                val release = inFlight?.await()?.getOrThrow() ?: UpdateChecker.fetchLatestRelease()
                val comparison = UpdateChecker.compareRelease(release, BuildConfig.VERSION_NAME, BuildConfig.VERSION_CODE)
                appendLog(
                    I18n.t(
                        "当前版本 $installedVersion；GitHub 最新 ${releaseLabel(release)}",
                        "current $installedVersion; latest on GitHub ${releaseLabel(release)}"
                    )
                )
                appendLog(
                    when {
                        comparison > 0 -> I18n.t("[OK] 发现新版本：${releaseLabel(release)}", "[OK] update available: ${releaseLabel(release)}")
                        comparison == 0 -> I18n.t("[OK] 已是最新版本；仍可选择重新下载。", "[OK] already up to date; you can still download it again.")
                        else -> I18n.t("[OK] 当前版本高于 GitHub 最新 release。", "[OK] current version is newer than the latest GitHub release.")
                    }
                )
                withContext(Dispatchers.Main) { showUpdateDialog(release, comparison) }
            } catch (e: Exception) {
                appendLog(I18n.t("[失败] 检查更新失败：${e.message}", "[FAIL] update check failed: ${e.message}"))
            } finally {
                setBusy(false)
            }
        }
    }

    private fun showUpdateDialog(release: UpdateRelease, comparison: Int, selectedApk: UpdateAsset? = null) {
        val apk = selectedApk ?: run {
            val apks = release.apkAssets()
            if (apks.isEmpty()) {
                appendLog(I18n.t("[失败] GitHub release 中没有 APK 资产。", "[FAIL] no APK asset in the GitHub release."))
                return
            }
            if (apks.size > 1) {
                showApkPicker(release, comparison, apks)
                return
            }
            apks.single()
        }
        val notes = release.body.trim().ifBlank {
            I18n.t("此 release 没有填写更新说明。", "This release has no notes.")
        }.take(1400)
        val status = when {
            comparison > 0 -> I18n.t("发现新版本", "Update available")
            comparison == 0 -> I18n.t("已是最新", "Already up to date")
            else -> I18n.t("当前版本更新", "Current version is newer")
        }
        val message = I18n.t(
            "当前：$installedVersion\n最新：${releaseLabel(release)}\n文件：${apk.name}（${apk.size / 1024 / 1024} MB）\n\n$notes",
            "Current: $installedVersion\nLatest: ${releaseLabel(release)}\nFile: ${apk.name} (${apk.size / 1024 / 1024} MB)\n\n$notes"
        )
        MaterialAlertDialogBuilder(this)
            .setTitle(I18n.t("获取更新 · $status", "Get updates · $status"))
            .setMessage(message)
            .setPositiveButton(
                when {
                    comparison > 0 -> I18n.t("下载更新", "Download update")
                    comparison == 0 -> I18n.t("重新下载", "Download again")
                    else -> I18n.t("仍下载 GitHub 版", "Download GitHub build anyway")
                }
            ) { _, _ -> runDownloadUpdate(release, apk) }
            .setNeutralButton(I18n.t("查看发布页", "Open release page")) { _, _ -> openReleasePage(release) }
            .setNegativeButton(I18n.t("取消", "Cancel"), null)
            .show()
    }

    private fun showApkPicker(release: UpdateRelease, comparison: Int, apks: List<UpdateAsset>) {
        val labels = apks.map { "${it.name} (${it.size / 1024 / 1024} MB)" }.toTypedArray()
        MaterialAlertDialogBuilder(this)
            .setTitle(I18n.t("选择要下载的 APK", "Choose an APK to download"))
            .setItems(labels) { _, which -> showUpdateDialog(release, comparison, apks[which]) }
            .setNegativeButton(I18n.t("取消", "Cancel"), null)
            .show()
    }

    private fun openReleasePage(release: UpdateRelease) {
        try {
            startActivity(Intent(Intent.ACTION_VIEW, Uri.parse(release.htmlUrl)))
        } catch (e: Exception) {
            appendLog(I18n.t("[失败] 无法打开发布页：${e.message}", "[FAIL] cannot open release page: ${e.message}"))
        }
    }

    private fun runDownloadUpdate(release: UpdateRelease, asset: UpdateAsset) {
        if (busy) return
        setBusy(true)
        lifecycleScope.launch(Dispatchers.IO) {
            val out = File(File(cacheDir, "updates"), UpdateChecker.safeFileName(asset.name))
            try {
                appendLog("\n" + I18n.t("=== 下载 GitHub 最新 APK ===", "=== DOWNLOADING LATEST APK FROM GITHUB ==="))
                var expected = asset.digest
                if (expected == null) {
                    val sums = release.sha256SumsAsset()
                        ?: throw IOException("release has no SHA-256 checksum asset")
                    expected = UpdateChecker.parseSha256Sums(UpdateChecker.fetchText(sums.downloadUrl), asset.name)
                        ?: throw IOException("checksum asset has no SHA-256 entry for ${asset.name}")
                }
                var nextPercent = 10
                val actual = UpdateChecker.downloadAsset(asset, out) { bytes, total ->
                    if (total > 0) {
                        val percent = (bytes * 100 / total).toInt()
                        if (percent >= nextPercent || bytes == total) {
                            appendLog(I18n.t("下载进度 $percent%", "download $percent%"))
                            nextPercent += 10
                        }
                    }
                }
                if (!actual.equals(expected, ignoreCase = true)) {
                    out.delete()
                    throw IOException("SHA-256 mismatch: got $actual, expected $expected")
                }
                appendLog(I18n.t("[OK] APK 下载完成，SHA-256 校验通过。", "[OK] APK downloaded; SHA-256 verified."))
                appendLog("sha256: $actual")
                withContext(Dispatchers.Main) { promptInstall(out) }
            } catch (e: Exception) {
                appendLog(I18n.t("[失败] 下载更新失败：${e.message}", "[FAIL] update download failed: ${e.message}"))
            } finally {
                setBusy(false)
            }
        }
    }

    private fun promptInstall(file: File) {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O && !packageManager.canRequestPackageInstalls()) {
            pendingInstallPath = file.absolutePath
            getSharedPreferences("update_install", Context.MODE_PRIVATE)
                .edit()
                .putString("pendingInstallPath", pendingInstallPath)
                .apply()
            appendLog(I18n.t("请先允许本应用安装未知来源应用；返回后会继续安装。", "Allow this app to install unknown apps; installation continues when you return."))
            try {
                startActivity(Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES, Uri.parse("package:$packageName")))
            } catch (e: Exception) {
                appendLog(I18n.t("[失败] 无法打开安装权限设置：${e.message}", "[FAIL] cannot open install-permission settings: ${e.message}"))
            }
            return
        }
        try {
            val uri = FileProvider.getUriForFile(this, "$packageName.fileprovider", file)
            val intent = Intent(Intent.ACTION_VIEW).apply {
                setDataAndType(uri, "application/vnd.android.package-archive")
                addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
            }
            startActivity(intent)
        } catch (e: Exception) {
            appendLog(I18n.t("[失败] 无法启动系统安装器：${e.message}", "[FAIL] cannot start the system installer: ${e.message}"))
        }
    }

    private fun loadFormalPackage(verbose: Boolean = false): FormalAssets.Package =
        if (verbose) {
            FormalAssets.verify({ path -> assets.open("payloads/$path").use { it.readBytes() } }, ::appendLog)
        } else {
            FormalAssets.verify({ path -> assets.open("payloads/$path").use { it.readBytes() } }) {}
        }

    private fun scratchParts(pkg: FormalAssets.Package): List<ScratchPart> =
        pkg.parts.map { ScratchPart(it.name, it.bytes, it.sha256) }

    private fun runLoadRamfx() {
        if (busy) return
        showOperation("load")
        var success = false
        var summary: String? = null
        setBusy(true)
        lifecycleScope.launch(Dispatchers.IO) {
            val session = SonyUsbSession(usbManager, ::requestUsbPermissionAwait, ::appendLog)
            try {
                appendLog("\n" + I18n.t("=== RAMFX 分块导入（仅内存，不写 flash） ===", "=== RAMFX CHUNKED LOAD (RAM-only, zero flash) ==="))
                appendLog(I18n.t("[1/5] 校验分包完整性…", "[1/5] verifying package integrity…"))
                val pkg = loadFormalPackage()
                appendLog(
                    I18n.t(
                        "  [OK] ${pkg.parts.size} 分块 + 触发库校验通过（module sha256 ${pkg.moduleSha256}）",
                        "  [OK] ${pkg.parts.size} parts + trigger verified (module sha256 ${pkg.moduleSha256})"
                    )
                )
                appendLog(I18n.t("[2/5] 连接相机（MSC → 服务模式）…", "[2/5] connecting to the camera (MSC to service mode)…"))
                val device = awaitCheckDevice()
                if (device == null) {
                    summary = I18n.t("已取消等待，未加载 RAMFX。", "Cancelled before loading RAMFX.")
                    return@launch
                }
                appendLog(I18n.t("[2/5] 请允许 USB 授权，等待相机切换。", "[2/5] Allow USB access and wait for the camera."))
                session.connect(checkDeviceId = device)
                val report = session.loadChunked(scratchParts(pkg), pkg.trigger)

                val triggerState = RamfxResult.field(report.triggerResult, "install")
                val moduleState = RamfxResult.field(report.moduleResult, "install")
                val triggerReason = RamfxResult.field(report.triggerResult, "reason") ?: "-"
                val moduleReason = RamfxResult.field(report.moduleResult, "reason") ?: "-"
                val pin = RamfxResult.field(report.moduleResult, "pin") ?: "-"
                val puremem = RamfxResult.field(report.moduleResult, "puremem") ?: "-"
                appendLog("")
                appendLog(I18n.t("  —— 相机侧结果 ————————————————", "  —— camera-side results ————————————"))
                appendLog("  trigger   ${triggerState ?: "missing"}   reason=$triggerReason")
                appendLog("  ramfx     ${moduleState ?: "missing"}   reason=$moduleReason  pin=$pin  puremem=$puremem")
                appendLog("")

                val healthy = RamfxResult.verified(report.triggerResult, report.moduleResult)
                if (!healthy) {
                    appendLog(I18n.t("—— 原始结果全文（诊断用）——", "—— raw result files (diagnostics) ——"))
                    appendLog(report.triggerResult.trim().ifEmpty { "(trigger result missing)" })
                    appendLog(report.moduleResult.trim().ifEmpty { "(module result missing)" })
                    if (triggerState != "TRIGGER_OK") {
                        throw RuntimeException(I18n.t("相机未报告 TRIGGER_OK（install=$triggerState）", "camera did not report TRIGGER_OK (install=$triggerState)"))
                    }
                    if (moduleState != "PUBLISHED") {
                        throw RuntimeException(I18n.t("RAMFX 模块未报告 PUBLISHED（install=$moduleState）", "RAMFX module did not report PUBLISHED (install=$moduleState)"))
                    }
                    throw RuntimeException(I18n.t("结果不完整或驻留核验未通过：pin=$pin，puremem=$puremem", "Incomplete result or residency check failed: pin=$pin, puremem=$puremem"))
                }

                appendLog("==================================================")
                appendLog(I18n.t("RAMFX 已在相机内存中运行（未写 flash）。", "RAMFX IS LIVE IN CAMERA RAM (nothing was flashed)."))
                appendLog(I18n.t("  1. Setup → Operation Customize 应出现 RAMFX 入口。", "  1. Setup -> Operation Customize: the RAMFX entry should be there."))
                appendLog(I18n.t("  2. 每次只试一个设置项；Compressed 可恢复原厂 CP 表。", "  2. Try ONE setting at a time; Compressed restores the stock CP tables."))
                appendLog(I18n.t("  3. 关机拔电池即卸载；重新运行本 App 再次导入。", "  3. Power off and remove the battery to unload; re-run this app to load again."))
                appendLog(I18n.t("离线校验与 USB 传输不等于出片验证。", "Offline checks and USB transfer are not a capture test."))
                appendLog("==================================================")
                success = true
                summary = I18n.t("临时加载已核验。断开 USB，保持相机开机，在「设置 → 操作自定义」查找 RAMFX。拔电池后需重新加载。", "Temporary load verified. Disconnect USB, leave the camera on and check Setup → Operation Customize for RAMFX. Reload after battery removal.")
            } catch (e: Exception) {
                summary = guideFailure(e)
                appendLog(I18n.t("[失败] ${e.message}", "[FAIL] ${e.message}"))
            } finally {
                try { session.close() } catch (e: Exception) {
                    success = false
                    summary = I18n.t("USB 会话结束异常，请保留日志，勿重复加载。", "USB close failed. Keep logs and do not reload.")
                    appendLog("[FAIL] USB: ${e.message}")
                }
                finishOperation(success, summary)
                runOnUiThread { refreshUsbStatus() }
            }
        }
    }

    private fun runRestoreLooks() {
        if (busy) return
        showOperation("restore")
        setBusy(true)
        lifecycleScope.launch(Dispatchers.IO) {
            var success = false
            val session = SonyUsbSession(usbManager, ::requestUsbPermissionAwait, ::appendLog)
            try {
                appendLog("\n" + I18n.t("=== 卸载 / 恢复：删除服务分区分块与触发库 ===", "=== UNLOAD / RESTORE: remove parts and trigger ==="))
                val pkg = loadFormalPackage()
                session.connect()
                session.removeChunked(scratchParts(pkg), pkg.trigger)
                appendLog(I18n.t("[OK] 服务分区的分块与触发库已删除；未触碰任何其他内容。", "[OK] service-partition parts and trigger removed; nothing else was touched."))
                appendLog(I18n.t("[注意] RAMFX 已驻留相机内存，此按钮无法卸载它。", "[NOTICE] RAMFX is already resident in camera RAM; this button cannot unload it."))
                appendLog(I18n.t("[注意] 必须拔出电池才能恢复：关机 → 拔电池 → 稍候 → 装回 → 开机。仅关机不足以恢复。", "[NOTICE] REMOVE THE BATTERY to restore: power off, battery out, wait, reinstall, power on. Power-off alone is not enough."))
                success = true
            } catch (e: Exception) {
                appendLog(I18n.t("[失败] ${e.message}", "[FAIL] ${e.message}"))
            } finally {
                try { session.close() } catch (e: Exception) {
                    success = false
                    appendLog("[FAIL] USB: ${e.message}")
                }
                finishOperation(success)
                runOnUiThread { refreshUsbStatus() }
            }
        }
    }

    private fun runCleanScratch() {
        if (busy) return
        setBusy(true)
        lifecycleScope.launch(Dispatchers.IO) {
            val session = SonyUsbSession(usbManager, ::requestUsbPermissionAwait, ::appendLog)
            try {
                appendLog("\n" + I18n.t("=== 清理 RAMFX 临时文件 ===", "=== CLEAN RAMFX SCRATCH FILES ==="))
                val pkg = loadFormalPackage()
                session.connect()
                session.cleanScratch(scratchParts(pkg), pkg.trigger)
                appendLog(I18n.t("[OK] 临时文件已清理干净。", "[OK] RAMFX scratch is clean."))
            } catch (e: Exception) {
                appendLog(I18n.t("[失败] ${e.message}", "[FAIL] ${e.message}"))
            } finally {
                session.close()
                setBusy(false)
                runOnUiThread { refreshUsbStatus() }
            }
        }
    }
}
