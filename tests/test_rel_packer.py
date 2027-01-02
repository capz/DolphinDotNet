"""Portable, SDK-independent ELF fixtures for the GameCube module packer."""
import hashlib
import json
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'scripts'))
import dnd_rel as rel


def fixture(path, host=False, relocations=None):
    """Emit ELF32 MSB using just the fields consumed by a PowerPC link."""
    data = bytearray(52)
    names = bytearray(b'\0')
    sections = [bytes(40)]
    symbols = bytearray(16)

    def label(value):
        at = len(names)
        names.extend(value.encode('ascii') + b'\0')
        return at

    def section(name, kind, flags, payload, address=0, alignment=4, link=0, info=0, entry=0):
        data.extend(bytes(-len(data) % alignment))
        sections.append(struct.pack(">10I", label(name), kind, flags, address, len(data),
                                    len(payload), link, info, alignment, entry))
        if kind != 8:
            data.extend(payload)

    def symbol(name, section, value, size, kind):
        symbols.extend(struct.pack(">IIIBBH", label(name), value, size, 16 + kind, 0, section))

    if host:
        section(".text", 1, 6, bytes(32), 0x80007000)
        registry = struct.pack(">II36xI4xII", 0x80008054, 7, 0x80008040, 0x8000804c, 1)
        tables = bytes(12) + struct.pack(">III", 1, 1, 0) + b"title\0" + bytes(6)
        section(".rodata", 1, 2, registry + tables, 0x80008000)
        symbol("service", 1, 0x80007000, 16, 2)
        symbol("dnd_rel_modules", 2, 0x80008000, 60, 1)
        symbol("dnd_rel_imports_7", 2, 0x80008040, 8, 1)
        symbol("dnd_rel_count", 2, 0x80008048, 4, 1)
        symbol("dnd_rel_exports_7", 2, 0x8000804c, 8, 1)
        symbol("dnd_rel_name_7", 2, 0x80008054, 6, 1)
    else:
        section(".text", 1, 6, struct.pack(">4I", 0x48000001, 0x4e800020, 0x3c600000, 0x38630000))
        section(".data", 1, 3, bytes(8))
        section(".bss", 8, 3, bytes(12), alignment=64)
        symbol("run", 1, 0, 16, 2)
        symbol("service", 0, 0, 0, 0)
        symbol("visits", 3, 0, 12, 1)
        if relocations is None:
            # Records deliberately out of order. .data includes an address
            # inside a DOL symbol and a self reference to executable code.
            relocations = [[(14, 3, 4, 0), (0, 2, 10, 0), (10, 3, 6, 0)],
                           [(4, 1, 1, 0), (0, 2, 1, 4)]]
        for i, records in enumerate(relocations):
            payload = b''.join(struct.pack(">IIi", off, sym << 8 | op, addend)
                               for off, sym, op, addend in records)
            section(".rela" + (".text" if not i else ".data"), 4, 0, payload,
                    link=4 + len(relocations), info=i + 1, entry=12)

    section(".symtab", 2, 0, symbols, link=len(sections) + 1, entry=16)
    section("", 3, 0, names)
    data.extend(bytes(-len(data) % 4))
    struct.pack_into(">16sHHIIIIIHHHHHH", data, 0, b"\x7fELF\1\2\1", 2 if host else 1,
                     20, 1, 0, 0, len(data), 0, 52, 0, 0, 40, len(sections), len(sections)-1)
    path.write_bytes(data + b''.join(sections))
    return rel.Elf(path, executable=host)


class RelPackerTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.build = self.root / 'build'
        self.build.mkdir()
        (self.root / 'rel').mkdir()
        self.spec = dict(name='title', id=7, exports=['run'])
        self.manifest = self.root / 'rel/modules.json'
        self.manifest.write_text(json.dumps([self.spec]))
        self.host = fixture(self.root / 'Game.elf', host=True)
        self.module = rel.Module(self.spec, fixture(self.build / 'dnd-rel-title.o'))

    def test_pack_and_bind(self):
        rel.prepare([self.module], self.build)
        self.assertEqual((self.build / 'dnd-rel-imports.rsp').read_text().splitlines(), [
            '-Wl,--undefined=dnd_rel_count', '-Wl,--undefined=dnd_rel_modules', '-Wl,--undefined=service'])
        rel.pack([self.module], self.root, self.host.path)
        image = (self.root / 'modules/title.rel').read_bytes()
        header = struct.unpack_from(">12I4B6I", image)
        self.assertEqual(header[:9], (7, 0, 0, 4, 76, 0, 0, 3, 12))
        self.assertEqual(header[9:12], (184, 168, 16))
        self.assertEqual(header[-3:], (32, 64, 184))
        self.assertEqual(struct.unpack_from(">8I", image, 76), (0, 0, 129, 16, 160, 8, 0, 12))
        self.assertEqual(struct.unpack_from(">4I", image, 168), (7, 184, 0, 232))
        self.assertEqual(list(struct.iter_unpack(">HBBI", image[184:])), [
            (0, 202, 1, 0), (10, 6, 3, 0), (4, 4, 3, 0), (0, 202, 2, 0), (4, 1, 1, 0), (0, 203, 0, 0),
            (0, 202, 1, 0), (0, 10, 0, 0x80007000), (0, 202, 2, 0), (0, 1, 0, 0x80007004), (0, 203, 0, 0)])
        bound = rel.Elf(self.host.path, executable=True)
        start = bound.patch_offset('dnd_rel_modules', 60)
        self.assertEqual(bound.globals, self.host.globals)
        self.assertEqual(struct.unpack_from(">I32s", bound.data, start+8),
                         (len(image), hashlib.sha256(image).digest()))
        self.assertEqual(struct.unpack_from(">I", bound.data, start+48)[0], 2)
        self.assertEqual(struct.unpack_from(">2I", bound.data, start+64), (0x80007000, 0x80007004))
        self.assertIn('memoryUsage=352', (self.build / 'dnd-rel-report.txt').read_text())
        self.assertEqual(json.loads((self.build / 'dnd-rel-title.map.json').read_text())[0]['name'], 'run')

        # Synthetic DOL puts the resident catalog at a different file offset.
        dol = bytearray(256) + bound.contents(bound.sections[1], 1) + bound.contents(bound.sections[2], 1)
        for i, offset, address, size in [(0, 256, 0x80007000, 32), (7, 288, 0x80008000, 96)]:
            for base, value in [(0, offset), (0x48, address), (0x90, size)]:
                struct.pack_into(">I", dol, base + i * 4, value)
        struct.pack_into(">I", dol, 0xe0, 0x80007000)
        path = self.root / 'Game.dol'
        path.write_bytes(dol)
        rel.verify_dol(self.root, path)
        dol[300] ^= 1
        path.write_bytes(dol)
        with self.assertRaisesRegex(ValueError, 'catalog mismatch'):
            rel.verify_dol(self.root, path)
        custom = self.root / 'modules/custom.rel'
        custom.write_bytes(b'other')
        rel.clean(self.root)
        self.assertTrue(custom.exists())
        self.assertFalse((self.root / 'modules/title.rel').exists())
        self.assertFalse((self.build / 'dnd-rel-title.map.json').exists())
        self.assertFalse((self.build / 'dnd-rel-title.o').exists())
        self.assertFalse((self.build / 'dnd_rel_registry.c').exists())

    def test_long_delta(self):
        records = rel.relocation_stream([(1, 0x20000, 1, 1, 4)])
        self.assertEqual(list(struct.iter_unpack(">HBBI", records)), [
            (0, 202, 1, 0), (65535, 201, 0, 0), (65535, 201, 0, 0),
            (2, 1, 1, 4), (0, 203, 0, 0)])

    def test_stale_registry(self):
        self.module.exports = [(1, 4)]
        with self.assertRaisesRegex(ValueError, 'stale REL catalog: dnd_rel_exports_7'):
            rel.pack([self.module], self.root, self.host.path)
        self.assertEqual(self.host.data, self.host.path.read_bytes())
        self.assertFalse((self.root / 'modules/title.rel').exists())

    def test_removing_one_module_preserves_other_outputs(self):
        rel.pack([self.module], self.root, self.host.path)
        folder = self.root / 'modules'
        (folder / 'other.rel').write_bytes(b'old')
        (self.build / 'dnd-rel-other.map.json').write_text('[]')
        (self.root / '.dnd-rel-files').write_text('title\nother\n')
        rel.pack([self.module], self.root, self.host.path)
        self.assertEqual((self.root / '.dnd-rel-files').read_text(), 'title\n')
        self.assertTrue((folder / 'title.rel').exists())
        self.assertFalse((folder / 'other.rel').exists())
        self.assertFalse((self.build / 'dnd-rel-other.map.json').exists())
        (folder / 'custom.rel').write_bytes(b'custom')
        with self.assertRaisesRegex(ValueError, 'unrelated file'):
            rel.clean(self.root, ['custom'])
        self.assertEqual((folder / 'custom.rel').read_bytes(), b'custom')
        self.assertTrue((folder / 'title.rel').exists())

    def test_empty_imports(self):
        module = rel.Module(self.spec, fixture(self.root / 'empty.o', relocations=[]))
        image, addresses, _ = module.pack(self.host)
        self.assertFalse(addresses)
        self.assertEqual(struct.unpack_from(">III", image, 0x24), (0, 0, 0))
        self.assertEqual(struct.unpack_from(">I", image, 0x48)[0], len(image))

    def test_reject_bad_inputs(self):
        for records, error in [
            ([(4, 2, 109, 0)], r"\.text\+0x4, relocation 109, service"),
            ([(2, 1, 1, 0)], 'invalid patch site'),
            ([(0, 2, 1, 0), (2, 2, 6, 0)], 'overlapping'),
            ([(0, 3, 1, 12)], 'target outside'),
            ([(4, 2, 10, 0)], 'expected relative branch'),
            ([(0, 2, 1, -4)], 'outside resident')]:
            with self.subTest(records=records), self.assertRaisesRegex(ValueError, error):
                rel.Module(self.spec, fixture(self.root / 'bad.o', relocations=[records])).pack(self.host)
        self.host.globals.clear()
        with self.assertRaisesRegex(ValueError, "service: unresolved host import"):
            self.module.pack(self.host)
        for specs in [[self.spec, self.spec], [dict(self.spec, name='../title')], [dict(self.spec, id=0)]]:
            self.manifest.write_text(json.dumps(specs))
            with self.assertRaises(ValueError):
                rel.specifications(self.root)

    @unittest.skipUnless(sys.platform.startswith("linux") and shutil.which("cc"), "Linux C linker")
    def test_read_with_runtime_at_two_addresses(self):
        image, _, _ = self.module.pack(self.host)
        digest = ",".join(str(b) for b in hashlib.sha256(image).digest())
        c = self.root / "host.c"
        c.write_text("""
#include "dnd_rel.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void) {
    const uint32_t imports[] = {0x80007000,0x80007004};
    const DndRelExport exports[] = {{1,0}};
    uint8_t input[272], image[272];
    const DndRelModule module = {"title",7,272,{DIGEST},imports,2,exports,1};
    assert(fread(input,1,272,stdin)==272);
    for (uint32_t base=0x80010000; base<=0x80020000; base+=0x10000) {
        memcpy(image,input,272);
        DndRelInfo info;
        assert(dnd_rel_link(image,272,&module,base,0x80108000,&info));
        assert(info.code_size==16 && info.bss_size==12 && info.memory_usage==352);
        assert(image[138]==0x80 && image[139]==0x11 && image[142]==0x80 && image[143]==0);
        assert(image[160]==0x80 && image[161]==0 && image[162]==0x70 && image[163]==4);
        assert(image[164]==0x80 && image[165]==((base>>16)&255) && image[166]==0 && image[167]==128);
    }
}
""".replace("DIGEST", digest))
        exe = self.root / "host"
        subprocess.run(["cc", "-std=c11", "-DDND_FEATURE_REL", "-Iinclude", "-ffunction-sections",
                        "-fdata-sections", str(c), "source/rel.c", "source/verified_copy.c",
                        "-Wl,--gc-sections", "-o", str(exe)], cwd=ROOT, check=True)
        subprocess.run([str(exe)], input=image, cwd=self.root, check=True)


if __name__ == "__main__":
    unittest.main()
