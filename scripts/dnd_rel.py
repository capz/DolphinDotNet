"""Build GameCube REL v3 files from the SDK's PowerPC ELF objects.

The prepare step runs before the resident link. It retains all imported symbols
and reserves catalog storage. Pack fills only those bytes using final addresses.
The REL itself contains ordinary GameCube records, no SDK-specific extensions.
"""
import argparse
from dataclasses import dataclass
import hashlib
import json
from pathlib import Path
import re
import struct
import sys

MEM1_START, MEM1_END = 0x80000000, 0x81800000
MAX_IMAGE = MEM1_END - MEM1_START
REL_HEADER = 0x4C
TEXT, DATA, BSS = 1, 2, 3
ADDR32, LO, HI, HA, REL24, REL14 = 1, 4, 5, 6, 10, 11
NOP, SECTION, END = 201, 202, 203
WIDTH = {ADDR32: 4, LO: 2, HI: 2, HA: 2, REL24: 4, REL14: 4}

# ELF32 PowerPC, big endian. Only the section and symbol tables are needed.
PROGBITS, SYMTAB, STRTAB, RELA, NOBITS, REL = 1, 2, 3, 4, 8, 9
ALLOC, EXEC, TLS = 2, 4, 0x400
STEM = re.compile(r"[a-z0-9_-]+")
SYMBOL = re.compile(r"[A-Za-z_.$][A-Za-z_.$0-9]*")


def require(ok, message):
    if not ok:
        raise ValueError(message)


def align(value, alignment):
    return (value + alignment - 1) & -alignment


def get_string(table, at):
    end = table.find(b'\0', at)
    require(end >= at, "invalid ELF string table offset")
    return table[at:end].decode("utf-8")


@dataclass(frozen=True)
class Section:
    name: str
    kind: int
    flags: int
    address: int
    offset: int
    size: int
    link: int
    info: int
    alignment: int
    entry_size: int


@dataclass(frozen=True)
class Symbol:
    name: str
    value: int
    size: int
    info: int
    other: int
    section: int


class Elf:
    def __init__(self, path, executable=False):
        self.path = Path(path)
        self.data = self.path.read_bytes()
        header = struct.unpack_from(">16sHHIIIIIHHHHHH", self.data)
        ident, kind, machine, version = header[:4]
        require(ident[:7] == b"\x7fELF\1\2\1" and machine == 20 and version == 1
                and kind == (2 if executable else 1),
                f"{path}: expected PowerPC ELF32 big-endian " +
                ("executable" if executable else "relocatable object"))
        shoff = header[6]
        stride, count, strings = header[11:14]
        require(stride == 40 and strings < count and shoff + count * stride <= len(self.data),
                f"{path}: invalid ELF section table")
        raw = list(struct.iter_unpack(">10I", self.data[shoff:shoff + count * stride]))
        names = self.contents(Section(*raw[strings]), STRTAB)
        self.sections = [Section(get_string(names, row[0]), *row[1:]) for row in raw]
        tables = [i for i, s in enumerate(self.sections) if s.kind == SYMTAB]
        require(len(tables) == 1, f"{path}: require one unstripped ELF symbol table")
        self.symtab = tables[0]
        table = self.sections[self.symtab]
        require(table.link < count and table.entry_size == 16, f"{path}: invalid symbol table")
        strings = self.contents(self.sections[table.link], STRTAB)
        self.symbols = [Symbol(get_string(strings, row[0]), *row[1:])
                        for row in struct.iter_unpack(">IIIBBH", self.contents(table, SYMTAB))]
        self.globals = {s.name: s for s in self.symbols if s.section and s.info >> 4 in (1, 2)}

    def contents(self, section, kind):
        end = section.offset + section.size
        require(section.kind == kind and end <= len(self.data),
                f"{self.path}: invalid ELF section {section.name}")
        return self.data[section.offset:end]

    def patch_offset(self, name, size):
        """Locate exactly the reserved initialized symbol in the final ELF."""
        sym = self.globals.get(name)
        require(sym and sym.size == size and sym.section < len(self.sections),
                f"{self.path}: missing or incorrectly sized catalog reservation {name}")
        sec = self.sections[sym.section]
        offset = sym.value - sec.address
        require(sec.kind == PROGBITS and sec.flags & ALLOC and not sec.flags & EXEC and
                0 <= offset <= sec.size - size and sec.offset + sec.size <= len(self.data),
                f"{self.path}: {name} is outside initialized resident data")
        return sec.offset + offset


