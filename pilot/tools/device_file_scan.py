"""Per-file analysis catalog for the FX30 6.01 device snapshot.

Walks firmware/device/fx30_601/files.tsv, re-hashes every local file, detects
the container/ELF format, extracts ELF dynamic/symbol details and kernel-module
modinfo, classifies each file's role, and writes TSV catalogs plus a manifest
under analysis/reports/device_fx30_601/. Read-only with respect to the snapshot;
only the report directory is written.
"""
import csv
import hashlib
import json
import math
import re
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

MACHINES = {
    0: 'NONE', 3: 'x86', 8: 'MIPS', 20: 'PPC', 21: 'PPC64', 22: 'S390',
    40: 'ARM', 42: 'SH', 43: 'SPARC', 50: 'IA64', 62: 'x86-64', 75: 'VAX',
    76: 'CRIS', 83: 'M32R', 87: 'VAX', 88: 'M32R', 92: 'OpenRISC',
    106: 'Blackfin', 138: 'TilePro', 164: 'Hexagon', 165: 'Hexagon',
    168: 'UniCore', 175: 'NDS32', 183: 'AArch64', 195: 'Arc',
    202: 'C6X', 217: 'AArch64 ILP32', 224: 'Xtensa', 243: 'RISC-V',
}
ETYPES = {0: 'NONE', 1: 'REL', 2: 'EXEC', 3: 'DYN', 4: 'CORE'}
OSABI = {0: 'SYSV', 1: 'HPUX', 2: 'NETBSD', 3: 'LINUX', 6: 'SOLARIS',
         7: 'AIX', 8: 'IRIX', 9: 'FreeBSD', 10: 'TRU64', 11: 'Modesto',
         12: 'OpenBSD', 13: 'OpenVMS', 14: 'NSK', 15: 'AROS', 16: 'FenixOS',
         17: 'Cloud', 53: 'Sortix', 64: 'ARM_AEABI', 97: 'ARM', 255: 'STANDALONE'}
DYNAMIC_TAGS = {1: 'NEEDED', 14: 'SONAME', 15: 'RPATH', 29: 'RUNPATH',
                30: 'FLAGS', 0x6ffffffb: 'FLAGS_1'}
SHF_WRITE, SHF_ALLOC, SHF_EXECINSTR = 1, 2, 4
SHT_NOBITS, SHT_DYNAMIC, SHT_DYNSYM = 8, 6, 11
NT_GNU_BUILD_ID = 3


def sha256_file(fp):
    h = hashlib.sha256()
    for block in iter(lambda: fp.read(1024 * 1024), b''):
        h.update(block)
    return h.hexdigest()


def entropy(data):
    if not data:
        return 0.0
    counts = [0] * 256
    for b in data:
        counts[b] += 1
    n = len(data)
    return round(-sum((c / n) * math.log2(c / n) for c in counts if c), 2)


def cstr(buf, off):
    end = buf.find(b'\0', off)
    if end < 0:
        end = len(buf)
    return buf[off:end].decode('utf-8', 'replace')


