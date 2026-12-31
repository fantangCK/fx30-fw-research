package com.fx30.ramfx

import android.view.Gravity
import android.view.View
import android.view.ViewGroup
import android.widget.BaseAdapter
import android.widget.ListView
import com.fx30.ramfx.I18n.t

internal fun operationTitle(id: String) = when (id) {
    "msc" -> t("部署 SD 卡模块", "Deploy card modules")
    "doctor" -> t("Pilot 离线核验", "Pilot offline checks")
    "all-check" -> t("Pilot 一键检测", "Check Pilot")
    "ap-check" -> t("AP 检测", "AP check")
    "cp-check" -> t("CP 检测", "CP check")
    "ap-restore" -> t("AP 还原", "AP restore")
    "cp-restore" -> t("CP 还原", "CP restore")
    "cp-repair-restore" -> t("CP 修复还原", "CP repair")
    "wbi-restore" -> t("WBI 恢复", "WBI restore")
    "wbi-clear" -> t("WBI 清除", "Clear WBI")
    "ap-install" -> t("AP 安装", "AP installation")
    "cp-install" -> t("CP 安装", "CP installation")
    "ap-scratch" -> t("核验并清理 AP 临时文件", "Verify and clear AP staging")
    "ap-purge" -> t("删除常驻 DSO 和机内备份", "Purge DSO and backup")
    "ap-legacy-purge" -> t("清理旧版 pilot.so 残留", "Remove legacy pilot.so")
    "ap-update-pilot" -> t("Pilot 框架更新", "Pilot update")
    "ap-full-uninstall" -> t("卸载 · 还原 AP（不删除 DSO）", "Removal · restore AP only")
    "load" -> t("RAMFX · 临时安装", "RAMFX · Temporary setup")
    "self" -> t("RAMFX 离线自检", "RAMFX self-test")
    "restore" -> t("RAMFX 卸载与恢复", "RAMFX restore")
    else -> id
}

internal data class LogPreview(val title: String, val note: String = "")
private val sha = Regex("[a-fA-F0-9]{64}")
private val image = Regex("^(AP|CP): ([a-zA-Z-]+) · (.+)")
private val action = Regex("^=== PILOT ([a-z-]+)")
private val tag = Regex("^\\[(?:OK|FAIL|失败|WARN|注意|NOTICE|MSC|STAGE|CLEAN|EXEC)]\\s*")
internal fun LogLine.preview(): LogPreview {
    val original = message.trim()
    val raw = original.replace(sha) { it.value.take(8)+"…"+it.value.takeLast(8) }
    action.find(raw)?.let { return LogPreview(operationTitle(it.groupValues[1]), t("开始执行", "Started")) }
    image.matchEntire(raw)?.destructured?.let { (name,state,hash) ->
        val label = when (state) {
            "baseline" -> t("原厂镜像", "Stock image")
            "patched" -> t("Pilot 镜像", "Pilot image")
            "legacy" -> t("历史版本", "Legacy image")
            else -> t("非标准镜像", "Unexpected image")
        }
        return LogPreview("$name · $label", "SHA-256  $hash")
    }
    if (raw.startsWith("DSO: ")) return LogPreview(t("常驻框架 DSO", "Pilot DSO"),raw.substringAfter(": ").replace("absent",t("未安装","Absent")))
    if (raw.startsWith("/data/") && raw.contains("/pilot/")) return LogPreview(t("本地记录目录", "Local records"),raw.substringAfterLast('/'))
    if (raw.startsWith("[OK] /tmp/jiritsu/")) return LogPreview(t("文件读回一致", "Readback verified"),raw.substringAfter("/tmp/jiritsu/").substringBefore(' '))
    if (raw.contains("\nRESULT=")) {
        val pairs=raw.lines().drop(1).associate { it.substringBefore('=') to it.substringAfter('=') }
        val name=if(raw.lineSequence().first().contains("CPFLASH")) "CP" else "AP"
        val status=if(pairs["RESULT"]=="OK") t("执行成功","Writer OK") else t("执行异常","Writer error")
        return LogPreview("$name · $status",listOfNotNull(pairs["mode"],pairs["state"],pairs["reason"]).joinToString("  ·  "))
    }
    val clean=raw.replaceFirst(tag,"").trim('=',' ','\n')
    if (original.startsWith("[OK]") && operationTitle(clean)!=clean) return LogPreview(operationTitle(clean)+t("完成"," complete"))
    if (raw.startsWith("[失败]") || raw.startsWith("[FAIL]")) return LogPreview(t("操作失败","Operation failed"),clean)
    val lines=clean.lines()
    return LogPreview(lines.first(),lines.drop(1).joinToString("  "))
}

/** Both log surfaces render the same summaries; the original line remains available verbatim. */
internal class LogRows(private val ui:InstallerUi, private val entries:List<LogLine>, private val compact:Boolean=false):BaseAdapter() {
    override fun getCount()=entries.size
    override fun getItem(position:Int)=entries[position]
    override fun getItemId(position:Int)=position.toLong()
    fun bind(view:ListView) = with(ui) {
        view.divider=null; view.dividerHeight=0
        view.transcriptMode=ListView.TRANSCRIPT_MODE_DISABLED
        view.adapter=this@LogRows
        view.setOnItemClickListener { _,_,i,_->val line=entries[i];details(line.stamp(),line.message) }
        view.setOnItemLongClickListener { _,_,i,_->copy(entries[i].full());true }
    }
    override fun getView(position:Int,convertView:View?,parent:ViewGroup):View=with(ui) {
        val line=entries[position];val preview=line.preview()
        val tint=when {
            line.type==3 -> errorColor
            line.success || line.message.startsWith("AP: patched") || line.message.startsWith("CP: patched") -> good
            line.type==2 -> accent
            else -> muted
        }
        val row=box(true).apply { gravity=Gravity.TOP;pad(if(compact)10 else 19,0) }
        val track=row.put(box().apply { gravity=Gravity.CENTER_HORIZONTAL },14,-1)
        fun stem(show:Boolean)=View(host).apply { if(show)setBackgroundColor(color(R.color.divider)) }
        track.put(stem(position>0),1,if(compact)16 else 20)
        track.put(View(host).apply { round(tint,5) },8,8)
        track.put(stem(position<entries.lastIndex),1,0,1f)
        val body=row.put(box().apply {pad(if(compact)7 else 12,if(compact)10 else 13)},0,-2,1f)
        val top=body.put(box(true))
        top.put(text(preview.title,if(compact)13 else 15,if(line.type==3)errorColor else ink,true).apply {
            maxLines=if(line.type==3)4 else 2;ellipsize=android.text.TextUtils.TruncateAt.END
        },0,-2,1f)
        top.put(text("  "+line.stamp(),if(compact)11 else 12,muted,mono=true),-2)
        if(preview.note.isNotBlank()) {
            body.gap(5);body.put(text(preview.note,if(compact)12 else 13,muted).apply {
                maxLines=if(line.type==3)5 else 2;ellipsize=android.text.TextUtils.TruncateAt.END
            })
        }
        row
    }
}