@dataclass(frozen=True)
class Patch:
    site: int             # REL section to patch
    offset: int           # byte offset in that section
    kind: int
    target: int           # REL target section, 0 for DOL
    value: int            # target section offset or addend to host symbol
    symbol: str
    location: str


def relocation_stream(patches):
    """Emit sorted delta records. The cursor resets on each SECTION."""
    result = bytearray()
    section = 0
    for site, offset, kind, target, value in sorted(patches):
        if site != section:
            result.extend(struct.pack(">HBBI", 0, SECTION, site, 0))
            section, cursor = site, 0
        delta = offset - cursor
        while delta > 0xffff:
            result.extend(struct.pack(">HBBI", 0xffff, NOP, 0, 0))
            delta -= 0xffff
        result.extend(struct.pack(">HBBI", delta, kind, target, value))
        cursor = offset
    result.extend(struct.pack(">HBBI", 0, END, 0, 0))
    return result


class Module:
    def __init__(self, spec, obj):
        self.spec = spec
        self.obj = obj
        # Coalesce like sections while retaining their ELF alignment and
        # translating every symbol and patch site through the same map.
        self.sizes = [0] * 4
        self.alignments = [32] * 4
        self.placement = {}
        for i, sec in enumerate(obj.sections):
            if not sec.flags & ALLOC or not sec.size:
                continue
            require(sec.kind in (PROGBITS, NOBITS) and not sec.flags & TLS and
                    not (sec.kind == NOBITS and sec.flags & EXEC),
                    f"{obj.path}: unsupported allocated section {sec.name}")
            dest = BSS if sec.kind == NOBITS else TEXT if sec.flags & EXEC else DATA
            alignment = max(sec.alignment, 4 if dest == TEXT else 1)
            require(alignment <= MAX_IMAGE and not alignment & (alignment - 1),
                    f"{obj.path}: invalid alignment in {sec.name}")
            start = align(self.sizes[dest], alignment)
            self.placement[i] = (dest, start)
            self.sizes[dest] = start + sec.size
            self.alignments[dest] = max(self.alignments[dest], alignment)
        require(sum(self.sizes) <= MAX_IMAGE and self.sizes[TEXT] and self.sizes[TEXT] % 4 == 0,
                f"{obj.path}: invalid GameCube module sizes {self.sizes}")
        self.exports = [self.function(name) for name in spec["exports"]]
        self.hooks = [self.function(name) if name in obj.globals else (0, 0)
                      for name in ("_prolog", "_epilog", "_unresolved")]
        self.patches = list(self.read_patches())
        self.imports = sorted({(p.symbol, p.value) for p in self.patches if not p.target})

    def function(self, name):
        sym = self.obj.globals.get(name)
        require(sym and sym.section in self.placement, f"{self.obj.path}: missing export {name}")
        dest, start = self.placement[sym.section]
        require(dest == TEXT and sym.info & 15 == 2 and sym.value % 4 == 0
                and sym.value + 4 <= self.obj.sections[sym.section].size,
                f"{self.obj.path}: invalid function {name}")
        return dest, start + sym.value

    def read_patches(self):
        obj = self.obj
        written = set()
        for table in obj.sections:
            if table.kind not in (RELA, REL):
                continue
            require(table.info < len(obj.sections), f"{obj.path}: bad relocation section")
            sec = obj.sections[table.info]
            if not sec.flags & ALLOC:  # DWARF and other host-only sections
                continue
            require(table.kind == RELA and table.entry_size == 12 and table.link == obj.symtab
                    and table.info in self.placement and sec.kind == PROGBITS,
                    f"{obj.path}: unsupported relocation table {table.name}")
            site, base = self.placement[table.info]
            for at, info, addend in struct.iter_unpack(">IIi", obj.contents(table, RELA)):
                kind, index = info & 255, info >> 8
                if kind == 0:
                    continue
                require(index < len(obj.symbols), f"{obj.path}: invalid symbol index {index}")
                sym = obj.symbols[index]
                loc = f"{obj.path}: {sec.name}+0x{at:x}, relocation {kind}, {sym.name or 'section '+str(sym.section)}"
                width = WIDTH.get(kind)
                require(width, f"{loc}: unsupported PowerPC relocation")
                require(at + width <= sec.size and (at + base) % width == 0, f"{loc}: invalid patch site")
                span = range(base + at, base + at + width)
                require(not any((site, n) in written for n in span), f"{loc}: overlapping patches")
                written.update((site, n) for n in span)
                if sym.section == 0:
                    require(SYMBOL.fullmatch(sym.name), f"{loc}: invalid import name")
                    target, value = 0, addend
                else:
                    require(sym.section in self.placement, f"{loc}: unsupported target section")
                    target, offset = self.placement[sym.section]
                    value = offset + sym.value + addend
                    require(0 <= value < self.sizes[target], f"{loc}: target outside loaded section")
                if kind in (REL24, REL14):
                    word = struct.unpack_from(">I", obj.data, sec.offset + at)[0]
                    require(site == TEXT and target in (0, TEXT) and value % 4 == 0 and
                            word >> 26 == (18 if kind == REL24 else 16) and not (word & 2),
                            f"{loc}: expected relative branch to word-aligned code")
                    if kind == REL14:
                        require(target == TEXT and -32768 <= value - base - at <= 32764,
                                f"{loc}: REL14 cannot reach target for all load addresses")
                yield Patch(site, base + at, kind, target, value, sym.name, loc)

    def pack(self, host):
        streams = {self.spec["id"]: [], 0: []}
        imports = set()
        for p in self.patches:
            value = p.value
            if not p.target:
                sym = host.globals.get(p.symbol)
                require(sym and sym.section < len(host.sections), f"{p.location}: unresolved host import")
                value += sym.value
                sec = host.sections[sym.section]
                require(sec.flags & ALLOC and sec.address <= value < sec.address + sec.size and
                        MEM1_START <= value < MEM1_END, f"{p.location}: import outside resident image")
                if p.kind in (REL24, REL14):
                    require(sec.flags & EXEC and value % 4 == 0, f"{p.location}: invalid branch target")
                imports.add(value)
            streams[self.spec["id"] if p.target else 0].append(
                (p.site, p.offset, p.kind, p.target, value))

        image = bytearray(REL_HEADER + 4 * 8)
        offsets = [0] * 4
        image_align = max(self.alignments[TEXT], self.alignments[DATA])
        for dest in (TEXT, DATA, BSS):
            if not self.sizes[dest]:
                continue
            if dest != BSS:
                start = align(len(image), image_align)
                require(start + self.sizes[dest] <= MAX_IMAGE, "REL payload exceeds MEM1")
                offsets[dest] = start
                image.extend(bytes(start + self.sizes[dest] - len(image)))
            struct.pack_into(">II", image, REL_HEADER + 8 * dest,
                             offsets[dest] | (dest == TEXT), self.sizes[dest])
        for i, (dest, at) in self.placement.items():
            if dest != BSS:
                sec = self.obj.sections[i]
                start = offsets[dest] + at
                image[start:start + sec.size] = self.obj.contents(sec, PROGBITS)

        image.extend(bytes(-len(image) % 4))
        tables = [(key, relocation_stream(ps)) for key, ps in streams.items() if ps]
        imp = len(image) if tables else 0
        fix = len(image) + len(tables) * 8
        stream_at = fix
        for key, records in tables:
            image.extend(struct.pack(">II", key, stream_at))
            stream_at += len(records)
        for _, records in tables:
            image.extend(records)
        bss_align = self.alignments[BSS]
        struct.pack_into(">12I4B6I", image, 0, self.spec["id"], 0, 0, 4, REL_HEADER, 0, 0, 3,
                         self.sizes[BSS], fix if tables else 0, imp, len(tables) * 8,
                         *(s for s, _ in self.hooks), 0, *(a for _, a in self.hooks),
                         image_align, bss_align, fix)
        image_bytes = align(len(image), image_align)
        bss_bytes = align(self.sizes[BSS], bss_align)
        memory = image_bytes + bss_bytes
        require(memory <= MAX_IMAGE, "REL allocations exceed MEM1")
        report = (f'{self.spec["name"]}: id={self.spec["id"]} version=3 sections=4 '
                  f'code={self.sizes[TEXT]} data={self.sizes[DATA]} bss={self.sizes[BSS]} '
                  f'file={len(image)} align={image_align} bssAlign={bss_align} '
                  f'fixSize={fix} imageAllocation={image_bytes} bssAllocation={bss_bytes} '
                  f'memoryUsage={memory} imports={len(imports)} exports={len(self.exports)}')
        return image, sorted(imports), report


