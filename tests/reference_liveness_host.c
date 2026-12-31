#include "dnd_managed.h"
#include <stdio.h>

extern intptr_t dnd_aot_entry(DndManagedHeap *heap);

int main(void) {
    static unsigned char storage[1024 * 1024];
    DndManagedHeap heap;
    dnd_managed_heap_init(&heap, storage, sizeof(storage));
    dnd_gc_set_stress(true);
    intptr_t result=dnd_aot_entry(&heap);
    if(result || dnd_exception_pending()) {
        fprintf(stderr,"reference liveness failed: result=%ld exception=%d message=%s\n",
            (long)result,dnd_exception_kind(),dnd_exception_message());
        return 1;
    }
    printf("reference liveness passed: capacity=%zu collections=%zu\n",heap.capacity,heap.collections);
    return 0;
}
