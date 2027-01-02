#ifndef DND_REL_H
#define DND_REL_H

#include "dnd_managed.h"

/* This catalog belongs to the final executable, never the input file.
 * Imports are sorted, exact DOL addresses. Exports follow generated gate order. */
typedef struct { uint32_t section, offset; } DndRelExport;
typedef struct {
    const char *name;
    uint32_t id, file_size;
    uint8_t digest[32];
    const uint32_t *imports;
    uint32_t import_count;
    const DndRelExport *exports;
    uint32_t export_count;
} DndRelModule;
extern const DndRelModule dnd_rel_modules[];
extern const uint32_t dnd_rel_count;

typedef struct {
    uint32_t id, version, section_count, alignment, bss_alignment;
    uint32_t code_size, data_size, bss_size, file_size, fix_size, memory_usage;
    uint32_t image_allocation, bss_allocation;
} DndRelInfo;

/* Portable file analysis and relocation. Caller owns the image and a separate
 * zeroed BSS. Virtual PowerPC addresses need not be host pointers. Inspect
 * validates the layout. Link also checks catalog, hash and all relocation
 * records before modifying the image. Neither function runs module code. */
bool dnd_rel_inspect(const uint8_t *image, size_t length, DndRelInfo *info);
bool dnd_rel_link(uint8_t *image, size_t length, const DndRelModule *module,
                  uint32_t image_base, uint32_t bss_base, DndRelInfo *info);

enum {
    DND_REL_IO = -1, DND_REL_INVALID = -2, DND_REL_MEMORY = -3,
    DND_REL_DUPLICATE = -4, DND_REL_STALE = -5, DND_REL_BUSY = -6,
    DND_REL_THREAD = -7, DND_REL_INIT = -8, DND_REL_CAPACITY = -9,
    DND_REL_UNSUPPORTED = -10, DND_REL_EXPORT = -11
};
/* Generated owners use positive, never recycled tokens. A successful enter
 * returns zero and must pair with leave in a finally. Only the resident
 * native gate may resolve the active export to a PowerPC address. */
int dnd_rel_check_thread(void);
int dnd_rel_load(DndString *name, DndString *path);
int dnd_rel_info(int token, int field);
int dnd_rel_enter(int token, int ordinal);
uintptr_t dnd_rel_active_export(const char *name, int ordinal);
int dnd_rel_leave(int token);
int dnd_rel_dispose(int token);

/* Platform boundary. Host tests substitute fake MEM1 and do not execute PPC. */
bool dnd_rel_platform_supported(void);
void *dnd_rel_platform_alloc(uint32_t size, uint32_t alignment, uint32_t *address);
void dnd_rel_platform_free(void *memory);
void dnd_rel_platform_sync(void *image, uint32_t image_size, void *bss, uint32_t bss_size);
int dnd_rel_platform_prolog(uint32_t address);
void dnd_rel_platform_epilog(uint32_t address);

#endif
