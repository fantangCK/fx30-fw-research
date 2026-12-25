package com.fx30.ramfx

import android.app.PendingIntent
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.hardware.usb.UsbDevice
import android.hardware.usb.UsbManager
import android.os.Build
import android.os.Bundle
import android.view.View
import android.view.WindowManager
import android.graphics.Color
import android.text.SpannableString
import android.text.style.ForegroundColorSpan
import android.widget.ScrollView
import android.widget.TextView
import androidx.appcompat.app.AppCompatActivity
import androidx.core.content.ContextCompat
import androidx.lifecycle.lifecycleScope
import com.google.android.material.button.MaterialButton
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import kotlinx.coroutines.withTimeoutOrNull

class MainActivity : AppCompatActivity() {

    companion object {
        private const val ACTION_USB_PERMISSION = "com.fx30.ramfx.USB_PERMISSION"
    }

    private lateinit var usbManager: UsbManager
    private lateinit var tvTitle: TextView
    private lateinit var tvSubtitle: TextView
    private lateinit var tvChecklist: TextView
    private lateinit var btnLanguage: MaterialButton
    private lateinit var tvUsbStatus: TextView
    private lateinit var tvLog: TextView
    private lateinit var scrollLog: ScrollView
    private lateinit var btnLoad: MaterialButton
    private lateinit var btnClean: MaterialButton
    private lateinit var btnRestore: MaterialButton
    private lateinit var btnSelfTest: MaterialButton

    private var busy = false
    private var chinese = true
    private var pendingPermDeviceId: Int? = null
    private var pendingPermDeferred: CompletableDeferred<Boolean>? = null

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
        super.onCreate(savedInstanceState)
        setContentView(R.layout.activity_main)

        usbManager = getSystemService(Context.USB_SERVICE) as UsbManager
        tvTitle = findViewById(R.id.tvTitle)
        tvSubtitle = findViewById(R.id.tvSubtitle)
        tvChecklist = findViewById(R.id.tvChecklist)
        btnLanguage = findViewById(R.id.btnLanguage)
        tvUsbStatus = findViewById(R.id.tvUsbStatus)
        tvLog = findViewById(R.id.tvLog)
        scrollLog = findViewById(R.id.scrollLog)
        btnLoad = findViewById(R.id.btnLoadRamfx)
        btnClean = findViewById(R.id.btnClean)
        btnRestore = findViewById(R.id.btnRestoreLooks)
        btnSelfTest = findViewById(R.id.btnSelfTest)

        val filter = IntentFilter().apply {
            addAction(ACTION_USB_PERMISSION)
            addAction(UsbManager.ACTION_USB_DEVICE_ATTACHED)
            addAction(UsbManager.ACTION_USB_DEVICE_DETACHED)
        }
        ContextCompat.registerReceiver(this, usbReceiver, filter, ContextCompat.RECEIVER_NOT_EXPORTED)

        btnLanguage.setOnClickListener { chinese = !chinese; applyLanguage() }
        applyLanguage()

        btnLoad.setOnClickListener { runLoadRamfx() }
        btnClean.setOnClickListener { runCleanScratch() }
        btnRestore.setOnClickListener { runRestoreLooks() }
        btnSelfTest.setOnClickListener { runOfflineSelfTest() }

