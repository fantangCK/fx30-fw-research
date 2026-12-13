import argparse, hashlib
from pathlib import Path
ap=argparse.ArgumentParser()
ap.add_argument("--apply", action="store_true", help="restore actual source instead of a scratch copy")
a=ap.parse_args()
here=Path(__file__).resolve().parent
original=(here/"native-menu.preimage.c").read_bytes()
h=lambda b: hashlib.sha256(b).hexdigest()
assert h(original)=='2b21c3779159354383f28ba8d33808444559b4358ec72fbca13dd9716e915c8f'
p=here.parents[2]/"modules/menu/native-menu.c" if a.apply else here/"rollback-check.c"
if a.apply:
    assert h(p.read_bytes())=='3149e9e01f3273737c03bcd994a19f1e359e3ca768f8edcabe68e1433e560ba5', "Refusing to overwrite later edits"
p.write_bytes(original)
restored=p.read_bytes()
assert restored==original
print(p, h(restored), len(restored), restored.splitlines()[0].decode())
