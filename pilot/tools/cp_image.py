"""Read the FX30 6.01 on-disk CP image via authenticated SDB. No device writes."""
import argparse
import base64
import hashlib
import json
import os
from pathlib import Path
import re
if __package__:
    from . import local_paths as paths
else:
    import local_paths as paths
from datetime import datetime, timezone

PILOT = Path(__file__).resolve().parents[1]
REMOTE = '/cp/cpapp-b.bin'
BASE = 0x108000
SPEC = json.loads((PILOT / 'upstream/targets/fx30/patch.json').read_text(encoding='utf8'))['cp']['patch']
TARGET = SPEC['target']
SIZE = TARGET['size_bytes']
KNOWN = {TARGET['sha256']: 'stock', TARGET['patched_sha256']: 'upstream',
         'db3a6565e77861a6bc4f485d29808869c64b076e9b406add9f7970743c7250e7': 'project-uipc'}


def sha(data):
    return hashlib.sha256(data).hexdigest()


def identity(data):
    digest = sha(data)
    if len(data) != SIZE or digest not in KNOWN:
        raise ValueError(f'Unrecognized FX30 6.01 CP image: {len(data)} bytes, {digest}')
    return dict(bytes=len(data), sha256=digest, variant=KNOWN[digest])


def read_blocks(shell, check_idle, size=SIZE, lines=12288):
    """OpenSSL wraps every 48 input bytes. Stay below the 1 MiB SHELL limit."""
    image = bytearray()
    for pos in range(0, size, lines*48):
        check_idle()
        expected = min(lines*48, size-pos)
        start = pos//48+1
        end = start+(expected+47)//48-1
        raw = shell(f"openssl base64 -in {REMOTE} | sed -n '{start},{end}p;{end}q'")
        block = base64.b64decode(raw.replace(b'\n', b''), validate=True)
        if len(block) != expected:
            raise ValueError(f'Short or excessive CP read at offset {pos}: {len(block)} vs {expected}')
        image.extend(block)
        print(f'CP read {len(image)}/{size}', flush=True)
    return bytes(image)


def extract(host, token):
    from sdb_read import rec_sample, sdb
    if not token:
        raise ValueError('SDB_TOKEN required')

    def shell(command):
        return sdb._run_shell_request(host, 5555, token, command)

    def guard():
        if rec_sample(host, token)['state'] != 'STBY':
            raise RuntimeError('Not in verified STBY')

    def fingerprint():
        guard()
        line = shell(f'openssl dgst -sha256 {REMOTE}').strip().decode('ascii')
        match = re.fullmatch(r'SHA(?:2-)?256\(/cp/cpapp-b\.bin\)= ([a-f0-9]{64})', line)
        if not match or match[1] not in KNOWN:
            raise ValueError('Missing or unknown CP checksum on device')
        return match[1]

    started = datetime.now(timezone.utc).isoformat()
    before = fingerprint()
    data = read_blocks(shell, guard)
    after = fingerprint()
    meta = identity(data)
    if before != after or before != meta['sha256']:
        raise ValueError('Device image changed or local checksum mismatch')
    meta.update(source=REMOTE, transport='SDB SHELL read-only', start_utc=started,
                end_utc=datetime.now(timezone.utc).isoformat(), device_before=before, device_after=after)
    path = paths.allocate_run(paths.checked('firmware', 'device', 'fx30_601', 'captures'))
    dest = path / 'cpapp-b.bin'
    dest.write_bytes(data)
    if sha(dest.read_bytes()) != before:
        raise IOError('Saved file failed readback')
    (path / 'acquisition.json').write_text(json.dumps(meta, indent=2)+'\n', encoding='utf8')
    print(dest, meta)


if __name__ == '__main__':
    from sdb_read import DEFAULT_HOST
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('--host', default=DEFAULT_HOST)
    extract(cli.parse_args().host, os.environ.get('SDB_TOKEN'))
