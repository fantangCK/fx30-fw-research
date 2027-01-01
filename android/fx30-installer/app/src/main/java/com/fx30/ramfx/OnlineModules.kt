package com.fx30.ramfx

import java.io.File
import java.io.IOException

/** Download only an explicit FX30 module asset. Never extract paths to the filesystem. */
internal object OnlineModules {
    data class Pack(val release: UpdateRelease, val asset: UpdateAsset)
    private val zipName = Regex("""(?i)FX30[-_]Pilot[-_]Modules?[-_]6\.01(?:[-_][a-z0-9._-]+)?\.zip""")
    private const val MAX = 16L * 1024 * 1024

    fun list(releases: List<UpdateRelease>) = releases.flatMap { release ->
        release.assets.filter { zipName.matches(it.name) && it.size in 1..MAX }.map { Pack(release,it) }
    }

    internal fun expected(pack: Pack, text: (String) -> String): String {
        val name = pack.asset.name
        pack.asset.digest?.let { return it }
        val personal = "$name.sha256"
        val sums = pack.release.assets.filter { it.size in 1..131072 }
        val file = sums.firstOrNull { it.name.equals(personal,true) }
            ?: sums.firstOrNull { it.name.lowercase() in setOf("sha256sums.txt","sha256sums","sha256sum.txt") }
            ?: throw IOException("Missing SHA-256: $name")
        val value = text(file.downloadUrl).trim()
        if (!file.name.equals(personal,true) && value.matches(Regex("[a-fA-F0-9]{64}")))
            throw IOException("Missing named checksum: $name")
        return UpdateChecker.parseSha256Sums(value,name) ?: throw IOException("Missing checksum: $name")
    }

    fun download(pack: Pack, cache: File, progress: (Long,Long) -> Unit): ModulePack.Imported {
        require(zipName.matches(pack.asset.name) && pack.asset.size in 1..MAX)
        val hash = expected(pack,UpdateChecker::fetchText)
        val zip = File.createTempFile("modules-", ".zip",cache)
        try {
            val actual = UpdateChecker.downloadAsset(pack.asset,zip,progress)
            require(hash.equals(actual,true)) { "Module ZIP SHA-256 mismatch" }
            return zip.inputStream().use(ModulePack::read).also { require(it.digest == actual) }
        } finally {
            zip.delete()
            File(cache,zip.name+".part").delete()
        }
    }
}