class Elf:
    """Minimal ELF32/ELF64 LE/BE header + section/dynamic/symbol reader."""

    def __init__(self, fp):
        head = fp.read(64)
        if len(head) < 52 or head[:4] != b'\x7fELF':
            raise ValueError('not ELF')
        self.cls, self.data_enc = head[4], head[5]
        if self.cls not in (1, 2) or self.data_enc not in (1, 2):
            raise ValueError('bad ELF class/data')
        self.is64 = self.cls == 2
        self.endian = '<' if self.data_enc == 1 else '>'
        e = self.endian
        if self.is64:
            (self.type, self.machine, self.version, self.entry, self.phoff,
             self.shoff, self.flags, self.ehsize, self.phentsize,
             self.phnum, self.shentsize, self.shnum, self.shstrndx) = \
                struct.unpack_from(e + 'HHIQQQIHHHHHH', head, 16)
        else:
            (self.type, self.machine, self.version, self.entry, self.phoff,
             self.shoff, self.flags, self.ehsize, self.phentsize,
             self.phnum, self.shentsize, self.shnum, self.shstrndx) = \
                struct.unpack_from(e + 'HHIIIIIHHHHHH', head, 16)
        self.osabi, self.abiversion = head[7], head[8]
        self.fp = fp
        self.size = fp.seek(0, 2)
        self._load_sections()

    def _read(self, off, size):
        if off < 0 or size < 0 or off + size > self.size + (1 << 20):
            return b''
        self.fp.seek(off)
        return self.fp.read(size)

    def _load_sections(self):
        e = self.endian
        shentsize = self.shentsize or (64 if self.is64 else 40)
        shnum = self.shnum
        if shnum == 0 and self.shoff:
            raw = self._read(self.shoff, shentsize)
            if len(raw) < shentsize:
                self.sections = []
                return
            shnum = struct.unpack_from(e + ('Q' if self.is64 else 'I'), raw,
                                       32 if self.is64 else 20)[0]
        if not (0 < shnum < 0x10000) or not self.shoff or \
                self.shoff + shnum * shentsize > self.size:
            self.sections = []
            return
        raw = self._read(self.shoff, shnum * shentsize)
        secs = []
        for i in range(shnum):
            o = i * shentsize
            if self.is64:
                vals = struct.unpack_from(e + 'IIQQQQIIQQ', raw, o)
            else:
                vals = struct.unpack_from(e + 'IIIIIIIIII', raw, o)
            secs.append(vals)
        shstrndx = self.shstrndx
        if shstrndx == 0xFFFF and secs:
            shstrndx = secs[0][6]
        names = b''
        if 0 <= shstrndx < len(secs):
            st = secs[shstrndx]
            if st[5] and st[4] + st[5] <= self.size:
                names = self._read(st[4], st[5])
        self.sections = []
        for i, s in enumerate(secs):
            name = cstr(names, s[0]) if names else ''
            self.sections.append(dict(no=i, name=name, type=s[1],
                                      flags=s[2], addr=s[3], off=s[4],
                                      size=s[5], link=s[6], info=s[7],
                                      align=s[8], entsize=s[9]))

    def section(self, name):
        for s in self.sections:
            if s['name'] == name:
                return s
        return None

    def interp(self):
        ent = 56 if self.is64 else 32
        for i in range(self.phnum):
            raw = self._read(self.phoff + i * ent, ent)
            if len(raw) < ent:
                return ''
            if self.is64:
                t, fl, off, va, pa, fsz, msz, al = struct.unpack_from(
                    self.endian + 'IIQQQQQQ', raw, 0)
            else:
                t, off, va, pa, fsz, msz, fl, al = struct.unpack_from(
                    self.endian + 'IIIIIIII', raw, 0)
            if t == 3:  # PT_INTERP
                return cstr(self._read(off, fsz), 0)
        return ''

    def dynamic(self):
        dyn = next((s for s in self.sections if s['type'] == SHT_DYNAMIC), None)
        if not dyn:
            return {}, []
        strsec = self.sections[dyn['link']] if dyn['link'] < len(self.sections) else None
        strtab = self._read(strsec['off'], strsec['size']) if strsec else b''
        out, needed = {}, []
        ent = 16 if self.is64 else 8
        raw = self._read(dyn['off'], dyn['size'])
        for o in range(0, len(raw) - ent + 1, ent):
            if self.is64:
                tag, val = struct.unpack_from(self.endian + 'qQ', raw, o)
            else:
                tag, val = struct.unpack_from(self.endian + 'iI', raw, o)
            if tag == 0:
                break
            if tag == 1:
                needed.append(cstr(strtab, val))
            elif tag == 14:
                out['soname'] = cstr(strtab, val)
            elif tag == 15:
                out['rpath'] = cstr(strtab, val)
            elif tag == 29:
                out['runpath'] = cstr(strtab, val)
            elif tag == 30:
                out['flags'] = val
            elif tag == 0x6ffffffb:
                out['flags_1'] = val
        return out, needed

    def dyn_symbols(self):
        sym = next((s for s in self.sections if s['type'] == SHT_DYNSYM), None)
        if not sym:
            return 0, 0, 0
        entsize = sym['entsize'] or (24 if self.is64 else 16)
        count = sym['size'] // entsize
        defined = undef = 0
        raw = self._read(sym['off'], sym['size'])
        for o in range(0, len(raw) - entsize + 1, entsize):
            if self.is64:
                _n, _i, _o, st_shndx = struct.unpack_from(
                    self.endian + 'IBBH', raw, o)
            else:
                _n, _v, _s, _i, _o, st_shndx = struct.unpack_from(
                    self.endian + 'IIIBBH', raw, o)
            if st_shndx == 0:
                undef += 1
            else:
                defined += 1
        return count, defined, undef

    def has_symtab(self):
        return any(s['type'] == 2 for s in self.sections)

    def build_id(self):
        for s in self.sections:
            if s['type'] != 7:  # SHT_NOTE
                continue
            raw = self._read(s['off'], min(s['size'], 1 << 20))
            o = 0
            while o + 12 <= len(raw):
                namesz, descsz, ntype = struct.unpack_from(self.endian + 'III', raw, o)
                o += 12
                name = raw[o:o + namesz].rstrip(b'\0')
                o += (namesz + 3) & ~3
                desc = raw[o:o + descsz]
                o += (descsz + 3) & ~3
                if ntype == NT_GNU_BUILD_ID and name == b'GNU' and descsz >= 8:
                    return desc[:20].hex()
        return ''

    def comment(self):
        for s in self.sections:
            if s['name'] == '.comment':
                raw = self._read(s['off'], s['size'])
                return ' | '.join(x.decode('utf-8', 'replace')
                                 for x in raw.split(b'\0') if x)
        return ''

    def modinfo(self):
        for s in self.sections:
            if s['name'] == '.modinfo':
                raw = self._read(s['off'], s['size'])
                return ';'.join(x.decode('utf-8', 'replace')
                                for x in raw.split(b'\0') if x)
        return ''

    def section_bytes(self):
        text = ro = data = bss = 0
        for s in self.sections:
            if not (s['flags'] & SHF_ALLOC):
                continue
            size = s['size']
            if s['flags'] & SHF_EXECINSTR:
                text += size
            elif s['type'] == SHT_NOBITS:
                if s['flags'] & SHF_WRITE:
                    bss += size
            elif s['flags'] & SHF_WRITE:
                data += size
            elif s['name'].startswith(('.rodata', '.eh_frame', '.gcc_except',
                                      '.note')):
                ro += size
        return text, ro, data, bss

    def details(self):
        d = {}
        d['class'] = 'ELF64' if self.is64 else 'ELF32'
        d['endian'] = 'LE' if self.data_enc == 1 else 'BE'
        d['osabi'] = OSABI.get(self.osabi, str(self.osabi))
        d['type'] = ETYPES.get(self.type, str(self.type))
        d['machine'] = MACHINES.get(self.machine, str(self.machine))
        d['entry'] = f'0x{self.entry:x}'
        d['phnum'] = self.phnum
        d['shnum'] = len(self.sections)
        d['flags'] = f'0x{self.flags:x}' if self.flags else ''
        d['interp'] = self.interp()
        dyn, needed = self.dynamic()
        d['soname'] = dyn.get('soname', '')
        d['needed'] = '|'.join(needed)
        d['rpath'] = dyn.get('runpath') or dyn.get('rpath', '')
        flags = dyn.get('flags', 0) | ((dyn.get('flags_1', 0) & 0x8) << 32)
        if flags & 0x8:
            d['bind_now'] = '1'
        total, defined, undef = self.dyn_symbols()
        d['dynsym'] = f'{total}/{defined}/{undef}'
        d['symtab'] = '1' if self.has_symtab() else '0'
        d['build_id'] = self.build_id()
        d['comment'] = self.comment()
        text, ro, data, bss = self.section_bytes()
        d['text_size'], d['rodata_size'] = text, ro
        d['data_size'], d['bss_size'] = data, bss
        d['modinfo'] = self.modinfo()
        return d


