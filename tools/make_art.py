"""A port saját képei, kódból rajzolva (nem az eredeti játék képeiből): launcher-háttér, ikon (PC és Android).
Sötét ring, zöld kiemelés, két harcos sziluettje; az ikon egy "F" betű egy gyűrűben. Semmi nem származik az eredeti grafikából,
így a repóba és a kiadásba is mehet.
  make_art.py scene <fájl.bmp>            launcher-háttér (24 bites BMP, 960x540)
  make_art.py ico <fájl.ico>              az exe ikonja (16 ... 256 pixel)
  make_art.py android <res mappa>         mipmap-*/ic_launcher.png, adaptív ikon (előtér + háttér)
Sima Python, csomagok nélkül."""
import math
import os
import struct
import sys
import zlib

ACC = (120, 200, 90)          # a launcher kiemelőszíne
DARK = (14, 17, 26)


class Canvas:
    def __init__(self, w, h, fill=(0, 0, 0, 0)):
        self.w, self.h = w, h
        self.p = [list(fill) for _ in range(w * h)]

    def blend(self, x, y, c, a):
        if a <= 0 or not (0 <= x < self.w and 0 <= y < self.h):
            return
        q = self.p[y * self.w + x]
        oa = q[3]
        na = a + oa * (1 - a)
        for i in range(3):
            q[i] = (c[i] * a + q[i] * oa * (1 - a)) / na if na else 0
        q[3] = na

    def seg(self, a, b, r0, r1, c, alpha=1.0):
        """kapszula: a-tól b-ig, a végein r0 / r1 sugárral (sima szél)"""
        (ax, ay), (bx, by) = a, b
        m = max(r0, r1) + 1.5
        x0, x1 = int(min(ax, bx) - m), int(max(ax, bx) + m) + 1
        y0, y1 = int(min(ay, by) - m), int(max(ay, by) + m) + 1
        dx, dy = bx - ax, by - ay
        l2 = dx * dx + dy * dy or 1e-9
        for y in range(max(0, y0), min(self.h, y1)):
            for x in range(max(0, x0), min(self.w, x1)):
                t = ((x + .5 - ax) * dx + (y + .5 - ay) * dy) / l2
                t = 0 if t < 0 else 1 if t > 1 else t
                d = math.hypot(x + .5 - ax - t * dx, y + .5 - ay - t * dy) - (r0 + (r1 - r0) * t)
                cov = min(1, max(0, 0.5 - d))
                if cov > 0:
                    self.blend(x, y, c, cov * alpha)

    def circle(self, cx, cy, r, c, alpha=1.0):
        self.seg((cx, cy), (cx, cy), r, r, c, alpha)

    def ring(self, cx, cy, r, w, c, alpha=1.0):
        m = r + w
        for y in range(max(0, int(cy - m)), min(self.h, int(cy + m) + 1)):
            for x in range(max(0, int(cx - m)), min(self.w, int(cx + m) + 1)):
                d = abs(math.hypot(x + .5 - cx, y + .5 - cy) - r) - w / 2
                cov = min(1, max(0, 0.5 - d))
                if cov > 0:
                    self.blend(x, y, c, cov * alpha)


def mix(a, b, t):
    return tuple(a[i] + (b[i] - a[i]) * t for i in range(3))


