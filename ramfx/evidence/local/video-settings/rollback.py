import hashlib, json, sys
from pathlib import Path
here=Path(__file__).resolve().parent
root=here.parents[3]
sha=lambda b: hashlib.sha256(b).hexdigest()
live=sys.argv[1:]==["--apply"]
assert live or not sys.argv[1:], "Use --apply to restore source and prebuilt"
plans=[]
for name,digest,exists in json.loads((here/"scope.json").read_text()):
    path=root/name
    assert path.is_relative_to(root)
    if live:
        assert sha(path.read_bytes())==digest, f"Later edits: {path}"
    dst=path if live else here/"rollback-check"/name
    plans.append((dst,(here/(path.name+".original")).read_bytes() if exists else None))
for dst,original in plans:
    if original is None:
        if live: dst.unlink()
        assert not dst.exists()
        print("ABSENT",dst)
    else:
        dst.parent.mkdir(parents=True,exist_ok=True)
        dst.write_bytes(original)
        restored=dst.read_bytes()
        assert restored==original
        print("IDENTICAL",sha(restored),len(restored),dst)
