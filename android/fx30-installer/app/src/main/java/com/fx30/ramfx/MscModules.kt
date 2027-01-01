package com.fx30.ramfx

import android.content.Context
import android.net.Uri
import android.os.Environment
import android.os.storage.StorageManager
import android.provider.DocumentsContract as Docs
import android.provider.DocumentsContract.Document as Doc
import java.io.ByteArrayOutputStream

/** Uses only the user-selected removable card via SAF. No Service Mode or block writes. */
internal class MscModules(private val context: Context, private val tree: Uri, private val log: (String) -> Unit) {
    private val resolver = context.contentResolver
    private val volume = Docs.getTreeDocumentId(tree).substringBefore(':')
    private val root = Docs.buildDocumentUriUsingTree(tree, Docs.getTreeDocumentId(tree))
    private data class Entry(val uri: Uri, val directory: Boolean)
    companion object {
        fun mountedCards(context: Context) = context.getSystemService(StorageManager::class.java)
            .storageVolumes.filter { it.isRemovable && !it.isPrimary && !it.isEmulated && !it.uuid.isNullOrBlank() }
    }

    private fun requireMounted() {
        require(tree.authority == "com.android.externalstorage.documents" &&
            Docs.getTreeDocumentId(tree) == "$volume:" && volume.isNotBlank()) {
            I18n.t("请选择读卡器内 SD 卡的根目录", "Select the SD card root in the reader")
        }
        val card = mountedCards(context).singleOrNull { volume.equals(it.uuid, true) }
        check(card?.state == Environment.MEDIA_MOUNTED) {
            I18n.t("所选 SD 卡未挂载、只读或卷标识冲突，请重新选卡", "Selected card unavailable, read-only or ambiguous. Select it again.")
        }
    }

    private fun children(parent: Uri): Map<String, Entry> {
        val uri = Docs.buildChildDocumentsUriUsingTree(tree, Docs.getDocumentId(parent))
        val result = linkedMapOf<String,Entry>()
        val columns = arrayOf(Doc.COLUMN_DOCUMENT_ID, Doc.COLUMN_DISPLAY_NAME, Doc.COLUMN_MIME_TYPE)
        requireNotNull(resolver.query(uri, columns, null, null, null)).use { rows ->
            check(!rows.extras.getBoolean(Docs.EXTRA_LOADING) && !rows.extras.containsKey(Docs.EXTRA_ERROR))
            while (rows.moveToNext()) {
                val name = rows.getString(1)
                require(name.isNotBlank() && name !in setOf(".","..") && '/' !in name && '\\' !in name)
                val id = rows.getString(0)
                require(id == Docs.getDocumentId(parent).trimEnd('/') + (if (parent == root) "" else "/") + name) { "Unexpected document ID: $id" }
                require(result.put(name, Entry(Docs.buildDocumentUriUsingTree(tree,id), rows.getString(2) == Doc.MIME_TYPE_DIR)) == null)
            }
        }
        return result
    }

    private fun card(): Entry? {
        requireMounted()
        val entries = children(root)
        require(entries.any { it.key.equals("DCIM", true) && it.value.directory }) { "未找到 DCIM，请选择已在相机内格式化的卡根目录" }
        require(entries.keys.none { it.startsWith("fx30_stage_",true) }) { "存在未完成的暂存目录，请先检查并保留备份" }
        val matches = entries.filterKeys { it.equals("pilot", true) }
        require(matches.isEmpty() || matches.keys == setOf("pilot") && matches.getValue("pilot").directory) { "Unexpected pilot entry" }
        return entries["pilot"]
    }

    private fun snapshot(folder: Uri): Map<String,ByteArray> {
        val files = linkedMapOf<String,ByteArray>()
        var remaining = 16 * 1024 * 1024
        var count = 0
        fun walk(parent: Uri, prefix: String, depth: Int) {
            require(depth <= 8)
            for ((name, entry) in children(parent)) {
                require(++count <= 512) { "Too many files; use desktop backup" }
                val path = prefix + name
                if (entry.directory) walk(entry.uri, "$path/", depth + 1) else {
                    val out = ByteArrayOutputStream()
                    requireNotNull(resolver.openInputStream(entry.uri)).use { source ->
                        val buffer = ByteArray(32768)
                        while (true) {
                            val n = source.read(buffer)
                            if (n < 0) break
                            remaining -= n
                            require(remaining >= 0) { "pilot/ > 16 MiB; use desktop backup" }
                            out.write(buffer,0,n)
                        }
                    }
                    files[path] = out.toByteArray()
                }
            }
        }
        walk(folder,"",0)
        return files
    }

