#include "dnd_managed.h"
#include <stdio.h>
#include <string.h>
extern intptr_t dnd_aot_entry(DndManagedHeap *heap);
int main(int argc, char **argv) {
  static _Alignas(8) unsigned char memory[1024 * 1024];
  DndManagedHeap heap; dnd_managed_heap_init(&heap, memory, sizeof(memory));
  dnd_gc_set_stress(argc > 1 && !strcmp(argv[1], "--gc-stress"));
  intptr_t result=dnd_aot_entry(&heap);
  if(result || dnd_exception_pending()) {
    fprintf(stderr,"Text allocation stage=%ld error=%s\n",(long)result,dnd_exception_message()); return 1;
  }
  puts("Text AOT: count/destination encodings, byte writes, bounded async accumulation, CRLF/EOF and faults passed.");
  return 0;
}
