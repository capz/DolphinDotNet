/* Hand-authored homebrew RELs. No SDK, external binaries or PPC execution.
 * The file builder deliberately does not depend on the packer under test. */
#include "dnd_rel.h"
#include "dnd_async.h"
#include "dnd_storage.h"
#include "dnd_verified_copy.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

enum { TEXT = 128, DATA = TEXT + 4096, IMPORTS = DATA + 640, SELF = IMPORTS + 16,
       DOL = SELF + 7 * 8, LENGTH = DOL + 10 * 8 };
static const uint32_t base = 0x80600000, bss = 0x81100000;
static const DndRelExport exports[] = {{1, 0}, {1, 12}};
static uint8_t bytes[68000];
static uint32_t word(unsigned at) {
    return (uint32_t)bytes[at] << 24 | (uint32_t)bytes[at+1] << 16 |
           (uint32_t)bytes[at+2] << 8 | bytes[at+3];
}
static void put(unsigned at, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) bytes[at+i] = (uint8_t)(value >> (24 - 8*i));
}
static void record(unsigned at, unsigned delta, unsigned op, unsigned sec, uint32_t value) {
    put(at, delta << 16 | op << 8 | sec);
    put(at+4, value);
}
static void fixture(unsigned id, unsigned length, unsigned code, unsigned zero) {
    memset(bytes, 0, sizeof(bytes));
    put(0, id); put(0xc, 4); put(0x10, 0x4c); put(0x1c, 3); put(0x20, zero);
    put(0x30, 0x01010000); put(0x34, 4); put(0x38, 8);
    put(0x40, 32); put(0x44, 64); put(0x48, length);
    put(0x54, TEXT | 1); put(0x58, code); put(0x68, zero);
}
static const uint32_t targets[] = {0x80047fff, 0x80048000, 0x8004ffff, 0x80050000};
static void full(void) {
    fixture(1, LENGTH, 4096, 96);
    put(0x5c, DATA); put(0x60, 640);
    put(0x24, SELF); put(0x28, IMPORTS); put(0x2c, 16); put(0x48, SELF);
    put(IMPORTS, 1); put(IMPORTS + 4, SELF); put(IMPORTS + 12, DOL);
    put(TEXT, 0x48000001); put(TEXT+4, 0x41820001); put(TEXT+40, 0x48000000);
    record(SELF,      0, 202, 1, 0);
    record(SELF + 8,  0, 10, 1, 12);
    record(SELF + 16, 4, 11, 1, 0);
    record(SELF + 24, 0, 202, 2, 0);
    record(SELF + 32, 0, 1, 1, 4);
    record(SELF + 40, 4, 1, 3, 8);
    record(SELF + 48, 0, 203, 0, 0);
    record(DOL,       0, 202, 1, 0);
    record(DOL + 8,  18, 6, 0, targets[0]);
    record(DOL + 16,  4, 6, 0, targets[1]);
    record(DOL + 24,  4, 6, 0, targets[2]);
    record(DOL + 32,  4, 5, 0, targets[2]);
    record(DOL + 40,  4, 4, 0, targets[2]);
    record(DOL + 48,  4, 4, 0, targets[1]);
    record(DOL + 56,  2, 10, 0, targets[3]);
    record(DOL + 64,  4, 1, 0, targets[2]);
    record(DOL + 72,  0, 203, 0, 0);
}
static DndRelModule catalog(unsigned length) {
    DndRelModule m = {"title", 1, length, {0}, targets, 4, exports, 2};
    DndSha256 sha;
    dnd_sha256_init(&sha);
    dnd_sha256_update(&sha, bytes, length);
    dnd_sha256_finish(&sha, m.digest);
    return m;
}
static void layout_and_link(void) {
    DndRelInfo h;
    assert(LENGTH == 5016);
    for (unsigned i = 0; i < 2; ++i) {
        full();
        uint32_t addr = base + 0x10000 * i;
        DndRelModule m = catalog(LENGTH);
        assert(dnd_rel_inspect(bytes, LENGTH, &h));
        assert(h.id == 1 && h.version == 3 && h.section_count == 4 && h.fix_size == SELF);
        assert(h.alignment == 32 && h.bss_alignment == 64 && h.bss_size == 96);
        assert(h.code_size == 4096 && h.data_size == 640 && h.file_size == LENGTH);
        assert(h.image_allocation == 5024 && h.bss_allocation == 128 && h.memory_usage == 5152);
        assert(dnd_rel_link(bytes, LENGTH, &m, addr, bss, &h));
        assert(word(TEXT) == 0x4800000d && word(TEXT+4) == 0x4182fffd);
        assert(word(TEXT+16) == 0x8004 && word(TEXT+20) == 0x8005 && word(TEXT+24) == 0x8005);
        assert(word(TEXT+28) == 0x8004 && word(TEXT+32) == 0xffff && word(TEXT+36) == 0x8000);
        assert(word(TEXT+40) == (0x48000000 | ((targets[3] - (addr + TEXT + 40)) & 0x03fffffc)));
        assert(word(TEXT+44) == targets[2]);
        assert(word(DATA) == addr + TEXT + 4 && word(DATA+4) == bss + 8);
    }
    /* Long delta and a zero-BSS, self-only image. */
    unsigned imp = TEXT + 65540, rel = imp + 8, length = rel + 32;
    fixture(1, length, imp - TEXT, 0);
    put(0x24, rel); put(0x28, imp); put(0x2c, 8); put(0x48, rel);
    put(imp, 1); put(imp+4, rel);
    record(rel, 0, 202, 1, 0); record(rel+8, 65535, 201, 0, 0);
    record(rel+16, 1, 1, 1, 0); record(rel+24, 0, 203, 0, 0);
    DndRelModule m = catalog(length);
    assert(dnd_rel_link(bytes, length, &m, base, 0, &h));
    assert(!h.bss_allocation && word(TEXT + 65536) == base + TEXT);
}

