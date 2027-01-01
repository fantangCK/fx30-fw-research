package com.fx30.ramfx

import okhttp3.OkHttpClient
import okhttp3.Request
import org.json.JSONObject
import org.json.JSONArray
import java.io.File
import java.io.FileOutputStream
import java.io.IOException
import java.security.MessageDigest
import java.util.concurrent.TimeUnit

data class UpdateAsset(
    val name: String,
    val downloadUrl: String,
    val size: Long,
    val digest: String? = null,
    val contentType: String? = null
)

data class UpdateRelease(
    val tagName: String,
    val name: String,
    val body: String,
    val htmlUrl: String,
    val assets: List<UpdateAsset>
) {
    fun apkAssets(): List<UpdateAsset> = UpdateChecker.apkAssets(assets)
    fun apkAsset(): UpdateAsset? = UpdateChecker.selectApkAsset(assets)
    fun sha256SumsAsset(): UpdateAsset? = UpdateChecker.selectChecksumAsset(assets)
}

object UpdateChecker {
    const val DEFAULT_REPO = "fantangCK/fx30-fw-research"
    private const val USER_AGENT = "fx30-ramfx-updater/1.0"
    private val sha256Regex = Regex("^[0-9a-fA-F]{64}$")
    private val whitespaceRegex = Regex("""\s+""")

    private val httpClient: OkHttpClient = OkHttpClient.Builder()
        .connectTimeout(15, TimeUnit.SECONDS)
        .readTimeout(30, TimeUnit.SECONDS)
        .writeTimeout(30, TimeUnit.SECONDS)
        .build()

    fun compareVersions(remote: String, current: String): Int {
        val a = numericParts(remote)
        val b = numericParts(current)
        val count = maxOf(a.size, b.size)
        for (i in 0 until count) {
            val av = a.getOrElse(i) { 0 }
            val bv = b.getOrElse(i) { 0 }
            if (av != bv) return if (av > bv) 1 else -1
        }
        return 0
    }

    private fun numericParts(version: String): List<Int> =
        Regex("\\d+").findAll(version.substringBefore('+').substringBefore('-'))
            .map { it.value.toInt() }
            .toList()

    private val releaseClient by lazy {
        httpClient.newBuilder().callTimeout(8,TimeUnit.SECONDS).retryOnConnectionFailure(false).build()
    }
    private val buildPattern = Regex("""(?i)\bbuild[ .#:_-]*(\d+)\b""")
    private val appTag = Regex("""(?i)^v?\d{1,9}(?:\.\d{1,9}){1,3}(?:[-+]build[.-]?\d{1,9})?$""")

    fun remoteBuild(release: UpdateRelease): Int? = buildPattern.find(release.name)?.groupValues?.get(1)?.toIntOrNull()
        ?: buildPattern.find(release.tagName)?.groupValues?.get(1)?.toIntOrNull()

    fun compareRelease(release: UpdateRelease, version: String, code: Int): Int {
        require(appTag.matches(release.tagName)) { "Not an installer version: ${release.tagName}" }
        val diff = compareVersions(release.tagName,version)
        return if (diff != 0) diff else remoteBuild(release)?.compareTo(code) ?: 0
    }

    // A separate module release must not hide the latest installer (and vice versa).
    internal fun stableReleases(text: String): List<UpdateRelease> {
        val items = JSONArray(text)
        return (0 until items.length()).map { items.getJSONObject(it) }
            .filterNot { it.optBoolean("draft") || it.optBoolean("prerelease") }
            .sortedByDescending { it.optString("published_at") }.map { parseRelease(it) }
    }

    fun releases(): List<UpdateRelease> {
        val query = request("https://api.github.com/repos/$DEFAULT_REPO/releases?per_page=30").build()
        return releaseClient.newCall(query).execute().use { response ->
            if (!response.isSuccessful) throw IOException("GitHub HTTP ${response.code}")
            stableReleases(response.body?.string() ?: throw IOException("Empty release"))
        }
    }

    fun latestInstaller(releases: List<UpdateRelease>) = releases.firstOrNull {
        appTag.matches(it.tagName) && it.apkAssets().isNotEmpty()
    } ?: throw IOException("No stable installer APK")

    fun fetchLatestRelease() = latestInstaller(releases())

    internal fun parseRelease(text: String) = parseRelease(JSONObject(text))
    private fun parseRelease(json: JSONObject): UpdateRelease {
        require(!json.optBoolean("draft") && !json.optBoolean("prerelease"))
        val prefix = "https://github.com/$DEFAULT_REPO/releases/"
        val page = json.getString("html_url")
        require(page.startsWith(prefix))
        val assets = json.getJSONArray("assets")
        val files = List(assets.length()) { i ->
            val file = assets.getJSONObject(i)
            val url = file.getString("browser_download_url")
            require(url.startsWith(prefix + "download/"))
            val hash = file.optString("digest").takeIf { it.startsWith("sha256:") }
                ?.removePrefix("sha256:")?.takeIf(sha256Regex::matches)
            UpdateAsset(file.getString("name"),url,file.getLong("size"),hash,file.optString("content_type"))
        }
        return UpdateRelease(json.getString("tag_name"),json.optString("name"),json.optString("body"),page,files)
    }

