"""A DOS-os CD zenéje: a CD-rip Ogg Vorbis sávjait (pl. "04 Fx Fighter.ogg") a port által keresett
music/trackNN.ogg nevekre másolja (újrakódolás nélkül).

Használat: python copy_dos_music.py <a rip mappája> <cél music mappa>
A port a music mappát a program mellett, eggyel feljebb vagy a játék mappája alatt keresi.
"""
import os, re, shutil, sys

src, dst = sys.argv[1], sys.argv[2]
os.makedirs(dst, exist_ok=True)
n = 0
for f in sorted(os.listdir(src)):
    m = re.match(r'(\d+)\D.*\.ogg$', f, re.I)
    if not m or int(m.group(1)) < 2:
        continue
    out = os.path.join(dst, 'track%02d.ogg' % int(m.group(1)))
    shutil.copyfile(os.path.join(src, f), out)
    n += 1
print('%d sáv -> %s' % (n, dst))
