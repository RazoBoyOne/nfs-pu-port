"""Compare two runs' shots: for each shot of B, the closest shot of A (by mean abs difference on a grid).
compare.py DIR_A DIR_B -> table; DIR_B/pairs.png: A over B for the 12 worst pairs"""
import sys, glob, zlib, struct
sys.path.insert(0, __file__.rsplit('/', 1)[0]); from sheet import ppm
A, B = sys.argv[1:3]
def grid(f, n=96):
    w, h, p = ppm(f); return w, h, [p[((y * h // n) * w + x * w // n) * 3 + k] for y in range(n) for x in range(n) for k in range(3)]
fa = sorted(glob.glob(A + '/shots/*.ppm')); fb = sorted(glob.glob(B + '/shots/*.ppm'))
ga = [grid(f) for f in fa]; out = []
for i, f in enumerate(fb):
    w, h, g = grid(f); best = None
    for j, (wa, ha, h2) in enumerate(ga):
        if (wa, ha) != (w, h): continue
        d = sum(abs(a - b) for a, b in zip(g, h2)) / len(g)
        if best is None or d < best[0]: best = (d, j)
    out.append((best[0] if best else 999, f, fa[best[1]] if best else None))
    print(f.split('/')[-1][:-4], (w, h), 'closest', best and fa[best[1]].split('/')[-1][:-4], 'mean diff %.2f' % (best[0] if best else -1))
W, H = 320, 240; worst = sorted(out, key=lambda x: -x[0])[:12]
buf = bytearray(W * 12 * H * 2 * 3)
for c, (d, fb_, fa_) in enumerate(worst):
    for r, f in enumerate((fa_, fb_)):
        if not f: continue
        w, h, p = ppm(f)
        for y in range(H):
            for x in range(W):
                o = ((y * h // H) * w + x * w // W) * 3; q = ((r * H + y) * W * 12 + c * W + x) * 3; buf[q:q + 3] = p[o:o + 3]
raw = b''.join(b'\0' + buf[y * W * 36:(y + 1) * W * 36] for y in range(H * 2))
ch = lambda t, c: struct.pack('>I', len(c)) + t + c + struct.pack('>I', zlib.crc32(t + c))
open(B + '/pairs.png', 'wb').write(b'\x89PNG\r\n\x1a\n' + ch(b'IHDR', struct.pack('>IIBBBBB', W * 12, H * 2, 8, 2, 0, 0, 0)) + ch(b'IDAT', zlib.compress(raw)) + ch(b'IEND', b''))
print('worst:', [(round(d, 1), b.split('/')[-1][:-4]) for d, b, a in worst])
