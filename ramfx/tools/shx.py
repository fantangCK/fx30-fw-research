#!/usr/bin/env python3
# shx.py CMD — hex-encode CMD and queue as SHX to the guest shell
import os, sys, time
cmd = sys.argv[1]
os.makedirs('/tmp/navq', exist_ok=True)
name = os.path.join('/tmp/navq', '%020d' % time.time_ns())
with open(name, 'w') as f:
    f.write('SHX:' + cmd.encode().hex())
print('queued:', cmd)
