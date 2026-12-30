"""Verify the two device-vs-stock firmware differences against the recorded
Pilot patch maps, and map every remaining byte difference.

Reads the device snapshot files and the pinned stock baselines, checks each
patch site's before/after bytes, then performs a full byte-level diff so the
report proves there are no undocumented changes. Writes JSON + TSV region maps
under analysis/reports/device_fx30_601/. Stock baselines default to the local
QEMU workspace copies; override with --stock-appfw / --stock-cp.
"""
import argparse
import hashlib
import json
import struct
import sys
from datetime import datetime, timezone
from pathlib import Path

if __package__:
    from . import local_paths as paths
else:
    import local_paths as paths

SNAPSHOT = ('firmware', 'device', 'fx30_601')
REPORT = ('analysis', 'reports', 'device_fx30_601')
PATCH_MAP = ('device', 'flash', 'fx30-patch-fixed.json')
REPO = Path(__file__).resolve().parents[2]
DEFAULT_STOCK_APPFW = REPO / 'qemu/output/dbg15/lib/appFw.so'
DEFAULT_STOCK_CP = REPO / 'qemu/workspace/cpemu/sysroot-fx30/cp/cpapp-b.bin'
CHUNK = 1 << 20
GAP_MERGE = 64


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        for block in iter(lambda: f.read(CHUNK), b''):
            h.update(block)
    return h.hexdigest()


def read_at(path, offset, size):
    with open(path, 'rb') as f:
        f.seek(offset)
        return f.read(size)


def diff_regions(a_path, b_path):
    """Yield (offset, length) regions where files a and b differ."""
    regions = []
    start = None
    pos = 0
    with open(a_path, 'rb') as fa, open(b_path, 'rb') as fb:
        while True:
            ba = fa.read(CHUNK)
            bb = fb.read(CHUNK)
            if not ba and not bb:
                break
            n = max(len(ba), len(bb))
            ba = ba.ljust(n, b'\0')
            bb = bb.ljust(n, b'\0')
            i = 0
            while i < n:
                if ba[i] != bb[i]:
                    if start is None:
                        start = pos + i
                else:
                    if start is not None:
                        regions.append((start, pos + i - start))
                        start = None
                i += 1
            pos += n
            if len(ba) < CHUNK and len(bb) < CHUNK:
                break
    if start is not None:
        regions.append((start, pos - start))
    # Merge regions separated by tiny equal gaps.
    merged = []
    for off, size in regions:
        if merged and off - (merged[-1][0] + merged[-1][1]) <= GAP_MERGE:
            prev_off, prev_size = merged[-1]
            merged[-1] = (prev_off, off + size - prev_off)
        else:
            merged.append((off, size))
    return merged


