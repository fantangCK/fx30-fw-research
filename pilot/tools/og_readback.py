"""FX30 6.01: read the SD log, module fingerprint and one CP output-size word."""
import getpass
import hashlib
import os
from pathlib import Path
import struct
import sys
if __package__:
    from . import local_paths as paths
else:
    import local_paths as paths
from types import SimpleNamespace

PILOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(PILOT / 'upstream/tools'))
import sdb


def describe(data):
    size = struct.unpack('<HH', data)
    label = {(3840,2160): 'stock size', (3840,2560): '4K OG size',
             (5760,3840): '5.7K OG size'}.get(size, 'unknown')
    return f'CP output: {size[0]}x{size[1]} ({label}; not a full state check)'


def main():
    host = sys.argv[1]
    key = os.getenv('SDB_TOKEN') or getpass.getpass('SDB token (hidden): ')
    args = SimpleNamespace(host=host, port=5555, token=key)
    sdb.cmd_ping(args)
    out = paths.experiment_dir('videomodel', 'readback')
    print(out)
    for name in ('log.txt','pilot_videomodel.so'):
        args.remote = 'sd:/pilot/' + name
        args.local = out / name
        sdb.cmd_pull(args)
    sha = hashlib.sha256(args.local.read_bytes()).hexdigest()
    print('SD module SHA256:',sha)
    with sdb.connect(host,5555,key) as sock:
        sock.sendall(b'CPMEM READ 0x155d444 4\n')
        reply = sdb.recv_line(sock)
        if reply != 'OK 4':
            raise RuntimeError('No verified 4-byte result; stopped')
        result = describe(sdb.recv_exact(sock,4))
    print(result)
    (out/'summary.txt').write_text(sha+'\n'+result+'\n',encoding='utf8')


if __name__ == '__main__':
    main()
