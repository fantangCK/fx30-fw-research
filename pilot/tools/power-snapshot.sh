#!/bin/sh
# Capture on the guest before/after a manual power event. No writes or polling.
for file in /proc/sys/kernel/random/boot_id /proc/uptime /sys/power/state /sys/power/mem_sleep /sys/power/wakeup_count /sys/power/suspend_stats/success /sys/power/suspend_stats/fail /sys/kernel/debug/suspend_stats /sys/class/thermal/thermal_zone*/type /sys/class/thermal/thermal_zone*/temp; do
    if [ -r "$file" ]; then
        printf '%s: ' "$file"
        cat "$file" || echo unreadable
    else
        echo "$file: unavailable"
    fi
done
printf 'app_pid: '
pidof im.elf || echo unavailable