MAGICS = [
    (b'hsqs', 'squashfs', 'squashfs'),
    (b'\x1f\x8b\x08', 'gzip', 'gzip'),
    (b'\xfd7zXZ\x00', 'xz', 'xz'),
    (b'BZh', 'bzip2', 'bzip2'),
    (b'\x28\xb5\x2f\xfd', 'zstd', 'zstd'),
    (b'PK\x03\x04', 'zip', 'zip'),
    (b'PK\x05\x06', 'zip', 'zip_empty'),
    (b'\x1aE\xdf\xa3', 'ebml_matroska', 'ebml'),
    (b'\x89PNG\r\n\x1a\n', 'png', 'png'),
    (b'\xff\xd8\xff', 'jpeg', 'jpeg'),
    (b'GIF87a', 'gif', 'gif'), (b'GIF89a', 'gif', 'gif'),
    (b'%PDF', 'pdf', 'pdf'),
    (b'SQLite format 3\x00', 'sqlite', 'sqlite'),
    (b'-----BEGIN', 'pem_text', 'pem'),
    (b'070701', 'cpio_newc', 'cpio'), (b'070702', 'cpio_crc', 'cpio'),
    (b'\x27\x05\x19\x56', 'uimage', 'uimage'),
    (b'\xd0\x0d\xfe\xed', 'dtb_fit', 'dtb/fit'),
    (b'ANDROID!', 'android_boot', 'android_boot'),
    (b'MIS_HEAD', 'mis_container', 'MIS_HEAD'),
    (b'CPIR', 'cpir_container', 'CPIR'),
    (b'LTT\n', 'sony_ltt_font', 'LTT font'),
    (b'OTTO', 'opentype_cff', 'OTTO'),
    (b'wOFF', 'woff', 'woff'), (b'wOF2', 'woff2', 'woff2'),
    (b'OggS', 'ogg', 'ogg'),
    (b'fLaC', 'flac', 'flac'),
    (b'ID3', 'mp3_id3', 'mp3'),
    (b'\x00\x00\x01\x00', 'ico', 'ico'),
    (b'\x49\x49\x2a\x00', 'tiff_le', 'tiff'),
    (b'\x4d\x4d\x00\x2a', 'tiff_be', 'tiff'),
]

