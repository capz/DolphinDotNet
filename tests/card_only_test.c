#define _POSIX_C_SOURCE 200809L
#include "dnd_storage.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* Deliberately link without filesystem volume, asset or card manager code. */
int main(void) {
    char root[] = "card-only-XXXXXX", slot[64];
    assert(mkdtemp(root));
    assert(!setenv("DND_STORAGE_ROOT", root, 1));
    snprintf(slot, sizeof(slot), "%s/mca", root);
    assert(!mkdir(slot, 0700));

    _Alignas(8) uint8_t bytes[64 * 1024];
    DndManagedHeap heap;
    dnd_managed_heap_init(&heap, bytes, sizeof(bytes));
    DndString *game = dnd_string_from_utf8(&heap, "GAME");
    DndString *company = dnd_string_from_utf8(&heap, "01");
    DndString *name = dnd_string_from_utf8(&heap, "Save01");
    assert(dnd_card_mount(4, game, company));
    assert(dnd_card_mount(4, game, company));
    assert(!dnd_card_mount(4, dnd_string_from_utf8(&heap, "OTHR"), company));
    assert(dnd_exception_kind() == DND_EXCEPTION_IO);
    dnd_exception_clear();
    dnd_storage_unmount(4);
    assert(dnd_storage_is_mounted(4));
    assert(!dnd_storage_is_mounted(2));

    DndArray *data = dnd_managed_array_new_typed(&heap, 1234, 1, &DND_TYPE_BYTE, false);
    assert(data);
    for (uint32_t i = 0; i < data->length; ++i) data->data[i] = (uint8_t)i;
    dnd_card_write(4, name, data);
    assert(!dnd_exception_pending());
    assert(dnd_card_length(4, name) == 1234);
    DndArray *read = dnd_card_read(&heap, 4, name);
    assert(read && read->length == data->length);
    assert(!memcmp(read->data, data->data, data->length));
    DndArray *entries = dnd_card_entries(&heap, 4);
    assert(entries && entries->length == 1);
    dnd_card_delete(4, name);
    assert(!dnd_exception_pending());

    assert(dnd_card_mount(4, game, company));
    dnd_storage_shutdown();
    assert(!dnd_storage_is_mounted(4));
    assert(!rmdir(slot));
    assert(!rmdir(root));
    puts("Memory card without filesystem volumes passed.");
    return 0;
}
