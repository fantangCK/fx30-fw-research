package com.fx30.ramfx

internal enum class ActionTone(val fill: Int, val ink: Int) {
    CHECK(R.color.op_check_bg, R.color.op_check_ink),
    INSTALL(R.color.op_install_bg, R.color.op_install_ink),
    RESTORE(R.color.op_restore_bg, R.color.op_restore_ink),
    UNINSTALL(R.color.op_uninstall_bg, R.color.op_uninstall_ink),
    DELETE(R.color.op_delete_bg, R.color.op_delete_ink);

    companion object {
        fun forAction(id: String): ActionTone? = when (id) {
            "all-check", "ap-check", "cp-check", "self", "doctor" -> CHECK
            "pilot-guide", "load", "ap-install", "cp-install", "ap-update-pilot", "msc" -> INSTALL
            "ap-restore", "cp-restore", "cp-repair-restore", "wbi-restore" -> RESTORE
            "pilot-remove", "ap-full-uninstall", "restore" -> UNINSTALL
            "ap-purge", "ap-legacy-purge", "ap-scratch", "clean", "wbi-clear" -> DELETE
            else -> null
        }
    }
}
