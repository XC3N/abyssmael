#!/usr/bin/env python3
"""Decode a scene QR from the SAV page (page 3) back into readable values.

usage: scripts/qr_decode.py PHOTO_OR_SCREENSHOT.png [--raw]
needs:  pip install zxing-cpp pillow

The payload is: 0xAB, the store magic (4 bytes, little endian), the scene's size (2 bytes), then a raw deflate stream of the
scene's bytes followed by the build text. The scene's layout and the names come from src/abyssmael.h (so run this from a
checkout that matches the firmware: it warns when the magic differs).
"""
import re, sys, zlib, pathlib

HDR = pathlib.Path(__file__).resolve().parent.parent / "src" / "abyssmael.h"


def enum_names(text, marker, last):
    m = re.search(r"enum \{[^\n]*" + marker + r"[^\n]*\n(.*?)\b" + last + r"\b", text, re.S)
    body = m.group(1) + last
    body = re.sub(r"/\*.*?\*/", "", body, flags=re.S)
    return [t for t in re.findall(r"[A-Z][A-Z0-9_]*", body)]


def table_names(text, decl):
    i = text.index(decl)
    j = text.index("};", i)
    return re.findall(r'\{"([^"]*)"', text[i:j])


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    import zxingcpp
    from PIL import Image
    codes = zxingcpp.read_barcodes(Image.open(sys.argv[1]))
    if not codes:
        sys.exit("no QR code found in the image")
    d = codes[0].bytes
    if d[0] != 0xAB:
        sys.exit("not a scene QR (first byte %02x)" % d[0])
    magic = int.from_bytes(d[1:5], "little")
    size = int.from_bytes(d[5:7], "little")
    raw = zlib.decompressobj(-15).decompress(d[7:])
    scene, tag = raw[:size], raw[size:].decode("latin1")
    text = HDR.read_text()
    hm = re.search(r"#define STORE_MAGIC (0x[0-9A-Fa-f]+)u", text)
    here = int(hm.group(1), 16)
    print("payload %d bytes, scene %d bytes, build %r, store magic %s (%s)" % (len(d), size, tag, magic.to_bytes(4, "big").decode("latin1"), "matches src" if magic == here else "DIFFERS from src: layout may be wrong"))
    tp = [n for n in enum_names(text, "a track's values", "NTP") if n != "NTP"]
    gp = [n for n in enum_names(text, "the scene's global values", "NGP") if n != "NGP"]
    tpn = table_names(text, "static const pdesc_t TPD[NTP]")
    gpn = table_names(text, "static const pdesc_t GPD[NGP]")
    ntrk = int(re.search(r"#define NTRK (\d+)", text).group(1))
    ngp, ntp = len(gp), len(tp)
    off = 0
    g = scene[off:off + ngp]; off += ngp
    t = [scene[off + i * ntp: off + (i + 1) * ntp] for i in range(ntrk)]; off += ntrk * ntp
    hn = [scene[off + i * 16: off + (i + 1) * 16] for i in range(ntrk)]; off += ntrk * 16
    sn = [scene[off + i * 16: off + (i + 1) * 16] for i in range(ntrk)]; off += ntrk * 16
    son = [int.from_bytes(scene[off + 2 * i: off + 2 * i + 2], "little") for i in range(ntrk)]; off += 2 * ntrk
    cd = [scene[off + i * 16: off + (i + 1) * 16] for i in range(ntrk)]; off += ntrk * 16
    if off != size:
        print("WARNING: the layout in src/abyssmael.h adds up to %d bytes, the scene has %d" % (off, size))
    if "--raw" in sys.argv:
        print(scene.hex())
    print("\nGLOBAL")
    for i, n in enumerate(gp):
        print("  %-14s %s" % (gpn[i] if i < len(gpn) else n, g[i]))
    inst = ["DRONE", "PAD", "BELL", "PLUCK", "TEXTURE"]
    for k in range(ntrk):
        iv = t[k][tp.index("TP_INST")]
        print("\nTRACK %d  %s" % (k + 1, inst[iv] if iv < len(inst) else iv))
        for i, n in enumerate(tp):
            if n != "TP_INST":
                print("  %-14s %s" % ((tpn[i] if i < len(tpn) else "") or n, t[k][i]))
        print("  hit notes      %s" % list(hn[k]))
        print("  step notes     %s   on %s" % (list(sn[k]), format(son[k], "016b")[::-1]))
        print("  conditions     %s" % list(cd[k]))


main()
