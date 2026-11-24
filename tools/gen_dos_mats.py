"""A DOS-os FIGHT.EXE beépített BRender 1.1 anyagai -> src/dos_materials.h

A DOS-os játékban nincs material.mat: az anyagok statikus br_material struktúrák (0x4c bájt, fixpontos
értékek) a 0x93ac8 címen, a darabszám a 0x95b70 címen; a 0x2d0bf-nél kezdődő ciklus másolja őket
BrMaterialAllocate-tel lefoglalt anyagokba. Szerkezet (BRender 1.1):
  0 identifier*  4 colour  8 opacity  0xa ka  0xc kd  0xe ks (br_ufraction, 16 bit)  0x10 power (16.16)
  0x14 flags  0x18 map_transform (6×16.16)  0x30 index_base  0x31 index_range  0x34 colour_map*
  0x38 screendoor*  0x3c index_shade*  0x40 index_blend*  0x44 prep_flags  0x48 rptr
Használat: python gen_dos_mats.py FIGHT.EXE > src/dos_materials.h
"""
import os, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import le

TAB, COUNT, SIZE = 0x93ac8, 0x95b70, 0x4c

sys.stdout.reconfigure(encoding="utf-8")
img = le.load(sys.argv[1])
n = img.u32(COUNT)
print('/* A DOS-os FIGHT.EXE beépített anyagai (0x93ac8, %d db), tools/gen_dos_mats.py generálja - ne szerkeszd */' % n)
print('#ifndef FX_DOS_MATERIALS_H\n#define FX_DOS_MATERIALS_H\n')
print('/* név, colour (RGB), opacity, ka, kd, ks, power, flags, index_base, index_range */')
print('static const struct { const char *name; unsigned colour; int opacity; float ka, kd, ks, power; int flags, base, range; }')
print('DOS_MATERIALS[%d] = {' % n)
for i in range(n):
    a = TAB + i * SIZE
    r = img.read(a, SIZE)
    name = img.cstr(img.u32(a)) if img.u32(a) else ''
    col = img.u32(a + 4)
    ka, kd, ks = struct.unpack_from('<HHH', r, 10)
    pw = struct.unpack_from('<i', r, 16)[0] / 65536
    fl = struct.unpack_from('<I', r, 20)[0]
    print('  { "%s", 0x%06x, %d, %.6ff, %.6ff, %.6ff, %.4ff, 0x%x, %d, %d },'
          % (name, col & 0xffffff, r[8], ka / 65536, kd / 65536, ks / 65536, pw, fl, r[48], r[49]))
print('};\n\n#endif')
