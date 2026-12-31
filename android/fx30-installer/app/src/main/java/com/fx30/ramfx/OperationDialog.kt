package com.fx30.ramfx

import android.view.View
import android.widget.ProgressBar
import android.widget.ListView
import android.widget.AbsListView
import android.widget.TextView
import androidx.appcompat.app.AlertDialog
import com.fx30.ramfx.I18n.t
import com.google.android.material.dialog.MaterialAlertDialogBuilder

/** One operation only. Its completion comes from the task, never from an intermediate [OK] log. */
internal class OperationDialog(private val ui: InstallerUi, private val title: String) {
    private var dialog: AlertDialog? = null
    private var scroll: ListView? = null
    private var jump: TextView? = null
    private var state: TextView? = null
    private var progress: ProgressBar? = null
    private var outcome: Boolean? = null
    private var summary: String? = null
    private var waiting: String? = null
    private var cancelWait: (() -> Unit)? = null
    fun waitingForMsc(label: String? = null, cancel: (() -> Unit)? = null) {
        waiting = label; cancelWait = cancel; updateState()
    }
    fun stage(label: String) {
        if (outcome == null && cancelWait == null) { waiting = label; updateState() }
    }
    private var following = true
    private var pending = 0
    private val entries = mutableListOf<LogLine>()
    private val adapter = LogRows(ui,entries,true)

    fun show() = with(ui) {
        if (host.isFinishing || host.isDestroyed) return@with
        val first = scroll?.firstVisiblePosition ?: 0
        val top = scroll?.getChildAt(0)?.top ?: 0
        dismiss()
        val body = box().apply { pad(20, 8) }
        val header = body.put(box(true))
        progress = header.put(ProgressBar(host), 22, 22)
        state = header.put(text("", 15, ink, true).apply { pad(8, 7) }, 0, -2, 1f)
        body.gap(8)
        val height = (host.resources.configuration.screenHeightDp * 0.35f).toInt().coerceIn(96, 350)
        val view = body.put(ListView(host).apply {
            round(color(R.color.screen), 10)
            isVerticalScrollBarEnabled = true
            isScrollbarFadingEnabled = false
        }, -1, height)
        scroll = view
        adapter.bind(view)
        view.setOnScrollListener(object : AbsListView.OnScrollListener {
            override fun onScrollStateChanged(v: AbsListView, value: Int) {
                if (value == AbsListView.OnScrollListener.SCROLL_STATE_TOUCH_SCROLL) following = false
                if (value == AbsListView.OnScrollListener.SCROLL_STATE_IDLE && !v.canScrollVertically(1)) {
                    following = true; pending = 0
                }
                updateJump()
            }
            override fun onScroll(v: AbsListView, first: Int, count: Int, total: Int) {}
        })
        jump = body.put(text("", 14, accent, true).apply {
            gravity = android.view.Gravity.CENTER
            tap { following = true; pending = 0; updateJump(); bottom() }
        }, -1, 42)
        val popup = MaterialAlertDialogBuilder(host).setTitle(title).setView(body)
            .setCancelable(false).setPositiveButton(t("关闭", "Close"), null)
            .setNeutralButton(t("复制日志", "Copy log"), null).create()
        dialog = popup
        popup.setOnDismissListener { if (dialog === popup) dismiss() }
        popup.show()
        popup.getButton(AlertDialog.BUTTON_NEUTRAL).setOnClickListener {
            val raw = entries.joinToString("\n") { it.full() }
            if (raw.length <= 120000) copy(raw) else {
                android.widget.Toast.makeText(host,t("日志较长，请在操作日志中导出 TXT", "Use TXT export for long logs"),android.widget.Toast.LENGTH_LONG).show()
            }
        }
        updateState(); updateJump()
        if (following) bottom() else view.post { view.setSelectionFromTop(first, top) }
    }

    fun append(line: String) {
        if (line.isBlank() || outcome != null) return
        entries.add(LogLine(System.currentTimeMillis(),line.trim()))
        adapter.notifyDataSetChanged()
        if (following) bottom() else { pending++; updateJump() }
    }
    private fun bottom() {
        val view = scroll ?: return
        view.post { if (following && scroll === view && entries.isNotEmpty()) view.setSelection(entries.lastIndex) }
    }
    private fun updateJump() {
        jump?.visibility = if (following) View.INVISIBLE else View.VISIBLE
        jump?.text = if (pending > 0) t("↓ 最新 $pending 条", "↓ $pending new") else t("↓ 返回最新", "↓ Latest")
    }
    private var next: (() -> Unit)? = null
    fun finish(ok: Boolean, result: String?, onNext: (() -> Unit)? = null) {
        next = if (ok) onNext else null
        waiting = null; cancelWait = null
        outcome = ok; summary = result; updateState()
    }
    private fun updateState() {
        val done = outcome != null
        state?.text = when (outcome) {
            true -> summary ?: t("操作完成", "Complete")
            false -> summary ?: t("操作失败，请查看日志", "Failed. Review the log.")
            null -> waiting ?: t("正在执行，请勿断开连接", "Running. Stay connected.")
        }
        state?.setTextColor(when (outcome) { true -> ui.good; false -> ui.errorColor; null -> ui.ink })
        progress?.visibility = if (done) View.GONE else View.VISIBLE
        dialog?.getButton(AlertDialog.BUTTON_POSITIVE)?.apply {
            isEnabled = done || cancelWait != null
            text = if (cancelWait != null) t("取消等待", "Cancel wait") else t("关闭", "Close")
            if (done && next != null) text = t("下一步", "Next")
            setOnClickListener {
                if (!done) cancelWait?.invoke() else {
                    val proceed = next
                    next = null
                    dialog?.dismiss()
                    proceed?.invoke()
                }
            }
        }
        dialog?.setCancelable(done)
        dialog?.setCanceledOnTouchOutside(false)
    }
    fun redraw() { if (dialog?.isShowing == true) show() }
    fun dismiss() {
        val old = dialog
        scroll?.setOnScrollListener(null);scroll?.adapter=null
        dialog = null; scroll = null; jump = null; state = null; progress = null
        old?.setOnDismissListener(null); old?.dismiss()
    }
}