# Short magics that collide with arbitrary binary payloads; skipped on paths
# that hold firmware data blobs rather than documents.
WEAK_FORMATS = {'ico', 'bmp', 'tiff_le', 'tiff_be', 'mp3_id3', 'gif'}
DATA_PATHS = ('/usr/share/screenreader/', '/usr/sabin/', '/usr/lib/firmware/',
              '/usr/codec/', '/usr/share/avsystemsound/', '/system/', '/cp/')


def detect_format(head, path=''):
    data_path = path.startswith(DATA_PATHS)
    for magic, fmt, detail in MAGICS:
        if fmt in WEAK_FORMATS and data_path:
            continue
        if head.startswith(magic):
            return fmt, detail
    if head.startswith(b'RIFF'):
        return 'riff_' + head[8:12].decode('ascii', 'replace').lower(), \
            head[8:12].decode('ascii', 'replace')
    if head.startswith(b'\x7fELF'):
        return 'elf', 'elf'
    if head.startswith(b'#!'):
        line = head.split(b'\n', 1)[0].decode('utf-8', 'replace')
        return 'script', line[:120]
    sample = head[:8192]
    try:
        text = sample.decode('utf-8')
    except UnicodeDecodeError:
        text = None
    if text is not None:
        printable = sum(1 for c in text[:4096]
                        if c.isprintable() or c in '\r\n\t')
        if printable / max(1, min(len(text), 4096)) > 0.92:
            first = next((ln.strip() for ln in text.splitlines() if ln.strip()), '')
            return 'text', first[:120]
    for tag in (b'uxb\x07', b'uxa\x07', b'uxc\x07', b'uxd\x07'):
        if head.startswith(tag):
            return 'sony_ui_resource', tag[:3].decode()
    # ARM64 kernel Image carries "ARM\x64" at offset 0x38.
    if len(head) > 0x3c and head[0x38:0x3c] == b'ARM\x64':
        return 'arm64_kernel_image', 'ARM64 Image header'
    return 'binary', ''


