import subprocess, re
from pathlib import Path
here=Path(__file__).resolve().parent
src=(here.parents[2]/"modules/menu/native-menu.c").read_text(encoding="utf-8")
body=re.search(r"static uint32_t slot_visible\(.*?(?=static const uintptr_t slot_visibility)",src,re.S).group()
for name in ("original_ctrl", "original_view"):
    assert re.search(r"building_list = 1;\s*void \*result = "+name+r"\([^;]+;\s*building_list = previous_build;",src)
assert "view_owner == result)\n        force_repaint();" in src
c=here/"slots-test.c"
c.write_text("#include <assert.h>\n#include <stdint.h>\n#define SLOT_COUNT 6\nstatic int building_list, cur_level;\nstatic uint8_t level_count[]={4,5,6};\n"+body+"""
int main(void) {
  uint32_t (*f[])(void)={slot_visible_0,slot_visible_1,slot_visible_2,slot_visible_3,slot_visible_4,slot_visible_5};
  for(cur_level=0;cur_level<3;cur_level++) {
    building_list=0;
    for(int i=0;i<6;i++) assert(f[i]() == (i<4+cur_level));
    building_list=1;
    for(int i=0;i<6;i++) assert(f[i]());
    building_list=0;
    for(int i=0;i<6;i++) assert(f[i]() == (i<4+cur_level));
  }
}
""",encoding="utf-8")
exe=here/"slots-test.exe"
for cmd in (["gcc","-std=c11","-Wall","-Wextra","-Werror",str(c),"-o",str(exe)],[str(exe)]):
    r=subprocess.run(cmd,capture_output=True,text=True)
    print(subprocess.list2cmdline(cmd), "exit=",r.returncode,"stdout=",repr(r.stdout),"stderr=",repr(r.stderr))
    r.check_returncode()
print("PASS: constructor sees six; runtime restores four/five/six")
