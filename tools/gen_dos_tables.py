"""A DOS-os FIGHT.EXE találat-táblái (fdetect.c, 0x2990e..) -> src/dos_tables.h

A találatnál az áldozat mozdulatának osztálya (a mozdulat 0x16. bájtja, 0..3) és az állapotrekord műveleti kódja
(0xfd / 0xfe / 0xff / más) választ egy reakciótáblát (128 × i16, 0x98418-tól 0x200-anként) és a vizsgált
testrészek listáját (bájtok 0x10-ig, 0x99a18..).
Használat: python gen_dos_tables.py <FIGHT.EXE> <kimenet.h>
"""
import struct, sys
import le

img = le.load(sys.argv[1])
TABLES = [0x98418 + 0x200 * k for k in range(11)]
LISTS = [0x99a18, 0x99a22, 0x99a2c, 0x99a36, 0x99a3f, 0x99a48, 0x99a51, 0x99a5b, 0x99a65, 0x99a6f, 0x99a79]
# [osztály][0: más, 1: 0xff, 2: 0xfd, 3: 0xfe] -> (lista, tábla) címek (a 0x2999c switch)
SEL = [
    [(0x99a18, 0x98418), (0x99a22, 0x98618), (0x99a2c, 0x98818), (0x99a79, 0x99818)],
    [(0x99a6f, 0x98a18), (0x99a65, 0x98c18), (0x99a79, 0x99818), (0x99a79, 0x99818)],
    [(0x99a36, 0x98e18), (0x99a3f, 0x99018), (0x99a48, 0x99218), (0x99a79, 0x99818)],
    [(0x99a51, 0x99418), (0x99a5b, 0x99618), (0x99a5b, 0x99618), (0x99a79, 0x99818)],
]
out = ['/* A DOS-os FIGHT.EXE találat-táblái (fdetect.c), tools/gen_dos_tables.py generálja - ne szerkeszd */',
       '#ifndef FX_DOS_TABLES_H', '#define FX_DOS_TABLES_H', '']
out.append('/* reakciótáblák (0x98418 + 0x200 * k): index = irány | vesztes ütés 4 | támadás típusa << 3 | magasság << 5 */')
out.append('static const short DOS_REACT[11][128] = {')
for a in TABLES:
    v = struct.unpack('<128h', img.read(a, 256))
    out.append('  { ' + ','.join(str(x) for x in v) + ' },  /* 0x%x */' % a)
out.append('};')
out.append('/* a vizsgált testrészek sorrendje (0x10-zel lezárva) */')
out.append('static const unsigned char DOS_PARTS[11][12] = {')
for a in LISTS:
    b = []
    p = a
    while True:
        c = img.u8(p); b.append(c); p += 1
        if c == 0x10 or len(b) >= 12: break
    b += [0x10] * (12 - len(b))
    out.append('  { ' + ','.join(str(x) for x in b) + ' },  /* 0x%x */' % a)
out.append('};')
out.append('/* [az áldozat mozdulatának osztálya][0: más, 1: 0xff, 2: 0xfd, 3: 0xfe] -> { lista, tábla } */')
out.append('static const unsigned char DOS_SEL[4][4][2] = {')
for row in SEL:
    out.append('  { ' + ', '.join('{ %d, %d }' % (LISTS.index(l), TABLES.index(t)) for l, t in row) + ' },')
out.append('};')
out.append('')
out.append('#endif')
open(sys.argv[2], 'w', encoding='utf-8', newline='\n').write('\n'.join(out) + '\n')
print('ok')
