package com.fx30.ramfx

import android.content.Context
import org.json.JSONObject

class PilotAssets(load: (String) -> ByteArray) {
    constructor(context: Context) : this({ name -> context.assets.open("pilot/$name").use { it.readBytes() } })
    private fun verified(name: String, digest: String) = loadFile(name).also {
        require(ElfVerifier.sha256Hex(it) == digest) { "SHA-256 mismatch: $name" }
    }
    private val loadFile = load
    val apWriter = verified("pilot_ap_flash.so", "7c388eb2eb26e6f5d810d5fa252492e5eec0e242d8600ddc4798deafeb169530")
    // Upstream-default build: its compiled-in bootstrap path is /usr/lib/pilot.so,
    // used only by the ap-legacy-purge action. Not a substitute for apWriter.
    // Lazy: a corrupted maintenance-only asset must not take down basic diagnostics.
    val legacyWriter by lazy { verified("pilot_ap_flash_generic.so", "0cc4de23fd28cf05c7881f3911248b0f46884875e35de154769cc0285000d9b1") }
    val cpWriter = verified("pilot_cp_flash.so", "10147e91eab2c25e59b849e8fd425ead53c94a33d7c269f2a1aa7f1aafbb6f9a")
    val pilotDso = verified("pilot_fx30.so", "9319cfd889c10ceb5b00b26af54ea60ef2c9dbbcfce898f7231f39625ec3e0de")
    val apPlan = verified("ap-patch-plan.bin", "f0cfd5aa88a5032c263983db15fe79a049f05e403989e1710a8160bf746be509")
    val cpPlan = verified("cpflash-plan.bin", "903a3d94442dadd14e128a40219bd140f68383cd97e8b36a58aeb1cc3d81eafc")
    val map = JSONObject(verified("fx30-patch-fixed.json", "f5a2f8997e26bbc760dff1359ac5a09f8b6d6db6f3555c409b2bb731ce5c8dbf").toString(Charsets.UTF_8))
    val ap = ImageSpec(map, false)
    val cp = ImageSpec(map.getJSONObject("cp").getJSONObject("patch"), true)
}

class ImageSpec(spec: JSONObject, cp: Boolean) {
    private val target = spec.getJSONObject("target")
    val size = target.getInt(if (cp) "size_bytes" else "binary_size")
    val stock = target.getString(if (cp) "sha256" else "binary_sha256")
    val patched = target.getString(if (cp) "patched_sha256" else "patched_binary_sha256")
    private val windows = spec.getJSONArray("patches").let { list ->
        List(list.length()) { i ->
            val w = list.getJSONObject(i)
            val offset = if (cp) w.getInt("offset") else Integer.decode(w.getString("file_offset"))
            val original = w.getString(if (cp) "before" else "original_bytes").replace(" ", "")
            offset to original.chunked(2).map { it.toInt(16).toByte() }.toByteArray()
        }
    }
    // Only normalize a private readback, never the saved preimage or the camera.
    fun classify(data: ByteArray): String {
        require(data.size == size) { "Image length ${data.size} != $size" }
        return when (ElfVerifier.sha256Hex(data)) {
            stock -> "baseline"
            patched -> "patched"
            "db3a6565e77861a6bc4f485d29808869c64b076e9b406add9f7970743c7250e7",
            "fc4cda0ea998e3f8a11563198415e8a20884edebf12ad052b408be8d2ea48226" -> "legacy"
            else -> {
                val saved = windows.map { (offset, bytes) -> data.copyOfRange(offset, offset + bytes.size) }
                try {
                    windows.forEach { (offset, bytes) -> bytes.copyInto(data, offset) }
                    if (ElfVerifier.sha256Hex(data) == stock) "windows-only" else "foreign"
                } finally {
                    windows.forEachIndexed { i, (offset, _) -> saved[i].copyInto(data, offset) }
                }
            }
        }
    }
}