def classify(path, fmt):
    """Assign a subsystem role from the device path and detected format."""
    p = path.lstrip('/')
    name = p.rsplit('/', 1)[-1]
    stem = name.rsplit('.', 1)[0]
    if fmt == 'squashfs':
        return 'squashfs_image'
    if fmt in ('cpio_newc', 'cpio_crc'):
        return 'cpio_archive'
    if fmt == 'uimage':
        return 'uimage'
    if fmt == 'dtb_fit':
        return 'dtb_or_fit_image'
    if fmt == 'android_boot':
        return 'android_boot_image'
    if fmt == 'arm64_kernel_image':
        return 'linux_kernel_image'
    if p == 'version.txt':
        return 'firmware_version'
    if p == 'cp/cpapp-b.bin':
        return 'cp_application_image'
    if p == 'cp/cpImg.dat':
        return 'cp_filesystem_image'
    if p.startswith('cp/'):
        return 'cp_config_or_asset'
    if p == 'system/vmlinux.bin':
        return 'linux_kernel_image'
    if p == 'system/initrd.img':
        return 'initramfs_image'
    if p == 'system/av-cam.bin':
        return 'av_cam_media_image'
    if p == 'system/wole_app.bin':
        return 'aarch64_raw_blob'
    if p.startswith('system/sabin/'):
        return 'system_sabin_data'
    if p.startswith('system/'):
        return 'system_asset'
    if p.startswith(('kmod/', 'usr/kmod/')):
        return 'kernel_module'
    if p == 'bin/busybox':
        return 'busybox_multicall'
    if p.startswith(('bin/', 'sbin/')):
        if fmt == 'script':
            return 'shell_script'
        return 'system_tool'
    if p.startswith('lib/'):
        if name.startswith('ld-'):
            return 'elf_interpreter'
        if re.match(r'lib(c|pthread|m|dl|rt|util|resolv|nsl|anl|crypt)-', name) \
                or name.startswith('libnss_'):
            return 'gnu_libc_2_25_component'
        return 'system_library'
    if p == 'usr/lib/appFw.so':
        return 'ap_application_firmware'
    if p.startswith('usr/lib/firmware/'):
        return 'wireless_or_calibration_firmware'
    if p.startswith('usr/lib/'):
        return 'shared_library'
    if p.startswith('usr/scenario/'):
        return 'av_scenario_module'
    if p.startswith('usr/codec/'):
        return 'video_codec_firmware'
    if p.startswith('usr/sabin/'):
        return 'sabin_dictionary_data'
    if p.startswith('usr/share/screenreader/'):
        return 'screenreader_voice_data'
    if p.startswith('usr/share/avsystemsound/'):
        return 'camera_sound_effect'
    if p.startswith('usr/share/aveffect/'):
        return 'video_effect_still'
    if p.startswith('usr/share/app/'):
        if stem.startswith('string_'):
            return 'ui_string_table'
        if stem.startswith('image_'):
            return 'ui_image_archive'
        if stem.startswith('LayoutMaster'):
            return 'ui_layout_master'
        if stem == 'fontlist':
            return 'font_registry'
        if name.endswith(('.ltt', '.ttf')):
            return 'ui_font'
        if stem in ('color', 'color_cmn', 'lang', 'lang_cmn'):
            return 'ui_table'
        if stem.startswith('master_'):
            return 'ui_master_menu'
        if name == 'global.xdb':
            return 'ui_global_database'
        return 'ui_resource'
    if p.startswith('usr/share/'):
        return 'share_asset'
    if p.startswith('usr/bin/'):
        if fmt in ('script', 'text') and \
                (name.endswith(('.sh', '.src')) or name in ('compile_et', 'mk_cmds')):
            return 'shell_script'
        if fmt == 'elf':
            return 'compiled_tool'
        return 'usr_bin_asset'
    if p.startswith(('usr/sbin/', 'usr/tool/')):
        return 'system_tool'
    return 'unclassified'


def scan_file(base, row):
    rel = row['local'].replace('\\', '/')
    fp = base / rel
    rec = {'path': row['path'], 'local': rel, 'kind': row['kind'],
           'bytes': row['bytes'], 'stock_match': row['stock_match'],
           'method': row['method'], 'sha256': row['sha256']}
    try:
        st = fp.stat()
        rec['local_bytes'] = st.st_size
        with fp.open('rb') as f:
            head = f.read(8192)
            f.seek(0)
            digest = sha256_file(f)
        rec['sha256_ok'] = '1' if digest == row['sha256'] else '0'
        fmt, detail = detect_format(head, row['path'])
        rec['format'] = fmt
        rec['entropy_head'] = entropy(head)
        rec['role'] = classify(row['path'], fmt)
        if fmt == 'elf':
            try:
                with fp.open('rb') as f:
                    elf = Elf(f)
                    det = elf.details()
                rec['elf_detail'] = det
                rec['format_detail'] = f"{det['type']}/{det['machine']}"
            except (ValueError, struct.error, OSError) as exc:
                rec['format'] = 'elf_broken'
                rec['format_detail'] = str(exc)[:80]
        else:
            rec['format_detail'] = (detail or '').replace('\t', ' ') \
                .replace('\r', ' ').replace('\n', ' ')[:120]
        return rec
    except OSError as exc:
        rec['error'] = str(exc)
        rec['sha256_ok'] = '0'
        rec['format'] = 'missing'
        return rec


