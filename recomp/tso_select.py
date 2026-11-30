"""Experiment: build the game code with x86 memory order on ARM (cpu.h, GUEST_TSO).
usage: tso_select.py GEN_DIR GEN_TSO_DIR   writes GEN_TSO_DIR: ESP-relative accesses made plain (private to the thread),
and prints the files that hold threaded code (files, sound, streams, movies, CRT): compile those with
-DGUEST_TSO and link them in place of the ordinary objects."""
import re, glob, os, sys
src, dst = sys.argv[1:3]
R = [(0x55f000, 0x56d500), (0x580000, 0x59a000), (0x4a5400, 0x4a6000), (0x4dc000, 0x4e3000), (0x532000, 0x532400), (0x5a2000, 0x5ad000)]
os.makedirs(dst, exist_ok=True)
for f in sorted(glob.glob(src + '/*')):
    t = open(f).read(); b = os.path.basename(f)
    if b.startswith('funcs_') and b.endswith('.c'):
        t = re.sub(r'\b((?:rd|wr)(?:8|16|32|64)|(?:rd|wr)f(?:32|64))\((?=\(uint32_t\)\(c->r\[4\][ )])', r'\1p(', t)
        e = [int(x, 16) for x in re.findall(r'^(?:static )?void f_([0-9a-f]{8})\(', t, re.M)]
        if sum(any(l <= a < h for l, h in R) for a in e) >= max(1, len(e) * .2): print(b[:-2])
    open(os.path.join(dst, b), 'w').write(t)