    fun apkAssets(assets: List<UpdateAsset>): List<UpdateAsset> =
        assets.filter {
            it.name.endsWith(".apk", ignoreCase = true) ||
                it.contentType.equals("application/vnd.android.package-archive", ignoreCase = true)
        }

    fun selectApkAsset(assets: List<UpdateAsset>): UpdateAsset? {
        val apks = apkAssets(assets)
        if (apks.isEmpty()) return null
        if (apks.size == 1) return apks.single()
        return apks.firstOrNull {
            it.name.contains("ramfx", ignoreCase = true) && it.name.contains("debug", ignoreCase = true)
        } ?: apks.firstOrNull { it.name.contains("ramfx", ignoreCase = true) }
            ?: apks.maxByOrNull { it.size }
    }

    fun safeFileName(name: String): String {
        val base = name.substringAfterLast('/').substringAfterLast('\\').ifBlank { "update.apk" }
        val cleaned = base.replace(Regex("[^A-Za-z0-9._-]"), "_")
        return if (cleaned.endsWith(".apk", ignoreCase = true)) cleaned else "$cleaned.apk"
    }

    fun selectChecksumAsset(assets: List<UpdateAsset>): UpdateAsset? =
        assets.mapNotNull { asset ->
            val score = checksumScore(asset.name)
            if (score > 0) asset to score else null
        }.maxByOrNull { it.second }?.first

    private fun checksumScore(name: String): Int {
        val n = name.lowercase()
        return when {
            n.endsWith(".sha256") || n.endsWith(".sha256sum") || n.endsWith(".sha256sums") -> 100
            n == "sha256sums.txt" || n == "sha256sum.txt" -> 95
            n.contains("sha256") -> 80
            n.contains("checksum") || n.contains("checksums") -> 60
            n.endsWith(".txt") -> 10
            else -> 0
        }
    }

    fun parseSha256Sums(text: String, fileName: String): String? {
        var onlyHash: String? = null
        var hashCount = 0
        for (line in text.lineSequence()) {
            val trimmed = line.trim()
            if (trimmed.isEmpty()) continue
            var hash: String? = null
            var listedName: String? = null

            val open = trimmed.indexOf('(')
            val close = trimmed.lastIndexOf(") = ")
            val bsdStyle = (trimmed.startsWith("SHA256", ignoreCase = true) ||
                trimmed.startsWith("SHA-256", ignoreCase = true)) && open >= 0 && close > open
            if (bsdStyle) {
                val candidate = trimmed.substring(close + 4).trim()
                if (sha256Regex.matches(candidate)) {
                    hash = candidate.lowercase()
                    listedName = trimmed.substring(open + 1, close)
                }
            }

            if (hash == null) {
                val parts = trimmed.split(whitespaceRegex).filter { it.isNotBlank() }
                hash = parts.firstOrNull { sha256Regex.matches(it) }?.lowercase()
                if (hash == null) continue
                listedName = parts.lastOrNull { !sha256Regex.matches(it) }
            }

            hashCount++
            onlyHash = if (listedName == null) hash else null
            val normalizedName = listedName
                ?.removePrefix("*")
                ?.removePrefix("./")
                ?.substringAfterLast('/')
            if (normalizedName == fileName) return hash
        }
        return if (hashCount == 1) onlyHash else null
    }


    fun fetchText(url: String): String {
        val request = request(url).build()
        httpClient.newCall(request).execute().use { response ->
            if (!response.isSuccessful) throw IOException("HTTP ${response.code}")
            return response.body?.string()
                ?: throw IOException("empty HTTP response")
        }
    }

    fun downloadAsset(asset: UpdateAsset, destination: File, progress: (bytes: Long, total: Long) -> Unit): String {
        destination.parentFile?.mkdirs()
        val tmp = File(destination.parentFile, destination.name + ".part")
        if (tmp.exists() && !tmp.delete()) throw IOException("cannot remove stale ${tmp.name}")
        val digest = MessageDigest.getInstance("SHA-256")
        var bytes = 0L
        httpClient.newCall(request(asset.downloadUrl).build()).execute().use { response ->
            if (!response.isSuccessful) throw IOException("HTTP ${response.code}")
            val body = response.body ?: throw IOException("empty download response")
            body.byteStream().use { input ->
                FileOutputStream(tmp).use { output ->
                    val buffer = ByteArray(64 * 1024)
                    while (true) {
                        val n = input.read(buffer)
                        if (n < 0) break
                        if (asset.size >= 0 && bytes + n > asset.size) throw IOException("Download exceeds advertised size")
                        digest.update(buffer, 0, n)
                        output.write(buffer, 0, n)
                        bytes += n
                        progress(bytes, asset.size)
                    }
                }
            }
        }
        if (asset.size >= 0 && bytes != asset.size) {
            tmp.delete()
            throw IOException("download size mismatch: got $bytes, expected ${asset.size}")
        }
        if (destination.exists() && !destination.delete()) {
            tmp.delete()
            throw IOException("cannot replace ${destination.name}")
        }
        if (!tmp.renameTo(destination)) {
            tmp.copyTo(destination, overwrite = true)
            tmp.delete()
        }
        return digest.digest().joinToString("") { "%02x".format(it) }
    }

    private fun request(url: String): Request.Builder =
        Request.Builder()
            .url(url)
            .header("Accept", "application/vnd.github+json")
            .header("User-Agent", USER_AGENT)
}
