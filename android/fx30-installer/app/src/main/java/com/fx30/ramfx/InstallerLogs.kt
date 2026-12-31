package com.fx30.ramfx

import android.view.*
import android.widget.*
import androidx.activity.result.contract.ActivityResultContracts
import androidx.lifecycle.lifecycleScope
import com.fx30.ramfx.I18n.t
import com.google.android.material.dialog.MaterialAlertDialogBuilder
import kotlinx.coroutines.*
import java.text.SimpleDateFormat
import java.util.*

internal data class LogLine(val time:Long,val message:String) {
    companion object {
        private val errorPattern = Regex("失败|异常|错误|\\[FAIL|WARN|ERROR|RESULT=FAIL|mismatch",RegexOption.IGNORE_CASE)
        private val checkPattern = Regex("(?:ap|cp)-check|mode=check|writer-check|doctor|离线核验|只读检查",RegexOption.IGNORE_CASE)
        private val writePattern = Regex("写入|安装|(?:ap|cp)-(?:install|purge|restore|repair|update|full)|wbi-(?:clear|restore)|mode=(?:write|apply|restore|pilot|purge|force-restore|clear-wbi|restore-wbi)|部署",RegexOption.IGNORE_CASE)
    }
    val type = when {
        errorPattern.containsMatchIn(message) -> 3
        checkPattern.containsMatchIn(message) -> 1
        writePattern.containsMatchIn(message) -> 2
        else -> 1
    }
    val success = type!=3 && (message.trimStart().startsWith("[OK]") || message.lineSequence().any { it=="RESULT=OK" })
    fun stamp() = SimpleDateFormat("HH:mm:ss",Locale.US).format(Date(time))
    fun full() = "${stamp()}  $message"
}

