# Restore the exact pre-edit bytes; reject a target changed since this edit.
import hashlib
import sys
from pathlib import Path

def sha(data):
    return hashlib.sha256(data).hexdigest()

target = Path(sys.argv[1]).resolve()
base = Path(__file__).resolve().parent
if target not in (base.parents[3] / "fx30.py", base / "rollback-probe.py"):
    raise SystemExit("unexpected rollback target")
source = (base / "fx30.before.py").read_bytes()
if sha(source) != 'ee289dd7442de8a67cb5bbaca27243ca3837c62204af28ba15daa71baac17949' or sha(target.read_bytes()) != '80838b77aff2b9b5b2924c667770e4460dffa28787c01b9eb31f7c09ea9b7707':
    raise SystemExit("rollback hash mismatch")
target.write_bytes(source)
actual = sha(target.read_bytes())
if actual != sha(source):
    raise SystemExit("restored hash mismatch")
print("restored SHA-256:", actual)
