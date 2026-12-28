"""Read only Linux temperature nodes via the project's authenticated SDB client."""
import os
from pathlib import Path
import subprocess
import sys

CLIENT = Path(__file__).resolve().parents[1] / 'upstream/tools/sdb.py'
COMMAND = (
    'ls -ld /sys/class/thermal /sys/class/hwmon /sys/class/power_supply 2>&1; '
    'for f in /sys/class/thermal/thermal_zone*/type /sys/class/thermal/thermal_zone*/temp '
    '/sys/class/hwmon/hwmon*/name /sys/class/hwmon/hwmon*/temp*_input '
    '/sys/class/hwmon/hwmon*/temp*_label /sys/class/power_supply/*/temp; '
    'do [ -e "$f" ] || continue; echo "$f"; cat "$f" 2>&1; done; echo TEMP_CHECK_END'
)

if __name__ == '__main__':
    if not os.environ.get('SDB_TOKEN'):
        sys.exit('Run in the terminal where SDB_TOKEN is already configured.')
    host = sys.argv[1] if len(sys.argv)>1 else '10.243.206.2'
    result = subprocess.run([sys.executable, str(CLIENT), host, 'shell', COMMAND],
                            timeout=15, stdout=subprocess.PIPE, check=True)
    sys.stdout.buffer.write(result.stdout)
    if not result.stdout.rstrip().endswith(b'TEMP_CHECK_END'):
        sys.exit('Incomplete SDB temperature report.')
