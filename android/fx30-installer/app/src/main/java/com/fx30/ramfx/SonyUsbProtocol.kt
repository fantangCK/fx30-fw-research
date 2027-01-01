package com.fx30.ramfx

import android.hardware.usb.UsbConstants
import android.hardware.usb.UsbDevice
import android.hardware.usb.UsbDeviceConnection
import android.hardware.usb.UsbEndpoint
import android.hardware.usb.UsbInterface
import android.hardware.usb.UsbManager
import kotlinx.coroutines.delay
import java.nio.ByteBuffer
import java.nio.ByteOrder

/**
 * Pure Kotlin Android USB-OTG implementation of Sony PMCA-RE (MSC 054C:0E0E / 054C:0E76 -> Service 054C:0336)
 * and FireHydrant Jiritsu file transport (commands 15/16/17/18 on /tmp/jiritsu/).
 *
 * RAMFX chunk loader only (Pilot has a separate persistent writer):
 *   - Only the pinned scratch paths, the RAMFX part names and the two result paths are reachable
 *   - DeviceInfo.xml is read first and must be the ILME-FX30 6.01 file before anything is written
 *   - Strict pre-flight checks (foreign leftovers, /tmp/jbusy, stale results) before writing anything
 *   - Full SHA-256 readback verification of every part before the trigger is written
 *   - Mandatory same-session cleanup of all scratch files + StopSenser in finally{}
 */

/** One RAMFX chunk as published by the Windows release splitter. */
data class ScratchPart(val name: String, val bytes: ByteArray, val sha256: String)