internal class InstallerLogs(private val ui:InstallerUi) {
    private val host=ui.host
    private val prefs=host.getSharedPreferences("installer_logs",0)
    private val key=System.currentTimeMillis().toString()
    private val current=mutableListOf<LogLine>()
    val size get()=current.size
    private var source:List<LogLine> = current
    private var session=key
    private val visible=mutableListOf<LogLine>()
    private var filter=0
    private var query=""
    private var following=true
    private var pending=0
    private var list:ListView?=null
    private var status:TextView?=null
    private var jump:TextView?=null
    private var total:TextView?=null
    private var exportText=""
    private val export=host.registerForActivityResult(ActivityResultContracts.CreateDocument("text/plain")) { uri ->
        val payload=exportText
        if(uri!=null) host.lifecycleScope.launch {
            val msg=try {
                withContext(Dispatchers.IO) { requireNotNull(host.contentResolver.openOutputStream(uri,"wt")).bufferedWriter().use { it.write(payload) } }
                t("日志已导出","Log exported")
            } catch(e:Exception) { e.message ?: "Export failed" }
            Toast.makeText(host,msg,Toast.LENGTH_LONG).show()
        }
    }
    private val adapter=LogRows(ui,visible)
    private fun matches(line:LogLine)=(filter==0 || filter==line.type) && line.message.contains(query,true)
    fun add(message:String) {
        if(message.trim().all { it=='-' || it=='=' }) return
        val line=LogLine(System.currentTimeMillis(),message);current.add(line)
        if(source!==current || list==null || !matches(line))return
        visible.add(line);adapter.notifyDataSetChanged()
        if(following) bottom() else pending++
        footer()
    }
    // Bounded, private history. Never persist camera binaries or copies of firmware.
    fun save() {
        val buffer=org.json.JSONArray()
        current.takeLast(500).forEach { buffer.put(org.json.JSONArray().put(it.time).put(it.message.take(4096))) }
        val editor=prefs.edit().putString(key,buffer.toString())
        prefs.all.keys.filter { it!=key }.sortedDescending().drop(7).forEach { editor.remove(it) };editor.apply()
    }
    private fun chooseSession() {
        val keys=listOf(key)+prefs.all.keys.filterNot { it==key }.sortedDescending()
        MaterialAlertDialogBuilder(host).setTitle(t("历史日志","Log history")).setItems(keys.map { label(it) }.toTypedArray()) { _,i ->
            session=keys[i]
            source=if(session==key)current else {
                val rows=org.json.JSONArray(prefs.getString(session,"[]"))
                List(rows.length()) { j-> val pair=rows.getJSONArray(j);LogLine(pair.getLong(0),pair.getString(1)) }
            }
            reset()
        }.show()
    }
    private fun label(id:String)=if(id==key)t("本次会话","Current session") else SimpleDateFormat("MM-dd HH:mm:ss",Locale.US).format(Date(id.toLong()))
    private fun reset() { detach();pending=0;following=true;ui.draw() }
    private fun bottom() { val view=list ?:return;view.post { if(view===list && following && visible.isNotEmpty()) view.setSelection(visible.lastIndex) } }
    private fun footer() {
        status?.text=if(following)t("自动跟随","Following") else t("已暂停跟随","Paused")
        jump?.visibility=if(following)View.GONE else View.VISIBLE
        jump?.text=if(pending>0)t("↓  最新 $pending 条","↓  $pending new") else t("↓  返回最新","↓  Latest")
        total?.text=t("${visible.size} 条记录","${visible.size} entries")
    }
    private fun search() {
        val field=EditText(host).apply { setText(query);setSingleLine();setSelection(query.length) }
        MaterialAlertDialogBuilder(host).setTitle(t("搜索日志","Search log")).setView(field)
            .setPositiveButton(android.R.string.ok) { _,_->query=field.text.toString().trim();reset() }
            .setNeutralButton(t("清除","Clear")) { _,_->query="";reset() }.show()
    }
    private fun options() {
        MaterialAlertDialogBuilder(host).setItems(arrayOf(t("导出当前列表 TXT","Export visible log as TXT"),t("复制当前列表","Copy visible log"),t("外观与语言","Appearance & language"))) { _,i->
            if(i==2) ui.menu() else {
                val data=visible.joinToString("\n") { it.full() }
                if(i==1 && data.length<150000) ui.copy(data) else {
                    exportText=data
                    try { export.launch("FX30-$session.txt") } catch(e:Exception) { Toast.makeText(host,e.message,Toast.LENGTH_LONG).show() }
                }
            }
        }.show()
    }
    fun detach() { list?.setOnScrollListener(null);list?.adapter=null;list=null;status=null;jump=null;total=null }
    fun show(content:LinearLayout)=with(ui) {
        val first=list?.firstVisiblePosition ?: 0;val offset=list?.getChildAt(0)?.top ?: 0
        detach();visible.clear();visible.addAll(source.filter(::matches))
        val header=content.put(box(true).apply {pad(8,4)})
        header.tool(R.drawable.ic_back,t("返回","Back")) { host.onBackPressedDispatcher.onBackPressed() }
        header.put(text(t("操作日志","Activity log"),21,ink,true).apply {pad(8)},0,-2,1f)
        header.tool(R.drawable.ic_search,t("搜索","Search")) { search() };header.tool(R.drawable.ic_more,t("更多","More")) { options() }
        val info=content.put(box(true).apply {pad(20,0)})
        info.put(text(label(session)+"  ▾",15,ink,true).apply {tap { chooseSession() }},0,47,1f)
        total=info.put(text("",13,muted),-2)
        val chips=content.put(box(true).apply {pad(15,5)})
        listOf(t("全部","All"),t("检查","Check"),t("写入","Write"),t("异常","Errors")).forEachIndexed { i,s ->
            val chip=chips.put(text(s,14,if(i==filter)accent else ink,i==filter).apply {
                round(color(if(i==filter)R.color.selected else R.color.sheet),22);gravity=Gravity.CENTER;tap { filter=i;reset() }
            },0,40,1f)
            (chip.layoutParams as LinearLayout.LayoutParams).setMargins(dp(4),0,dp(4),0)
        }
        if(query.isNotEmpty())content.put(text("$query   ×",14,accent).apply {pad(20,8);tap { query="";reset() }})
        content.gap(10);content.rule()
        val view=ListView(host);list=view;content.put(view,-1,0,1f)
        adapter.bind(view)
        val empty = content.put(text(t("暂无符合条件的记录","No matching entries"),14,muted).apply { gravity=Gravity.CENTER },-1,0,1f)
        view.emptyView=empty
        view.setOnScrollListener(object:AbsListView.OnScrollListener {
            override fun onScrollStateChanged(v:AbsListView,state:Int) {
                if(state==AbsListView.OnScrollListener.SCROLL_STATE_TOUCH_SCROLL) { following=false;footer() }
                if(state==AbsListView.OnScrollListener.SCROLL_STATE_IDLE && !v.canScrollVertically(1)) { following=true;pending=0;footer() }
            }
            override fun onScroll(v:AbsListView,first:Int,count:Int,total:Int) {}
        })
        content.rule();val bar=content.put(box(true).apply {setBackgroundColor(color(R.color.sheet));pad(18,10)})
        status=bar.put(text("",14,muted),0,44,1f)
        jump=bar.put(text("",14,accent,true).apply {round(color(R.color.selected),23);pad(18);tap { following=true;pending=0;bottom();footer() }},-2,44)
        footer();if(following) bottom() else view.setSelectionFromTop(first,offset)
    }
}