def specifications(root):
    specs = json.loads((root / "rel/modules.json").read_text(encoding="utf-8-sig"))
    require(isinstance(specs, list) and specs, "missing REL module list")
    names, ids = set(), set()
    for spec in specs:
        name, ident, exports = spec["name"], spec["id"], spec["exports"]
        require(STEM.fullmatch(name) and name not in names, f"invalid or duplicate module {name}")
        require(type(ident) is int and 0 < ident <= 0xffffffff and ident not in ids,
                f"{name}: invalid or duplicate module ID")
        require(isinstance(exports, list) and exports and len(exports) == len(set(exports))
                and all(SYMBOL.fullmatch(e) for e in exports), f"{name}: invalid exports")
        names.add(name)
        ids.add(ident)
    return specs


def prepare(modules, build):
    # This file is compiled without LTO. The compiler must not fold loads of
    # file_size, digest or import_count before the post-link patch.
    lines = ['#include "dnd_rel.h"', '#include <stddef.h>',
             '_Static_assert(sizeof(DndRelModule) == 60 && offsetof(DndRelModule, file_size) == 8'
             ' && offsetof(DndRelModule, digest) == 12 && offsetof(DndRelModule, import_count) == 48,'
             ' "REL catalog ABI changed");',
             f'const uint32_t dnd_rel_count = {len(modules)};']
    entries = []
    # Even a declaration whose Load() is currently unreachable is a build
    # root. Keep its catalog through --gc-sections and the resident LTO pass.
    retain = {"dnd_rel_count", "dnd_rel_modules"}
    for mod in modules:
        name, ident = mod.spec["name"], mod.spec["id"]
        imports = "NULL"
        if mod.imports:
            imports = f"dnd_rel_imports_{ident}"
            lines.append(f"const uint32_t {imports}[{len(mod.imports)}] = {{UINT32_MAX}};")
            retain.update(sym for sym, _ in mod.imports)
        exports = ", ".join(f"{{{s}, {p}}}" for s, p in mod.exports)
        lines.append(f'const char dnd_rel_name_{ident}[] = "{name}";')
        lines.append(f"const DndRelExport dnd_rel_exports_{ident}[] = {{{exports}}};")
        entries.append(f'  {{dnd_rel_name_{ident}, {ident}u, 0, {{0}}, {imports}, 0, '
                       f'dnd_rel_exports_{ident}, {len(mod.exports)}}},')
    lines += ["const DndRelModule dnd_rel_modules[] = {", *entries, "};"]
    (build / "dnd-rel-imports.rsp").write_text(
        "".join(f"-Wl,--undefined={sym}\n" for sym in sorted(retain)), encoding="ascii")
    (build / "dnd_rel_registry.c").write_text("\n".join(lines) + "\n", encoding="ascii")