        appendLog("FX30 RAMFX Installer (Android USB-OTG v2.2.2)")
        appendLog(I18n.t("仅内存运行 · 索尼 ILME-FX30 · 固件 6.01 · 零 flash 写入", "RAM-only · Sony ILME-FX30 · FW 6.01 · zero flash writes"))
        appendLog("--------------------------------------------------")
        refreshUsbStatus()
    }


    private fun applyLanguage() {
        I18n.chinese = chinese
        if (chinese) {
            btnLanguage.text = "中文 / EN"
            tvTitle.text = "FX30 RAMFX"
            tvSubtitle.text = "MSC 临时加载器 · ILME-FX30 · 固件 6.01"
            tvChecklist.text = "使用前准备：\n1. USB 供电：关\n2. USB 连接模式：Mass Storage (MSC)\n3. 通过 USB-OTG 连接手机与相机\n4. 首次使用时允许 USB 权限"
            btnLoad.text = "加载 FX30 RAMFX"
            btnSelfTest.text = "离线自检"
            btnClean.text = "清理临时文件"
            btnRestore.text = "卸载 / 恢复"
        } else {
            btnLanguage.text = "中文 / EN"
            tvTitle.text = "FX30 RAMFX"
            tvSubtitle.text = "MSC RAM loader · ILME-FX30 · Firmware 6.01"
            tvChecklist.text = "Before loading:\n1. USB Power Supply: Off\n2. USB Connection Mode: Mass Storage (MSC)\n3. Connect phone and camera with USB-OTG\n4. Grant USB permission on first use"
            btnLoad.text = "Load FX30 RAMFX"
            btnSelfTest.text = "Offline self-test"
            btnClean.text = "Clean scratch"
            btnRestore.text = "Unload / restore"
        }
        if (::tvUsbStatus.isInitialized) refreshUsbStatus()
    }

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        refreshUsbStatus()
    }

    override fun onDestroy() {
        super.onDestroy()
        try {
            unregisterReceiver(usbReceiver)
        } catch (_: Exception) {
        }
    }

    private fun refreshUsbStatus() {
        val sony = usbManager.deviceList.values.filter { it.vendorId == SonyUsbSession.SONY_VID }
        val svc = sony.firstOrNull { it.productId == SonyUsbSession.SVC_PID }
        val msc = sony.firstOrNull { it.productId == SonyUsbSession.MSC_PID }
        when {
            svc != null -> {
                tvUsbStatus.text = I18n.t("USB 就绪：相机服务模式 (054C:0336)", "USB ready: camera service mode (054C:0336)")
                tvUsbStatus.setTextColor(ContextCompat.getColor(this, R.color.status_ready))
            }
            msc != null -> {
                tvUsbStatus.text = I18n.t("USB 就绪：FX30 海量存储模式 (054C:0E76)", "USB ready: FX30 mass storage (054C:0E76)")
                tvUsbStatus.setTextColor(ContextCompat.getColor(this, R.color.status_ready))
            }
            sony.isNotEmpty() -> {
                val p = sony.first()
                tvUsbStatus.text = I18n.t("USB 已检测到索尼设备 054C:${"%04X".format(p.productId)}", "USB detected: Sony 054C:${"%04X".format(p.productId)}")
                tvUsbStatus.setTextColor(ContextCompat.getColor(this, R.color.status_wait))
            }
            else -> {
                tvUsbStatus.text = I18n.t("USB 状态：等待索尼 FX30（MSC 模式）…", "USB status: waiting for Sony FX30 (MSC)…")
                tvUsbStatus.setTextColor(ContextCompat.getColor(this, R.color.status_wait))
            }
        }
    }

    private fun appendLog(line: String) {
        runOnUiThread {
            if (tvLog.text.isNotEmpty()) tvLog.append("\n")
            val success = line.contains("RAMFX 已在相机内存中运行") ||
                line.contains("RAMFX IS LIVE IN CAMERA RAM") ||
                line.contains("RAMFX 已成功导入相机 RAM")
            val failure = line.startsWith("[失败]") || line.startsWith("[ERROR]") || line.startsWith("[FAIL]")
            val warning = line.contains("拔出电池") || line.contains("REMOVE THE BATTERY")
            val color = when {
                success -> Color.rgb(76, 220, 145)
                failure -> Color.rgb(255, 110, 110)
                warning -> Color.rgb(255, 190, 90)
                else -> 0
            }
            if (color != 0) {
                val styled = SpannableString(line).apply {
                    setSpan(ForegroundColorSpan(color), 0, length, 0)
                }
                tvLog.append(styled)
            } else {
                tvLog.append(line)
            }
            scrollLog.post { scrollLog.fullScroll(View.FOCUS_DOWN) }
        }
    }

    private fun setBusy(active: Boolean) {
        runOnUiThread {
            busy = active
            btnLoad.isEnabled = !active
            btnClean.isEnabled = !active
            btnRestore.isEnabled = !active
            btnSelfTest.isEnabled = !active
            if (active) {
                window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
            } else {
                window.clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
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
        setBusy(true)
        lifecycleScope.launch(Dispatchers.IO) {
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
            } catch (e: Exception) {
                appendLog(I18n.t("[失败] 自检未通过：${e.message}", "[FAIL] self-test failed: ${e.message}"))
            } finally {
                setBusy(false)
            }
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

    /* the camera-side protocol is last-key-wins: the result file starts with
     * "install INCOMPLETE" at the constructor checkpoint and the final
     * outcome is appended later (see menu-service.c). */
    private fun resultField(text: String, key: String): String? =
        text.lineSequence().map { it.trim() }.lastOrNull { it.startsWith("$key ") }
            ?.substring(key.length + 1)?.trim()

    private fun runLoadRamfx() {
        if (busy) return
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
                session.connect()
                val report = session.loadChunked(scratchParts(pkg), pkg.trigger)

                val triggerState = resultField(report.triggerResult, "install")
                val moduleState = resultField(report.moduleResult, "install")
                val triggerReason = resultField(report.triggerResult, "reason") ?: "-"
                val moduleReason = resultField(report.moduleResult, "reason") ?: "-"
                val pin = resultField(report.moduleResult, "pin") ?: "-"
                val puremem = resultField(report.moduleResult, "puremem") ?: "-"
                appendLog("")
                appendLog(I18n.t("  —— 相机侧结果 ————————————————", "  —— camera-side results ————————————"))
                appendLog("  trigger   ${triggerState ?: "missing"}   reason=$triggerReason")
                appendLog("  ramfx     ${moduleState ?: "missing"}   reason=$moduleReason  pin=$pin  puremem=$puremem")
                appendLog("")

                val healthy = triggerState == "TRIGGER_OK" && moduleState == "PUBLISHED" &&
                    report.triggerResult.trimEnd().endsWith("== done")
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
                    throw RuntimeException(I18n.t("触发结果不完整。", "the trigger result is incomplete."))
                }

                appendLog("==================================================")
                appendLog(I18n.t("RAMFX 已在相机内存中运行（未写 flash）。", "RAMFX IS LIVE IN CAMERA RAM (nothing was flashed)."))
                appendLog(I18n.t("  1. Setup → Operation Customize 应出现 RAMFX 入口。", "  1. Setup -> Operation Customize: the RAMFX entry should be there."))
                appendLog(I18n.t("  2. 每次只试一个设置项；Compressed 可恢复原厂 CP 表。", "  2. Try ONE setting at a time; Compressed restores the stock CP tables."))
                appendLog(I18n.t("  3. 关机拔电池即卸载；重新运行本 App 再次导入。", "  3. Power off and remove the battery to unload; re-run this app to load again."))
                appendLog(I18n.t("离线校验与 USB 传输不等于出片验证。", "Offline checks and USB transfer are not a capture test."))
                appendLog("==================================================")
            } catch (e: Exception) {
                appendLog(I18n.t("[失败] ${e.message}", "[FAIL] ${e.message}"))
            } finally {
                session.close()
                setBusy(false)
                runOnUiThread { refreshUsbStatus() }
            }
        }
    }

    private fun runRestoreLooks() {
        if (busy) return
        setBusy(true)
        lifecycleScope.launch(Dispatchers.IO) {
            val session = SonyUsbSession(usbManager, ::requestUsbPermissionAwait, ::appendLog)
            try {
                appendLog("\n" + I18n.t("=== 卸载 / 恢复：删除服务分区分块与触发库 ===", "=== UNLOAD / RESTORE: remove parts and trigger ==="))
                val pkg = loadFormalPackage()
                session.connect()
                session.removeChunked(scratchParts(pkg), pkg.trigger)
                appendLog(I18n.t("[OK] 服务分区的分块与触发库已删除；未触碰任何其他内容。", "[OK] service-partition parts and trigger removed; nothing else was touched."))
                appendLog(I18n.t("[注意] RAMFX 已驻留相机内存，此按钮无法卸载它。", "[NOTICE] RAMFX is already resident in camera RAM; this button cannot unload it."))
                appendLog(I18n.t("[注意] 必须拔出电池才能恢复：关机 → 拔电池 → 稍候 → 装回 → 开机。仅关机不足以恢复。", "[NOTICE] REMOVE THE BATTERY to restore: power off, battery out, wait, reinstall, power on. Power-off alone is not enough."))
            } catch (e: Exception) {
                appendLog(I18n.t("[失败] ${e.message}", "[FAIL] ${e.message}"))
            } finally {
                session.close()
                setBusy(false)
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