static void rejection(void) {
    DndRelInfo h;
    full();
    DndRelModule m = catalog(LENGTH);
    for (unsigned n = 0; n < LENGTH; ++n) assert(!dnd_rel_link(bytes, n, &m, base, bss, &h));
    assert(!dnd_rel_inspect(NULL, LENGTH, &h));
    assert(!dnd_rel_inspect(bytes, SIZE_MAX, &h));
    assert(!dnd_rel_link(bytes, LENGTH, &m, base+1, bss, &h));
    assert(!dnd_rel_link(bytes, LENGTH, &m, base, bss+32, &h));
    assert(!dnd_rel_link(bytes, LENGTH, &m, base, base+64, &h));
    assert(!dnd_rel_link(bytes, LENGTH, &m, 0xffffffe0, bss, &h));
    m.id++;
    assert(!dnd_rel_link(bytes, LENGTH, &m, base, bss, &h));
    m.id--;
    static const DndRelExport bad_exports[] = {{1, 2}, {1,4096}, {2,0}, {3,0}, {4,0}};
    for (unsigned i = 0; i < sizeof(bad_exports)/sizeof(bad_exports[0]); ++i) {
        m.exports = bad_exports+i; m.export_count = 1;
        assert(!dnd_rel_link(bytes, LENGTH, &m, base, bss, &h));
    }
    m = catalog(LENGTH);
    bytes[DATA+100] = 9;
    assert(!dnd_rel_link(bytes, LENGTH, &m, base, bss, &h));
    static const struct { unsigned at; uint32_t value; } invalid[] = {
        {0,0}, {0xc,257}, {0x10,0xfffffffcu}, {0x10,4}, {0x1c,2}, {0x20,0},
        {0x20,0xffffffff}, {0x24,SELF+8}, {0x28,4}, {0x2c,7}, {0x2c,0xfffffff8u},
        {0x30,0x02010000}, {0x34,2}, {0x38,4096}, {0x3c,8}, {0x40,3}, {0x44,0},
        {0x44,0x80000000u}, {0x48,SELF-8}, {0x4c,1}, {0x54,5}, {0x58,4095},
        {0x5c,0}, {0x5c,TEXT}, {0x60,641}, {0x64,1}, {0x68,0},
        {IMPORTS,0}, {IMPORTS+4,SELF+8}, {IMPORTS+8,1}, {IMPORTS+8,8}, {IMPORTS+12,SELF},
        {IMPORTS+12,LENGTH}, {SELF,0x0000ca03}, {SELF+8,0x00000a02},
        {SELF+12,4096}, {SELF+24,0x0000ca00}, {SELF+40,0x00020001},
        {SELF+44,96}, {SELF+48,0x0000c900}, {TEXT,0x48000002}, {TEXT+4,0x48000000},
        {DOL+8,0x00020000u | 0x600}, /* overlaps the first self branch */
        {DOL+8,0x00110000u | 0x600}, /* misaligned halfword */
        {DOL+16,0x00000600}, {DOL+56,0x00020a01}, {DOL+60,0x80050004},
        {DOL+64,0x0004ff00}, {DOL+68,0xdeadbeef}, {DOL+72,0x0000c900}
    };
    for (unsigned i = 0; i < sizeof(invalid)/sizeof(invalid[0]); ++i) {
        full();
        put(invalid[i].at, invalid[i].value);
        uint8_t copy[LENGTH];
        memcpy(copy, bytes, LENGTH);
        m = catalog(LENGTH); /* Never let the digest hide a parser/linker bug. */
        assert(!dnd_rel_link(bytes, LENGTH, &m, base, bss, &h));
        assert(!memcmp(bytes, copy, LENGTH));
    }
}

