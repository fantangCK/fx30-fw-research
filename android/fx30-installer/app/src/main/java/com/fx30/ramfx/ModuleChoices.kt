package com.fx30.ramfx

import android.content.Context
import android.widget.*
import com.google.android.material.dialog.MaterialAlertDialogBuilder

/** Editing a draft never touches the card. Updates and startup are separate decisions. */
internal class ModuleChoices(pack: Map<String,ByteArray>, old: Map<String,ByteArray>) {
    val installed = ModulePack.binaries(old).toSet()
    val rows = ModuleUpdates.compare(pack,old,emptyList()).associateBy { it.path }
    private val startup = old["modules.json"]?.let(ModulePack::names).orEmpty()
    private val proposed = ModulePack.names(pack.getValue("modules.json"))
    val missing = startup.filterNot { it in installed }
    val newOnCard = installed - startup.toSet()
    val required = setOf("pilot_menu_ui.so","pilot_menu_layout.so")
    val rebuild = old.isNotEmpty() && "modules.json" !in old
    val names = (startup + proposed + installed + rows.keys).distinct()
    val selected = rows.values.filterNot { it.blocked }.mapTo(linkedSetOf()) { it.path }
    val enabled = (startup.filter { it in installed || it in selected } +
        proposed.filter { it !in installed && it in selected } +
        required.filter {
            (rebuild || it == "pilot_menu_ui.so") && (it in installed || it in selected)
        }).toMutableSet()
    val policies = mutableMapOf<String,ModulePack.Policy>()
    fun select(name: String, on: Boolean) {
        if (on) { require(rows[name]?.downgrade == false); selected.add(name) }
        else { selected.remove(name); if (name !in installed) enabled.remove(name) }
    }
}

internal fun Context.showModuleChoices(draft: ModuleChoices, review: () -> Unit) {
    val context = this
    fun t(zh: String,en: String) = I18n.t(zh,en)
    val pad = (18*resources.displayMetrics.density).toInt()
    val list = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; setPadding(pad,0,pad,pad) }
    fun text(value: String) = TextView(context).apply { text = value; list.addView(this) }
    text(t("关闭仅停止下次启动加载，保留文件和偏好。仅启用可信模块；请自行确认依赖。", "Off keeps files and preferences. Enable only trusted modules and check dependencies."))
    if (draft.rebuild) text(t("缺少启动清单，将根据开关重建。", "Missing startup list. Rebuild from switches."))
    if (draft.missing.isNotEmpty()) text(t("缺失文件：未补装的项目将在确认后移出启动清单。", "Missing files will be removed from startup unless reinstalled."))
    val counter = text("")
    fun count() { counter.text = t("已启用 ${draft.enabled.size}/32 · 选择安装/更新 ${draft.selected.size}","Active ${draft.enabled.size}/32 · Install/update ${draft.selected.size}") }
    val checks = mutableListOf<CheckBox>()
    if (draft.rows.isNotEmpty()) list.addView(Button(this).apply {
        text = t("取消全部更新选择", "Clear update selection")
        setOnClickListener { checks.forEach { it.isChecked = false } }
    })
    for (name in draft.names) {
        val row = draft.rows[name]
        val menu = name in draft.required && (name in draft.enabled || name in draft.missing)
        val installed = name in draft.installed
        val title = name.removePrefix("pilot_").removeSuffix(".so")
        val toggle = androidx.appcompat.widget.SwitchCompat(this).apply {
            text = title + (if (menu) t(" · 必需", " · Required") else "")
            textSize = 16f; setTypeface(typeface,android.graphics.Typeface.BOLD)
            minHeight = pad*3; isChecked = name in draft.enabled
            isEnabled = !menu && (installed || name in draft.selected)
            setOnCheckedChangeListener { _,on -> if (on) draft.enabled.add(name) else draft.enabled.remove(name); count() }
        }
        list.addView(toggle)
        if (name in draft.missing) text(t("文件缺失 · $name", "Missing · $name"))
        if (row == null) {
            if (name in draft.newOnCard && name !in draft.enabled) text(t("卡上文件 · $name", "On card · $name"))
            continue
        }
        val policy = if (row.configs.isNotEmpty() && installed) Button(this).apply {
            fun label() { text = when (draft.policies[name]) {
                ModulePack.Policy.KEEP -> t("配置：保留原文件", "Config: keep")
                ModulePack.Policy.RESET -> t("配置：恢复包内默认值", "Config: reset")
                else -> t("配置：智能合并", "Config: merge")
            } }
            label(); isEnabled = name in draft.selected
            setOnClickListener {
                MaterialAlertDialogBuilder(context).setTitle(title).setItems(arrayOf(
                    t("智能合并 · 保留个人修改", "Merge · keep edits"),t("保留原配置文件", "Keep existing files"),
                    t("恢复包内 JSON 默认值（不改偏好文件）", "Reset JSON only, not preferences"))) { _,index ->
                    draft.policies[name] = ModulePack.Policy.values()[index]; label()
                }.show()
            }
        } else null
        val check = CheckBox(this).apply {
            text = t("安装/更新 · ","Install/update · ") + t(row.binary.zh,row.binary.en) +
                (if (row.downgrade) t(" · 禁止降级", " · Downgrade blocked") else "")
            isChecked = name in draft.selected
            isEnabled = !row.downgrade && !(menu && !installed)
            setOnCheckedChangeListener { _,on ->
                draft.select(name,on); policy?.isEnabled = on
                toggle.isEnabled = !menu && (on || installed)
                toggle.isChecked = name in draft.enabled; count()
            }
        }
        if (check.isEnabled) checks.add(check)
        list.addView(check)
        if (policy != null) list.addView(policy)
    }
    count()
    MaterialAlertDialogBuilder(this).setTitle(t("模块管理", "Module manager"))
        .setView(ScrollView(this).apply { addView(list) })
        .setNegativeButton(android.R.string.cancel,null)
        .setPositiveButton(t("预览变更", "Review changes")) { _,_ -> review() }.show()
}
