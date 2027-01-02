#ifdef DND_FEATURE_REL
#include "dnd_rel.h"
#include <stdlib.h>

#if defined(GEKKO) && defined(HW_DOL)
#include <gccore.h>
#include <malloc.h>

bool dnd_rel_platform_supported(void) { return true; }

void *dnd_rel_platform_alloc(uint32_t size, uint32_t alignment, uint32_t *address) {
    void *p = memalign(alignment, size);
    uintptr_t base = (uintptr_t)p;
    if (base < 0x80003100u || base >= 0x81800000u || size > 0x81800000u - base) {
        free(p);
        return NULL;
    }
    *address = (uint32_t)base;
    return p;
}

void dnd_rel_platform_sync(void *image, uint32_t image_size, void *bss, uint32_t bss_size) {
    /* Flush entire exclusive, cache-line-aligned allocations. This also covers
     * code at non-cache-line section boundaries and stale addresses on reload. */
    DCFlushRange(image, image_size);
    if (bss_size) DCFlushRange(bss, bss_size);
    __asm__ volatile("sync" ::: "memory");
    ICInvalidateRange(image, image_size);
    __asm__ volatile("sync; isync" ::: "memory");
}

int dnd_rel_platform_prolog(uint32_t address) {
    return ((int (*)(void))(uintptr_t)address)();
}

void dnd_rel_platform_epilog(uint32_t address) {
    ((void (*)(void))(uintptr_t)address)();
}
#else
bool dnd_rel_platform_supported(void) { return false; }
void *dnd_rel_platform_alloc(uint32_t n, uint32_t a, uint32_t *p) {
    (void)n; (void)a; (void)p;
    return NULL;
}
void dnd_rel_platform_sync(void *p, uint32_t n, void *b, uint32_t m) {
    (void)p; (void)n; (void)b; (void)m;
}
int dnd_rel_platform_prolog(uint32_t address) { (void)address; return 0; }
void dnd_rel_platform_epilog(uint32_t address) { (void)address; }
#endif

void dnd_rel_platform_free(void *memory) { free(memory); }
#endif