def main():
    base = paths.checked(*SNAPSHOT)
    outdir = paths.checked(*REPORT, create=True)
    with (base / 'files.tsv').open(encoding='utf-8-sig', newline='') as f:
        rows = list(csv.DictReader(f, delimiter='\t'))
    results = []
    elf_rows = []
    for i, row in enumerate(rows):
        rec = scan_file(base, row)
        results.append(rec)
        if 'elf_detail' in rec:
            d = rec['elf_detail']
            elf_rows.append({
                'path': rec['path'], 'kind': rec['kind'], 'bytes': rec['bytes'],
                'sha256_ok': rec['sha256_ok'], 'role': rec['role'],
                **{k: d.get(k, '') for k in (
                    'class', 'endian', 'osabi', 'type', 'machine', 'entry',
                    'phnum', 'shnum', 'flags', 'interp', 'soname', 'needed',
                    'rpath', 'bind_now', 'dynsym', 'symtab', 'build_id',
                    'comment', 'text_size', 'rodata_size', 'data_size',
                    'bss_size', 'modinfo')}})
        if (i + 1) % 500 == 0:
            print(f'{i + 1}/{len(rows)}', file=sys.stderr)

    cols = ['path', 'local', 'kind', 'bytes', 'local_bytes', 'sha256_ok',
            'stock_match', 'method', 'format', 'format_detail',
            'entropy_head', 'role']
    with (outdir / 'files_analysis.tsv').open('w', encoding='utf-8',
                                              newline='') as f:
        w = csv.DictWriter(f, fieldnames=cols, delimiter='\t',
                           extrasaction='ignore')
        w.writeheader()
        for r in results:
            w.writerow(r)

    ecols = ['path', 'kind', 'bytes', 'sha256_ok', 'role', 'class', 'endian',
             'osabi', 'type', 'machine', 'entry', 'phnum', 'shnum', 'flags',
             'interp', 'soname', 'needed', 'rpath', 'bind_now', 'dynsym',
             'symtab', 'build_id', 'comment', 'text_size', 'rodata_size',
             'data_size', 'bss_size', 'modinfo']
    with (outdir / 'elf_details.tsv').open('w', encoding='utf-8',
                                           newline='') as f:
        w = csv.DictWriter(f, fieldnames=ecols, delimiter='\t',
                           extrasaction='ignore')
        w.writeheader()
        for r in elf_rows:
            w.writerow(r)

    manifest = {
        'generated_utc': datetime.now(timezone.utc).isoformat(),
        'source': 'firmware/device/fx30_601 snapshot (ILME-FX30 fw 6.01, '
                  'version 31182_15.2025122501)',
        'tool': 'pilot/tools/device_file_scan.py',
        'files_scanned': len(results),
        'sha256_mismatches': [r['path'] for r in results
                              if r.get('sha256_ok') == '0'],
        'missing': [r['path'] for r in results
                    if r.get('format') == 'missing'],
        'elf_count': len(elf_rows),
        'format_counts': {},
        'role_counts': {},
    }
    for r in results:
        manifest['format_counts'][r.get('format', '?')] = \
            manifest['format_counts'].get(r.get('format', '?'), 0) + 1
        manifest['role_counts'][r.get('role', '?')] = \
            manifest['role_counts'].get(r.get('role', '?'), 0) + 1
    manifest['outputs'] = {}
    for name in ('files_analysis.tsv', 'elf_details.tsv'):
        p = outdir / name
        manifest['outputs'][name] = {
            'bytes': p.stat().st_size,
            'sha256': hashlib.sha256(p.read_bytes()).hexdigest()}
    with (outdir / 'manifest.json').open('w', encoding='utf-8') as f:
        json.dump(manifest, f, indent=2, ensure_ascii=False)
        f.write('\n')
    print(json.dumps({k: manifest[k] for k in
                      ('files_scanned', 'elf_count', 'sha256_mismatches',
                       'missing')}, indent=2))
    print('report:', outdir)


if __name__ == '__main__':
    main()
