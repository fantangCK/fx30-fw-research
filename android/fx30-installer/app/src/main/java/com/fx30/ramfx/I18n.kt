package com.fx30.ramfx

/**
 * App-wide language for log output, toggled by the language button.
 * Static labels are already bilingual in MainActivity; this carries the same
 * choice into the session progress lines, which are assembled deep inside the
 * USB transport layer where no resources or context are available.
 */
object I18n {
    @Volatile
    var chinese = true

    fun t(zh: String, en: String): String = if (chinese) zh else en
}
