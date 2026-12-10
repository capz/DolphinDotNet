#include "dnd_text.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Count native staging allocations portably, including on macOS where the
 * linker's GNU --wrap option is unavailable. This is the production converter. */
static unsigned native_allocations;
static void *count_text_malloc(size_t size) { native_allocations++; return malloc(size); }
#define malloc count_text_malloc
#include "../source/text.c"
#undef malloc

static _Alignas(8) unsigned char memory[1024 * 1024];
static DndManagedHeap heap;
static void begin(void) {
  dnd_gc_set_stress(false); dnd_exception_clear();
  dnd_managed_heap_init(&heap, memory, sizeof(memory)); native_allocations = 0;
}
static void roundtrip(int code, const uint16_t *units, unsigned unit_count,
                       const uint8_t *bytes, unsigned byte_count) {
  begin();
  DndObject *live[4] = {NULL, NULL, NULL, NULL};
  DndObject **slots[] = {&live[0], &live[1], &live[2], &live[3]};
  DndGcFrame frame; dnd_gc_frame_push(&frame, slots, 4);
  dnd_gc_set_stress(true);
  live[0] = (DndObject *)dnd_string_from_utf16(&heap, units, unit_count);
  assert(live[0]);
  size_t used = heap.used, collections = heap.collections;
  assert(dnd_text_byte_count((DndString *)live[0], code, true) == (int)byte_count);
  assert(heap.used == used && heap.collections == collections);
  live[1] = (DndObject *)dnd_text_encode(&heap, (DndString *)live[0], code, true);
  DndArray *encoded = (DndArray *)live[1];
  assert(encoded && encoded->length == byte_count && !memcmp(encoded->data, bytes, byte_count));
  live[2] = (DndObject *)dnd_managed_array_new_typed(&heap, unit_count, 2, &DND_TYPE_CHAR, false);
  assert(live[2]); memcpy(((DndArray *)live[2])->data, units, unit_count * 2);
  used = heap.used; collections = heap.collections;
  assert(dnd_text_chars_byte_count((DndArray *)live[2], 0, (int)unit_count, code, true) == (int)byte_count);
  assert(heap.used == used && heap.collections == collections);
  live[3] = (DndObject *)dnd_text_encode_chars(&heap, (DndArray *)live[2], 0, (int)unit_count, code, true);
  assert(live[3] && !memcmp(((DndArray *)live[3])->data, bytes, byte_count));
  live[3] = (DndObject *)dnd_managed_array_new_typed(&heap, byte_count + 4, 1, &DND_TYPE_BYTE, false);
  DndArray *destination = (DndArray *)live[3]; assert(destination);
  memset(destination->data, 0x7f, byte_count + 4);
  used = heap.used; collections = heap.collections;
  assert(dnd_text_encode_into((DndString *)live[0], 0, (int)unit_count, destination, 2, code, true) == (int)byte_count);
  assert(heap.used == used && heap.collections == collections);
  assert(destination->data[0] == 0x7f && destination->data[1] == 0x7f &&
         destination->data[byte_count + 2] == 0x7f && destination->data[byte_count + 3] == 0x7f);
  assert(!memcmp(destination->data + 2, bytes, byte_count));
  assert(dnd_text_char_count(destination, 2, (int)byte_count, code, true) == (int)unit_count);
  assert(heap.used == used && heap.collections == collections);
  live[2] = (DndObject *)dnd_text_decode(&heap, destination, 2, (int)byte_count, code, true);
  DndString *decoded = (DndString *)live[2];
  assert(decoded && decoded->length == unit_count && decoded->chars[unit_count] == 0);
  assert(!memcmp(decoded->chars, units, unit_count * 2));
  live[2] = (DndObject *)dnd_text_decode_chars(&heap, destination, 2, (int)byte_count, code, true);
  assert(live[2] && ((DndArray *)live[2])->length == unit_count &&
         !memcmp(((DndArray *)live[2])->data, units, unit_count * 2));
  assert(!native_allocations && !dnd_exception_pending());
  dnd_gc_frame_pop(&frame); dnd_gc_set_stress(false);
}
static void invalid_decode(int code, const uint8_t *bytes, unsigned byte_count,
                           const uint16_t *expected, unsigned units) {
  begin();
  DndObject *input = (DndObject *)dnd_managed_array_new_typed(&heap, byte_count, 1, &DND_TYPE_BYTE, false);
  assert(input); memcpy(((DndArray *)input)->data, bytes, byte_count);
  DndObject **slots[] = {&input}; DndGcFrame frame; dnd_gc_frame_push(&frame, slots, 1);
  dnd_gc_set_stress(true);
  assert(dnd_text_char_count((DndArray *)input, 0, (int)byte_count, code, false) == (int)units);
  DndString *s = dnd_text_decode(&heap, (DndArray *)input, 0, (int)byte_count, code, false);
  assert(s && s->length == units && !memcmp(s->chars, expected, units * 2));
  size_t used = heap.used, collections = heap.collections;
  assert(!dnd_text_decode(&heap, (DndArray *)input, 0, (int)byte_count, code, true));
  assert(dnd_exception_kind() == DND_EXCEPTION_DECODER_FALLBACK);
  assert(heap.used == used && heap.collections == collections);
  assert(!native_allocations); dnd_exception_clear();
  dnd_gc_frame_pop(&frame); dnd_gc_set_stress(false);
}
static void invalid_encode(void) {
  begin(); uint16_t invalid_units[] = {0xd800, 'A', 0xdc00};
  DndObject *source = (DndObject *)dnd_string_from_utf16(&heap, invalid_units, 3);
  DndObject *target = (DndObject *)dnd_managed_array_new_typed(&heap, 32, 1, &DND_TYPE_BYTE, false);
  DndObject **slots[] = {&source, &target}; DndGcFrame frame; dnd_gc_frame_push(&frame, slots, 2);
  dnd_gc_set_stress(true); memset(((DndArray *)target)->data, 0x55, 32);
  size_t used = heap.used, collections = heap.collections;
  assert(!dnd_text_encode_into((DndString *)source, 0, 3, (DndArray *)target, 0, 65001, true));
  assert(dnd_exception_kind() == DND_EXCEPTION_ENCODER_FALLBACK);
  for (int i = 0; i < 32; i++) assert(((DndArray *)target)->data[i] == 0x55);
  assert(heap.used == used && heap.collections == collections); dnd_exception_clear();
  assert(dnd_text_byte_count((DndString *)source, 65001, false) == 7);
  assert(dnd_text_encode_into((DndString *)source, 0, 3, (DndArray *)target, 0, 65001, false) == 7);
  uint8_t expected[] = {0xef,0xbf,0xbd,'A',0xef,0xbf,0xbd};
  assert(!memcmp(((DndArray *)target)->data, expected, 7));
  memset(((DndArray *)target)->data, 0x55, 32);
  assert(!dnd_text_encode_into((DndString *)source, 0, 3, (DndArray *)target, 31, 65001, false));
  assert(dnd_exception_kind() == DND_EXCEPTION_ARGUMENT);
  for (int i = 0; i < 32; i++) assert(((DndArray *)target)->data[i] == 0x55);
  assert(!native_allocations); dnd_exception_clear();
  dnd_gc_frame_pop(&frame); dnd_gc_set_stress(false);
}
int main(void) {
  uint16_t unicode[] = {'A',0xe9,0x20ac,0xd83d,0xde00};
  uint8_t utf8[] = {'A',0xc3,0xa9,0xe2,0x82,0xac,0xf0,0x9f,0x98,0x80};
  uint8_t utf16le[] = {'A',0,0xe9,0,0xac,0x20,0x3d,0xd8,0,0xde};
  uint8_t utf16be[] = {0,'A',0,0xe9,0x20,0xac,0xd8,0x3d,0xde,0};
  uint16_t ascii[] = {'A','Z'}, latin[] = {'A',0xe9};
  uint8_t ascii_bytes[] = {'A','Z'}, latin_bytes[] = {'A',0xe9};
  roundtrip(65001,unicode,5,utf8,10); roundtrip(1200,unicode,5,utf16le,10);
  roundtrip(1201,unicode,5,utf16be,10); roundtrip(20127,ascii,2,ascii_bytes,2);
  roundtrip(28591,latin,2,latin_bytes,2); roundtrip(65001,unicode,0,utf8,0);
  uint8_t truncated[] = {0xe2,0x82}, overlong[] = {0xe0,0x80,0xaf}, invalid_cont[] = {0xe2,'(',0xa1};
  uint8_t unpaired[] = {0,0xd8,'A',0}, odd[] = {'A'}, high_ascii[] = {0x80};
  uint16_t one[] = {0xfffd}, three[] = {0xfffd,0xfffd,0xfffd}, mixed[] = {0xfffd,'(',0xfffd};
  uint16_t pair[] = {0xfffd,'A'}, question[] = {'?'};
  invalid_decode(65001,truncated,2,one,1); invalid_decode(65001,overlong,3,three,3);
  invalid_decode(65001,invalid_cont,3,mixed,3); invalid_decode(1200,unpaired,4,pair,2);
  invalid_decode(1200,odd,1,one,1); invalid_decode(20127,high_ascii,1,question,1);
  invalid_encode();
  puts("Text conversion: exact output, allocation-free counts/destination writes, all encodings, fallback and GC stress passed.");
  return 0;
}
