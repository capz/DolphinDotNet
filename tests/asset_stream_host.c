#define _POSIX_C_SOURCE 200809L
#include "dnd_storage.h"
#include "dnd_draw.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int checkpoints;
void dnd_console_write_line(const char *text) {
  int handles = dnd_fs_open_handles();
  if (!strcmp(text, "ASSET_NATIVE_ONLY"))
    assert(handles == 1);
  else if (!strcmp(text, "ASSET_LEGACY_OPEN") ||
           !strcmp(text, "ASSET_PENDING_DISPOSE"))
    assert(handles == 2);
  else if (!strcmp(text, "ASSET_CLOSED"))
    assert(handles == 0);
  else
    assert(!"Unexpected asset-stream checkpoint");
  checkpoints++;
}
void dnd_console_write_managed_line(DndString *message) {
  char text[96];
  assert(message->length < sizeof(text));
  for (uint32_t i = 0; i < message->length; i++)
    text[i] = (char)message->chars[i];
  text[message->length] = 0;
  dnd_console_write_line(text);
}

extern intptr_t dnd_aot_entry(DndManagedHeap *heap);
int main(int argc, char **argv) {
  (void)argv;
  char root[] = "/tmp/dnd-asset-stream-XXXXXX", path[256];
  assert(mkdtemp(root));
  assert(!setenv("DND_STORAGE_ROOT", root, 1));
  snprintf(path, sizeof(path), "%s/sd", root);
  assert(!mkdir(path, 0700));
  snprintf(path, sizeof(path), "%s/sd/assets", root);
  assert(!mkdir(path, 0700));
  snprintf(path, sizeof(path), "%s/sd/assets/data.bin", root);
  FILE *file = fopen(path, "wb");
  assert(file);
  for (int i = 0; i < 20000; i++)
    fputc((unsigned char)(i * 13), file);
  assert(!fclose(file));

  static unsigned char memory[1024 * 1024];
  DndManagedHeap heap;
  dnd_managed_heap_init(&heap, memory, sizeof(memory));
  dnd_gc_set_stress(argc > 1);
  intptr_t result = dnd_aot_entry(&heap);
  if (result || dnd_exception_pending()) {
    fprintf(stderr, "AssetStream result=%ld error=%s handles=%d\n",
            (long)result, dnd_exception_message(), dnd_fs_open_handles());
    DndObject *error = dnd_exception_object();
    if (error) {
      DndString *detail = dnd_exception_get_message((DndException *)error);
      if (detail) {
        for (uint32_t i = 0; i < detail->length; i++)
          fputc(detail->chars[i] < 128 ? detail->chars[i] : '?', stderr);
        fputc('\n', stderr);
      }
    }
    return 1;
  }
  assert(checkpoints == 5 && !dnd_draw_live() && !dnd_draw_total_bytes() &&
         !dnd_fs_open_handles());
  assert(!unlink(path));
  snprintf(path, sizeof(path), "%s/sd/assets", root);
  assert(!rmdir(path));
  snprintf(path, sizeof(path), "%s/sd", root);
  assert(!rmdir(path));
  assert(!rmdir(root));
  printf("AssetStream native/legacy AOT passed; stress=%d collections=%zu heap=%zu\n",
         argc > 1, heap.collections, heap.used);
  return 0;
}
