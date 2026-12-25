package com.fx30.ramfx

import okhttp3.OkHttpClient
import okhttp3.Request
import org.kohsuke.github.GHAsset
import org.kohsuke.github.GHRelease
import org.kohsuke.github.GitHubAbuseLimitHandler
import org.kohsuke.github.GitHubBuilder
import org.kohsuke.github.GitHubRateLimitHandler
import org.kohsuke.github.extras.okhttp3.OkHttpGitHubConnector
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

    fun fetchLatestRelease(repo: String = DEFAULT_REPO): UpdateRelease {
        val github = GitHubBuilder()
            .withConnector(OkHttpGitHubConnector(httpClient))
            .withRateLimitHandler(GitHubRateLimitHandler.FAIL)
            .withAbuseLimitHandler(GitHubAbuseLimitHandler.FAIL)
            .build()
        val repository = github.getRepository(repo)
        val release = repository.latestRelease
            ?: throw IOException("GitHub repository $repo has no latest release")
        return release.toUpdateRelease()
    }

    private fun GHRelease.toUpdateRelease(): UpdateRelease =
        UpdateRelease(
            tagName = tagName.orEmpty(),
            name = name.orEmpty(),
            body = body.orEmpty(),
            htmlUrl = htmlUrl?.toExternalForm().orEmpty(),
            assets = listAssets().toList().map { it.toUpdateAsset() }
        )

    private fun GHAsset.toUpdateAsset(): UpdateAsset =
        UpdateAsset(
            name = name.orEmpty(),
            downloadUrl = browserDownloadUrl.orEmpty(),
            size = size,
            contentType = contentType
        )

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
            onlyHash = hash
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
