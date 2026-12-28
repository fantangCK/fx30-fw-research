import re, struct
KO="/root/fx30/fx30-qemu/runtime/analysis/menu-root/usr/kmod/upm.ko"
data=open(KO,"rb").read()
# jump table at rodata+0x574: file offset = 0x2de00+0x574
base = 0x2de00 + 0x574
offs = struct.unpack_from("<45b", data, base)
base_addr = 0xba58
# targets
targets = [(base_addr + o*4) for o in offs]
# map relocations: vaddr -> symbol
relocs={}
for line in open("/tmp/upm_reloc.txt"):
    parts=line.split()
    if len(parts)>=5 and "R_AARCH64_CALL26" in parts[2]:
        off=int(parts[0],16); sym=parts[4]
        relocs[off]=sym
# for each index, the stub is a `bl` at the target address? Actually target is the bl instruction itself.
# In disasm: index45->ba58 (bl upm_framework_senser_cmd), index44->ba68? no wait.
# From byte table: idx1->bc18, idx45->ba58. So higher index = earlier code. The stub at each target does bl <func>.
# But reloc for `bl` is at the bl instruction address = target.
names={}
for i,t in enumerate(targets):
    idx=i+1
    sym=relocs.get(t,"?")
    print(f"idx {idx:2d} code={idx+0:#04x} stub={t:#x} -> {sym}")
