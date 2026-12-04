"""Turns a raw CD image into a plain .iso that macOS can open (hdiutil mounts only 2048-byte-sector images).

usage: rawcd.py IMAGE OUT.iso      prints the .iso path, or exits 1 when the image isn't a data CD it knows

IMAGE may be .bin, .img, .mdf (raw 2352-byte sectors: Mode 1 or Mode 2 Form 1), their .cue/.mds descriptors
(the data file next to them is used), or an image that already has 2048-byte sectors (then it's copied as is).
Only the data track matters: the game's files are on it; audio tracks after it are left in, unread.
"""
import os, re, shutil, sys

SYNC = b'\x00' + b'\xff' * 10 + b'\x00'


def data_file(path):
    low = path.lower()
    if low.endswith('.cue'):
        text = open(path, 'rb').read().decode('latin-1')
        m = re.search(r'FILE\s+"([^"]+)"', text) or re.search(r'FILE\s+(\S+)', text)
        if m:
            cand = os.path.join(os.path.dirname(path), os.path.basename(m.group(1).replace('\\', '/')))
            if os.path.exists(cand):
                return cand
        path = path[:-4] + '.bin'
    elif low.endswith('.mds'):
        path = path[:-4] + '.mdf'
    if not os.path.exists(path):
        sys.exit(f"no data file for the image: {path}")
    return path


def main():
    src, out = data_file(sys.argv[1]), sys.argv[2]
    with open(src, 'rb') as f:
        head = f.read(16 * 2352 + 2352)
    if head[:12] == SYNC:                       # raw sectors
        mode = head[15]
        off = 16 if mode == 1 else 24           # Mode 2 Form 1 has an 8-byte subheader
        with open(src, 'rb') as f, open(out, 'wb') as o:
            while True:
                s = f.read(2352)
                if len(s) < 2352:
                    break
                o.write(s[off:off + 2048])
    elif head[0x8001:0x8006] == b'CD001':       # already 2048-byte sectors
        shutil.copyfile(src, out)
    else:
        sys.exit("not a data CD image this tool knows (raw 2352-byte or ISO 2048-byte sectors)")
    with open(out, 'rb') as f:
        f.seek(0x8001)
        if f.read(5) != b'CD001':
            sys.exit("the converted image has no ISO 9660 file system")
    print(out)


main()
