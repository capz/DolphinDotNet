#ifdef DND_FEATURE_REL
#include "dnd_rel.h"
#include "dnd_async.h"
#include "dnd_storage.h"
#include "dnd_verified_copy.h"
#include <limits.h>

/* Original reader for the DolphinDotNet GameCube REL v3 profile described in
 * docs/gamecube-rel-handoff.md. Never overlay a native struct on file bytes. */
enum {
    HEADER_SIZE = 0x4c, RECORD_SIZE = 8, MEM1_SIZE = 24 * 1024 * 1024,
    ADDR32 = 1, LO = 4, HI = 5, HA = 6, REL24 = 10, REL14 = 11,
    SKIP = 201, SECTION = 202, END = 203
};

static uint32_t be16(const uint8_t *p) {
    return ((uint32_t)p[0] << 8) | p[1];
}
static uint32_t be32(const uint8_t *p) {
    return (be16(p) << 16) | be16(p + 2);
}
static void put16(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}
static uint32_t alignment(uint32_t n) { return n < 32 ? 32 : n; }
static bool allocation(uint32_t size, uint32_t align, uint32_t *bytes) {
    if (!align || (align & (align - 1)) || align > MEM1_SIZE || size > MEM1_SIZE)
        return false;
    align = alignment(align);
    *bytes = (size + align - 1) & ~(align - 1);
    return *bytes <= MEM1_SIZE;
}

/* Validate all bounds needed for allocation using only the fixed header. */
static bool header(const uint8_t *p, size_t length, DndRelInfo *out) {
    if (!p || !out || length < HEADER_SIZE || length > MEM1_SIZE) return false;
    DndRelInfo h = {
        .id = be32(p), .version = be32(p + 0x1c), .section_count = be32(p + 0xc),
        .alignment = be32(p + 0x40), .bss_alignment = be32(p + 0x44),
        .bss_size = be32(p + 0x20), .file_size = (uint32_t)length, .fix_size = be32(p + 0x48)
    };
    if (!h.id || h.version != 3 || h.section_count < 2 || h.section_count > 256 ||
        !allocation(h.file_size, h.alignment, &h.image_allocation) ||
        !allocation(h.bss_size, h.bss_alignment, &h.bss_allocation)) return false;
    h.memory_usage = h.image_allocation + h.bss_allocation;
    if (h.memory_usage > MEM1_SIZE) return false;
    *out = h;
    return true;
}

typedef struct {
    uint32_t offset, size;
    bool code;
} Section;

/* Only used after checking the table range and index. */
static Section section(const uint8_t *image, uint32_t index) {
    const uint8_t *entry = image + be32(image + 0x10) + index * RECORD_SIZE;
    uint32_t flags = be32(entry);
    return (Section){ flags & ~1u, be32(entry + 4), (flags & 1u) != 0 };
}

static bool code_at(const uint8_t *image, const DndRelInfo *info, uint32_t id, uint32_t off) {
    if (id >= info->section_count) return false;
    Section s = section(image, id);
    return s.code && !(off & 3) && off < s.size;
}

