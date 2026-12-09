#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Regenerate the application icons from the SVG sources (Python stdlib + Qt only, works offline).

    python3 packaging/icons/make_icons.py [--check]

Rasterises src/app/resources/icons/logo.svg and logo-document.svg with the tiny Qt helper
render_svg.cpp (built on the fly with g++ and pkg-config Qt6Gui/Qt6Svg) and writes
  src/app/resources/furnitureos.ico      app icon, PNG-compressed frames 16..256
  src/app/resources/fosp-document.ico    .fosp file icon
  packaging/linux/icons/hicolor/<N>x<N>/{apps,mimetypes}/*.png
  src/app/resources/icons/app/furnitureos-<N>.png   embedded (icons.qrc) for QApplication::setWindowIcon
The results are committed; CI does not need Qt tooling for this. --check only verifies the .ico files.
"""
import os, shutil, struct, subprocess, sys, tempfile

SIZES = (16, 24, 32, 48, 64, 128, 256)
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
RES = os.path.join(ROOT, "src", "app", "resources")
HICOLOR = os.path.join(ROOT, "packaging", "linux", "icons", "hicolor")
JOBS = (  # svg, ico, hicolor sub-dir, png name
    ("logo.svg", "furnitureos.ico", "apps", "furnitureos.png"),
    ("logo-document.svg", "fosp-document.ico", "mimetypes", "application-x-furnitureos-project.png"),
)

def pack_ico(pngs):
    """pngs: list of (size, bytes). Vista+ PNG frames; 256 is stored as 0 in the directory."""
    out = struct.pack("<HHH", 0, 1, len(pngs))
    offset = 6 + 16 * len(pngs)
    body = b""
    for size, data in pngs:
        out += struct.pack("<BBBBHHII", size % 256, size % 256, 0, 0, 1, 32, len(data), offset + len(body))
        body += data
    return out + body

def read_ico(path):
    data = open(path, "rb").read()
    reserved, kind, count = struct.unpack_from("<HHH", data, 0)
    assert (reserved, kind) == (0, 1), "not an .ico"
    sizes = []
    for i in range(count):
        w, h, _, _, planes, bpp, length, off = struct.unpack_from("<BBBBHHII", data, 6 + 16 * i)
        w, h = w or 256, h or 256
        assert data[off:off + 8] == b"\x89PNG\r\n\x1a\n" and off + length <= len(data)
        pw, ph = struct.unpack_from(">II", data, off + 16)
        assert (pw, ph) == (w, h), f"frame {i}: header {w}x{h} vs PNG {pw}x{ph}"
        sizes.append(w)
    return sizes

def check():
    ok = True
    for _, ico, _, _ in JOBS:
        sizes = read_ico(os.path.join(RES, ico))
        good = sorted(sizes) == sorted(SIZES)
        ok &= good
        print(f"{ico}: {sizes} {'OK' if good else 'MISSING SIZES'}")
    return ok

def main():
    if "--check" in sys.argv:
        return 0 if check() else 1
    tmp = tempfile.mkdtemp()
    try:
        flags = subprocess.check_output(["pkg-config", "--cflags", "--libs", "Qt6Gui", "Qt6Svg"], text=True).split()
        tool = os.path.join(tmp, "render_svg")
        subprocess.check_call(["g++", "-std=c++17", "-fPIC", os.path.join(HERE, "render_svg.cpp"), *flags, "-o", tool])
        for svg, ico, sub, name in JOBS:
            frames = []
            for s in SIZES:
                png = os.path.join(tmp, f"{s}.png")
                subprocess.check_call([tool, os.path.join(RES, "icons", svg), png, str(s)])
                data = open(png, "rb").read()
                frames.append((s, data))
                if sub == "apps":
                    d = os.path.join(RES, "icons", "app")
                    os.makedirs(d, exist_ok=True)
                    shutil.copy(png, os.path.join(d, f"furnitureos-{s}.png"))
                if s != 24:  # hicolor has no 24x24 requirement; keep 16,32,48,64,128,256
                    d = os.path.join(HICOLOR, f"{s}x{s}", sub)
                    os.makedirs(d, exist_ok=True)
                    shutil.copy(png, os.path.join(d, name))
            with open(os.path.join(RES, ico), "wb") as f:
                f.write(pack_ico(frames))
    finally:
        shutil.rmtree(tmp)
    return 0 if check() else 1

if __name__ == "__main__":
    sys.exit(main())