static void limits(void) {
    /* The portable linker can use virtual addresses outside MEM1 so that even
     * impossible-on-console REL24 overflows are tested without truncation. */
    static const struct { unsigned kind; int32_t delta; bool ok; } cases[] = {
        {10,-33554432,true}, {10,33554428,true}, {10,-33554436,false}, {10,33554432,false},
        {11,-32768,true}, {11,32764,true}, {11,-32772,false}, {11,32768,false}, {11,2,false}
    };
    for (unsigned i = 0; i < sizeof(cases)/sizeof(cases[0]); ++i) {
        unsigned imp = TEXT + 16, rel = imp + 8, len = rel + 24, kind = cases[i].kind;
        fixture(1, len, 16, 0);
        put(0x24, rel); put(0x28, imp); put(0x2c, 8); put(0x48, rel); put(imp+4, rel);
        put(TEXT, kind == 10 ? 0x48000001 : 0x41820001);
        uint32_t target = base + TEXT + cases[i].delta;
        record(rel, 0, 202, 1, 0); record(rel+8, 0, kind, 0, target); record(rel+16, 0, 203, 0, 0);
        DndRelModule m = catalog(len);
        m.imports = &target; m.import_count = 1;
        DndRelInfo h;
        assert(dnd_rel_link(bytes, len, &m, base, 0, &h) == cases[i].ok);
    }
}

/* Two minimal zero-import files created by fixture(id,144,16,id==1?96:0).
 * Hashes computed independently over those bytes with Python hashlib. */
const DndRelModule dnd_rel_modules[] = {
    {"title",1,144,{0x89,0x87,0x9c,0xc6,0x61,0x36,0xb1,0x28,0x7e,0x6f,0x19,0xaa,0xf7,0x3a,0xea,0x77,
                    0xa6,0x31,0x85,0x56,0x35,0xc2,0xd8,0xc9,0x6b,0x55,0x24,0x65,0xb8,0x25,0xad,0x97},
                    NULL,0,exports,2},
    {"town",2,144,{0xf5,0x3b,0x33,0xcb,0x8c,0xd3,0x2d,0x1a,0x22,0x37,0x84,0x2e,0x3e,0xde,0xf9,0x9c,
                   0x11,0x05,0x5f,0x29,0x35,0x63,0x31,0x8a,0xd6,0x5e,0x9c,0xfe,0x0a,0x67,0xcd,0x01},
                   NULL,0,exports,1}
};
const uint32_t dnd_rel_count = 2;