# ---------------------------------------------------------------- háttér
def fighter(cv, ox, oy, s, face, pose):
    """sziluett kapszulákból; face: 1 = jobbra néz, -1 = balra; pose: 'punch' vagy 'guard'"""
    def P(x, y):
        return (ox + face * x * s, oy + y * s)
    if pose == 'punch':
        parts = [((0, -170), (0, -95), 15, 20),                       # nyak-törzs
                 ((0, -95), (-6, -40), 20, 16),                       # medence
                 ((-6, -40), (-48, 0), 15, 11), ((-48, 0), (-70, 60), 11, 9),     # hátsó láb
                 ((-6, -40), (40, -8), 15, 11), ((40, -8), (46, 60), 11, 9),      # elülső láb
                 ((8, -150), (50, -120), 10, 8), ((50, -120), (110, -128), 8, 12),  # elülső kar: ütés
                 ((-8, -150), (-30, -118), 10, 8), ((-30, -118), (-6, -138), 8, 11)]  # hátsó kar: védés
        head = (4, -190, 22)
    else:
        parts = [((0, -170), (0, -95), 15, 20), ((0, -95), (4, -40), 20, 16),
                 ((4, -40), (-30, 8), 15, 11), ((-30, 8), (-44, 62), 11, 9),
                 ((4, -40), (46, 4), 15, 11), ((46, 4), (62, 62), 11, 9),
                 ((8, -150), (40, -128), 10, 8), ((40, -128), (34, -158), 8, 11),
                 ((-8, -150), (-34, -126), 10, 8), ((-34, -126), (-18, -156), 8, 11)]
        head = (2, -190, 22)
    for dx, dy, col, a in ((-3, -3, ACC, 0.9), (0, 0, DARK, 1.0)):    # zöld pereműzésű fény, alatta a sötét test
        for p0, p1, r0, r1 in parts:
            cv.seg(P(p0[0] + dx / s * face, p0[1] + dy / s), P(p1[0] + dx / s * face, p1[1] + dy / s), r0 * s, r1 * s, col, a)
        hx, hy = P(head[0] + dx / s * face, head[1] + dy / s)
        cv.circle(hx, hy, head[2] * s, col, a)


def scene(path, W=960, H=540):
    cv = Canvas(W, H, (0, 0, 0, 1))
    hor = int(H * 0.56)
    for y in range(H):                                                  # ég és padló
        for x in range(W):
            if y < hor:
                t = y / hor
                c = mix((22, 14, 46), (60, 36, 70), t ** 1.5)
                g = math.exp(-(((x - W * .5) / (W * .33)) ** 2 + ((y - hor) / (H * .22)) ** 2))   # a ring fénye a horizonton
                c = mix(c, (120, 200, 90), g * 0.35)
            else:
                t = (y - hor) / (H - hor)
                c = mix((26, 30, 44), (8, 10, 16), t)
            q = cv.p[y * W + x]
            q[0], q[1], q[2] = c
    for i in range(-14, 15):                                            # a padló rácsa, perspektívában
        x1 = W * .5 + i * (W * .55) * 1.0
        cv.seg((W * .5 + i * 22, hor), (x1, H + 20), 0.6, 1.6, ACC, 0.16)
    for k in range(1, 9):
        y = hor + (H - hor) * (k / 8) ** 2.0
        cv.seg((0, y), (W, y), 0.5, 0.5 + k * .12, ACC, 0.12)
    cv.ring(W * .5, hor + (H - hor) * .52, W * .34, 3, ACC, 0.45)       # a ring széle
    for sx, tilt in ((W * .18, 1), (W * .82, -1)):                      # reflektorfény
        cv.seg((sx, -10), (W * .5 + tilt * -W * .05, hor + 30), 3, 90, (200, 240, 190), 0.07)
    base = hor + (H - hor) * .62
    fighter(cv, W * .36, base, 1.15, 1, 'punch')
    fighter(cv, W * .66, base + 4, 1.15, -1, 'guard')
    for y in range(H):                                                  # lágy sötétítés a szélekre
        for x in range(W):
            v = ((x - W / 2) / (W * .62)) ** 2 + ((y - H / 2) / (H * .7)) ** 2
            f = max(0.35, 1 - 0.55 * v)
            q = cv.p[y * W + x]
            q[0] *= f; q[1] *= f; q[2] *= f
    line = (W * 3 + 3) & ~3
    out = bytearray()
    for y in range(H - 1, -1, -1):
        row = bytearray()
        for x in range(W):
            q = cv.p[y * W + x]
            row += bytes((int(max(0, min(255, q[2]))), int(max(0, min(255, q[1]))), int(max(0, min(255, q[0])))))
        out += row + b'\0' * (line - len(row))
    with open(path, 'wb') as f:
        f.write(struct.pack('<2sIHHI', b'BM', 54 + len(out), 0, 0, 54))
        f.write(struct.pack('<IiiHHIIiiII', 40, W, H, 1, 24, 0, len(out), 0, 0, 0, 0))
        f.write(out)


