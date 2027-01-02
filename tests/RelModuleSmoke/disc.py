"""Pack only this homebrew smoke program and its modules into a bootable GameCube image."""
import argparse
from pathlib import Path
import struct


def aligned(n):
    return (n + 32767) & ~32767


def make_disc(native, output):
    app = (native / "apploader.img").read_bytes()
    dol = (native / "Game.dol").read_bytes()
    modules = [native / "modules" / name for name in ("other.rel", "title.rel")]
    if len(app) > 0x10000 - 0x2440:
        raise ValueError("Apploader overlaps the DOL")
    fst = aligned(0x10000 + len(dol))
    data = aligned(fst + 4096)
    count = len(modules) + 2
    table = bytearray(struct.pack(">6I", 1 << 24, 0, count, (1 << 24) | 1, 0, count))
    names = bytearray(b"\0modules\0")
    with output.open("wb") as stream:
        for path in modules:
            payload = path.read_bytes()
            table.extend(struct.pack(">3I", len(names), data, len(payload)))
            names.extend(path.name.encode("ascii") + b"\0")
            stream.seek(data)
            stream.write(payload)
            data = aligned(data + len(payload))
        table.extend(names)
        header = bytearray(0x2440)
        header[:6] = b"DRLE01"
        struct.pack_into(">I", header, 0x1C, 0xC2339F3D)
        header[32:49] = b"DolphinDotNet REL"
        struct.pack_into(">4I", header, 0x420, 0x10000, fst, len(table), len(table))
        struct.pack_into(">I", header, 0x444, 0x1800000)
        struct.pack_into(">2I", header, 0x458, 1, 1)
        stream.seek(0)
        stream.write(header)
        stream.write(app)
        stream.seek(0x10000)
        stream.write(dol)
        stream.seek(fst)
        stream.write(table)
        stream.truncate(data)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("native", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    make_disc(args.native, args.output)