enum Fault { OK, MISSING, SHORT_READ, THROW_READ, THROW_CLOSE, LENGTH_CHANGED, CORRUPT,
             IMAGE_OOM, BSS_OOM, FAILED_START, THROW_START };
static enum Fault fault;
static int executor, opened, position, blocks, reserved, syncs, starts, stops;
static uint8_t ram[3][160];
static bool used[3];
static bool supported = true;
static DndString *title, *town;
static DndString *text(const char *s) {
    size_t n = strlen(s);
    DndString *str = calloc(1, sizeof(*str) + n * sizeof(uint16_t));
    assert(str);
    str->length = (uint32_t)n;
    for (size_t i = 0; i < n; ++i) str->chars[i] = (uint8_t)s[i];
    return str;
}

int dnd_async_context(void) { return executor; }
int dnd_fs_open(DndString *path, int mode, int access, int share) {
    assert(!opened && mode == 3 && access == 1 && share == 1);
    if (fault == MISSING) dnd_exception_throw(DND_EXCEPTION_IO, "Open failed");
    fixture(path == title ? 1 : 2, 144, 16, path == title ? 96 : 0);
    if (fault == CORRUPT) ++bytes[TEXT];
    position = 0;
    opened = 1;
    return 7;
}
int64_t dnd_fs_length_native(int file) {
    assert(opened && file == 7);
    return fault == LENGTH_CHANGED && position ? 145 : 144;
}
int dnd_fs_read_native(int file, void *p, int count) {
    assert(opened && file == 7 && position + count <= 144);
    if (position >= 76 && fault == THROW_READ) dnd_exception_throw(DND_EXCEPTION_IO, "Read failed");
    if (position >= 76 && fault == SHORT_READ) return 0;
    if (count > 9) count = 9;
    memcpy(p, bytes + position, (size_t)count);
    position += count;
    return count;
}
void dnd_fs_close(int file) {
    assert(opened && file == 7);
    opened = 0;
    if (fault == THROW_CLOSE) dnd_exception_throw(DND_EXCEPTION_IO, "Close failed");
}
bool dnd_rel_platform_supported(void) { return supported; }
void *dnd_rel_platform_alloc(uint32_t size, uint32_t align, uint32_t *address) {
    bool zero = size == 128;
    assert(zero ? align == 64 : size == 160 && align == 32);
    if (fault == (zero ? BSS_OOM : IMAGE_OOM)) return NULL;
    unsigned index = zero ? 2 : used[0] ? 1 : 0;
    assert(!used[index]);
    *address = zero ? bss : base + index * 0x10000;
    used[index] = true;
    ++blocks; reserved += size;
    memset(ram[index], 0xee, size);
    return ram[index];
}
void dnd_rel_platform_free(void *memory) {
    for (unsigned i = 0; i < 3; ++i) {
        if (ram[i] == memory) {
            assert(used[i]);
            used[i] = false;
            --blocks; reserved -= i == 2 ? 128 : 160;
            return;
        }
    }
    assert(0);
}
void dnd_rel_platform_sync(void *image, uint32_t size, void *zero, uint32_t zero_size) {
    assert(!opened && size == 160 && (image == ram[0] || image == ram[1]));
    if (zero_size) {
        assert(zero == ram[2] && zero_size == 128);
        for (unsigned i = 0; i < zero_size; ++i) assert(!ram[2][i]);
        ram[2][0] = 45;
    } else assert(!zero);
    ++syncs;
}
int dnd_rel_platform_prolog(uint32_t address) {
    assert(address == base + TEXT + 4 || address == base + 0x10000 + TEXT + 4);
    assert(syncs == ++starts && blocks > 0);
    if (fault == THROW_START) dnd_exception_throw(DND_EXCEPTION_INVALID_OPERATION, "Init failed");
    return fault != FAILED_START;
}
void dnd_rel_platform_epilog(uint32_t address) {
    assert(address == base + TEXT + 8 || address == base + 0x10000 + TEXT + 8);
    assert(blocks > 0);
    ++stops;
}
static void clean_state(void) {
    assert(!opened && !blocks && !reserved && !dnd_exception_pending());
}
static void lifetime(void) {
    title = text("title"); town = text("town");
    supported = false;
    assert(dnd_rel_load(title, title) == DND_REL_UNSUPPORTED);
    supported = true;
    assert(dnd_rel_load(NULL, town) == DND_REL_INVALID);
    assert(dnd_rel_load(title, town) == DND_REL_INVALID);
    for (fault = MISSING; fault <= THROW_START; ++fault) {
        int result = fault >= FAILED_START ? DND_REL_INIT : fault >= IMAGE_OOM ? DND_REL_MEMORY :
                     fault == CORRUPT ? DND_REL_INVALID : DND_REL_IO;
        assert(dnd_rel_load(title, title) == result);
        clean_state();
    }
    fault = OK;
    assert(syncs == 2 && !stops);
    int prior = 0;
    for (int i = 0; i < 100; ++i) {
        int token = dnd_rel_load(title, title);
        assert(token > prior && reserved == 288);
        assert(dnd_rel_load(title, title) == DND_REL_DUPLICATE);
        assert(dnd_rel_enter(prior, 0) == DND_REL_STALE);
        assert(dnd_rel_enter(token, -1) == DND_REL_EXPORT);
        assert(dnd_rel_enter(token, 2) == DND_REL_EXPORT);
        int fields[] = {1,3,4,32,64,16,0,96,144,144,288};
        for (int j = 0; j < 11; ++j) assert(dnd_rel_info(token,j) == fields[j]);
        executor = 1;
        assert(dnd_rel_check_thread() == DND_REL_THREAD);
        assert(dnd_rel_load(town, town) == DND_REL_THREAD);
        assert(dnd_rel_enter(token, 0) == DND_REL_THREAD);
        assert(dnd_rel_info(token, 0) == DND_REL_THREAD);
        assert(dnd_rel_dispose(token) == DND_REL_THREAD);
        executor = 0;
        assert(dnd_rel_enter(token, 1) == 0);
        assert(dnd_rel_enter(token, 0) == DND_REL_BUSY);
        assert(dnd_rel_dispose(token) == DND_REL_BUSY);
        int other = dnd_rel_load(town, town);
        assert(other > token && reserved == 448);
        assert(dnd_rel_enter(other, 0) == 0);
        assert(!dnd_rel_active_export("title", 0));
        assert(dnd_exception_kind() == DND_EXCEPTION_INVALID_OPERATION);
        dnd_exception_clear();
        assert(dnd_rel_active_export("town", 0) == base + 0x10000 + TEXT);
        assert(dnd_rel_leave(token) == DND_REL_STALE);
        assert(dnd_rel_leave(other) == 0 && dnd_rel_dispose(other) == 0);
        assert(dnd_rel_active_export("title", 1) == base + TEXT + 12);
        assert(dnd_rel_leave(token) == 0 && dnd_rel_dispose(token) == 0);
        assert(dnd_rel_info(token, 0) == DND_REL_STALE);
        assert(dnd_rel_dispose(token) == DND_REL_STALE);
        prior = token;
        clean_state();
    }
    assert(stops == 200 && syncs == 202);
    free(title); free(town);
}
int main(void) {
    layout_and_link();
    rejection();
    limits();
    lifetime();
    puts("REL v3: sizes, two bases, bounded relocation streams, rejection, rollback and 100 reload cycles passed");
    return 0;
}
