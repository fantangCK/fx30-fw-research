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
        appendLog("100% Zero-Flash RAM-Only 路 Sony ILME-FX30 FW v6.01")
        appendLog("--------------------------------------------------")
        refreshUsbStatus()
    }


    private fun applyLanguage() {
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
                tvUsbStatus.text = "USB Ready: Sony Service Mode (054C:0336)"
                tvUsbStatus.setTextColor(ContextCompat.getColor(this, R.color.status_ready))
            }
            msc != null -> {
                tvUsbStatus.text = "USB Ready: Sony ILME-FX30 MSC (054C:0E76)"
                tvUsbStatus.setTextColor(ContextCompat.getColor(this, R.color.status_ready))
            }
            sony.isNotEmpty() -> {
                val p = sony.first()
                tvUsbStatus.text = "USB Detected: Sony 054C:${"%04X".format(p.productId)}"
                tvUsbStatus.setTextColor(ContextCompat.getColor(this, R.color.status_wait))
            }
            else -> {
                tvUsbStatus.text = "USB Status: Waiting for Sony FX30 (MSC)..."
                tvUsbStatus.setTextColor(ContextCompat.getColor(this, R.color.status_wait))
            }
        }
    }

    private fun appendLog(line: String) {
        runOnUiThread {
            if (tvLog.text.isNotEmpty()) tvLog.append("\n")
            val success = line.contains("RAMFX IS LIVE IN CAMERA RAM") ||
                line.contains("RAMFX 已成功导入相机 RAM")
            val warning = line.contains("拔出电池") || line.contains("REMOVE THE BATTERY")
            if (success || warning) {
                val color = if (success) Color.rgb(76, 220, 145) else Color.rgb(255, 190, 90)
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
                appendLog("\n=== OFFLINE SELF-TEST (0 USB CALLS) ===")
                val pkg = loadFormalPackage()
                appendLog("[OK] Package: ${pkg.parts.size} parts, module ${pkg.moduleSha256.take(16)}..., trigger ${pkg.triggerSha256.take(16)}...")
                val h = SonySenserCrypto.sha1Faulty("test".toByteArray(Charsets.US_ASCII))
                appendLog("[OK] Senser crypto ready (sha1Faulty=${h.size}B, keys=3x512B SHA1 + 3x512B SHA256)")
                appendLog("=== SELF-TEST PASSED ===")
            } catch (e: Exception) {
                appendLog("[ERROR] Self-test failed: ${e.message}")
            } finally {
                setBusy(false)
            }
        }
    }

    private fun loadFormalPackage(): FormalAssets.Package =
        FormalAssets.verify({ path -> assets.open("payloads/$path").use { it.readBytes() } }, ::appendLog)

    private fun scratchParts(pkg: FormalAssets.Package): List<ScratchPart> =
        pkg.parts.map { ScratchPart(it.name, it.bytes, it.sha256) }

    private fun resultField(text: String, key: String): String? =
        text.lineSequence().map { it.trim() }.firstOrNull { it.startsWith("$key ") }
            ?.substring(key.length + 1)?.trim()

    private fun runLoadRamfx() {
        if (busy) return
        setBusy(true)
        lifecycleScope.launch(Dispatchers.IO) {
            val session = SonyUsbSession(usbManager, ::requestUsbPermissionAwait, ::appendLog)
            try {
                appendLog("\n=== LOADING FX30 RAMFX (chunked, RAM-only) ===")
                val pkg = loadFormalPackage()
                appendLog("[PREFLIGHT] ${pkg.parts.size} parts + trigger verified against the Windows release")
                session.connect()
                val report = session.loadChunked(scratchParts(pkg), pkg.trigger)
                appendLog(report.triggerResult.trim().ifEmpty { "(trigger result missing)" })
                appendLog(report.moduleResult.trim().ifEmpty { "(module result missing)" })

                val triggerState = resultField(report.triggerResult, "install")
                if (triggerState != "TRIGGER_OK") {
                    throw RuntimeException("Camera did not report TRIGGER_OK (install=$triggerState).")
                }
                val moduleState = resultField(report.moduleResult, "install")
                if (moduleState != "PUBLISHED") {
                    throw RuntimeException("RAMFX module did not report PUBLISHED (install=$moduleState).")
                }
                if (!report.triggerResult.trimEnd().endsWith("== done")) {
                    throw RuntimeException("Trigger result is incomplete.")
                }

                appendLog("\n==================================================")
                appendLog("RAMFX IS LIVE IN CAMERA RAM (nothing was flashed).")
                appendLog("  1. Setup -> Operation Customize: the RAMFX entry should be there.")
                appendLog("  2. Try ONE setting at a time; Compressed restores the stock CP tables.")
                appendLog("  3. Power the camera OFF to unload; re-run this app to load again.")
                appendLog("Offline checks and USB transfer are not a capture test.")
                appendLog("==================================================")
            } catch (e: Exception) {
                appendLog("[ERROR] ${e.message}")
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
                appendLog("\n=== UNLOADING RAMFX SCRATCH ===")
                val pkg = loadFormalPackage()
                session.connect()
                session.removeChunked(scratchParts(pkg), pkg.trigger)
                appendLog("[OK] Service-partition parts and trigger removed; nothing else was touched.")
                appendLog("[NOTICE] RAMFX cannot be unloaded by this button because it is already resident in camera RAM.")
                appendLog("[NOTICE] MUST REMOVE THE BATTERY to restore the camera. Power off, remove the battery, wait briefly, reinstall it, then reboot.")
                appendLog("[提示] 必须拔出电池才能恢复。请关机，拔出电池，等待片刻后重新装回，再开机。仅关机不足以恢复。")
            } catch (e: Exception) {
                appendLog("[ERROR] ${e.message}")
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
                appendLog("\n=== CLEANING RAMFX SCRATCH FILES ===")
                val pkg = loadFormalPackage()
                session.connect()
                session.cleanScratch(scratchParts(pkg), pkg.trigger)
                appendLog("[OK] RAMFX scratch is clean.")
            } catch (e: Exception) {
                appendLog("[ERROR] ${e.message}")
            } finally {
                session.close()
                setBusy(false)
                runOnUiThread { refreshUsbStatus() }
            }
        }
    }
}