# ---------------------------------------------------------------- ikon
def icon_image(n, adaptive=False, background=True):
    """n×n RGBA; adaptive: az előtér az adaptív ikon biztonságos zónájában (a kép 66%-a); background: saját háttérrel (lekerekítve)"""
    cv = Canvas(n, n, (0, 0, 0, 0))
    if background:
        rr = n * (0 if adaptive else 0.2)
        for y in range(n):
            for x in range(n):
                cx, cy = min(max(x + .5, rr), n - rr), min(max(y + .5, rr), n - rr)
                a = min(1, max(0, rr - math.hypot(x + .5 - cx, y + .5 - cy) + .5)) if rr else 1
                t = y / n
                cv.p[y * n + x] = [*mix((26, 34, 30), (10, 12, 18), t), a]
    k = 0.66 if adaptive else 0.92
    c = n / 2
    R = n * k / 2
    cv.ring(c, c, R * .93, max(2, R * .12), ACC, 1.0)
    w = R * .25                                                       # az F betű: egy szár, két vízszintes
    x0, top, bot = c - R * .36, c - R * .52, c + R * .52
    for a, b in (((x0, top), (x0, bot)), ((x0, top), (c + R * .46, top)), ((x0, c - R * .02), (c + R * .26, c - R * .02))):
        cv.seg(a, b, w / 2, w / 2, (236, 238, 245), 1.0)
    return cv


def png(cv):
    raw = b''.join(b'\0' + bytes(max(0, min(255, int(v))) if i < 3 else max(0, min(255, int(v * 255))) for q in cv.p[y * cv.w:(y + 1) * cv.w] for i, v in enumerate(q)) for y in range(cv.h))

    def chunk(t, d):
        return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    return b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', cv.w, cv.h, 8, 6, 0, 0, 0)) + chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b'')


def ico(path):
    sizes = [16, 24, 32, 48, 64, 128, 256]
    imgs = [png(icon_image(n)) for n in sizes]
    off = 6 + 16 * len(sizes)
    ent = b''
    for n, d in zip(sizes, imgs):
        ent += struct.pack('<BBBBHHII', n % 256, n % 256, 0, 0, 1, 32, len(d), off)
        off += len(d)
    with open(path, 'wb') as f:
        f.write(struct.pack('<HHH', 0, 1, len(sizes)) + ent + b''.join(imgs))


def android(res):
    for name, n in (('mdpi', 48), ('hdpi', 72), ('xhdpi', 96), ('xxhdpi', 144), ('xxxhdpi', 192)):
        d = os.path.join(res, 'mipmap-' + name)
        os.makedirs(d, exist_ok=True)
        open(os.path.join(d, 'ic_launcher.png'), 'wb').write(png(icon_image(n)))
    d = os.path.join(res, 'mipmap-xxxhdpi')
    open(os.path.join(d, 'ic_launcher_foreground.png'), 'wb').write(png(icon_image(432, True, False)))
    d = os.path.join(res, 'mipmap-anydpi-v26')
    os.makedirs(d, exist_ok=True)
    open(os.path.join(d, 'ic_launcher.xml'), 'w').write(
        '<?xml version="1.0" encoding="utf-8"?>\n<adaptive-icon xmlns:android="http://schemas.android.com/apk/res/android">\n'
        '    <background android:drawable="@color/icon_background"/>\n'
        '    <foreground android:drawable="@mipmap/ic_launcher_foreground"/>\n</adaptive-icon>\n')
    os.makedirs(os.path.join(res, 'values'), exist_ok=True)
    open(os.path.join(res, 'values', 'icon_colors.xml'), 'w').write(
        '<?xml version="1.0" encoding="utf-8"?>\n<resources>\n    <color name="icon_background">#FF121620</color>\n</resources>\n')


if __name__ != '__main__':
    pass
elif len(sys.argv) >= 3:
    {'scene': scene, 'ico': ico, 'android': android}[sys.argv[1]](sys.argv[2])
else:
    sys.exit(__doc__)