bool dnd_rel_inspect(const uint8_t *image, size_t length, DndRelInfo *info) {
    DndRelInfo h;
    if (!info || !header(image, length, &h)) return false;
    uint32_t table = be32(image + 0x10), rel = be32(image + 0x24);
    uint32_t imports = be32(image + 0x28), bytes = be32(image + 0x2c);
    if ((table | imports | rel | h.fix_size | h.file_size) & 3u) return false;
    if (table < HEADER_SIZE || table > length || h.section_count * RECORD_SIZE > length - table)
        return false;
    uint32_t start = table + h.section_count * RECORD_SIZE;
    if (be32(image + table) || be32(image + table + 4)) return false;
    if (!bytes) {
        if (h.fix_size != length || (imports && imports != length) || (rel && rel != length))
            return false;
        imports = h.file_size;
    } else {
        /* Only self and DOL imports, in that order. The v3 list area ends at EOF. */
        if ((bytes != 8 && bytes != 16) || imports < start || imports > length ||
            bytes > length - imports || imports + bytes != rel ||
            h.fix_size != rel || (length - rel) % RECORD_SIZE) return false;
        uint32_t previous = 0;
        for (uint32_t pos = imports; pos < rel; pos += RECORD_SIZE) {
            uint32_t id = be32(image + pos), list = be32(image + pos + 4);
            if ((id != h.id && id != 0) || list >= length || list < rel ||
                (list - rel) % RECORD_SIZE) return false;
            if (pos == imports) {
                if (list != rel || (bytes == 16 && id != h.id)) return false;
            } else if (id || list <= previous) return false;
            previous = list;
        }
    }

    bool has_bss = false;
    for (uint32_t i = 1; i < h.section_count; ++i) {
        Section s = section(image, i);
        if (!s.size) continue;
        if (!s.offset) {
            if (has_bss || s.code || s.size != h.bss_size) return false;
            has_bss = true;
            continue;
        }
        if (s.offset < start || s.offset > imports || s.size > imports - s.offset) return false;
        /* Bound work by the format's 8-bit section indices. */
        for (uint32_t j = 1; j < i; ++j) {
            Section other = section(image, j);
            if (other.offset && other.size && s.offset < other.offset + other.size &&
                other.offset < s.offset + s.size) return false;
        }
        if (s.code) {
            if ((s.offset | s.size) & 3u) return false;
            h.code_size += s.size;
        } else h.data_size += s.size;
    }
    if (!h.code_size || (h.bss_size && !has_bss)) return false;
    for (unsigned i = 0; i < 3; ++i) {
        uint8_t id = image[0x30 + i];
        uint32_t off = be32(image + 0x34 + 4 * i);
        if (!id ? off != 0 : !code_at(image, &h, id, off)) return false;
    }
    *info = h;
    return true;
}

typedef struct {
    uint8_t *image;
    const DndRelModule *module;
    const DndRelInfo *info;
    uint32_t base, bss;
} Link;

/* A DOL addend is already an absolute address, even for an import which
 * points inside a larger symbol. Only the exact values from this link match. */
static bool allowed(const DndRelModule *module, uint32_t address) {
    uint32_t lo = 0, hi = module->import_count;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2;
        uint32_t value = module->imports[mid];
        if (value == address) return true;
        if (value < address) lo = mid + 1;
        else hi = mid;
    }
    return false;
}

static bool resolve(const Link *link, bool self, uint8_t id, uint32_t addend,
                    bool branch, uint32_t *target) {
    if (!self) {
        if (id || !allowed(link->module, addend)) return false;
        *target = addend;
    } else {
        if (id >= link->info->section_count) return false;
        Section s = section(link->image, id);
        if (addend >= s.size || (branch && !s.code)) return false;
        *target = (s.offset ? link->base + s.offset : link->bss) + addend;
    }
    return !branch || !(*target & 3u);
}

typedef struct {
    uint32_t pos, end, id, cursor, last_end;
    bool self;
    Section source;
} Stream;

typedef struct {
    uint32_t id, offset, width, value;
} Patch;

static bool branch_word(uint32_t op, uint32_t instruction, int64_t delta, uint32_t *value) {
    bool full = op == REL24;
    uint32_t mask = full ? 0x03fffffcu : 0x0000fffcu;
    int64_t limit = full ? 0x2000000 : 0x8000;
    if ((instruction >> 26) != (full ? 18u : 16u) || (instruction & 2) ||
        delta < -limit || delta >= limit || (delta & 3)) return false;
    *value = (instruction & ~mask) | ((uint32_t)delta & mask);
    return true;
}

/* Produce one validated write, or the end sentinel. A SECTION orders patch
 * sites, while the section byte in each write selects the target. */