    private fun create(parent: Uri, name: String, directory: Boolean): Uri {
        val uri = requireNotNull(Docs.createDocument(resolver,parent,if (directory) Doc.MIME_TYPE_DIR else "application/octet-stream",name))
        check(Docs.getDocumentId(uri) == Docs.getDocumentId(parent) + (if (parent == root) "" else "/") + name) { "Unexpected filename: $uri" }
        return uri
    }
    private fun rename(uri: Uri, name: String): Uri {
        requireMounted()
        val renamed = requireNotNull(Docs.renameDocument(resolver,uri,name))
        check(Docs.getDocumentId(renamed) == "$volume:$name") { "Unexpected rename: $renamed" }
        return renamed
    }
    private fun verify(uri: Uri, expected: Map<String,ByteArray>) {
        val actual = snapshot(uri)
        check(expected.keys == actual.keys && expected.all { (k,v) -> v.contentEquals(actual[k]) }) { "SD readback mismatch" }
    }
    private var before: Map<String,ByteArray>? = null
    private var existing: Entry? = null
    private lateinit var target: Map<String,ByteArray>
    var hasChanges = false
        private set
    var blocked = false
        private set
    private lateinit var pack: Map<String,ByteArray>
    fun inspect(imported: Map<String,ByteArray>?): ModuleChoices {
        requireMounted()
        existing = card()
        val old = existing?.let { snapshot(it.uri) }.orEmpty()
        require(imported != null || old.isNotEmpty()) { "请先导入完整模块包 / Import a full ZIP first" }
        before = old
        pack = imported ?: ModulePack.cardCatalog(old)
        return ModuleChoices(pack,old)
    }
    fun preview(choices: ModuleChoices): String {
        val old = requireNotNull(before)
        val plan = ModulePack.plan(pack,old,choices.selected,choices.enabled,choices.policies)
        target = plan.target
        blocked = plan.blocked
        hasChanges = !blocked && plan.changes.isNotEmpty()
        require(target.size + target.keys.flatMap { path ->
            path.indices.filter { path[it] == '/' }.map { path.take(it) }
        }.distinct().size <= 512) { "Too many files; use desktop backup" }
        require(target.values.sumOf { it.size.toLong() } <= 16L * 1024 * 1024)
        before = old
        return buildString {
            appendLine("SD · $volume:/pilot/ · FX30 6.01")
            for (name in choices.missing) appendLine(if (name in plan.selected)
                I18n.t("补装：$name", "Restore: $name") else I18n.t("缺失，移出启动清单：$name", "Missing, remove from startup: $name"))
            val chosen = plan.rows.filter { it.path in plan.selected }
            val updates = chosen.count { it.binary == ModuleUpdates.State.UPDATE }
            val added = chosen.count { it.binary == ModuleUpdates.State.ADD }
            val configs = chosen.sumOf { row -> row.configs.values.count {
                it == ModuleUpdates.State.UPDATE || it == ModuleUpdates.State.ADD || it == ModuleUpdates.State.MERGED
            } }
            appendLine(I18n.t("模块更新 $updates · 新增 $added · 配置变化 $configs", "Updates $updates · Add $added · Config changes $configs"))
            if (blocked) appendLine(I18n.t("卡上有较新或版本未知的文件，已停止整包写入。请核对模块来源。", "Newer or unknown files on card. Deployment blocked; check module sources."))
            val previous = old["modules.json"]?.let(ModulePack::names).orEmpty()
            appendLine(I18n.t("启动 ${plan.active.size}/32", "Active ${plan.active.size}/32"))
            for (name in plan.active - previous.toSet()) appendLine("+ $name")
            for (name in previous - plan.active.toSet()) appendLine("− $name")
            for (path in plan.invalid) appendLine(I18n.t("配置损坏，保留原文件：", "Invalid config retained: ") + path)
            for (row in chosen) {
                appendLine("\n" + row.label())
                if (row.binary == ModuleUpdates.State.UNKNOWN) appendLine(I18n.t("⚠ 无版本关系，手动替换", "⚠ Unverified version replacement"))
                if (choices.policies[row.path] == ModulePack.Policy.RESET) appendLine(I18n.t("⚠ 使用包内默认配置", "⚠ Reset to ZIP defaults"))
            }
            val shared = plan.changes.filterNot { it.endsWith(".so") || it.startsWith("modules/") }
            if (shared.isNotEmpty()) appendLine(I18n.t("\n公共文件：", "\nShared files: ") + shared.joinToString())
            if (hasChanges && existing != null) append(I18n.t("\n先暂存完整目录并核验，保留旧目录备份。", "\nStage and verify the entire folder; retain a backup."))
        }
    }
    fun deploy() {
        check(!blocked) { "Module version conflict" }
        val old = requireNotNull(before)
        check(card() == existing)
        existing?.let { verify(it.uri, old) }
        if (old.keys == target.keys && old.all { (k,v) -> v.contentEquals(target[k]) }) { log("[OK] 已是当前模块包，未写入"); return }
        val stamp = System.currentTimeMillis()
        val stageName = "fx30_stage_$stamp"
        val backupName = "fx30_backup_$stamp"
        log("SD: $volume:/$stageName")
        check(children(root).keys.none { it.equals(backupName, true) || it.equals(stageName, true) })
        requireMounted()
        val stage = create(root,stageName,true)
        val dirs = mutableMapOf("" to stage)
        for ((path,data) in target.entries.sortedBy { it.key == "modules.json" }) {
            requireMounted()
            var parent = stage
            var prefix = ""
            for (part in path.split('/').dropLast(1)) {
                prefix += "/$part"
                parent = dirs.getOrPut(prefix) { create(parent,part,true) }
            }
            val uri = create(parent,path.substringAfterLast('/'),false)
            requireNotNull(resolver.openOutputStream(uri,"w")).use { it.write(data) }
        }
        verify(stage,target)
        existing?.let { verify(it.uri,old) }
        check(children(root).filterKeys { it.equals("pilot", true) }.values.toList() == listOfNotNull(existing)) { "Card changed" }
        val backup = existing?.let { log("Backup: /$backupName"); rename(it.uri,backupName) }
        var installed: Uri? = null
        try {
            installed = rename(stage,"pilot")
            verify(installed,target)
        } catch (failure: Exception) {
            try {
                installed?.let { rename(it,stageName) }
                if (backup != null) verify(rename(backup,"pilot"),old)
            } catch (recovery: Exception) {
                error("请勿用此卡启动；手动检查 /$backupName、/$stageName 和 /pilot：${recovery.message}")
            }
            throw failure
        }
        requireMounted()
        log("[OK] FX30 6.01 · ${target.size} files verified · $volume:/pilot/")
    }
}
