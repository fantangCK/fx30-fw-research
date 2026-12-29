"""FX30 6.01 passive USB-LAN comparison, not a Host or power control path.

Use only after checking STBY, package and device identity. The SDB shell
returns immediately. Fetch trace from the same boot, even if Wi-Fi dropped.
No persistent install: one trial and one real trace per RAM filesystem.
"""
import re

BOOT = re.compile(r'[0-9a-f]{8}(?:-[0-9a-f]{4}){3}-[0-9a-f]{12}')
KERNEL = (r'dmesg | grep -Ei "dwc3.*host|fusb_try|USB Beets IF Driver:|'
          r'usb [1-9]-[1-9].*: (new |USB disconnect|device |reset |unable |Product:|Manufacturer:)|'
          r'dwc3_drd_notifier| sd[a-z]+: sd[a-z]+[0-9]|usb-storage|scsi host|scsi .*Direct-Access|sd .*\[sd|over.current|xhci"')


def kernel_delta(before, after, first_boot, last_boot):
    """Require continuity. Kernel timestamps are not /proc/uptime samples."""
    if not BOOT.fullmatch(first_boot) or first_boot != last_boot:
        raise ValueError('Boot changed')
    if (not before.endswith('\n') or not after.startswith(before) or not after.endswith('\n')):
        raise ValueError('Missing baseline, rotated or truncated log')
    last = -1
    for line in after.splitlines():
        m = re.match(r'^\[ *(\d+)\.(\d{6})\] ', line)
        if not m:
            raise ValueError('Bad kernel timestamp')
        now = int(m[1])*1000000 + int(m[2])
        if now < last:
            raise ValueError('Kernel timestamp rollback')
        last = now
    return after[len(before):]


def location(trial=False):
    return '/tmp_wbshd/pilot-usblan-v2-' + ('trial' if trial else 'capture')


def command(pid, boot, *, trial=False):
    if type(pid) is not int or not 0 < pid < 2**31 or not BOOT.fullmatch(boot):
        raise ValueError('Bad PID or boot ID')
    # BusyBox ash: close all inherited im.elf handles *in the worker only*.
    # For each sd node record name:major:minor:start_512:size_512:ro:logical.
    # sysfs observations can race unplug; never grant a mount from this trace.
    # No signals sent to the parent. Numeric descriptors from procfs only.
    # Limit fusb readouts to changes and heartbeats. IRQ counters are not
    # levels. Sample sysfs only; never open a block node or an event queue.
    body = r'''
    umask 077; D=@DIR@;
    grep -q '^none /tmp_wbshd tmpfs rw,' /proc/mounts &&
    read -r b < /proc/sys/kernel/random/boot_id && [ "$b" = @BOOT@ ] &&
    read -r app < /proc/@PID@/comm && [ "$app" = im.elf ] && mkdir "$D" || exit 1;
    (trap '' 1;
    for f in /proc/self/fd/*; do n=${f##*/}; case "$n" in 0|1|2|*[!0-9]*) continue;; esac; eval "exec $n>&-"; done;
    P=/sys/devices/platform/soc/f1080000.usbs; C=$P/f10c0000.usb;
    i=0; rows=0; active=0; prev=''; oldirq='';
    read -r t rest < /proc/uptime || exit 1; until_s=$((${t%%.*}+@SECONDS@)); echo "BEGIN $t @PID@ $b";
    i_end=@COUNT@; while [ "$i" -lt "$i_end" ] && [ "$rows" -lt 96 ]; do
    read -r t rest < /proc/uptime || exit 1; [ "${t%%.*}" -lt "$until_s" ] || break;
    read -r app < /proc/@PID@/comm && [ "$app" = im.elf ] || exit 1;
    { read -r h && read -r g; } < /sys/class/extcon/extcon0/state || exit 1;
    read -r pc < $P/power/control && read -r cc < $C/power/control &&
    read -r ps < $P/power/runtime_status && read -r cs < $C/power/runtime_status || exit 1;
    u=absent; if [ -r /sys/class/udc/f10c0000.usb/state ]; then read -r u < /sys/class/udc/f10c0000.usb/state || u=unknown; fi;
    dev=''; for f in /sys/bus/usb/devices/* /sys/class/block/sd*; do [ -d "$f" ] || continue;
    dev="$dev ${f##*/}"; if [ -r "$f/idVendor" ]; then
    read -r v < "$f/idVendor" && read -r p < "$f/idProduct" && dev="$dev:$v:$p";
    elif [ -r "$f/size" ]; then
    start=0; logical=-; case "${f##*/}" in *[0-9]) read -r start < "$f/start" || start=?;;
    *) read -r logical < "$f/queue/logical_block_size" || logical=?;; esac;
    read -r id < "$f/dev" && read -r size < "$f/size" && read -r ro < "$f/ro" &&
    dev="$dev:$id:$start:$size:$ro:$logical"; fi; done;
    state="$h $g $pc/$cc $ps/$cs udc=$u bus=$dev";
    if [ @LIVE@ = 1 ] && [ "$active" = 0 ] && [ "$h" = USB_HOST=1 ]; then
    active=1; until_s=$((${t%%.*}+90)); i_end=$((i+1100)); fi;
    if [ "$state" != "$prev" ] || [ $((i%5)) = 0 ]; then
    irq=$(grep -E 'CPU0|Beets$|vbus[01]$' /proc/interrupts) || exit 1;
    if [ "$state" != "$prev" ] || [ "$irq" != "$oldirq" ] || [ $((i%100)) = 0 ]; then
    echo "S $i $t $state"; echo "$irq"; grep -E 'USB_OTG_VBUS_PORT1|^extcon ' /proc/udm/fusb || exit 1;
    read -r stamp rest < /proc/uptime || exit 1; echo "T $stamp"; rows=$((rows+1)); prev=$state; oldirq=$irq; fi; fi;
    i=$((i+1)); if [ @LIVE@ = 1 ] && [ "$active" = 0 ] && [ "$ps/$cs" = suspended/suspended ]; then
    sleep 0.16 || exit 1; else sleep 0.08 || exit 1; fi; done;
    read -r t rest < /proc/uptime && echo "END $t $i $rows" ) </dev/null >"$D/trace" 2>&1 & echo START $!
    '''
    cmd = ' '.join(line.strip() for line in body.splitlines() if line.strip())
    cmd = (cmd.replace('@DIR@', location(trial)).replace('@PID@', str(pid)).replace('@BOOT@', boot)
           .replace('@LIVE@', '0' if trial else '1')
           .replace('@SECONDS@', '4' if trial else '480').replace('@COUNT@', '30' if trial else '6000'))
    if len(cmd) > 4000:
        raise ValueError('SDB request too long')
    return cmd
