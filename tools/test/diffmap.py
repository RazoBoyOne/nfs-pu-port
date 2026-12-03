"""Where two frames differ: diffmap.py A.ppm B.ppm OUT.png -> pixels off by more than 8 in red over a dimmed A,
plus a list of the worst spots"""
import sys, zlib, struct
sys.path.insert(0, __file__.rsplit('/', 1)[0]); from sheet import ppm
w, h, a = ppm(sys.argv[1]); _, _, b = ppm(sys.argv[2]); S = 4; W, H = w // S, h // S
out = bytearray(W * H * 3); spots = []
for y in range(H):
    for x in range(W):
        m = 0
        for yy in range(S):
            o = ((y * S + yy) * w + x * S) * 3
            for k in range(S * 3): m = max(m, abs(a[o + k] - b[o + k]))
        o = (y * S * w + x * S) * 3; q = (y * W + x) * 3
        if m > 8: out[q:q + 3] = bytes((255, 0, 0)); spots.append((m, x * S, y * S))
        else: out[q:q + 3] = bytes(c // 3 for c in a[o:o + 3])
raw = b''.join(b'\0' + out[y * W * 3:(y + 1) * W * 3] for y in range(H))
ch = lambda t, c: struct.pack('>I', len(c)) + t + c + struct.pack('>I', zlib.crc32(t + c))
open(sys.argv[3], 'wb').write(b'\x89PNG\r\n\x1a\n' + ch(b'IHDR', struct.pack('>IIBBBBB', W, H, 8, 2, 0, 0, 0)) + ch(b'IDAT', zlib.compress(raw)) + ch(b'IEND', b''))
print(len(spots), 'cells off; worst', sorted(spots, reverse=True)[:6])
