"""DOS/4G LE betöltő a DOS-os FIGHT.EXE-hez.

Az objektumokat a saját báziscímükre rakja egy lapos memóriaképbe, és alkalmazza a fixupokat,
így a kód és az adat címei közvetlenül olvashatók (mint egy betöltött program memóriája).

Használat modulként:
    import le; img = le.load('FIGHT.EXE')
    img.read(addr, n), img.u32(addr), img.cstr(addr), img.objects, img.entry
Parancssorból: python le.py FIGHT.EXE [kimenet.bin]  -> objektumlista, és opcionálisan a lapos kép
(a kép a legkisebb objektumbázistól kezdődik, ezt kiírja: Ghidrában raw binary-ként ezzel a bázissal tölthető be).
"""
import struct, sys


class Image:
    def __init__(self, objects, mem, base, entry, fixups):
        self.objects = objects      # [(index, base, size, flags)]
        self.mem = mem              # bytearray, a 'base' címtől
        self.base = base
        self.entry = entry
        self.fixups = fixups        # {cím: célcím} a 32 bites offszet-fixupokhoz

    def read(self, a, n):
        o = a - self.base
        if o < 0 or o + n > len(self.mem):
            return None
        return bytes(self.mem[o:o + n])

    def u8(self, a): return self.mem[a - self.base]
    def u16(self, a): return struct.unpack_from('<H', self.mem, a - self.base)[0]
    def u32(self, a): return struct.unpack_from('<I', self.mem, a - self.base)[0]
    def i32(self, a): return struct.unpack_from('<i', self.mem, a - self.base)[0]

    def cstr(self, a, maxlen=256):
        o = a - self.base
        e = self.mem.find(b'\0', o, o + maxlen)
        return self.mem[o:e if e >= 0 else o + maxlen].decode('latin1')

    def obj_of(self, a):
        for ob in self.objects:
            if ob[1] <= a < ob[1] + ob[2]:
                return ob[0]
        return None

    def find(self, pat, start=None):
        """Bájtminta keresése; címeket ad vissza."""
        out, i = [], 0
        while True:
            i = self.mem.find(pat, i)
            if i < 0:
                return out
            out.append(self.base + i); i += 1


def load(path):
    d = open(path, 'rb').read()
    le = struct.unpack_from('<I', d, 0x3c)[0]
    if d[le:le + 2] != b'LE':
        raise ValueError('nem LE')
    H = lambda off, fmt='<I': struct.unpack_from(fmt, d, le + off)[0]
    npages = H(0x14)
    eip_obj, eip = H(0x18), H(0x1c)
    page_size, last_page = H(0x28), H(0x2c)
    obj_tab, nobj = H(0x40), H(0x44)
    page_map = H(0x48)
    fix_page_tab, fix_rec_tab = H(0x68), H(0x6c)
    data_pages = H(0x80)                        # abszolút fájlofszet

    objs = []
    for i in range(nobj):
        vsize, base, flags, pidx, pcnt, _ = struct.unpack_from('<6I', d, le + obj_tab + i * 24)
        objs.append((i + 1, base, vsize, flags, pidx, pcnt))
    lo = min(o[1] for o in objs)
    hi = max(o[1] + ((o[2] + page_size - 1) // page_size) * page_size for o in objs)
    mem = bytearray(hi - lo)

    # LE lapleíró: 4 bájt, a lapsorszám 24 bites big-endian + 8 bites flag
    def page_no(p):
        e = d[le + page_map + (p - 1) * 4: le + page_map + p * 4]
        return (e[0] << 16) | (e[1] << 8) | e[2]

    page_owner = {}
    for (idx, base, vsize, flags, pidx, pcnt) in objs:
        for k in range(pcnt):
            p = pidx + k
            pn = page_no(p)
            sz = last_page if pn == npages else page_size
            src = data_pages + (pn - 1) * page_size
            dst = base - lo + k * page_size
            mem[dst:dst + sz] = d[src:src + sz]
            page_owner[p] = base + k * page_size

    obj_base = {o[0]: o[1] for o in objs}
    fixups = {}
    for p in range(1, npages + 1):
        a = struct.unpack_from('<I', d, le + fix_page_tab + (p - 1) * 4)[0]
        b = struct.unpack_from('<I', d, le + fix_page_tab + p * 4)[0]
        q = le + fix_rec_tab + a
        end = le + fix_rec_tab + b
        pbase = page_owner.get(p)
        while q < end:
            src, flg = d[q], d[q + 1]; q += 2
            if src & 0x20:
                cnt = d[q]; q += 1
                offs = None
            else:
                offs = [struct.unpack_from('<h', d, q)[0]]; q += 2
            if flg & 3 != 0:
                raise ValueError('csak belső fixup támogatott (flag %x)' % flg)
            if flg & 0x40:
                tobj = struct.unpack_from('<H', d, q)[0]; q += 2
            else:
                tobj = d[q]; q += 1
            styp = src & 0xf
            toff = 0
            if styp != 2:                           # 2 = 16 bites szelektor, nincs offszet
                if flg & 0x10:
                    toff = struct.unpack_from('<I', d, q)[0]; q += 4
                else:
                    toff = struct.unpack_from('<H', d, q)[0]; q += 2
            if offs is None:
                offs = [struct.unpack_from('<h', d, q + 2 * i)[0] for i in range(cnt)]; q += 2 * cnt
            if pbase is None:
                continue
            tgt = obj_base[tobj] + toff
            for so in offs:
                site = pbase + so
                o = site - lo
                if styp == 7:                       # 32 bites offszet
                    if 0 <= o and o + 4 <= len(mem):
                        struct.pack_into('<I', mem, o, tgt)
                    fixups[site] = tgt
                elif styp == 8:                     # 32 bites relatív (call/jmp)
                    if 0 <= o and o + 4 <= len(mem):
                        struct.pack_into('<i', mem, o, tgt - (site + 4))
                elif styp == 5:                     # 16 bites offszet
                    if 0 <= o and o + 2 <= len(mem):
                        struct.pack_into('<H', mem, o, tgt & 0xffff)
    objects = [(o[0], o[1], o[2], o[3]) for o in objs]
    return Image(objects, mem, lo, obj_base[eip_obj] + eip, fixups)


if __name__ == '__main__':
    img = load(sys.argv[1])
    for o in img.objects:
        print('objektum %d: bázis %08x méret %08x flag %04x' % o)
    print('belépési pont %08x, fixupok: %d' % (img.entry, len(img.fixups)))
    if len(sys.argv) > 2:
        open(sys.argv[2], 'wb').write(img.mem)
        print('lapos kép: %s, bázis %08x' % (sys.argv[2], img.base))