/** Text results the camera leaves on its RAM disk after a chunked load. */
data class ChunkedReport(val triggerResult: String, val moduleResult: String)
class SonyUsbSession(
    private val usbManager: UsbManager,
    private val requestPermission: suspend (UsbDevice) -> Boolean,
    private val log: (String) -> Unit,
) {
    companion object {
        const val SONY_VID = 0x054C
        const val MSC_PID = 0x0E0E
        private const val LEGACY_MSC_PID = 0x0E76
        fun isMscPid(pid: Int) = pid == MSC_PID || pid == LEGACY_MSC_PID
        const val SVC_PID = 0x0336

        const val STAGE_NAME = "stage.so"
        const val TRIGGER_NAME = "libJit.so"
        const val RESULT_NAME = "rampatch.result"
        private val ALLOWED_NAMES = setOf(STAGE_NAME, TRIGGER_NAME, RESULT_NAME)
        private const val JIRITSU_PREFIX = "/tmp/jiritsu/"

        const val TRIGGER_PATH = "/tmp/jiritsu/libJit.so"
        const val DEVICE_INFO_PATH = "../../usr/share/pmbp/DeviceInfo.xml"
        const val BUSY_PATH = "../../tmp/jbusy"
        const val MENU_RESULT_PATH = "../../tmp_wbshd/readcheck_result.txt"
        const val TRIGGER_RESULT_PATH = "../../tmp_wbshd/ramfx-trigger-result.txt"
        const val PRELOAD = "/tmp/jiritsu/../../etc/ld.so.preload"
        private const val MOUNT_INFO = "/tmp/jiritsu/../../proc/self/mountinfo"
        const val WBI_BACKUP = "/tmp/jiritsu/../../usr/lib/pilot_wbi_hdr.bak"
        const val WBI_TEMP = "/tmp/jiritsu/pilotflash.wbi.bak"
        const val PILOT_AP_PATH = "/tmp/jiritsu/../../usr/lib/appFw.so"
        const val PILOT_DSO_PATH = "/tmp/jiritsu/../../usr/lib/pilot_fx30.so"
        const val PILOT_DSO_LEGACY_PATH = "/tmp/jiritsu/../../usr/lib/pilot.so"
        const val PILOT_AP_TRIGGER = "/tmp/jiritsu/libJit.so"
        const val PILOT_AP_STAGED = "/tmp/jiritsu/pilotflash-staged.so"
        const val PILOT_AP_MODE = "/tmp/jiritsu/pilotflash.mode"
        const val PILOT_AP_PLAN = "/tmp/jiritsu/pilotflash-plan.bin"
        const val PILOT_AP_PILOT = "/tmp/jiritsu/pilotflash-pilot.so"
        const val PILOT_AP_WBI_HOST = "/tmp/jiritsu/pilotflash.wbi.host"
        const val PILOT_AP_RESULT = "/tmp/jiritsu/pilotflash.result"
        const val PILOT_CP_PATH = "/tmp/jiritsu/../../cp/cpapp-b.bin"
        const val PILOT_CP_TRIGGER = "/tmp/jiritsu/libJit.so"
        const val PILOT_CP_STAGED = "/tmp/jiritsu/cpflash-staged.so"
        const val PILOT_CP_MODE = "/tmp/jiritsu/cpflash.mode"
        const val PILOT_CP_PLAN = "/tmp/jiritsu/cpflash-plan.bin"
        const val PILOT_CP_RESULT = "/tmp/jiritsu/cpflash.result"

        /** ILME-FX30 6.01 DeviceInfo.xml (517 bytes), the same known answer the Windows loader checks. */
        const val DEVICE_INFO_SHA256 = "e44713178fad970870ead845c93abdfcf150c418de11b306da91f2d09d67c1b7"

        private val PART_PATH = Regex("""^/tmp/jiritsu/ramfx-\d{2}\.part$""")
        private val ALLOWED_PATHS = setOf(
            JIRITSU_PREFIX + STAGE_NAME,
            JIRITSU_PREFIX + TRIGGER_NAME,
            JIRITSU_PREFIX + RESULT_NAME,
            DEVICE_INFO_PATH,
            BUSY_PATH,
            MENU_RESULT_PATH,
            TRIGGER_RESULT_PATH,
            MOUNT_INFO, PRELOAD, WBI_BACKUP, WBI_TEMP, "/tmp/jiritsu/.pilotflash.wbi.bak.tmp",
            "/tmp/jiritsu/.pilotflash.result.tmp", "/tmp/jiritsu/.cpflash.result.tmp",
            PILOT_AP_PATH, PILOT_DSO_PATH, PILOT_DSO_LEGACY_PATH, PILOT_AP_STAGED, PILOT_AP_MODE, PILOT_AP_PLAN,
            PILOT_AP_PILOT, PILOT_AP_WBI_HOST, PILOT_AP_RESULT, PILOT_CP_PATH, PILOT_CP_STAGED, PILOT_CP_MODE,
            PILOT_CP_PLAN, PILOT_CP_RESULT,
        )
        private val GET_BODY = byteArrayOf(0, 0xFF.toByte(), 0)
        private val DELETE_BODY = byteArrayOf(0, 0xFF.toByte())

        private const val MAX_TEMP_SIZE = 65520

        private const val CTRL_REQ_TYPE_VENDOR_OTHER_OUT = 0x43
        private const val SENSER_PFUNC_ADJUST = 0x40
        private const val SENSER_HDR_SIZE = 12
        private const val SENSER_PART_MAX = 0x100000
        private const val SENSER_PKT_ALIGN = 1024
        private const val BULK_CHUNK_MAX = 0x4000 // 16 KiB: safe across all Android USB kernels (API 26+)

        fun packSenserHeader(size: Int, pFunc: Int, sequence: Int): ByteArray {
            val bb = ByteBuffer.allocate(SENSER_HDR_SIZE).order(ByteOrder.LITTLE_ENDIAN)
            bb.putInt(size)
            bb.putShort(pFunc.toShort())
            bb.putShort(sequence.toShort())
            bb.put(0)
            bb.put(0)
            bb.put(0)
            bb.put(0)
            return bb.array()
        }

        data class SenserHeader(val size: Int, val pFunc: Int, val sequence: Int, val response: Int)

        fun unpackSenserHeader(buf: ByteArray, offset: Int = 0): SenserHeader {
            require(buf.size - offset >= SENSER_HDR_SIZE) { "Senser header too short: ${buf.size - offset}" }
            val bb = ByteBuffer.wrap(buf, offset, SENSER_HDR_SIZE).order(ByteOrder.LITTLE_ENDIAN)
            val size = bb.int
            val pFunc = bb.short.toInt() and 0xFFFF
            val seq = bb.short.toInt() and 0xFFFF
            bb.get() // version
            bb.get() // miconType
            bb.get() // offsetType
            val response = bb.get().toInt() and 0xFF
            return SenserHeader(size, pFunc, seq, response)
        }

        fun packMscCbw(direction: Int, command: ByteArray, dataSize: Int, tag: Int = 0): ByteArray {
            val bb = ByteBuffer.allocate(31).order(ByteOrder.LITTLE_ENDIAN)
            bb.put('U'.code.toByte())
            bb.put('S'.code.toByte())
            bb.put('B'.code.toByte())
            bb.put('C'.code.toByte())
            bb.putInt(tag)
            bb.putInt(dataSize)
            bb.put(direction.toByte())
            bb.put(0) // lun
            bb.put(command.size.toByte())
            val cmdPadded = ByteArray(16)
            command.copyInto(cmdPadded, 0, 0, minOf(command.size, 16))
            bb.put(cmdPadded)
            return bb.array()
        }

        fun packJiritsuCommand(cmd: Int, body: ByteArray): ByteArray {
            val out = ByteArray(4 + body.size)
            out[0] = 0x01
            out[1] = 0x10 // 0x1001 LE
            out[2] = (cmd and 0xFF).toByte()
            out[3] = ((cmd ushr 8) and 0xFF).toByte()
            body.copyInto(out, 4)
            return out
        }
    }

    private class BulkTransport(
        val device: UsbDevice,
        val conn: UsbDeviceConnection,
        val intf: UsbInterface,
        val epIn: UsbEndpoint,
        val epOut: UsbEndpoint,
    ) : AutoCloseable {
        fun vendorRequestOut(request: Int, value: Int, index: Int): Int {
            return conn.controlTransfer(CTRL_REQ_TYPE_VENDOR_OTHER_OUT, request, value, index, null, 0, 5000)
        }

        fun startSenser() {
            vendorRequestOut(1, 0x37FF, 0xD7AA)
        }

        fun stopSenser() {
            vendorRequestOut(1, 0xC800, 0x2855)
        }

        fun clearHalt(ep: UsbEndpoint) {
            conn.controlTransfer(0x02, 1, 0, ep.address, null, 0, 2000)
        }

        fun writeAll(data: ByteArray, timeoutMs: Int = 15000) {
            var offset = 0
            while (offset < data.size) {
                val chunk = minOf(data.size - offset, BULK_CHUNK_MAX)
                val n = conn.bulkTransfer(epOut, data, offset, chunk, timeoutMs)
                if (n <= 0) {
                    throw RuntimeException("USB bulk OUT failed at $offset/${data.size} (rc=$n)")
                }
                offset += n
            }
        }

        fun readChunk(maxLen: Int, timeoutMs: Int = 15000): ByteArray {
            val buf = ByteArray(maxLen)
            val n = conn.bulkTransfer(epIn, buf, maxLen, timeoutMs)
            if (n < 0) {
                throw RuntimeException("USB bulk IN failed (len=$maxLen, rc=$n)")
            }
            return if (n == 0) ByteArray(0) else buf.copyOf(n)
        }

        fun readExact(length: Int, timeoutMs: Int = 15000): ByteArray {
            val out = ByteArray(length)
            var got = 0
            var emptyCount = 0
            while (got < length) {
                val want = minOf(length - got, BULK_CHUNK_MAX)
                val n = conn.bulkTransfer(epIn, out, got, want, timeoutMs)
                if (n < 0) {
                    throw RuntimeException("USB bulk IN exact failed at $got/$length (rc=$n)")
                }
                if (n == 0) {
                    emptyCount++
                    if (emptyCount > 4) {
                        throw RuntimeException("USB bulk IN stalled at $got/$length bytes")
                    }
                    continue
                }
                emptyCount = 0
                got += n
            }
            return out
        }

        override fun close() {
            try {
                conn.releaseInterface(intf)
            } catch (_: Exception) {
            }
            try {
                conn.close()
            } catch (_: Exception) {
            }
        }
    }

    private var svcTransport: BulkTransport? = null
    private var sequence: Int = 1
    private var healthy: Boolean = true

    private fun openDevice(device: UsbDevice, preferClass: Int? = null): BulkTransport {
        var chosenIntf: UsbInterface? = null
        var chosenIn: UsbEndpoint? = null
        var chosenOut: UsbEndpoint? = null

        for (pass in 0..1) {
            for (i in 0 until device.interfaceCount) {
                val intf = device.getInterface(i)
                if (pass == 0 && preferClass != null && intf.interfaceClass != preferClass) continue
                var epIn: UsbEndpoint? = null
                var epOut: UsbEndpoint? = null
                for (e in 0 until intf.endpointCount) {
                    val ep = intf.getEndpoint(e)
                    if (ep.type == UsbConstants.USB_ENDPOINT_XFER_BULK) {
                        if (ep.direction == UsbConstants.USB_DIR_IN && epIn == null) epIn = ep
                        if (ep.direction == UsbConstants.USB_DIR_OUT && epOut == null) epOut = ep
                    }
                }
                if (epIn != null && epOut != null) {
                    chosenIntf = intf
                    chosenIn = epIn
                    chosenOut = epOut
                    break
                }
            }
            if (chosenIntf != null) break
        }

        val intf = chosenIntf ?: throw RuntimeException(
            "No Bulk IN/OUT interface found on 054C:${"%04X".format(device.productId)}"
        )
        val conn = usbManager.openDevice(device)
            ?: throw RuntimeException("Failed to open Android USB connection for 054C:${"%04X".format(device.productId)}")
        if (!conn.claimInterface(intf, true)) {
            conn.close()
            throw RuntimeException(
                "Could not claim USB interface on 054C:${"%04X".format(device.productId)}. " +
                    "Close any file manager / gallery app accessing the camera and retry."
            )
        }
        return BulkTransport(device, conn, intf, chosenIn!!, chosenOut!!)
    }

    private fun mscReadCswAndClearSense(t: BulkTransport, allowSense: Boolean = true) {
        val csw = t.readExact(13, timeoutMs = 8000)
        if (csw[0] != 'U'.code.toByte() || csw[1] != 'S'.code.toByte() ||
            csw[2] != 'B'.code.toByte() || csw[3] != 'S'.code.toByte()
        ) {
            throw RuntimeException("Wrong MSC status signature")
        }
        val status = csw[12].toInt() and 0xFF
        if (status != 0 && allowSense) {
            // SCSI REQUEST SENSE (0x03, 18 bytes) to clear unit attention
            val senseCmd = byteArrayOf(0x03, 0, 0, 0, 18, 0)
            t.writeAll(packMscCbw(0x80, senseCmd, 18), timeoutMs = 8000)
            try {
                t.readExact(18, timeoutMs = 8000)
            } catch (_: Exception) {
                t.clearHalt(t.epIn)
            }
            mscReadCswAndClearSense(t, allowSense = false)
        }
    }

    private fun mscProbeSony(t: BulkTransport) {
        // 1. SCSI TEST UNIT READY (6 zero bytes)
        t.writeAll(packMscCbw(0x00, ByteArray(6), 0), timeoutMs = 8000)
        mscReadCswAndClearSense(t)

        // 2. SCSI INQUIRY (36 bytes)
        val inqCmd = byteArrayOf(0x12, 0, 0, 0, 36, 0)
        t.writeAll(packMscCbw(0x80, inqCmd, 36), timeoutMs = 8000)
        val data = try {
            t.readExact(36, timeoutMs = 8000)
        } catch (e: Exception) {
            t.clearHalt(t.epIn)
            throw e
        }
        mscReadCswAndClearSense(t)

        val vendor = String(data, 8, 8, Charsets.ISO_8859_1).trim('\u0000', ' ')
        val model = String(data, 16, 16, Charsets.ISO_8859_1).trim('\u0000', ' ')
        log(I18n.t("  MSC 设备：vendor='$vendor' model='$model'", "  MSC inquiry: vendor='$vendor' model='$model'"))
        if (!vendor.contains("Sony", ignoreCase = true)) {
            throw RuntimeException(I18n.t("USB 设备不是索尼相机（vendor='$vendor'）", "USB device is not a Sony camera (vendor='$vendor')"))
        }
    }

    private fun sendAuthPacket(t: BulkTransport, cmd: Int, data: ByteArray = ByteArray(0)): Pair<Int, ByteArray> {
        t.writeAll(SonySenserCrypto.packAuthPacket(cmd, data), timeoutMs = 10000)
        val raw = t.readExact(SonySenserCrypto.AUTH_PACKET_SIZE, timeoutMs = 10000)
        return SonySenserCrypto.unpackAuthPacket(raw)
    }

    private fun authenticate(t: BulkTransport, isService: Boolean) {
        for (i in 0 until 3) {
            val (ret, challenge) = sendAuthPacket(t, 1)
            if (ret != 2 && ret != 8) {
                throw RuntimeException("Invalid Senser auth challenge response: $ret")
            }
            val msg = if (isService) {
                val key = if (ret == 2) SonySenserCrypto.senserKeysSha1[i] else SonySenserCrypto.senserKeysSha256[i]
                challenge + key
            } else {
                challenge.copyOfRange(0, 4)
            }
            val hash = if (ret == 2) SonySenserCrypto.sha1Faulty(msg) else SonySenserCrypto.sha256(msg)
            val reply = ByteArray(1 + hash.size)
            reply[0] = 1
            hash.copyInto(reply, 1)

            val (ret2, _) = sendAuthPacket(t, 3, reply)
            if (ret2 != 4) {
                throw RuntimeException("Invalid Senser auth verify response: $ret2")
            }
        }
        val (retFinal, finalData) = sendAuthPacket(t, 5)
        if (retFinal != 6) {
            throw RuntimeException("Invalid Senser auth final response: $retFinal")
        }
        val res = finalData[0].toInt() and 0xFF
        if (res != 1) {
            throw RuntimeException("Senser auth rejected with code $res")
        }
    }

    suspend fun connect(waitSeconds: Int = 45, checkDeviceId: Int? = null) {
        val sonyDevices = usbManager.deviceList.values.filter { it.vendorId == SONY_VID }
        val ready = PilotChecks.ready(sonyDevices.map { it.productId }, true)
        if (checkDeviceId != null) {
            check(ready && sonyDevices.any {
                it.deviceId == checkDeviceId && isMscPid(it.productId)
            }) { "USB device changed; restart check" }
        }
        if (sonyDevices.isEmpty()) {
            log(I18n.t("  未检测到索尼 USB 设备", "  no Sony USB devices visible"))
        } else {
            for (d in sonyDevices) {
                log(I18n.t("  检测到 054C:${"%04X".format(d.productId)} (${d.productName ?: "Sony Camera"})", "  detected 054C:${"%04X".format(d.productId)} (${d.productName ?: "Sony Camera"})"))
            }
        }

        var svcDev = sonyDevices.firstOrNull { it.productId == SVC_PID }
        if (svcDev == null) {
            val mscDev = sonyDevices.singleOrNull { isMscPid(it.productId) }
                ?: throw RuntimeException(
                    I18n.t(
                        "未通过 USB-OTG 检测到索尼相机。\n请检查：(1) 相机 USB 供电 = 关；(2) USB 连接模式 = 海量存储 (MSC)；(3) OTG 线连接牢固。",
                        "No Sony camera detected over USB-OTG.\n" +
                            "Check: (1) USB Power Supply = OFF, (2) USB Connection Mode = Mass Storage (MSC), " +
                            "(3) OTG cable firmly connected."
                    )
                )

            if (!usbManager.hasPermission(mscDev)) {
                log(I18n.t("  请求索尼 MSC 设备的 USB 权限…", "  requesting USB permission for the Sony MSC device…"))
                if (!requestPermission(mscDev)) {
                    throw RuntimeException(I18n.t("索尼 MSC 相机的 USB 权限被拒绝。", "Android USB permission denied for the Sony MSC camera."))
                }
            }

            openDevice(mscDev, preferClass = UsbConstants.USB_CLASS_MASS_STORAGE).use { msc ->
                mscProbeSony(msc)
                log(I18n.t("  请求相机切换到服务模式 (054C:0336)…", "  asking the camera to switch to service mode (054C:0336)…"))
                try {
                    msc.startSenser()
                } catch (e: Exception) {
                    log(I18n.t("  StartSenser 异常（可忽略）：${e.message}", "  StartSenser note: ${e.message}"))
                }
                try {
                    authenticate(msc, isService = false)
                    log(I18n.t("  第一轮认证通过", "  round 1 authentication passed"))
                } catch (e: Exception) {
                    log(I18n.t("  第一轮按预期提前结束，转为轮询等待 054C:0336", "  round 1 ended early as expected; polling for 054C:0336"))
                }
                try {
                    msc.stopSenser()
                } catch (_: Exception) {
                }
            }

            log(I18n.t("  等待相机重新枚举为服务模式（最长 ${waitSeconds} 秒）…", "  waiting up to ${waitSeconds}s for service mode (054C:0336)…"))
            log(I18n.t("  首次使用：请在弹窗中点击「允许」（可勾选「始终」）", "  first run? Tap ALLOW on the Android USB popup (check 'Always')"))
            val deadline = System.currentTimeMillis() + waitSeconds * 1000L
            while (System.currentTimeMillis() < deadline) {
                delay(500)
                val found = usbManager.deviceList.values.firstOrNull {
                    it.vendorId == SONY_VID && it.productId == SVC_PID
                }
                if (found != null) {
                    svcDev = found
                    break
                }
            }
            if (svcDev == null) {
                throw RuntimeException(
                    I18n.t(
                        "服务模式 (054C:0336) 在 ${waitSeconds} 秒内未出现。请确认相机菜单中 USB 供电已关闭后重试。",
                        "Sony Service Mode (054C:0336) did not appear within ${waitSeconds}s. " +
                            "Make sure USB Power Supply is OFF in camera menu and try again."
                    )
                )
            }
        } else {
            log(I18n.t("  服务模式 (054C:0336) 已处于活动状态", "  service mode (054C:0336) already active"))
        }

        val targetSvc = svcDev!!
        if (!usbManager.hasPermission(targetSvc)) {
            log(I18n.t("  请求服务模式设备的 USB 权限…", "  requesting USB permission for the service-mode device…"))
            if (!requestPermission(targetSvc)) {
                throw RuntimeException(I18n.t("服务模式 (054C:0336) 的 USB 权限被拒绝。", "Android USB permission denied for Sony Service Mode (054C:0336)."))
            }
        }

        // Brief settle delay after permission grant before Round 2 auth
        delay(250)
        var lastErr: Exception? = null
        for (attempt in 1..3) {
            var opened: BulkTransport? = null
            try {
                opened = openDevice(targetSvc, preferClass = UsbConstants.USB_CLASS_VENDOR_SPEC)
                try {
                    opened.startSenser()
                } catch (_: Exception) {
                }
                authenticate(opened, isService = true)
                svcTransport = opened
                sequence = 1
                healthy = true
                log(I18n.t("  [OK] 服务模式认证通过，传输通道就绪", "  [OK] service-mode authentication passed; channel ready"))
                return
            } catch (e: Exception) {
                opened?.close()
                lastErr = e
                log(I18n.t("  第 $attempt 次认证失败（${e.message}），重试…", "  round 2 attempt $attempt failed (${e.message}), retrying…"))
                delay(600)
            }
        }
        throw RuntimeException(I18n.t("054C:0336 服务模式认证失败：${lastErr?.message}", "Round 2 authentication failed on 054C:0336: ${lastErr?.message}"), lastErr)
    }

    private fun sendSenserPacket(pFunc: Int, data: ByteArray, readTimeoutMs: Int = 20000): Pair<Int, ByteArray> {
        if (!healthy) throw RuntimeException("Session state unknown; aborting further commands")
        val t = svcTransport ?: throw RuntimeException("Not connected to Sony Service Mode")

        try {
            var offset = 0
            while (offset < data.size) {
                val rem = data.size - offset
                val sliceLen = minOf(rem, SENSER_PART_MAX)
                val hdr = packSenserHeader(rem, pFunc, sequence)
                val packet = ByteArray(hdr.size + sliceLen)
                hdr.copyInto(packet, 0)
                data.copyInto(packet, hdr.size, offset, offset + sliceLen)
                t.writeAll(packet, timeoutMs = 20000)
                offset += sliceLen
            }

            var out = ByteArray(0)
            var received = 0
            var total: Int? = null
            var responseCode = 0
            val hdrReadLen = maxOf(t.epIn.maxPacketSize, 64)

            while (true) {
                var raw = ByteArray(0)
                for (r in 0 until 4) {
                    raw = t.readChunk(hdrReadLen, timeoutMs = readTimeoutMs)
                    if (raw.isNotEmpty()) break
                }
                if (raw.size < SENSER_HDR_SIZE) {
                    throw RuntimeException("Service answer header is ${raw.size} bytes, expected >= $SENSER_HDR_SIZE")
                }
                val hdr = unpackSenserHeader(raw, 0)
                if (hdr.sequence != sequence) {
                    throw RuntimeException("Wrong Senser sequence ${hdr.sequence} (expected $sequence)")
                }
                responseCode = hdr.response
                if (total == null) {
                    require(hdr.size in 0..79_032_108) { "Unexpected USB response length ${hdr.size}" }
                    total = hdr.size
                    out = ByteArray(total)
                }
                val part = minOf(total - received, SENSER_PART_MAX)
                var got = 0
                if (raw.size > SENSER_HDR_SIZE) {
                    val extra = raw.size - SENSER_HDR_SIZE
                    if (extra > part) {
                        throw RuntimeException("Service answer header overran part by ${extra - part} bytes")
                    }
                    raw.copyInto(out, received, SENSER_HDR_SIZE)
                    received += extra
                    got += extra
                }
                var empty = 0
                while (got < part) {
                    val want = minOf(part - got, BULK_CHUNK_MAX)
                    val ask = ((want + SENSER_PKT_ALIGN - 1) / SENSER_PKT_ALIGN) * SENSER_PKT_ALIGN
                    val chunk = t.readChunk(ask, timeoutMs = readTimeoutMs)
                    if (chunk.isEmpty()) {
                        empty++
                        if (empty > 4) {
                            throw RuntimeException("Service answer stalled at ${received}/$total bytes")
                        }
                        continue
                    }
                    if (chunk.size > want) {
                        throw RuntimeException("Service answer overran part by ${chunk.size - want} bytes")
                    }
                    empty = 0
                    chunk.copyInto(out, received)
                    received += chunk.size
                    got += chunk.size
                }
                if (received >= total) break
            }
            sequence++
            return responseCode to out
        } catch (e: Exception) {
            healthy = false
            throw e
        }
    }

    private fun jiritsuCmd(
        cmd: Int,
        body: ByteArray,
        allowMissing: Boolean = false,
        readTimeoutMs: Int = 20000,
    ): ByteArray? {
        require(cmd in setOf(15, 16, 17, 18)) { "Disallowed Jiritsu command $cmd" }
        val (resp, out) = sendSenserPacket(SENSER_PFUNC_ADJUST, packJiritsuCommand(cmd, body), readTimeoutMs)
        if (resp != 0 || out.size < 4) {
            throw RuntimeException("Malformed Jiritsu response code=$resp len=${out.size}")
        }
        val status = ByteBuffer.wrap(out, 0, 4).order(ByteOrder.LITTLE_ENDIAN).int
        if (allowMissing && status == 0x10000006) {
            return null
        }
        if (status != 0) {
            throw RuntimeException("Jiritsu status 0x${status.toUInt().toString(16)}")
        }
        return out.copyOfRange(4, out.size)
    }

    private fun partPath(name: String): String {
        require(name in ALLOWED_NAMES || PART_PATH.matches(JIRITSU_PREFIX + name)) { "Filename not allowed: $name" }
        return JIRITSU_PREFIX + name
    }

    /** Exact path selection: a single leading NUL, no trailing padding, as the Windows loader sends it. */
    private fun selectPath(path: String) {
        require(path in ALLOWED_PATHS || PART_PATH.matches(path)) { "Path not allowed: $path" }
        val pathBytes = path.toByteArray(Charsets.US_ASCII)
        val body = ByteArray(1 + pathBytes.size)
        body[0] = 0
        pathBytes.copyInto(body, 1)
        jiritsuCmd(15, body)
    }

    private fun select(name: String) {
        require(name in ALLOWED_NAMES) { "Filename not allowed: $name" }
        selectPath(JIRITSU_PREFIX + name)
    }

    private fun readPath(path: String, missingOk: Boolean = false): ByteArray? {
        selectPath(path)
        return jiritsuCmd(17, GET_BODY, allowMissing = missingOk)
    }

    private fun writePath(path: String, data: ByteArray, readTimeoutMs: Int = 20000) {
        require(data.isNotEmpty() && data.size <= MAX_TEMP_SIZE) { "Invalid write size ${data.size}" }
        require(path != MOUNT_INFO)
        selectPath(path)
        val body = ByteArray(3 + data.size)
        body[0] = 0
        body[1] = 0xFF.toByte()
        body[2] = 0
        data.copyInto(body, 3)
        jiritsuCmd(16, body, readTimeoutMs = readTimeoutMs)
    }

    private fun deletePath(path: String) {
        require(path != MOUNT_INFO)
        selectPath(path)
        jiritsuCmd(18, DELETE_BODY)
    }

    fun readFile(name: String, missingOk: Boolean = false): ByteArray? = readPath(partPath(name), missingOk)

    fun writeFile(name: String, data: ByteArray) = writePath(partPath(name), data)

    fun removeFile(name: String) {
        require(name in ALLOWED_NAMES) { "Filename not allowed: $name" }
        deletePath(JIRITSU_PREFIX + name)
    }

    fun checkEmptyPreflight() {
        val stale = listOf(STAGE_NAME, TRIGGER_NAME, RESULT_NAME).filter { readFile(it, missingOk = true) != null }
        if (stale.isNotEmpty()) {
            throw RuntimeException(
                "Leftover files in /tmp/jiritsu/: $stale. Tap 'Clean /tmp/jiritsu' first."
            )
        }
    }

    fun cleanupScratch() {
        for (fn in listOf(TRIGGER_NAME, STAGE_NAME, RESULT_NAME)) {
            try {
                if (readFile(fn, missingOk = true) != null) {
                    removeFile(fn)
                    val gone = readFile(fn, missingOk = true) == null
                    log("[CLEAN] /tmp/jiritsu/$fn removed=$gone")
                }
            } catch (e: Exception) {
                log("[WARN] Cleanup failed for $fn: ${e.message}")
            }
        }
    }

    /** Read-only firmware identity check, the same known answer the Windows formal loader uses. */
    private fun verifyFirmwareIdentity() {
        val info = readPath(DEVICE_INFO_PATH, missingOk = true)
            ?: throw RuntimeException(I18n.t("相机未返回 DeviceInfo.xml；未发送任何内容。", "DeviceInfo.xml was not returned by the camera; nothing was sent."))
        val hash = ElfVerifier.sha256Hex(info)
        if (hash != DEVICE_INFO_SHA256) {
            throw RuntimeException(
                I18n.t(
                    "DeviceInfo.xml 不是 ILME-FX30 6.01 的文件（${info.size} B，SHA-256 $hash）；未发送任何内容。",
                    "DeviceInfo.xml is not the ILME-FX30 6.01 file (${info.size} B, SHA-256 $hash); nothing was sent."
                )
            )
        }
        log(I18n.t("  [OK] 固件身份核验通过：DeviceInfo.xml 与 ILME-FX30 6.01 一致", "  [OK] identity check passed: DeviceInfo.xml is the ILME-FX30 6.01 file"))
    }

    /** Delete only when the camera still holds exactly the expected bytes; anything else is reported. */
    private fun deleteExact(path: String, expected: ByteArray, label: String): String? {
        return try {
            val data = readPath(path, missingOk = true)
            if (data == null) {
                null
            } else if (!data.contentEquals(expected)) {
                "$label: " + I18n.t("外来内容，已保留", "foreign contents retained")
            } else {
                deletePath(path)
                if (readPath(path, missingOk = true) != null) {
                    "$label: " + I18n.t("删除未确认", "delete unconfirmed")
                } else {
                    log(I18n.t("  已清理临时文件 $label", "  scratch file removed: $label"))
                    null
                }
            }
        } catch (e: Exception) {
            "$label: " + I18n.t("清理错误", "cleanup error") + " ${e.message}"
        }
    }

    private fun isRamfxResult(data: ByteArray): Boolean {
        val first = data.toString(Charsets.UTF_8).lineSequence().firstOrNull().orEmpty()
        return first.startsWith("ramfxchunk 1 for ILME-FX30 6.01") ||
            first.startsWith("ramfxmenu 1 for ILME-FX30 6.01")
    }

    /**
     * Chunked RAMFX load, mirroring the verified Windows flow: parts first, trigger last,
     * every upload read back before the trigger, then all scratch files removed.
     */
    suspend fun loadChunked(parts: List<ScratchPart>, trigger: ByteArray): ChunkedReport {
        require(parts.isNotEmpty()) { "No RAMFX parts supplied" }
        require(trigger.isNotEmpty() && trigger.size <= MAX_TEMP_SIZE) { "Invalid trigger size ${trigger.size}" }
        val triggerData = trigger.copyOf()

        log(I18n.t("[3/5] 核验固件身份与残留检查…", "[3/5] checking firmware identity and leftovers…"))
        verifyFirmwareIdentity()

        check(readPath(PILOT_DSO_PATH, true) == null && readPath(PILOT_DSO_LEGACY_PATH, true) == null) {
            I18n.t("检测到 Pilot 文件，已停止 RAMFX。请到 Pilot 页面一键检测。", "Pilot files found. Stop RAMFX and check Pilot first.")
        }
        for ((path, label) in listOf(MENU_RESULT_PATH to "menu result", TRIGGER_RESULT_PATH to "trigger result")) {
            val data = readPath(path, missingOk = true)
            if (data != null) {
                throw RuntimeException(
                    I18n.t(
                        "相机 RAM 盘上仍留有$label（${data.size} B，SHA-256 ${ElfVerifier.sha256Hex(data)}）。请先查看，然后点「清理临时文件」。",
                        "$label is still on the camera RAM disk (${data.size} B, SHA-256 ${ElfVerifier.sha256Hex(data)}). " +
                            "Review it, then tap 'Clean scratch' first."
                    )
                )
            }
        }
        if (readPath(BUSY_PATH, missingOk = true) != null) {
            throw RuntimeException(I18n.t("相机忙标记 /tmp/jbusy 存在：相机会拒绝触发库。已安全停止。", "/tmp/jbusy exists; the camera would refuse the trigger."))
        }

        val leftoverTrigger = readPath(TRIGGER_PATH, missingOk = true)
        if (leftoverTrigger != null) {
            if (!leftoverTrigger.contentEquals(triggerData)) {
                throw RuntimeException(I18n.t("服务分区上已有一个不属于本包的 libJit.so；未覆盖任何内容。", "A foreign libJit.so is already on the service partition; nothing was overwritten."))
            }
            deleteExact(TRIGGER_PATH, triggerData, "leftover trigger")?.let { throw RuntimeException(it) }
        }

        val reusable = HashSet<String>()
        for (p in parts) {
            val data = readPath(partPath(p.name), missingOk = true) ?: continue
            if (!data.contentEquals(p.bytes)) {
                throw RuntimeException(I18n.t("${partPath(p.name)} 存在外来内容；未覆盖任何内容。", "Foreign contents at ${partPath(p.name)}; nothing was overwritten."))
            }
            reusable.add(p.name)
            log(I18n.t("  复用已校验的残留分块 ${p.name}", "  reusing verified leftover ${p.name}"))
        }

        log(I18n.t("[4/5] 传输分块（逐片写入 + 读回校验）…", "[4/5] transferring parts (write + read-back)…"))
        val managed = HashSet<String>()
        var primary: Exception? = null
        try {
            for (p in parts) {
                val path = partPath(p.name)
                if (p.name !in reusable) {
                    writePath(path, p.bytes)
                }
                managed.add(path)
                val back = readPath(path) ?: throw RuntimeException("${p.name}: read-back returned no file")
                if (!back.contentEquals(p.bytes)) throw RuntimeException("${p.name}: read-back mismatch")
                log(I18n.t("  ${p.name}  ${p.bytes.size} 字节  读回一致", "  ${p.name}  ${p.bytes.size} B  read-back identical"))
            }
            log(I18n.t("[5/5] 写入触发库，等待相机装配 RAMFX（最长约 30 秒）…", "[5/5] writing the trigger; the camera assembles RAMFX (up to ~30 s)…"))
            // The camera loads the module before answering the trigger write; allow the same 30 s as the Windows loader.
            writePath(TRIGGER_PATH, triggerData, readTimeoutMs = 30_000)
            log(I18n.t("  [OK] 触发库已接受", "  [OK] trigger accepted"))
        } catch (e: Exception) {
            primary = e
        }

        val errors = ArrayList<String>()
        for (p in parts.asReversed()) {
            if (partPath(p.name) in managed) {
                deleteExact(partPath(p.name), p.bytes, p.name)?.let { errors.add(it) }
            }
        }
        deleteExact(TRIGGER_PATH, triggerData, "trigger")?.let { errors.add(it) }
        for (err in errors) log(I18n.t("  [警告] $err", "  [WARN] $err"))

        if (primary != null) {
            val suffix = if (errors.isEmpty()) "" else " (cleanup: ${errors.joinToString("; ")})"
            throw RuntimeException("${primary.message}$suffix", primary)
        }
        if (errors.isNotEmpty()) {
            throw RuntimeException(I18n.t("清理需要注意：${errors.joinToString("; ")}", "Cleanup needs attention: ${errors.joinToString("; ")}"))
        }

        val triggerText = readPath(TRIGGER_RESULT_PATH, missingOk = true)?.toString(Charsets.UTF_8).orEmpty()
        val moduleText = readPath(MENU_RESULT_PATH, missingOk = true)?.toString(Charsets.UTF_8).orEmpty()
        if (triggerText.isEmpty()) log(I18n.t("  [警告] 相机上缺少触发结果文件", "  [WARN] trigger result file is missing on the camera"))
        if (moduleText.isEmpty()) log(I18n.t("  [警告] 相机上缺少 RAMFX 模块结果文件", "  [WARN] RAMFX module result file is missing on the camera"))
        return ChunkedReport(triggerText, moduleText)
    }

    /** Unload: remove the published parts and trigger, never anything with foreign contents. */
    fun removeChunked(parts: List<ScratchPart>, trigger: ByteArray) {
        verifyFirmwareIdentity()
        val errors = ArrayList<String>()
        for (p in parts) {
            deleteExact(partPath(p.name), p.bytes, p.name)?.let {
                errors.add(it)
                log(I18n.t("  [警告] $it", "  [WARN] $it"))
            }
        }
        deleteExact(TRIGGER_PATH, trigger, "trigger")?.let {
            errors.add(it)
            log(I18n.t("  [警告] $it", "  [WARN] $it"))
        }
        if (errors.isNotEmpty()) {
            throw RuntimeException(I18n.t("清理需要注意：${errors.joinToString("; ")}", "Cleanup needs attention: ${errors.joinToString("; ")}"))
        }
    }

    /** Clean scratch: parts, trigger, legacy names, and RAMFX result files only. */
    fun cleanScratch(parts: List<ScratchPart>, trigger: ByteArray) {
        val errors = ArrayList<String>()
        for (p in parts) {
            deleteExact(partPath(p.name), p.bytes, p.name)?.let {
                errors.add(it)
                log(I18n.t("  [警告] $it", "  [WARN] $it"))
            }
        }
        deleteExact(TRIGGER_PATH, trigger, "trigger")?.let {
            errors.add(it)
            log(I18n.t("  [警告] $it", "  [WARN] $it"))
        }

        for (path in listOf(JIRITSU_PREFIX + STAGE_NAME, JIRITSU_PREFIX + RESULT_NAME)) {
            try {
                if (readPath(path, missingOk = true) == null) continue
                deletePath(path)
                if (readPath(path, missingOk = true) == null) {
                    log(I18n.t("  已清理临时文件 $path", "  scratch file removed: $path"))
                } else {
                    errors.add("$path: " + I18n.t("删除未确认", "delete unconfirmed"))
                }
            } catch (e: Exception) {
                errors.add("$path: ${e.message}")
            }
        }

        for (path in listOf(MENU_RESULT_PATH, TRIGGER_RESULT_PATH)) {
            val data = try {
                readPath(path, missingOk = true)
            } catch (e: Exception) {
                errors.add("$path: ${e.message}")
                null
            } ?: continue
            val digest = ElfVerifier.sha256Hex(data)
            if (!isRamfxResult(data)) {
                log(I18n.t("  [警告] $path：外来内容，已保留（${data.size} B，SHA-256 $digest）", "  [WARN] $path: foreign contents retained (${data.size} B, SHA-256 $digest)"))
                continue
            }
            log(I18n.t("  $path：RAMFX 结果 ${data.size} B，SHA-256 $digest", "  $path: RAMFX result ${data.size} B, SHA-256 $digest"))
            try {
                deletePath(path)
                if (readPath(path, missingOk = true) == null) {
                    log(I18n.t("  已清理临时文件 $path", "  scratch file removed: $path"))
                } else {
                    errors.add("$path: " + I18n.t("删除未确认", "delete unconfirmed"))
                }
            } catch (e: Exception) {
                errors.add("$path: ${e.message}")
            }
        }

        if (errors.isNotEmpty()) {
            throw RuntimeException(I18n.t("清理需要注意：${errors.joinToString("; ")}", "Cleanup needs attention: ${errors.joinToString("; ")}"))
        }
    }

    suspend fun runModule(payload: VerifiedPayload): String {
        val digest = payload.sha256
        try {
            log("[STAGE] Writing ${payload.name} (${payload.bytes.size} B) -> $STAGE_NAME...")
            writeFile(STAGE_NAME, payload.bytes)
            val back = readFile(STAGE_NAME) ?: throw RuntimeException("Stage readback returned null")
            val backSha = ElfVerifier.sha256Hex(back)
            if (!backSha.equals(digest, ignoreCase = true)) {
                throw RuntimeException("Stage SHA-256 mismatch -- nothing triggered!")
            }
            log("[STAGE] Full SHA-256 readback verified ($backSha).")

            log("[EXEC] Triggering $TRIGGER_NAME (100% RAM-only)...")
            writeFile(TRIGGER_NAME, payload.bytes)

            var resultBytes: ByteArray? = null
            for (poll in 0 until 120) {
                val r = readFile(RESULT_NAME, missingOk = true)
                if (r != null && r.isNotEmpty()) {
                    resultBytes = r
                    break
                }
                delay(500)
            }
            val raw = resultBytes ?: throw RuntimeException("Timed out waiting for $RESULT_NAME from camera")
            return String(raw, Charsets.UTF_8)
        } finally {
            cleanupScratch()
        }
    }


    private fun writeExactPath(path: String, data: ByteArray, label: String) {
        require(data.isNotEmpty() && data.size <= MAX_TEMP_SIZE) { "Invalid $label size ${data.size}" }
        writePath(path, data, readTimeoutMs = 120_000)
        val back = readPath(path, missingOk = false) ?: throw RuntimeException("$label readback missing")
        if (!back.contentEquals(data)) throw RuntimeException("$label readback mismatch")
        log("[OK] $label readback verified (${data.size} B, ${ElfVerifier.sha256Hex(back)})")
    }

    fun readAbsolute(path: String, missingOk: Boolean = false): ByteArray? = readPath(path, missingOk)

    // Diagnostic only. Some camera file transports return empty procfs files.
    fun inspectUsrMount(): String = try {
        val data = readPath(MOUNT_INFO, true)
        PilotDiagnostics.mountInfo(data).also {
            if (it == "unknown") log("[WARN] mountinfo: ${PilotDiagnostics.mountDiagnostic(data)} · ${data?.size ?: 0} B")
        }
    } catch (e: Exception) {
        if (!healthy) throw e
        log("[WARN] mountinfo: ${e.message}")
        "unknown"
    }

    internal fun requireNoInstalledDso() = PilotGuard.requireNoInstalledDso { readPath(it, missingOk = true) }

    fun pilotPreflight() {
        val occupied = pilotOccupancy()
        require(occupied.isEmpty()) { "Occupied: ${occupied.joinToString()}; preserve files for recovery" }
    }

    fun pilotOccupancy(): List<String> {
        verifyFirmwareIdentity()
        return listOf(PRELOAD, BUSY_PATH, MENU_RESULT_PATH, TRIGGER_RESULT_PATH, TRIGGER_PATH, PILOT_AP_STAGED, PILOT_AP_MODE,
            PILOT_AP_PLAN, PILOT_AP_PILOT, PILOT_AP_WBI_HOST, PILOT_AP_RESULT, WBI_TEMP,
            PILOT_CP_STAGED, PILOT_CP_MODE, PILOT_CP_PLAN, PILOT_CP_RESULT,
            "/tmp/jiritsu/.pilotflash.result.tmp", "/tmp/jiritsu/.cpflash.result.tmp",
            "/tmp/jiritsu/.pilotflash.wbi.bak.tmp").filter { readPath(it, true) != null }
    }

    internal fun clearUpdateReceipt(saved: ByteArray) {
        check(PilotDiagnostics.isUpdate(saved) && pilotOccupancy() == listOf(PILOT_AP_RESULT))
        check(inspectUsrMount() == "ro" && readPath(BUSY_PATH, true) == null && saved.contentEquals(readPath(PILOT_AP_RESULT)))
        deletePath(PILOT_AP_RESULT)
        pilotPreflight()
    }

    internal fun removeVerifiedApScratch(files: Map<String,ByteArray>) {
        val update = PILOT_AP_PILOT in files
        val paths = if (update) ApScratch.updatePaths else ApScratch.paths
        if (update) {
            check(inspectUsrMount() == "ro" && readPath(PILOT_DSO_LEGACY_PATH, true) == null)
            check(files.getValue(PILOT_AP_PILOT).contentEquals(readAbsolute(PILOT_DSO_PATH)))
        }
        check(files.keys == paths.toSet() && pilotOccupancy().toSet() == files.keys)
        // Check the entire snapshot before the first deletion; retain the receipt until last.
        for (path in paths) check(files.getValue(path).contentEquals(readPath(path))) { "Changed: $path" }
        for (path in paths) {
            check(readPath(BUSY_PATH, true) == null && files.getValue(path).contentEquals(readPath(path))) { "Busy or changed: $path" }
            deletePath(path)
            check(readPath(path, true) == null) { "Cleanup failed: $path" }
        }
        pilotPreflight()
    }

    suspend fun pilotWriter(assets: PilotAssets, cp: Boolean, mode: String,
                            writerOverride: ByteArray? = null,
                            archive: (String, ByteArray) -> Unit): Map<String,String> {
        pilotPreflight()
        // Re-read after the AP probe and before staging any persistent install inputs.
        if (!cp && mode == "write") requireNoInstalledDso()
        require(writerOverride == null || !cp) { "Writer override is AP-only" }
        val writer = writerOverride ?: if (cp) assets.cpWriter else assets.apWriter
        val inputs = linkedMapOf<String, ByteArray>()
        if (cp) {
            require(mode in setOf("check", "apply", "restore", "force-restore"))
            inputs[PILOT_CP_PLAN] = assets.cpPlan
        } else {
            require(mode in setOf("check", "write", "restore", "pilot", "clear-wbi", "restore-wbi", "purge"))
            if (mode in setOf("check", "write", "restore", "purge")) inputs[PILOT_AP_PLAN] = assets.apPlan
            if (mode == "write" || mode == "pilot") inputs[PILOT_AP_PILOT] = assets.pilotDso
        }
        inputs[if (cp) PILOT_CP_MODE else PILOT_AP_MODE] = "$mode\n".toByteArray()
        inputs[if (cp) PILOT_CP_STAGED else PILOT_AP_STAGED] = writer
        for ((path, data) in inputs) writeExactPath(path, data, path)
        val resultPath = if (cp) PILOT_CP_RESULT else PILOT_AP_RESULT
        require(readPath(resultPath, true) == null && readPath(TRIGGER_PATH, true) == null)
        writePath(TRIGGER_PATH, writer, 120_000)
        val raw = waitPilotResult(resultPath)
        archive("$mode.result", raw)
        log(raw.toString(Charsets.US_ASCII).trim())

        val executionFiles = linkedMapOf(TRIGGER_PATH to writer) + inputs
        var disarmError: Exception? = null
        for ((path, expected) in executionFiles) {
            try {
                val actual = readPath(path, true) ?: continue
                check(actual.contentEquals(expected)) { "Changed staging file: $path" }
                deletePath(path)
                check(readPath(path, true) == null) { "Cleanup failed: $path" }
            } catch (e: Exception) {
                if (disarmError == null) disarmError = e
            }
        }
        if (!cp) readPath(WBI_TEMP, true)?.let {
            PilotGuard.wbi(it)
            archive("$mode.wbi", it)
            inputs[WBI_TEMP] = it
        }
        disarmError?.let { throw it }

        val fields = PilotGuard.result(raw, cp, mode)
        val owned = linkedMapOf<String, ByteArray>()
        inputs[WBI_TEMP]?.let { owned[WBI_TEMP] = it }
        owned[resultPath] = raw
        for ((path, expected) in owned) {
            val actual = readPath(path, true) ?: continue
            require(actual.contentEquals(expected)) { "Changed staging file: $path" }
            deletePath(path)
            check(readPath(path, true) == null) { "Cleanup failed: $path" }
        }
        return fields
    }

    private suspend fun waitPilotResult(path: String): ByteArray {
        repeat(120) {
            readPath(path, true)?.let { return it }
            delay(1000)
        }
        error("Pilot timeout; preserve camera state and do not power off")
    }

    fun close() {
        val t = svcTransport
        svcTransport = null
        if (t != null) {
            if (healthy) {
                try {
                    t.stopSenser()
                } catch (_: Exception) {
                }
            }
            t.close()
        }
    }
}
