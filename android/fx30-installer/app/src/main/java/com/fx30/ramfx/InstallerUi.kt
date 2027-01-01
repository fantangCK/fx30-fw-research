package com.fx30.ramfx

import android.content.ClipData
import android.content.ClipboardManager
import android.content.res.Configuration
import android.graphics.Typeface
import android.graphics.drawable.GradientDrawable
import android.graphics.drawable.RippleDrawable
import android.content.res.ColorStateList
import android.view.*
import android.widget.*
import androidx.activity.OnBackPressedCallback
import androidx.appcompat.app.AppCompatDelegate
import androidx.core.view.WindowCompat
import com.google.android.material.dialog.MaterialAlertDialogBuilder
import com.fx30.ramfx.I18n.t
import java.text.SimpleDateFormat
import java.util.*
import kotlin.math.roundToInt

/** Only successful checks can suggest an installation. Results are never authorization to write. */
data class CheckReport(val cp: Boolean, val state: String, val digest: String, val dso: String,
                       val wbi: String, val fields: Map<String,String>, val timestamp: Long = System.currentTimeMillis())

internal class InstallerUi(val host: MainActivity, private val execute: (String) -> Unit) {
    private val prefs = host.getSharedPreferences("appearance", 0)
    private val root = host.findViewById<FrameLayout>(R.id.installerRoot)
    private val logs = InstallerLogs(this)
    private var page = "pilot"
    private var home = "pilot"
    private var scroll: ScrollView? = null
    private var connectionLabel: TextView? = null
    private var resultTime: TextView? = null
    private val historyLabels = mutableMapOf<Boolean,TextView>()
    private var statusHint: TextView? = null
    private var usb = ""
    private var usbId: Int? = null
    private val historical = mutableSetOf<Boolean>()
    private val stale get() = historical.isNotEmpty()
    private var busy = false
    private var last = ""
    private var active = ""
    private val reports = mutableMapOf<Boolean,CheckReport>()
    private val failures = mutableMapOf<Boolean,String>()
    private val back = object : OnBackPressedCallback(false) {
        override fun handleOnBackPressed() { open(home) }
    }
    init {
        I18n.chinese = prefs.getBoolean("zh",true)
        host.onBackPressedDispatcher.addCallback(host,back)
        draw()
    }
    fun dp(n:Int) = (host.resources.displayMetrics.density*n).roundToInt()
    fun color(id:Int) = host.getColor(id)
    val ink get() = color(R.color.ink)
    val muted get() = color(R.color.muted)
    val accent get() = color(R.color.highlight)
    val good get() = color(R.color.positive)
    val errorColor get() = color(R.color.alert)
    fun box(horizontal:Boolean=false) = LinearLayout(host).apply {
        orientation = if (horizontal) LinearLayout.HORIZONTAL else LinearLayout.VERTICAL
        gravity = Gravity.CENTER_VERTICAL
    }
    fun View.pad(x:Int,y:Int=0) = setPadding(dp(x),dp(y),dp(x),dp(y))
    fun View.round(fill:Int,radius:Int=16) {
        background = GradientDrawable().apply { setColor(fill); cornerRadius = dp(radius).toFloat() }
    }
    fun View.tap(block:()->Unit) {
        foreground = RippleDrawable(ColorStateList.valueOf(0x24888888),null,GradientDrawable().apply { setColor(-1);cornerRadius=dp(12).toFloat() })
        setOnClickListener { block() }
    }
    fun <T:View> LinearLayout.put(v:T,w:Int=-1,h:Int=-2,weight:Float=0f):T {
        addView(v,LinearLayout.LayoutParams(if(w<0) w else dp(w),if(h<0) h else dp(h),weight));return v
    }
    fun LinearLayout.gap(n:Int) { put(View(host),h=n) }
    fun LinearLayout.rule(indent:Int=0) {
        val line = put(View(host).apply { setBackgroundColor(color(R.color.divider)) },h=1)
        (line.layoutParams as LinearLayout.LayoutParams).apply { height=1; marginStart=dp(indent) }
    }
    fun text(s:String,size:Int=15,c:Int=ink,bold:Boolean=false,mono:Boolean=false) = TextView(host).apply {
        text=s; textSize=size.toFloat(); setTextColor(c); gravity=Gravity.CENTER_VERTICAL
        typeface=Typeface.create(if(mono) Typeface.MONOSPACE else Typeface.DEFAULT,if(bold) Typeface.BOLD else Typeface.NORMAL)
        includeFontPadding=false
    }
    fun icon(id:Int,c:Int=ink,size:Int=24) = ImageView(host).apply {
        setImageResource(id);setColorFilter(c);scaleType=ImageView.ScaleType.FIT_CENTER
        layoutParams=LinearLayout.LayoutParams(dp(size),dp(size))
    }
    fun LinearLayout.tool(id:Int,label:String,block:()->Unit) {
        put(icon(id).apply { pad(12,12);contentDescription=label; tap(block) },48,48)
    }
    fun copy(value:String) {
        host.getSystemService(ClipboardManager::class.java).setPrimaryClip(ClipData.newPlainText("FX30",value))
        Toast.makeText(host,t("已复制","Copied"),Toast.LENGTH_SHORT).show()
    }
    fun details(title:String,value:String) {
        MaterialAlertDialogBuilder(host).setTitle(title).setMessage(value).setPositiveButton(android.R.string.ok,null)
            .setNeutralButton(t("复制","Copy")) { _,_->copy(value) }.show()
    }
    fun menu() {
        val labels=arrayOf(t("主题模式","Theme"),t("语言","Language"),t("检查更新","Check updates"),t("关于","About"))
        MaterialAlertDialogBuilder(host).setItems(labels) { _,i -> when(i) {
            0 -> {
                val modes=intArrayOf(AppCompatDelegate.MODE_NIGHT_FOLLOW_SYSTEM,AppCompatDelegate.MODE_NIGHT_NO,AppCompatDelegate.MODE_NIGHT_YES)
                MaterialAlertDialogBuilder(host).setTitle(labels[0]).setSingleChoiceItems(arrayOf(t("跟随系统","System"),t("浅色模式","Light"),t("深色模式","Dark")),modes.indexOf(prefs.getInt("night",-1))) { dlg,j ->
                    dlg.dismiss();prefs.edit().putInt("night",modes[j]).apply(); host.delegate.localNightMode=modes[j]
                }.show()
            }
            1 -> MaterialAlertDialogBuilder(host).setTitle(labels[1]).setSingleChoiceItems(arrayOf("简体中文","English"),if(I18n.chinese)0 else 1) { dlg,j ->
                dlg.dismiss(); I18n.chinese=j==0; prefs.edit().putBoolean("zh",I18n.chinese).apply();draw()
            }.show()
            2 -> run("update")
            else -> details("FX30 Installer ${BuildConfig.VERSION_NAME}",t("仅适用于 ILME-FX30 6.01。测试版，尚未通过真机验收。","ILME-FX30 6.01 only. Experimental, not camera-validated."))
        } }.show()
    }
    fun open(next:String) {
        logs.detach(); page=next; if(next=="ram" || next=="pilot") home=next
        back.isEnabled=next!=home;scroll=null;draw()
    }
    fun draw() {
        connectionLabel=null; resultTime=null; statusHint=null; historyLabels.clear()
        val y=scroll?.scrollY ?: 0
        val light=host.resources.getBoolean(R.bool.lightBars)
        host.window.apply {
            statusBarColor=color(R.color.screen); navigationBarColor=statusBarColor
            WindowCompat.getInsetsController(this,decorView).apply { isAppearanceLightStatusBars=light;isAppearanceLightNavigationBars=light }
        }
        root.setBackgroundColor(color(R.color.screen));root.removeAllViews()
        val content=box();root.addView(content,FrameLayout.LayoutParams(-1,-1))
        if(page=="log") { logs.show(content);return }
        val header=content.put(box(true).apply { setPadding(dp(10),dp(4),dp(6),dp(4)) })
        if(page!=home) header.tool(R.drawable.ic_back,t("返回","Back")) { open(home) }
        header.put(text(if(page==home) "FX30 Installer" else t("安装与恢复","Install & recovery"),22,ink,true).apply { pad(10) },0,-2,1f)
        if(page==home) header.tool(R.drawable.ic_refresh,t("刷新 USB 状态","Refresh USB")) { execute("refresh");Toast.makeText(host,usb.ifEmpty { t("未连接","Disconnected") },Toast.LENGTH_SHORT).show() }
        header.tool(R.drawable.ic_more,t("设置","Settings")) { menu() }
        if(page==home) {
            val tabs=content.put(box(true))
            for ((key,label) in listOf("ram" to "RAMFX","pilot" to "Pilot")) {
                val tab=tabs.put(box().apply { gravity=Gravity.CENTER_HORIZONTAL; tap { open(key) } },0,-2,1f)
                tab.put(text(label,16,if(key==page)ink else muted,key==page).apply { gravity=Gravity.CENTER },-1,46)
                tab.put(View(host).apply { if(key==page) round(accent,2) },58,3)
            }
            content.rule()
        }
        val sc=content.put(ScrollView(host),-1,0,1f);scroll=sc
        val body=box().apply { pad(18,14) };sc.addView(body)
        val device=body.put(box(true).apply { pad(3,8) })
        device.put(icon(R.drawable.ic_camera),26,26)
        device.put(text("ILME-FX30",16,ink,true).apply { pad(9) },-2)
        device.put(text("6.01",13,muted),0,-2,1f)
        connectionLabel=device.put(text("",13),-2)
        bindConnection()
        if(page=="pilot") pilot(body) else if(page=="ram") ram(body) else maintenance(body)
        if((busy && page!="pilot") || last.startsWith("[失败]") || last.startsWith("[FAIL]") || last.contains("冷启动") || last.contains("cold boot")) {
            body.gap(12);val footer=body.put(text(last.ifEmpty { t("处理中…","Working…") },13,muted).apply { maxLines=4;tap { open("log") } })
            if (page!="pilot") statusHint=footer
        }
        body.gap(12);sc.post { sc.scrollTo(0,y) }
    }
    private fun run(id:String) { if(!busy) execute(id) }
    private fun LinearLayout.row(label:String,drawable:Int=0,summary:String="",action:String="",click:()->Unit) {
        val tone=ActionTone.forAction(action)
        val tint=tone?.let { color(it.ink) }
        val row=put(box(true).apply {
            minimumHeight=dp(57);pad(16,12)
            if(tone!=null) round(color(tone.fill),12)
            tap(click)
        })
        if(drawable!=0) row.put(icon(drawable,tint ?: muted),22,22)
        row.put(text(label,16,tint ?: ink).apply { if(drawable!=0) pad(15) },0,-2,1f)
        if(summary.isNotEmpty()) row.put(text(summary,13,muted).apply { pad(8) },-2)
        row.put(icon(R.drawable.ic_next,tint ?: muted),17,17)
    }
    private fun LinearLayout.group()=put(box().apply { round(color(R.color.sheet)) })
    private fun LinearLayout.primary(label:String,tone:ActionTone=ActionTone.INSTALL,click:()->Unit) {
        put(text(if(busy)t("处理中…","Working…") else label,17,color(tone.ink),true).apply {
            minimumHeight=dp(53);gravity=Gravity.CENTER;pad(10,12);round(color(tone.fill),14);tap(click);isEnabled=!busy
        })
    }
    private fun LinearLayout.logLink() { row(t("操作日志","Activity log"),R.drawable.ic_log,"${logs.size}"+t(" 条","")) { open("log") } }
    private fun pilot(body:LinearLayout)=with(body) {
        gap(16)
        primary(t("一键安装 Pilot", "Install Pilot")) { run("pilot-guide") }
        gap(8);put(text(t("先核验 AP、CP、DSO、WBI 和 /usr，确认后才写入。", "Check AP, CP, DSO, WBI and /usr before any confirmed write."),13,muted).apply { gravity=Gravity.CENTER })
        gap(12);primary(t("一键卸载 Pilot","Uninstall Pilot"),ActionTone.UNINSTALL) { run("pilot-remove") }
        gap(23)
        val latest=reports.values.filterNot { it.cp in historical }.maxByOrNull { it.timestamp }
        val head=put(box(true).apply { pad(3) });head.put(text(t("检测结果","Results"),19,ink,true),0,-2,1f)
        resultTime=head.put(text(latest?.let { SimpleDateFormat("HH:mm:ss",Locale.US).format(Date(it.timestamp))+t(" 更新"," updated") } ?: t("等待检测","Not checked"),13,muted),-2)
        gap(14); val card=group()
        for(cp in listOf(false,true)) {
            val title=if(cp)"CP" else "AP";val id=title.lowercase()+"-check";val report=reports[cp]
            val (label,tint)=when {
                busy && (active==id || active=="all-check" && report==null) -> t("检测中","Checking") to accent
                failures.containsKey(cp) -> t("检测失败","Failed") to errorColor
                report==null -> t("未检测","Unchecked") to muted
                "occupied" in report.fields && report.state=="baseline" -> t("原厂镜像","Stock image") to color(R.color.stock)
                PilotChecks.issue(report)!=null -> t("需复核","Review") to accent
                report.state=="patched" -> t("已安装","Installed") to good
                report.state=="baseline" -> t("原厂","Stock") to color(R.color.stock)
                report.state=="legacy" -> t("历史版本","Legacy") to accent
                else -> t("异常","Mismatch") to errorColor
            }
            val row=card.put(box(true).apply { minimumHeight=dp(74);pad(16,12) })
            val left=row.put(box(),0,-2,1f); val name=left.put(box(true));name.put(text(title,18,ink,true),39)
            name.put(text(if(cp)t("协处理器固件","Coprocessor") else t("应用固件","Application"),14))
            historyLabels[cp]=left.put(text(t("上次连接","Previous connection"),12,accent).apply {
                visibility=if (cp in historical) View.VISIBLE else View.GONE
            })
            left.gap(5);left.put(text(report?.digest?.let { "SHA-256  ${it.take(8)}…${it.takeLast(8)}" } ?: t("点击查看或检测","Tap to inspect"),12,muted,false,true))
            row.put(text(label,15,tint,true).apply { pad(6) },-2);row.put(icon(R.drawable.ic_next,muted),17,17)
            row.tap {
                val info=failures[cp] ?: report?.let { "${it.state} · DSO: ${it.dso}\n${PilotChecks.issue(it).orEmpty()}\nSHA-256\n${it.digest}\n\n" + it.fields.entries.joinToString("\n") { e->"${e.key} = ${e.value}" } }
                if(info==null) run(id) else MaterialAlertDialogBuilder(host).setTitle("$title · $label").setMessage(info)
                    .setPositiveButton(t("重新检测","Check again")) { _,_->run(id) }.setNeutralButton(t("复制","Copy")) { _,_->copy(info) }.setNegativeButton(android.R.string.cancel,null).show()
            }
            card.rule(16)
        }
        fun field(name:String,value:String) {
            val row=card.put(box(true).apply { minimumHeight=dp(48);pad(16,9) });row.put(text(name),0,-2,1f);row.put(text(value),-2)
        }
        val unknown=t("未检测","Unchecked")
        field(t("Pilot 框架  ·  DSO","Pilot  ·  DSO"),when(latest?.dso){"current"->t("版本匹配","Matched");"absent"->t("未安装","Absent");"other"->t("版本不符","Mismatch");else->unknown})
        card.rule(16)
        field(t("历史版本 DSO  ·  pilot.so","Legacy DSO  ·  pilot.so"),when(latest?.fields?.get("legacy_dso")){
            "absent"->t("不存在","Absent")
            "legacy"->t("已识别残留","Known leftover")
            "other"->t("未知文件","Unknown file")
            else->unknown})
        card.rule(16)
        field(t("暖启动快照  ·  WBI","Warm boot  ·  WBI"),when(latest?.wbi){
            "zero","clear"->t("已清除","Clear")
            "wbi2"->t("未清除","Present")
            // A report without a WBI reading (e.g. staging occupied, writer check skipped)
            // is unverified real-time state, not absence of the snapshot.
            ""->t("未确认","Unverified")
            null->unknown
            else->t("状态异常","Unknown")})
        val mount = latest?.fields?.get("usr_mount")
        card.rule(16)
        field(t("当前 /usr 挂载","Current /usr mount"), PilotDiagnostics.mountLabel(mount))
        card.rule(16)
        field(t("机内 WBI 备份","Camera WBI backup"), when(latest?.fields?.get("wbi_backup")) {
            "absent" -> t("不存在","Absent")
            "present" -> t("存在","Present")
            "invalid" -> t("格式异常","Invalid")
            else -> unknown
        })
        val blocked = reports.values.any { it.fields["previous_ap"] in setOf("purge_remount_ro", "do_not_reboot") }
        val coldBoot = reports.values.size == 2 && reports.values.all(PilotChecks::coldBootRecovery)
        if (blocked) {
            card.rule(16)
            val message = if (coldBoot) t("AP、CP、DSO 和 WBI 已核验干净；仅运行中 /usr 未能收尾。用电源键正常关机，等待后取电池至少 10 秒，冷启动并重新一键检测。不要在开机状态拔电池。",
                "AP, CP, DSO and WBI are verified clean; only the live /usr mount was not finalized. Power off normally, wait, remove the battery for at least 10 seconds, cold boot and check again. Never remove the battery while powered on.")
            else t("上次操作失败。保持供电，勿重启。原厂镜像不代表恢复完成，检测不会删除文件。",
                "Previous operation failed. Keep power on; do not reboot. Stock images do not confirm recovery. Checks preserve files.")
            card.put(text(message,14,if(coldBoot) accent else errorColor,true).apply { pad(16,14) })
        }
        gap(21)
        primary(t("一键检测 AP + CP","Check AP + CP"),ActionTone.CHECK) { run("all-check") }
        val hint = when {
            busy -> last.take(100)
            reports.values.any { "occupied" in it.fields } -> t("已保留残留文件，仅核验镜像。点 AP / CP 查看路径。","Files preserved. Tap AP / CP for paths.")
            stale -> t("连接已变化，请重新检测。","Connection changed. Check again.")
            else -> t("仅检测，不安装。可等待 MSC 连接 90 秒。","Check only. Waits up to 90 s for MSC.")
        }
        gap(12);statusHint=put(text(hint,13,muted).apply { gravity=Gravity.CENTER;tap { open("log") } })
        gap(25);group().apply {
            if (!blocked && reports.values.any { "occupied" in it.fields }) {
                row(t("核验并清理 AP 临时文件","Verify and clear AP staging"),R.drawable.ic_settings,action="ap-scratch") { run("ap-scratch") };rule(56)
            }
            row(t("GitHub 下载模块包","Download modules from GitHub"),R.drawable.ic_refresh,action="module-download") { run("module-download") };rule(56)
            row(t("模块管理 · 扫描与修复","Modules · Scan & repair"),R.drawable.ic_card,action="msc") { run("msc") };rule(56)
            row(t("安装与恢复","Install & recovery"),R.drawable.ic_settings) { open("manage") };rule(56);logLink()
        }
    }
    private fun ram(body:LinearLayout)=with(body) {
        gap(24);put(text(t("临时加载 RAMFX","Temporary RAMFX") + " · v${BuildConfig.RAMFX_VERSION}",19,ink,true));gap(14)
        group().put(text(t("关闭 USB 供电，选择海量存储模式（MSC），通过 OTG 连接。仅加载到内存，不写固件。关机并拔电池可卸载。","Turn USB power off. Select MSC and connect via OTG. RAM only. Power off and remove the battery to unload."),15).apply {pad(16,18);setLineSpacing(0f,1.3f)})
        gap(20);primary(t("一键安装 RAMFX（临时）","Install RAMFX temporarily")) { run("load") };gap(20)
        group().apply {
            row(t("离线自检","Self-test"),action="self") { run("self") };gap(5);row(t("清理临时文件","Clean scratch"),action="clean") { run("clean") };gap(5)
            row(t("卸载与恢复","Unload & restore"),action="restore") { run("restore") };rule(16);logLink()
        }
    }
    private fun maintenance(body:LinearLayout)=with(body) {
        fun section(title:String,vararg entries:Pair<String,String>) {
            gap(18);put(text(title,15,muted,true));gap(10)
            group().apply { entries.forEachIndexed { i,(label,id) -> if(i>0) gap(5);row(label,action=id) { run(id) } } }
        }
        section("Pilot",t("安装与核验说明","Installation guide") to "guide",t("离线核验","Offline checks") to "doctor")
        section("AP",t("检测 AP","Check AP") to "ap-check",t("安装 AP","Install AP") to "ap-install",t("更新 Pilot 框架","Update DSO") to "ap-update-pilot",t("还原 AP","Restore AP") to "ap-restore",t("核验并清理 AP 临时文件","Verify and clear AP staging") to "ap-scratch",t("删除常驻 DSO 和机内备份","Purge DSO and device backup") to "ap-purge",t("清理旧版 pilot.so 残留","Remove legacy pilot.so") to "ap-legacy-purge")
        section("CP",t("检测 CP","Check CP") to "cp-check",t("安装 CP","Install CP") to "cp-install",t("还原 CP","Restore CP") to "cp-restore",t("修复还原 CP","Repair CP") to "cp-repair-restore")
        section("WBI",t("清除 WBI","Clear WBI") to "wbi-clear",t("恢复 WBI","Restore WBI") to "wbi-restore")
        gap(18);group().logLink()
    }
    fun saveHistory() = logs.save()
    private fun bindConnection() {
        connectionLabel?.apply {
            text=if(usb.isEmpty()) t("未连接","Offline") else "●  $usb"
            setTextColor(if(usb.isNotEmpty()) good else muted)
        }
    }
    fun connection(mode:String, deviceId:Int?) {
        if(usb==mode && usbId==deviceId) return
        usb=mode;usbId=deviceId
        bindConnection()
        if (busy) return
        val previousCount=historical.size
        historical.addAll(reports.keys); historical.addAll(failures.keys)
        if (historical.size == previousCount || page!="pilot") return
        resultTime?.text=t("等待检测","Not checked")
        historical.forEach { historyLabels[it]?.visibility=View.VISIBLE }
        if (reports.values.none { "occupied" in it.fields }) {
            statusHint?.text=t("连接已变化，请重新检测。","Connection changed. Check again.")
        }
    }
    fun begin(id:String) {
        active=id
        if(id=="all-check") { reports.clear(); failures.clear(); historical.clear() }
        else if(id.endsWith("-check")) { val cp=id=="cp-check";reports.remove(cp);failures.remove(cp);historical.remove(cp) }
        else if(id!="doctor") { reports.clear();failures.clear();historical.clear() }
        update()
    }
    fun checked(result:CheckReport) { reports[result.cp]=result; if(usb.isEmpty()) historical.add(result.cp); update() }
    fun failed(id:String,message:String) { PilotChecks.components(id).filterNot { it in reports }.forEach { failures[it]=message }; update() }
    fun busy(value:Boolean) { busy=value;if(!value)active="";update() }
    fun append(line:String) {
        if(line.isBlank())return
        last=line.trim();logs.add(line)
        if (busy) statusHint?.text=if(page=="pilot") last.take(100) else last
    }
    private fun update() { if(page!="log") draw() }
}