def check_site(path, offset, before_hex, after_hex, label):
    size = len(after_hex) // 2
    got = read_at(path, offset, size).hex()
    return {
        'site': label, 'offset': offset, 'size': size,
        'expected_after': after_hex[:64] + ('...' if len(after_hex) > 64 else ''),
        'actual': got[:64] + ('...' if len(got) > 64 else ''),
        'matches_patch_map': got == after_hex,
        'matches_stock_before': got == before_hex,
    }


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('--stock-appfw', default=str(DEFAULT_STOCK_APPFW))
    cli.add_argument('--stock-cp', default=str(DEFAULT_STOCK_CP))
    args = cli.parse_args()

    base = paths.checked(*SNAPSHOT)
    outdir = paths.checked(*REPORT, create=True)
    patch_path = paths.checked(*PATCH_MAP[:-1]) / PATCH_MAP[-1]
    patch = json.loads(patch_path.read_text(encoding='utf-8'))

    device_appfw = base / 'files/usr/lib/appFw.so'
    device_cp = base / 'files/cp/cpapp-b.bin'
    stock_appfw = Path(args.stock_appfw)
    stock_cp = Path(args.stock_cp)

    result = {'generated_utc': datetime.now(timezone.utc).isoformat(),
              'patch_map': str(patch_path), 'checks': {}}

    # --- appFw.so ---
    ap = patch['target']
    appfw = {'device': str(device_appfw), 'stock': str(stock_appfw),
             'device_sha256': sha256_file(device_appfw),
             'stock_sha256': sha256_file(stock_appfw),
             'expected_patched_sha256': ap['patched_binary_sha256'],
             'expected_stock_sha256': ap['binary_sha256'],
             'device_matches_patch_map': None, 'stock_matches_baseline': None,
             'sites': [], 'diff_regions': []}
    appfw['device_matches_patch_map'] = \
        appfw['device_sha256'] == ap['patched_binary_sha256']
    appfw['stock_matches_baseline'] = \
        appfw['stock_sha256'] == ap['binary_sha256']
    for p in patch['patches']:
        off = int(p['file_offset'], 16) if isinstance(p['file_offset'], str) \
            else int(p['offset'] if 'offset' in p else p['file_offset'])
        before = p.get('original_bytes') or p.get('before')
        after = p.get('target_bytes') or p.get('after')
        appfw['sites'].append(check_site(device_appfw, off, before, after,
                                         p['id']))
        # Stock side should still carry the original bytes.
        stock_got = read_at(stock_appfw, off, len(after) // 2).hex()
        appfw['sites'][-1]['stock_has_original'] = stock_got == before
    if appfw['stock_matches_baseline']:
        appfw['diff_regions'] = [
            {'offset': f'0x{off:x}', 'size': size}
            for off, size in diff_regions(stock_appfw, device_appfw)]
    result['checks']['appFw.so'] = appfw

    # --- cpapp-b.bin ---
    cpp = patch['cp']['patch']
    ct = cpp['target']
    cp = {'device': str(device_cp), 'stock': str(stock_cp),
          'device_sha256': sha256_file(device_cp),
          'stock_sha256': sha256_file(stock_cp),
          'expected_patched_sha256': ct['patched_sha256'],
          'expected_stock_sha256': ct['sha256'],
          'device_matches_patch_map': None, 'stock_matches_baseline': None,
          'sites': [], 'diff_regions': []}
    cp['device_matches_patch_map'] = \
        cp['device_sha256'] == ct['patched_sha256']
    cp['stock_matches_baseline'] = cp['stock_sha256'] == ct['sha256']
    for p in cpp['patches']:
        cp['sites'].append(check_site(device_cp, p['offset'],
                                      p['before'], p['after'], p['id']))
        stock_got = read_at(stock_cp, p['offset'], len(p['after']) // 2).hex()
        cp['sites'][-1]['stock_has_original'] = stock_got == p['before']
    if cp['stock_matches_baseline']:
        cp['diff_regions'] = [
            {'offset': f'0x{off:x}', 'size': size}
            for off, size in diff_regions(stock_cp, device_cp)]
    result['checks']['cpapp-b.bin'] = cp

    ok = all(c['device_matches_patch_map'] and c['stock_matches_baseline']
             and all(s['matches_patch_map'] and s['stock_has_original']
                     for s in c['sites']) for c in result['checks'].values())
    result['all_sites_verified'] = ok

    with (outdir / 'patch_audit.json').open('w', encoding='utf-8') as f:
        json.dump(result, f, indent=2, ensure_ascii=False)
        f.write('\n')
    for name, key in (('appfw_diff.tsv', 'appFw.so'), ('cpapp_diff.tsv', 'cpapp-b.bin')):
        with (outdir / name).open('w', encoding='utf-8', newline='') as f:
            f.write('offset\tsize\n')
            for r in result['checks'][key]['diff_regions']:
                f.write(f"{r['offset']}\t{r['size']}\n")
    print(json.dumps({'all_sites_verified': ok,
                      'appFw_diff_regions': len(appfw['diff_regions']),
                      'cpapp_diff_regions': len(cp['diff_regions'])}, indent=2))
    for key, c in result['checks'].items():
        print(key, 'device==patched_map:', c['device_matches_patch_map'],
              'stock==baseline:', c['stock_matches_baseline'],
              'sites:', [(s['site'], s['matches_patch_map'],
                          s['stock_has_original']) for s in c['sites']])


if __name__ == '__main__':
    main()