static bool next_patch(const Link *link, Stream *s, Patch *out) {
    while (s->pos < s->end) {
        const uint8_t *r = link->image + s->pos;
        s->pos += RECORD_SIZE;
        uint32_t delta = be16(r), op = r[2], id = r[3], addend = be32(r + 4);
        if (op == END) {
            if (s->pos != s->end || delta || id || addend) return false;
            out->id = 0;
            return true;
        }
        if (op == SECTION) {
            if (delta || addend || id <= s->id || id >= link->info->section_count) return false;
            s->source = section(link->image, id);
            if (!s->source.offset || !s->source.size) return false;
            s->id = id;
            s->cursor = s->last_end = 0;
            continue;
        }
        if (!s->id || delta > s->source.size - s->cursor) return false;
        s->cursor += delta;
        if (op == SKIP) {
            if (id || addend) return false;
            continue;
        }
        bool branch = op == REL24 || op == REL14;
        uint32_t offset = s->source.offset + s->cursor, width = branch || op == ADDR32 ? 4 : 2;
        if (s->cursor < s->last_end || width > s->source.size - s->cursor ||
            offset % width || (branch && !s->source.code)) return false;
        uint32_t target;
        if (!resolve(link, s->self, (uint8_t)id, addend, branch, &target)) return false;
        uint32_t value;
        switch (op) {
            case ADDR32: value = target; break;
            case LO: value = target & 0xffff; break;
            case HI: value = target >> 16; break;
            case HA: value = (target + 0x8000u) >> 16; break;
            case REL24:
            case REL14:
                if (!branch_word(op, be32(link->image + offset),
                                 (int64_t)target - (link->base + offset), &value)) return false;
                break;
            default: return false;
        }
        s->last_end = s->cursor + width;
        *out = (Patch){ s->id, offset, width, value };
        return true;
    }
    return false; /* Missing END. */
}

/* Merge at most two ordered streams. This detects overlapping writes across
 * imports without a relocation-sized scratch array. Entire first pass is dry. */
static bool relocate(const Link *link, bool apply) {
    Stream streams[2] = {0};
    Patch pending[2] = {0};
    uint32_t count = be32(link->image + 0x2c) / 8;
    for (uint32_t i = 0; i < count; ++i) {
        const uint8_t *entry = link->image + be32(link->image + 0x28) + 8 * i;
        streams[i].self = be32(entry) != 0;
        streams[i].pos = be32(entry + 4);
        streams[i].end = i + 1 < count ? be32(entry + 12) : link->info->file_size;
        if (!next_patch(link, streams + i, pending + i)) return false;
    }
    while (pending[0].id || pending[1].id) {
        Patch a = pending[0], b = pending[1];
        if (a.id == b.id && a.offset < b.offset + b.width && b.offset < a.offset + a.width)
            return false;
        int i = !b.id || (a.id && (a.id < b.id || (a.id == b.id && a.offset < b.offset))) ? 0 : 1;
        Patch p = pending[i];
        if (apply) {
            uint8_t *site = link->image + p.offset;
            if (p.width == 4) put16(site, p.value >> 16);
            put16(site + p.width - 2, p.value);
        }
        if (!next_patch(link, streams + i, pending + i)) return false;
    }
    return true;
}

static bool verify(const uint8_t *image, size_t length, const DndRelModule *module, DndRelInfo *h) {
    if (!module || !dnd_rel_inspect(image, length, h) ||
        module->file_size != length || module->id != h->id ||
        (module->import_count && !module->imports) || (module->export_count && !module->exports))
        return false;
    for (uint32_t i = 0; i < module->export_count; ++i) {
        DndRelExport e = module->exports[i];
        if (!code_at(image, h, e.section, e.offset)) return false;
    }
    DndSha256 sha;
    uint8_t digest[32];
    dnd_sha256_init(&sha);
    dnd_sha256_update(&sha, image, length);
    dnd_sha256_finish(&sha, digest);
    return !memcmp(digest, module->digest, sizeof(digest));
}

static bool link_verified(const Link *link) {
    const DndRelInfo *h = link->info;
    uint32_t base = link->base, bss = link->bss;
    if (!base || base % alignment(h->alignment) || base > UINT32_MAX - h->image_allocation)
        return false;
    if (h->bss_size && (!bss || bss % alignment(h->bss_alignment) ||
        bss > UINT32_MAX - h->bss_allocation ||
        (base < bss + h->bss_allocation && bss < base + h->image_allocation))) return false;
    return relocate(link, false) && relocate(link, true);
}

bool dnd_rel_link(uint8_t *image, size_t length, const DndRelModule *module,
                  uint32_t image_base, uint32_t bss_base, DndRelInfo *info) {
    DndRelInfo h;
    Link link = { image, module, &h, image_base, bss_base };
    if (!info || !verify(image, length, module, &h) || !link_verified(&link)) return false;
    *info = h;
    return true;
}

/* Only the application executor modifies this registry. Gate nesting uses a
 * stack of owners, with at most one call per owner. The generation token is
 * never reused, even if the allocator returns exactly the same address. */
typedef enum { LOADING, READY, ACTIVE, UNLOADING } State;
typedef struct Owner {
    const DndRelModule *module;
    DndRelInfo info;
    uint8_t *image;
    void *bss;
    uint32_t base, bss_base;
    int token, ordinal;
    State state;
    struct Owner *caller;
} Owner;