def clean(root, keep=()):
    # Never glob-delete a directory that may contain hand-authored assets.
    listing = root / ".dnd-rel-files"
    folder = root / "modules"
    previous = set(listing.read_text(encoding="ascii").splitlines()) if listing.exists() else set()
    require(all(STEM.fullmatch(name) for name in previous), "invalid generated REL file list")
    require(not folder.is_symlink() and not listing.is_symlink(), "invalid REL output path")
    for name in keep:
        target = folder / (name + ".rel")
        require(not target.is_symlink() and (name in previous or not target.exists()),
                f"refusing to overwrite unrelated file {target}")
    build = root / "build"
    require(not build.is_symlink(), "invalid REL build path")
    for name in previous.difference(keep):
        (folder / (name + ".rel")).unlink(missing_ok=True)
        for suffix in (".o", ".d", ".map.json"):
            (build / ("dnd-rel-" + name + suffix)).unlink(missing_ok=True)
    if keep:
        listing.write_text("".join(name + "\n" for name in keep), encoding="ascii")
    else:
        listing.unlink(missing_ok=True)
        if previous:
            for name in ("dnd_rel_registry.c", "dnd_rel_registry.o", "dnd_rel_registry.d",
                         "dnd-rel-imports.rsp", "dnd-rel-report.txt"):
                (build / name).unlink(missing_ok=True)


def catalog_symbols(host):
    return ["dnd_rel_modules", "dnd_rel_count"] + [
        name for name in host.globals if name.startswith(("dnd_rel_imports_", "dnd_rel_exports_", "dnd_rel_name_"))]


