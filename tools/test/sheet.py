"""Contact sheet of a run's PPM shots: sheet.py DIR [COLUMNS] -> DIR/sheet.png; prints each shot's mean brightness."""
import sys, glob, zlib, struct
def ppm(f):
    b = open(f, 'rb').read(); t = []; p = 0
    while len(t) < 4:
        e = p
        while b[e:e + 1] not in (b' ', b'\n'): e += 1
        t.append(b[p:e]); p = e + 1
    return int(t[1]), int(t[2]), b[p:]
def main():
    d = sys.argv[1]; C = int(sys.argv[2]) if len(sys.argv) > 2 else 6
    fs = sorted(glob.glob(d + '/shots/*.ppm')); W, H = 300, 225; R = (len(fs) + C - 1) // C
    buf = bytearray(W * C * H * R * 3)
    for i, f in enumerate(fs):
        w, h, px = ppm(f); tot = 0
        for y in range(H):
            for x in range(W):
                o = ((y * h // H) * w + x * w // W) * 3; c = px[o:o + 3]; tot += sum(c)
                q = ((i // C * H + y) * W * C + i % C * W + x) * 3; buf[q:q + 3] = c
        print(f.split('/')[-1][:-4], w, h, 'mean', tot // (W * H * 3))
    raw = b''.join(b'\0' + buf[y * W * C * 3:(y + 1) * W * C * 3] for y in range(H * R))
    ch = lambda t, c: struct.pack('>I', len(c)) + t + c + struct.pack('>I', zlib.crc32(t + c))
    open(d + '/sheet.png', 'wb').write(b'\x89PNG\r\n\x1a\n' + ch(b'IHDR', struct.pack('>IIBBBBB', W * C, H * R, 8, 2, 0, 0, 0)) + ch(b'IDAT', zlib.compress(raw)) + ch(b'IEND', b''))

if __name__ == '__main__':
    main()