enum { SLOT_COUNT = 16 };
static Owner owners[SLOT_COUNT];
static Owner *active;
static int generation;

int dnd_rel_check_thread(void) {
    return dnd_async_context() == 0 ? 0 : DND_REL_THREAD;
}

static Owner *lookup(int token) {
    if (token > 0) {
        for (int i = 0; i < SLOT_COUNT; ++i)
            if (owners[i].token == token) return &owners[i];
    }
    return NULL;
}

static const DndRelModule *find_module(const DndString *name) {
    if (!name || !name->length) return NULL;
    for (uint32_t i = 0; i < dnd_rel_count; ++i) {
        const DndRelModule *m = &dnd_rel_modules[i];
        if (strlen(m->name) != name->length) continue;
        uint32_t j = 0;
        while (j < name->length && name->chars[j] == (uint8_t)m->name[j]) ++j;
        if (j == name->length) return m;
    }
    return NULL;
}

static void release(Owner *owner) {
    if (owner->bss) dnd_rel_platform_free(owner->bss);
    if (owner->image) dnd_rel_platform_free(owner->image);
    memset(owner, 0, sizeof(*owner));
}

static bool read_exact(int file, uint8_t *out, uint32_t bytes) {
    while (bytes) {
        int n = dnd_fs_read_native(file, out, (int)bytes);
        if (n <= 0 || (uint32_t)n > bytes) return false;
        out += n;
        bytes -= (uint32_t)n;
    }
    return true;
}

static int read_image(Owner *owner, int file) {
    uint8_t first[HEADER_SIZE];
    int64_t length = dnd_fs_length_native(file);
    if (length < 0) return DND_REL_IO;
    if (length < HEADER_SIZE || length != owner->module->file_size || length > MEM1_SIZE)
        return DND_REL_INVALID;
    if (!read_exact(file, first, sizeof(first))) return DND_REL_IO;
    DndRelInfo *h = &owner->info;
    if (!header(first, (size_t)length, h) || h->id != owner->module->id)
        return DND_REL_INVALID;
    owner->image = dnd_rel_platform_alloc(h->image_allocation, alignment(h->alignment), &owner->base);
    if (!owner->image) return DND_REL_MEMORY;
    memcpy(owner->image, first, sizeof(first));
    if (!read_exact(file, owner->image + sizeof(first), h->file_size - sizeof(first)) ||
        dnd_fs_length_native(file) != length) return DND_REL_IO;
    return 0;
}

/* The mounted stream functions can throw via longjmp. Close exactly once
 * even if the stream disappears during a read or a close reports an error. */
static int load_file(Owner *owner, DndString *path) {
    volatile int file = 0;
    volatile int result = DND_REL_IO;
    DndEhFrame guard;
    dnd_eh_push(&guard);
    if (setjmp(guard.environment) == 0) {
        file = dnd_fs_open(path, 3, 1, 1); /* Open, Read, Share.Read */
        if (file > 0) result = read_image(owner, file);
    } else dnd_exception_clear();
    dnd_eh_pop(&guard);
    if (file > 0) {
        dnd_eh_push(&guard);
        if (setjmp(guard.environment) == 0) dnd_fs_close(file);
        else {
            dnd_exception_clear();
            result = DND_REL_IO;
        }
        dnd_eh_pop(&guard);
    }
    return result;
}

static uint32_t hook(Owner *owner, unsigned index) {
    uint8_t id = owner->image[0x30 + index];
    return id ? owner->base + section(owner->image, id).offset +
                be32(owner->image + 0x34 + index * 4) : 0;
}

static int initialize(Owner *owner) {
    DndRelInfo *h = &owner->info;
    if (!verify(owner->image, owner->module->file_size, owner->module, h)) return DND_REL_INVALID;
    if (h->bss_size) {
        owner->bss = dnd_rel_platform_alloc(h->bss_allocation, alignment(h->bss_alignment),
                                            &owner->bss_base);
        if (!owner->bss) return DND_REL_MEMORY;
        memset(owner->bss, 0, h->bss_allocation);
    }
    Link link = { owner->image, owner->module, h, owner->base, owner->bss_base };
    if (!link_verified(&link)) return DND_REL_INVALID;
    dnd_rel_platform_sync(owner->image, h->image_allocation, owner->bss, h->bss_allocation);
    uint32_t start = hook(owner, 0);
    if (!start) return 0;
    DndEhFrame guard;
    dnd_eh_push(&guard);
    if (setjmp(guard.environment) != 0) {
        dnd_eh_pop(&guard);
        dnd_exception_clear();
        return DND_REL_INIT;
    }
    int result = dnd_rel_platform_prolog(start);
    dnd_eh_pop(&guard);
    return result == 1 ? 0 : DND_REL_INIT;
}