def check_catalog(host, mod, entry):
    """A stale registry could otherwise dispatch a gate to the wrong function."""
    ident = mod.spec["id"]
    name = f"dnd_rel_name_{ident}"
    exports = f"dnd_rel_exports_{ident}"
    imports = f"dnd_rel_imports_{ident}"
    for symbol, data in [(name, mod.spec["name"].encode("ascii") + b"\0"),
                         (exports, b"".join(struct.pack(">II", *pair) for pair in mod.exports))]:
        start = host.patch_offset(symbol, len(data))
        require(host.data[start:start + len(data)] == data, f"stale REL catalog: {symbol}")
    expected = (host.globals[name].value, ident, host.globals[imports].value if mod.imports else 0,
                host.globals[exports].value, len(mod.exports))
    require(struct.unpack_from(">II36xI4xII", host.data, entry) == expected,
            f"{mod.spec['name']}: stale REL catalog")


def pack(modules, root, path):
    host = Elf(path, executable=True)
    output = bytearray(host.data)
    catalog = host.patch_offset("dnd_rel_modules", len(modules) * 60)
    count = host.patch_offset("dnd_rel_count", 4)
    require(struct.unpack_from(">I", output, count)[0] == len(modules), "stale REL catalog count")
    payloads = {}
    overhead = sum(host.globals[name].size for name in catalog_symbols(host))
    report = ["", "GameCube REL modules (sizes in bytes)",
              f"Resident catalog tables (included in DOL): {overhead}"]
    for i, mod in enumerate(modules):
        name, ident = mod.spec["name"], mod.spec["id"]
        image, addresses, description = mod.pack(host)
        entry = catalog + i * 60
        check_catalog(host, mod, entry)
        struct.pack_into(">I32s", output, entry + 8, len(image), hashlib.sha256(image).digest())
        struct.pack_into(">I", output, entry + 48, len(addresses))
        if addresses:
            start = host.patch_offset(f"dnd_rel_imports_{ident}", 4 * len(mod.imports))
            struct.pack_into(f">{len(addresses)}I", output, start, *addresses)
        payloads[name] = image
        report.append(description)
        symbols = []
        for sym in mod.obj.symbols:
            if sym.name and sym.section in mod.placement:
                section, offset = mod.placement[sym.section]
                symbols.append(dict(name=sym.name, section=section, offset=offset + sym.value,
                                    size=sym.size))
        (root / "build" / f"dnd-rel-{name}.map.json").write_text(
            json.dumps(symbols, indent=2) + "\n", encoding="utf-8")
    (root / "modules").mkdir(exist_ok=True)
    clean(root, payloads)
    for name, image in payloads.items():
        (root / "modules" / f"{name}.rel").write_bytes(image)
    (root / "build/dnd-rel-report.txt").write_text("\n".join(report) + "\n", encoding="utf-8")
    path.write_bytes(output)


def verify_dol(root, path):
    from dol_sections import sections

    host = Elf(path.with_suffix(".elf"), executable=True)
    dol = path.read_bytes()
    # Check every catalog record, including linker-resolved pointers and
    # post-link patches. The DOL converter can change file offsets.
    for name in catalog_symbols(host):
        sym = host.globals[name]
        start = host.patch_offset(name, sym.size)
        for _, offset, address, size in sections(dol, aligned=True):
            delta = sym.value - address
            if 0 <= delta <= size - sym.size:
                require(dol[offset + delta:offset + delta + sym.size] ==
                        host.data[start:start + sym.size], f"DOL catalog mismatch for {name}")
                break
        else:
            raise ValueError(f"{name} missing from DOL")
    with path.with_suffix(".dnd-report.txt").open("a", encoding="utf-8") as report:
        report.write((root / "build/dnd-rel-report.txt").read_text(encoding="utf-8"))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("command", choices=["names", "prepare", "pack", "verify", "clean"])
    parser.add_argument("root", type=Path, help="native bundle root")
    parser.add_argument("image", type=Path, nargs="?")
    args = parser.parse_args()
    root = args.root
    if args.command in ("verify", "pack") and not args.image:
        parser.error(f"{args.command} requires an image path")
    if args.command == "clean":
        clean(root)
    elif args.command == "names":
        print(" ".join(s["name"] for s in specifications(root)))
    elif args.command == "verify":
        verify_dol(root, args.image)
    else:
        build = root / "build"
        modules = [Module(s, Elf(build / ('dnd-rel-' + s["name"] + '.o')))
                   for s in specifications(root)]
        if args.command == "prepare":
            prepare(modules, build)
        else:
            pack(modules, root, args.image)


if __name__ == "__main__":
    try:
        main()
    except (ValueError, KeyError, TypeError, struct.error, OSError) as exc:
        sys.exit(f"dnd-rel: {exc}")