int dnd_rel_load(DndString *name, DndString *path) {
    if (dnd_rel_check_thread()) return DND_REL_THREAD;
    if (!dnd_rel_platform_supported()) return DND_REL_UNSUPPORTED;
    const DndRelModule *module = find_module(name);
    if (!module) return DND_REL_INVALID;
    if (!path) return DND_REL_IO;
    Owner *owner = NULL;
    for (int i = 0; i < SLOT_COUNT; ++i) {
        if (owners[i].module && owners[i].module->id == module->id) return DND_REL_DUPLICATE;
        if (!owners[i].module && !owner) owner = &owners[i];
    }
    if (!owner || generation == INT_MAX) return DND_REL_CAPACITY;
    owner->module = module;
    owner->token = ++generation;
    owner->state = LOADING;
    int result = load_file(owner, path);
    if (!result) result = initialize(owner);
    if (result) {
        release(owner);
        return result;
    }
    owner->state = READY;
    return owner->token;
}

int dnd_rel_info(int token, int field) {
    if (dnd_rel_check_thread()) return DND_REL_THREAD;
    Owner *owner = lookup(token);
    if (!owner || (owner->state != READY && owner->state != ACTIVE)) return DND_REL_STALE;
    const DndRelInfo *h = &owner->info;
    switch (field) {
        case 0: return (int)h->id;
        case 1: return (int)h->version;
        case 2: return (int)h->section_count;
        case 3: return (int)h->alignment;
        case 4: return (int)h->bss_alignment;
        case 5: return (int)h->code_size;
        case 6: return (int)h->data_size;
        case 7: return (int)h->bss_size;
        case 8: return (int)h->file_size;
        case 9: return (int)h->fix_size;
        case 10: return (int)h->memory_usage;
        default: return DND_REL_INVALID;
    }
}

static uintptr_t export_address(Owner *owner) {
    DndRelExport e = owner->module->exports[owner->ordinal];
    return owner->base + section(owner->image, e.section).offset + e.offset;
}

int dnd_rel_enter(int token, int ordinal) {
    if (dnd_rel_check_thread()) return DND_REL_THREAD;
    Owner *owner = lookup(token);
    if (!owner) return DND_REL_STALE;
    if (owner->state != READY) return DND_REL_BUSY;
    if ((uint32_t)ordinal >= owner->module->export_count) return DND_REL_EXPORT;
    owner->state = ACTIVE;
    owner->ordinal = ordinal;
    owner->caller = active;
    active = owner;
    return 0;
}

uintptr_t dnd_rel_active_export(const char *name, int ordinal) {
    if (dnd_rel_check_thread() || !active || active->ordinal != ordinal ||
        !name || strcmp(active->module->name, name)) {
        dnd_exception_throw(DND_EXCEPTION_INVALID_OPERATION, "No matching active GameCube module export.");
        return 0;
    }
    return export_address(active);
}

int dnd_rel_leave(int token) {
    if (dnd_rel_check_thread()) return DND_REL_THREAD;
    if (!active || active->token != token) return DND_REL_STALE;
    Owner *owner = active;
    active = owner->caller;
    owner->caller = NULL;
    owner->state = READY;
    return 0;
}

int dnd_rel_dispose(int token) {
    if (dnd_rel_check_thread()) return DND_REL_THREAD;
    Owner *owner = lookup(token);
    if (!owner) return DND_REL_STALE;
    if (owner->state != READY) return DND_REL_BUSY;
    /* A generated epilog must not throw. An unexpected nonlocal exit leaves
     * the gates closed and this slot quarantined, never freed while suspect. */
    owner->state = UNLOADING;
    uint32_t end = hook(owner, 1);
    if (end) dnd_rel_platform_epilog(end);
    release(owner);
    return 0;
}
#endif
