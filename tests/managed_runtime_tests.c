#include "dnd_managed.h"
#include "dnd_bcl.h"
#include "dnd_stw.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>

typedef struct { DndObject object; DndObject *child; int32_t value; } TestNode;
static const uint32_t node_refs[] = { (uint32_t)offsetof(TestNode, child) };
static const DndType NODE_TYPE = { "TestNode", &DND_TYPE_OBJECT, sizeof(TestNode), 0, NULL, 1, node_refs, 0, 0, NULL, 0, NULL };

static intptr_t virtual_base(intptr_t *args) { (void)args; return 10; }
static intptr_t virtual_derived(intptr_t *args) { (void)args; return 20; }
static intptr_t interface_method(intptr_t *args) { (void)args; return 30; }
static const DndManagedMethod base_vtable[] = { virtual_base };
static const DndManagedMethod derived_vtable[] = { virtual_derived };
static const DndType INTERFACE_TYPE = { "ITest", &DND_TYPE_OBJECT, sizeof(DndObject), 0, NULL, 0, NULL, 0, 0, NULL, 0, NULL };
static const DndManagedMethod iface_methods[] = { interface_method };
static const DndInterfaceEntry iface_map[] = { { &INTERFACE_TYPE, 1, iface_methods } };
static const DndType BASE_TYPE = { "Base", &DND_TYPE_OBJECT, sizeof(DndObject), 0, NULL, 0, NULL, 0, 1, base_vtable, 0, NULL };
static const DndType DERIVED_TYPE = { "Derived", &BASE_TYPE, sizeof(DndObject), 1, (const DndType *const[]){ &INTERFACE_TYPE }, 0, NULL, 0, 1, derived_vtable, 1, iface_map };

static intptr_t managed_add(intptr_t *args) { return args[0]+1; }
static int invoked;
static int safepoint_calls;
static void count_safepoint(void *ctx) { (*(int *)ctx)++; }
static void callback(void *target, void *arg) {
    (void)target; invoked = *(int *)arg;
}

static void ascii_message(DndString *message, const char *expected) {
    assert(message && message->object.type == &DND_TYPE_STRING);
    assert(message->length == strlen(expected));
    for (uint32_t i = 0; i < message->length; ++i)
        assert(message->chars[i] == (unsigned char)expected[i]);
    assert(message->chars[message->length] == 0);
}

static void builtin_message_contracts(void) {
    /* The complete heap is occupied by one rooted object. Raising/reading a
       useful emergency diagnostic must not need even one spare byte. */
    _Alignas(8) uint8_t memory[128]; DndManagedHeap heap;
    dnd_managed_heap_init(&heap, memory, sizeof(memory));
    const DndType whole_type = {"WholeHeap", &DND_TYPE_OBJECT,
        sizeof(memory) - 16, 0, NULL, 0, NULL, 0, 0, NULL, 0, NULL};
    DndObject *whole = dnd_object_new(&heap, &whole_type);
    assert(whole && heap.used == sizeof(memory));
    DndObject **slots[] = { &whole }; DndRootSet roots;
    dnd_roots_init(&roots, slots, 1); assert(dnd_root_add(&roots, &whole));
    DndGcFrame frame; dnd_gc_frame_push(&frame, slots, 1);
    dnd_gc_set_stress(true);
    assert(!dnd_object_new(&heap, &NODE_TYPE));
    assert(dnd_exception_kind() == DND_EXCEPTION_OUT_OF_MEMORY);
    DndException *oom = (DndException *)dnd_exception_object();
    assert(oom->object.type == &DND_TYPE_OUT_OF_MEMORY_EXCEPTION);
    ascii_message(oom->message, "Managed heap exhausted.");
    size_t used = heap.used, collections = heap.collections;
    dnd_exception_clear();
    dnd_exception_throw(DND_EXCEPTION_DIRECTORY_NOT_FOUND, "Cannot open directory.");
    DndException *directory = (DndException *)dnd_exception_object();
    assert(directory != oom && directory->object.type == &DND_TYPE_DIRECTORY_NOT_FOUND_EXCEPTION);
    ascii_message(directory->message, "Cannot open directory.");
    ascii_message(oom->message, "Managed heap exhausted.");
    assert(heap.used == used && heap.collections == collections);
    dnd_gc_collect(&heap, &roots);
    ascii_message(directory->message, "Cannot open directory.");
    ascii_message(oom->message, "Managed heap exhausted.");
    assert(heap.used == sizeof(memory) && whole->type == &whole_type);
    dnd_exception_clear();

    dnd_exception_throw(DND_EXCEPTION_FORMAT, "Caf\xc3\xa9 \xf0\x9f\xa6\x8a");
    DndString *unicode = ((DndException *)dnd_exception_object())->message;
    assert(unicode->length == 7 && unicode->chars[3] == 0xe9 &&
        unicode->chars[5] == 0xd83e && unicode->chars[6] == 0xdd8a);
    dnd_exception_clear();
    dnd_exception_throw(DND_EXCEPTION_FORMAT, "\xff\xc0\x80\xe2\x82");
    DndString *invalid = ((DndException *)dnd_exception_object())->message;
    assert(invalid->length == 5);
    for (uint32_t i = 0; i < invalid->length; ++i) assert(invalid->chars[i] == 0xfffd);
    dnd_exception_clear();

    char long_message[400]; memset(long_message, 'x', sizeof(long_message));
    /* A supplementary character fits at the boundary only as a full pair. */
    memcpy(long_message + 189, "\xf0\x9f\xa6\x8a", 4); long_message[193] = 0;
    dnd_exception_throw(DND_EXCEPTION_FORMAT, long_message);
    DndString *last_pair = ((DndException *)dnd_exception_object())->message;
    assert(last_pair->length == 191 && last_pair->chars[189] == 0xd83e && last_pair->chars[190] == 0xdd8a);
    dnd_exception_clear();
    memset(long_message, 'x', sizeof(long_message));
    memcpy(long_message + 190, "\xf0\x9f\xa6\x8a", 4); long_message[194] = 0;
    dnd_exception_throw(DND_EXCEPTION_FORMAT, long_message);
    DndString *truncated = ((DndException *)dnd_exception_object())->message;
    assert(truncated->length == 190 && truncated->chars[190] == 0);
    dnd_exception_clear();
    dnd_exception_throw(DND_EXCEPTION_FORMAT, NULL);
    ascii_message(((DndException *)dnd_exception_object())->message, "");
    assert(heap.used == sizeof(memory));
    dnd_exception_clear(); dnd_gc_set_stress(false); dnd_gc_frame_pop(&frame);
}

static void shaped_array_contracts(void) {
    uint8_t memory[4096];DndManagedHeap heap;
    dnd_managed_heap_init(&heap,memory,sizeof(memory));
    int32_t dimensions[]={-2,2,5,3};
    DndArray *array=dnd_managed_array_new_shaped(&heap,2,dimensions,true,4,&DND_TYPE_BOXED_INT32,false);
    assert(array&&array->length==6&&dnd_array_rank(array)==2);
    assert(dnd_array_get_lower_bound(array,0)==-2&&dnd_array_get_upper_bound(array,1)==7);
    int32_t index[]={-1,7};int32_t *last=dnd_array_shaped_at(array,2,index);
    assert(last==(int32_t*)(void*)(array->data+20));*last=73;
    assert(dnd_array_load_i32(array,5)==73);
    index[1]=8;assert(!dnd_array_shaped_at(array,2,index));assert(dnd_exception_kind()==DND_EXCEPTION_INDEX_OUT_OF_RANGE);dnd_exception_clear();
    int32_t bad[]={-1,2};assert(!dnd_managed_array_new_shaped(&heap,2,bad,false,4,NULL,false));assert(dnd_exception_kind()==DND_EXCEPTION_OVERFLOW);dnd_exception_clear();
    int32_t enormous[]={INT32_MAX,INT32_MAX};assert(!dnd_managed_array_new_shaped(&heap,2,enormous,false,8,NULL,false));assert(dnd_exception_kind()==DND_EXCEPTION_OUT_OF_MEMORY);dnd_exception_clear();
    int32_t shape[]={1,1},zero[]={0,0};
    DndArray *refs=dnd_managed_array_new_shaped(&heap,2,shape,false,sizeof(DndObject*),&DND_TYPE_STRING,true);
    DndString *text=dnd_string_from_utf8(&heap,"kept");assert(dnd_array_shaped_store_ref(refs,2,zero,(DndObject*)text));
    DndObject *wrong=dnd_box_i32(&heap,1);assert(!dnd_array_shaped_store_ref(refs,2,zero,wrong));assert(dnd_exception_kind()==DND_EXCEPTION_INVALID_CAST);dnd_exception_clear();
    assert(dnd_array_load_ref(refs,0)==(DndObject*)text);
    assert(!dnd_array_shaped_reference_address(refs,2,zero,&DND_TYPE_OBJECT));assert(dnd_exception_kind()==DND_EXCEPTION_INVALID_CAST);dnd_exception_clear();
    assert(dnd_array_shaped_reference_address(refs,2,zero,&DND_TYPE_STRING));
}

static void array_clone_contracts(void) {
    uint8_t memory[4096]; DndManagedHeap heap;
    dnd_managed_heap_init(&heap, memory, sizeof(memory));
    assert(!dnd_array_clone(&heap, NULL));
    assert(dnd_exception_kind() == DND_EXCEPTION_NULL_REFERENCE);
    dnd_exception_clear();
    DndArray *empty = dnd_managed_array_new(&heap, 0, 4);
    DndArray *empty_copy = dnd_array_clone(&heap, empty);
    assert(empty_copy && empty_copy != empty && empty_copy->length == 0);
    int32_t dimensions[] = {-2, 2, 5, 3};
    DndArray *source = dnd_managed_array_new_shaped(&heap, 2, dimensions, true,
        4, &DND_TYPE_BOXED_INT32, false);
    assert(dnd_array_store_i32(source, 5, 73));
    DndArray *copy = dnd_array_clone(&heap, source);
    assert(copy && copy != source && copy->element_type == source->element_type);
    assert(dnd_array_rank(copy) == 2 && dnd_array_get_length(copy, 1) == 3);
    assert(dnd_array_get_lower_bound(copy, 0) == -2 && dnd_array_get_upper_bound(copy, 1) == 7);
    assert(dnd_array_load_i32(copy, 5) == 73);
    assert(dnd_array_store_i32(copy, 5, 99) && dnd_array_load_i32(source, 5) == 73);
    DndArray *refs = dnd_managed_array_new_typed(&heap, 1, sizeof(DndObject *), &NODE_TYPE, true);
    TestNode *child = (TestNode *)dnd_object_new(&heap, &NODE_TYPE);
    child->value = 42;
    assert(dnd_array_store_ref(refs, 0, (DndObject *)child));
    /* Clone's allocation must keep its source and children alive by itself. */
    dnd_gc_set_stress(true);
    DndArray *refs_copy = dnd_array_clone(&heap, refs);
    dnd_gc_set_stress(false);
    assert(refs_copy && refs_copy != refs && refs_copy->elements_are_references);
    assert(dnd_array_load_ref(refs_copy, 0) == (DndObject *)child);
    DndObject *root = (DndObject *)refs_copy; DndObject **slots[1]; DndRootSet roots;
    dnd_roots_init(&roots, slots, 1); assert(dnd_root_add(&roots, &root));
    dnd_gc_collect(&heap, &roots);
    assert(((TestNode *)dnd_array_load_ref(refs_copy, 0))->value == 42);
}

static void allocator_fragmentation_contracts(void) {
    _Alignas(8) uint8_t memory[4096];
    DndManagedHeap heap;
    dnd_managed_heap_init(&heap, memory, sizeof(memory));
    DndType small = DND_TYPE_OBJECT, medium = DND_TYPE_OBJECT, large = DND_TYPE_OBJECT;
    small.instance_size = sizeof(DndObject) + 16;
    medium.instance_size = 128;
    large.instance_size = 320;
    DndObject *roots[8] = {0};
    DndObject **slots[8];
    for (size_t i = 0; i < 8; ++i) slots[i] = &roots[i];
    DndGcFrame frame;
    dnd_gc_frame_push(&frame, slots, 8);

    DndObject *first_gap = dnd_object_new(&heap, &small);
    roots[0] = dnd_object_new(&heap, &NODE_TYPE);
    DndObject *large_gap = dnd_object_new(&heap, &large);
    roots[1] = dnd_object_new(&heap, &NODE_TYPE);
    DndObject *adjacent_gap = dnd_object_new(&heap, &medium);
    DndObject *adjacent_second = dnd_object_new(&heap, &medium);
    roots[2] = dnd_object_new(&heap, &NODE_TYPE);
    assert(first_gap && large_gap && adjacent_gap && adjacent_second && roots[2]);
    memset((uint8_t *)large_gap + sizeof(DndObject), 0xa5,
           large.instance_size - sizeof(DndObject));
    size_t retained_end = heap.used;
    assert(dnd_object_new(&heap, &large));
    dnd_gc_collect(&heap, NULL);
    assert(heap.used == retained_end);

    /* A failed request must leave each surviving free region reusable. */
    DndType oversized = DND_TYPE_OBJECT;
    oversized.instance_size = sizeof(memory);
    assert(!dnd_object_new(&heap, &oversized));
    assert(dnd_exception_kind() == DND_EXCEPTION_OUT_OF_MEMORY);
    dnd_exception_clear();
    assert(heap.used == retained_end);

    /* Skip a small head, replace a later free-list entry with its split tail,
       then remove the head without losing either later free region. */
    roots[3] = dnd_object_new(&heap, &medium);
    assert(roots[3] == large_gap);
    for (size_t i = sizeof(DndObject); i < medium.instance_size; ++i)
        assert(((uint8_t *)roots[3])[i] == 0);
    roots[7] = dnd_object_new(&heap, &DND_TYPE_OBJECT);
    assert(roots[7] == first_gap);
    roots[4] = dnd_object_new(&heap, &medium);
    roots[5] = dnd_object_new(&heap, &medium);
    roots[6] = dnd_object_new(&heap, &medium);
    assert(roots[4] && roots[5] == adjacent_gap && roots[6] == adjacent_second);
    assert(heap.used == retained_end);
    dnd_gc_collect(&heap, NULL);
    for (size_t i = 0; i < 8; ++i) assert(roots[i] && roots[i]->type);

    /* Recombine the split allocation and its remainder, including a free
       block too small for the preceding medium requests. */
    roots[3] = roots[4] = NULL;
    dnd_gc_collect(&heap, NULL);
    roots[3] = dnd_object_new(&heap, &large);
    assert(roots[3] == large_gap && heap.used == retained_end);
    for (size_t i = 0; i < 8; ++i) roots[i] = NULL;
    dnd_gc_collect(&heap, NULL);
    assert(heap.used == 0 && !heap.blocks && !heap.free_list);
    roots[0] = dnd_object_new(&heap, &small);
    assert(roots[0] == first_gap);
    dnd_gc_frame_pop(&frame);
    dnd_gc_collect(&heap, NULL);
    assert(heap.used == 0);
}

static void heap_accounting_contracts(void) {
    _Alignas(8) uint8_t memory[2048];
    DndManagedHeap heap;
    dnd_managed_heap_init(&heap, memory, sizeof(memory));
    DndManagedHeapStats empty = dnd_managed_heap_stats(&heap);
    assert(empty.tail_bytes == sizeof(memory) && !empty.live_blocks && !empty.hole_blocks);
    DndObject *parent = NULL;
    DndObject **slots[] = { &parent };
    DndGcFrame frame;
    dnd_gc_frame_push(&frame, slots, 1);
    TestNode *first = (TestNode *)dnd_object_new(&heap, &NODE_TYPE);
    size_t span = heap.used;
    DndObject *discard = dnd_object_new(&heap, &NODE_TYPE);
    TestNode *last = (TestNode *)dnd_object_new(&heap, &NODE_TYPE);
    assert(first && discard && last && dnd_object_new(&heap, &NODE_TYPE));
    parent = &last->object;
    last->child = &first->object;
    first->child = parent;
    first->value = 42;
    for (unsigned round = 0; round < 4; ++round) {
        dnd_gc_collect(&heap, NULL);
        const size_t collections = heap.collections;
        DndManagedHeapStats stats = dnd_managed_heap_stats(&heap);
        assert(stats.live_bytes == 2 * span && stats.live_blocks == 2);
        assert(stats.hole_bytes == span && stats.hole_blocks == 1);
        assert(stats.tail_bytes == sizeof(memory) - 3 * span);
        assert(heap.collections == collections && first->value == 42 && last->child == &first->object);
        dnd_gc_set_stress(true);
        assert(dnd_object_new(&heap, &NODE_TYPE) == discard);
        dnd_gc_set_stress(false);
        stats = dnd_managed_heap_stats(&heap);
        assert(stats.live_blocks == 3 && stats.live_bytes == 3 * span && !stats.hole_blocks);
    }
    parent = NULL;
    dnd_gc_collect(&heap, NULL);
    empty = dnd_managed_heap_stats(&heap);
    assert(empty.tail_bytes == sizeof(memory) && !empty.live_bytes && !empty.hole_bytes);
    dnd_gc_frame_pop(&frame);
}

static void reverse_graph_contracts(void) {
    static _Alignas(8) uint8_t memory[256 * 1024];
    DndManagedHeap heap;
    dnd_managed_heap_init(&heap, memory, sizeof(memory));
    DndObject *head = NULL, *array_root = NULL;
    DndObject **slots[] = { &head, &array_root };
    DndGcFrame frame;
    dnd_gc_frame_push(&frame, slots, 2);
    TestNode *tail = NULL;
    enum { count = 4096 };
    for (int i = 0; i < count; ++i) {
        TestNode *node = (TestNode *)dnd_object_new(&heap, &NODE_TYPE);
        assert(node);
        node->value = i;
        node->child = head;
        head = (DndObject *)node;
        if (!tail) tail = node;
    }
    tail->child = head;

    /* Packed value-array references share the reverse chain and its cycle.
       Duplicated roots must not enqueue the same block twice. */
    const uint32_t packed_refs[] = { sizeof(DndObject) + 1 };
    const DndType packed = { "PackedReference", &DND_TYPE_OBJECT,
        sizeof(DndObject) + 1 + sizeof(DndObject *), 0, NULL, 1, packed_refs,
        DND_TYPE_FLAG_VALUE_TYPE, 0, NULL, 0, NULL };
    size_t stride = sizeof(DndObject *) + 1;
    DndArray *array = dnd_managed_array_new_typed(&heap, 3, (uint32_t)stride, &packed, false);
    assert(array);
    array_root = (DndObject *)array;
    memcpy(array->data + 1, &head, sizeof(head));
    memcpy(array->data + stride + 1, &head, sizeof(head));
    memcpy(array->data + 2 * stride + 1, &tail, sizeof(tail));
    head = NULL;
    size_t retained = heap.used;
    for (int round = 0; round < 3; ++round) {
        dnd_gc_collect(&heap, NULL);
        assert(heap.used == retained);
        TestNode *start;
        memcpy(&start, array->data + 1, sizeof(start));
        TestNode *node = start;
        for (int i = count - 1; i >= 0; --i) {
            assert(node && node->object.type == &NODE_TYPE && node->value == i);
            node = (TestNode *)node->child;
        }
        assert(node == start);
    }
    memset(array->data, 0, 3 * stride);
    dnd_gc_collect(&heap, NULL);
    assert(array->object.type == &DND_TYPE_ARRAY);
    array_root = NULL;
    dnd_gc_collect(&heap, NULL);
    assert(heap.used == 0 && !heap.blocks && !heap.free_list);
    dnd_gc_frame_pop(&frame);
}

static void check_compact_recursion(DndManagedHeap *heap, int depth) {
    volatile intptr_t refs[8] = {0};
    DndGcFrame frame;
    dnd_gc_frame_push_compact(&frame, NULL, 0, refs, 8);
    refs[7] = (intptr_t)dnd_object_new(heap, &NODE_TYPE);
    assert(refs[7]);
    ((TestNode *)refs[7])->value = depth;
    if (depth) check_compact_recursion(heap, depth - 1);
    dnd_gc_collect(heap, NULL);
    assert(((TestNode *)refs[7])->value == depth);
    dnd_gc_frame_pop(&frame);
}

static void compact_frame_contracts(void) {
    /* The collector mutates both during the setjmp/longjmp test below. */
    static uint8_t memory[4096];
    static DndManagedHeap heap;
    dnd_managed_heap_init(&heap, memory, sizeof(memory));
    dnd_gc_set_stress(true);
    check_compact_recursion(&heap, 8);
    dnd_gc_collect(&heap, NULL);
    assert(heap.used == 0);

    DndExecutionContext suspended = {0}, executing = {0};
    DndObject *indirect = NULL;
    DndObject **slots[] = { &indirect };
    volatile intptr_t refs[8] = {0};
    DndGcFrame frame;
    dnd_gc_frame_push_compact(&frame, slots, 1, refs, 8);
    indirect = dnd_object_new(&heap, &NODE_TYPE);
    refs[2] = (intptr_t)dnd_object_new(&heap, &NODE_TYPE);
    ((TestNode *)refs[2])->child = dnd_object_new(&heap, &NODE_TYPE);
    ((TestNode *)((TestNode *)refs[2])->child)->value = 71;
    assert(dnd_context_switch(&suspended, &executing));
    assert(dnd_context_register(&suspended));
    dnd_gc_collect(&heap, NULL);
    assert(dnd_managed_heap_stats(&heap).live_blocks == 3);
    assert(dnd_context_switch(&executing, &suspended));
    dnd_context_unregister(&suspended);
    assert(indirect->type == &NODE_TYPE);
    assert(((TestNode *)((TestNode *)refs[2])->child)->value == 71);

    DndEhFrame eh;
    dnd_eh_push(&eh);
    if (setjmp(eh.environment) == 0) {
        volatile intptr_t inner[8] = {0};
        DndGcFrame nested;
        dnd_gc_frame_push_compact(&nested, NULL, 0, inner, 8);
        inner[0] = (intptr_t)dnd_object_new(&heap, &NODE_TYPE);
        refs[1] = (intptr_t)dnd_object_new(&heap, &NODE_TYPE);
        dnd_exception_throw(DND_EXCEPTION_OPERATION_CANCELED, "cancel");
        assert(0);
    }
    dnd_eh_pop(&eh);
    assert(dnd_exception_kind() == DND_EXCEPTION_OPERATION_CANCELED);
    dnd_exception_clear();
    dnd_gc_collect(&heap, NULL);
    assert(dnd_managed_heap_stats(&heap).live_blocks == 4);
    refs[2] = 0;
    dnd_gc_collect(&heap, NULL);
    assert(dnd_managed_heap_stats(&heap).live_blocks == 2);
    dnd_gc_frame_pop(&frame);
    dnd_gc_collect(&heap, NULL);
    assert(heap.used == 0);
    dnd_gc_set_stress(false);
}

int main(void) {
    compact_frame_contracts();
    allocator_fragmentation_contracts();
    heap_accounting_contracts();
    reverse_graph_contracts();
    builtin_message_contracts();
    shaped_array_contracts();
    array_clone_contracts();
    uint8_t memory[16384];
    DndManagedHeap heap;
    dnd_managed_heap_init(&heap, memory, sizeof(memory));

    DndString *unicode = dnd_string_from_utf8(&heap, "A\xC3\xA9\xF0\x9F\x98\x80");
    assert(unicode && unicode->length == 4);
    assert(unicode->chars[0] == 'A' && unicode->chars[1] == 0x00e9);
    assert(unicode->chars[2] == 0xd83d && unicode->chars[3] == 0xde00);
    DndString *invalid_utf8 = dnd_string_from_utf8(&heap, "\xFF");
    assert(invalid_utf8 && invalid_utf8->length == 1 && invalid_utf8->chars[0] == 0xfffd);
    /* Phase 6 integration: ordinal UTF-16 search must operate on code units. */
    DndString *emoji_needle = dnd_string_from_utf8(&heap, "\xF0\x9F\x98\x80");
    assert(emoji_needle && dnd_string_index_of(unicode, emoji_needle) == 2);
    assert(dnd_string_char_at(unicode, 2) == 0xd83d);
    assert(dnd_string_char_at(unicode, 3) == 0xde00);
    DndString *unicode_copy = dnd_string_substring(&heap, unicode, 1, 3);
    assert(unicode_copy && unicode_copy->length == 3);
    assert(dnd_string_index_of(unicode_copy, emoji_needle) == 1);
    DndString *hello = dnd_string_from_utf8(&heap, "Hello");
    DndString *space = dnd_string_from_utf8(&heap, " ");
    DndString *world = dnd_string_from_utf8(&heap, "World");
    DndString *hello2 = dnd_string_from_utf8(&heap, "Hello");
    assert(hello && hello->length == 5);
    assert(dnd_string_equals(hello, hello2));
    DndString *left = dnd_string_concat(&heap, hello, space);
    DndString *sentence = dnd_string_concat(&heap, left, world);
    assert(sentence && sentence->length == 11);

    DndArray *array = dnd_managed_array_new(&heap, 4, sizeof(int32_t));
    *(int32_t *)dnd_managed_array_at(array, 2) = 42;
    assert(*(int32_t *)dnd_managed_array_at(array, 2) == 42);
    assert(dnd_managed_array_at(array, 9) == NULL);
    assert(dnd_exception_kind() == DND_EXCEPTION_INDEX_OUT_OF_RANGE);
    dnd_exception_clear();

    /* SZ arrays are zero-initialized and preserve scalar widths. */
    DndArray *bytes = dnd_managed_array_new(&heap, 2, 1);
    DndArray *wide = dnd_managed_array_new(&heap, 1, 8);
    assert(bytes && wide && dnd_array_load_scalar(bytes, 0, 1, false) == 0);
    assert(dnd_array_store_scalar(bytes, 0, 0xff, 1));
    assert(dnd_array_load_scalar(bytes, 0, 1, false) == 0xff);
    assert(dnd_array_store_scalar(wide, 0, UINT64_C(0xf000000000000002), 8));
    assert(dnd_array_load_scalar(wide, 0, 8, false) == UINT64_C(0xf000000000000002));

    /* Reference array stores enforce their declared element type. */
    DndArray *typed_refs = dnd_managed_array_new_typed(&heap, 1, sizeof(DndObject *), &BASE_TYPE, true);
    DndObject *derived_for_array = dnd_object_new(&heap, &DERIVED_TYPE);
    DndObject *wrong_for_array = dnd_object_new(&heap, &NODE_TYPE);
    assert(dnd_array_store_ref(typed_refs, 0, derived_for_array));
    dnd_exception_clear();
    assert(!dnd_array_store_ref(typed_refs, 0, wrong_for_array));
    assert(dnd_exception_kind() == DND_EXCEPTION_INVALID_CAST);
    dnd_exception_clear();

    DndArray *array_copy = dnd_managed_array_new(&heap, 4, sizeof(int32_t));
    assert(array_copy && dnd_array_long_length(array) == 4 && dnd_array_get_length(array, 0) == 4);
    assert(dnd_array_get_lower_bound(array, 0) == 0 && dnd_array_get_upper_bound(array, 0) == 3);
    assert(dnd_array_copy(array, 0, array_copy, 0, 4));
    assert(dnd_array_load_i32(array_copy, 2) == 42);
    assert(dnd_array_index_of(array_copy, 42, 4, false, 0, 4) == 2);
    assert(dnd_array_clear(array_copy, 1, 2));
    assert(dnd_array_load_i32(array_copy, 2) == 0);

    DndList list;
    assert(dnd_list_init(&list, &heap, sizeof(int32_t), 2));
    for (int32_t i = 0; i < 10; i++) assert(dnd_list_add(&list, &i));
    assert(dnd_list_count(&list) == 10);
    assert(*(int32_t *)dnd_list_get(&list, 7) == 7);

    DndRandom random;
    dnd_random_init(&random, 1234);
    int32_t value = dnd_random_next_max(&random, 10);
    assert(value >= 0 && value < 10);
    assert(dnd_math_abs_i32(-12) == 12);
    assert(dnd_math_min_i32(2, 9) == 2);
    assert(dnd_math_max_i32(2, 9) == 9);

    DndDelegate *delegate = dnd_delegate_new(&heap, NULL, callback);
    int n = 73; dnd_delegate_invoke(delegate, &n);
    assert(invoked == 73);

    DndObject *root = (DndObject *)hello;
    DndObject **slots[1];
    DndRootSet roots;
    dnd_roots_init(&roots, slots, 1);
    assert(dnd_root_add(&roots, &root));
    dnd_gc_collect(&heap, &roots);
    assert(root == (DndObject *)hello);
    assert(hello->length == 5);
    root = NULL;
    dnd_gc_collect(&heap, &roots);
    assert(heap.used == 0);

    DndObject *dispatch = dnd_object_new(&heap, &DERIVED_TYPE); assert(dispatch); intptr_t dispatch_args[1] = { (intptr_t)dispatch };
    assert(dnd_virtual_resolve(dispatch, 0)(dispatch_args) == 20);
    assert(dnd_interface_resolve(dispatch, &INTERFACE_TYPE, 0)(dispatch_args) == 30);
    assert(dnd_type_is_assignable_from(&BASE_TYPE, dispatch->type));
    assert(dnd_type_is_assignable_from(&INTERFACE_TYPE, dispatch->type));

    assert(dnd_isinst(dispatch, &BASE_TYPE) == dispatch);
    assert(dnd_cast(dispatch, &BASE_TYPE) == dispatch);
    dnd_exception_clear(); assert(!dnd_require_object(NULL)); assert(dnd_exception_kind() == DND_EXCEPTION_NULL_REFERENCE); dnd_exception_clear();

    DndDelegate *managed_delegate=dnd_managed_delegate_new(&heap,NULL,managed_add,false); intptr_t managed_args[1]={10}; assert(dnd_managed_delegate_invoke(managed_delegate,managed_args,1)==11);

    /* EH frames cost nothing in methods that do not install one. A throw jumps
       directly to the nearest protected frame and restores the precise-GC chain. */
    DndEhFrame eh;
    dnd_eh_push(&eh);
    if (setjmp(eh.environment) == 0) {
        dnd_exception_throw(DND_EXCEPTION_INVALID_OPERATION, "boom");
        assert(!"throw must transfer control");
    } else {
        assert(dnd_exception_pending());
        assert(dnd_exception_kind() == DND_EXCEPTION_INVALID_OPERATION);
        assert(dnd_exception_message()[0] == 'b');
        dnd_exception_clear();
    }
    dnd_eh_pop(&eh);

    DndObject *boxed = dnd_box_i32(&heap, 123);
    assert(boxed && dnd_unbox_i32(boxed) == 123);

    /* Reference arrays participate in precise tracing. */
    DndArray *references = dnd_managed_array_new_typed(&heap, 1, sizeof(DndObject *), &NODE_TYPE, true);
    TestNode *array_child = (TestNode *)dnd_object_new(&heap, &NODE_TYPE);
    assert(references && array_child);
    assert(dnd_array_store_ref(references, 0, (DndObject *)array_child));
    DndObject *array_root = (DndObject *)references; DndObject **array_slots[1]; DndRootSet array_roots;
    dnd_roots_init(&array_roots, array_slots, 1); assert(dnd_root_add(&array_roots, &array_root));
    dnd_gc_collect(&heap, &array_roots);
    assert(dnd_array_load_ref(references, 0) == (DndObject *)array_child);

    /* Stress collection exercises precise roots on every allocation. */
    dnd_gc_set_stress(true);
    DndObject *stress_root = dnd_object_new(&heap, &NODE_TYPE); DndObject **stress_slots[1]; DndRootSet stress_roots;
    dnd_roots_init(&stress_roots, stress_slots, 1); assert(dnd_root_add(&stress_roots, &stress_root));
    for (int i=0;i<8;i++) { DndObject *temporary=dnd_object_new(&heap,&NODE_TYPE); assert(temporary); dnd_gc_collect(&heap,&stress_roots); assert(stress_root); }
    dnd_gc_set_stress(false);

    /* Precise tracing keeps an object reachable through a managed field. */
    TestNode *parent = (TestNode *)dnd_object_new(&heap, &NODE_TYPE);
    TestNode *child = (TestNode *)dnd_object_new(&heap, &NODE_TYPE);
    assert(parent && child); parent->child = (DndObject *)child; child->value = 99;
    DndObject *parent_root = (DndObject *)parent; DndObject **trace_slots[1]; DndRootSet trace_roots;
    dnd_roots_init(&trace_roots, trace_slots, 1); assert(dnd_root_add(&trace_roots, &parent_root));
    dnd_gc_collect(&heap, &trace_roots); assert(parent->child == (DndObject *)child); assert(child->value == 99);

    /* Dead middle blocks are reusable without requiring the whole heap to die. */
    parent->child = NULL; size_t before_collect = heap.used; dnd_gc_collect(&heap, &trace_roots);
    TestNode *replacement = (TestNode *)dnd_object_new(&heap, &NODE_TYPE);
    assert(replacement); assert(heap.used <= before_collect);

    /* Phase 7: pending exception objects must survive a collection even when
       no managed stack frame currently contains a reference to them. */
    dnd_exception_clear();
    DndException *pending = dnd_exception_new(&heap, &DND_TYPE_EXCEPTION, NULL);
    assert(pending);
    dnd_exception_throw_object((DndObject *)pending);
    assert(dnd_exception_pending() && dnd_exception_object() == (DndObject *)pending);
    dnd_gc_collect(&heap, NULL);
    assert(dnd_exception_object() == (DndObject *)pending);
    assert(dnd_exception_object()->type == &DND_TYPE_EXCEPTION);
    dnd_exception_clear();

    /* Oversized requests must fail safely instead of wrapping the allocation. */
    assert(dnd_managed_array_new(&heap, UINT32_MAX, UINT32_MAX) == NULL);
    assert(dnd_exception_kind() == DND_EXCEPTION_OUT_OF_MEMORY);
    dnd_exception_clear();

    /* Malformed metadata must not corrupt precise reference-array tracing. */
    assert(dnd_object_new(&heap, NULL) == NULL);
    assert(dnd_exception_kind() == DND_EXCEPTION_ARGUMENT);
    dnd_exception_clear();
    assert(dnd_managed_array_new_typed(&heap, 2, 1, &NODE_TYPE, true) == NULL);
    assert(dnd_exception_kind() == DND_EXCEPTION_ARGUMENT);
    dnd_exception_clear();
    assert(dnd_managed_array_new(&heap, 1, 0) == NULL);
    assert(dnd_exception_kind() == DND_EXCEPTION_ARGUMENT);
    dnd_exception_clear();

    /* Length arithmetic must reject impossible UTF-16 concatenations before
       reading either source buffer or attempting allocation. */
    struct { DndObject object; uint32_t length; uint16_t chars[1]; } huge_string = {0};
    huge_string.object.type = &DND_TYPE_STRING;
    huge_string.length = UINT32_MAX;
    assert(dnd_string_concat(&heap, (DndString *)&huge_string, hello) == NULL);
    assert(dnd_exception_kind() == DND_EXCEPTION_OUT_OF_MEMORY);
    dnd_exception_clear();

    /* Input references to allocating runtime helpers must be rooted even when
       the caller has not installed a separate shadow-stack frame. */
    dnd_gc_set_stress(false);
    DndString *gc_left = dnd_string_from_utf8(&heap, "Left");
    DndString *gc_right = dnd_string_from_utf8(&heap, "Right");
    assert(gc_left && gc_right);
    dnd_gc_set_stress(true);
    DndString *gc_joined = dnd_string_concat(&heap, gc_left, gc_right);
    assert(gc_joined && gc_joined->length == 9);
    assert(gc_joined->chars[0] == 'L' && gc_joined->chars[8] == 't');
    dnd_gc_set_stress(false);
    DndString *gc_message = dnd_string_from_utf8(&heap, "Survives");
    assert(gc_message);
    dnd_gc_set_stress(true);
    DndException *gc_exception = dnd_exception_new(&heap, &DND_TYPE_EXCEPTION, gc_message);
    assert(gc_exception && gc_exception->message == gc_message);
    assert(gc_exception->message->length == 8);
    dnd_gc_set_stress(false);

    /* A reference store into scalar storage must fail, even if the stride
       happens to match a native pointer width. */
    DndArray *scalar_pointer_width = dnd_managed_array_new(&heap, 1, sizeof(void *));
    assert(scalar_pointer_width);
    assert(!dnd_array_store_ref(scalar_pointer_width, 0, NULL));
    assert(dnd_exception_kind() == DND_EXCEPTION_INVALID_CAST);
    dnd_exception_clear();

    /* Scalar and reference accessors must never reinterpret each other's
       storage: doing so can hide pointers from precise tracing. */
    DndArray *access_scalars = dnd_managed_array_new(&heap, 1, sizeof(void *));
    DndArray *access_refs = dnd_managed_array_new_typed(&heap, 1, sizeof(DndObject *), &DND_TYPE_OBJECT, true);
    assert(access_scalars && access_refs);
    assert(dnd_array_load_ref(access_scalars, 0) == NULL);
    assert(dnd_exception_kind() == DND_EXCEPTION_INVALID_CAST);
    dnd_exception_clear();
    assert(dnd_array_load_scalar(access_refs, 0, 4, false) == 0);
    assert(dnd_exception_kind() == DND_EXCEPTION_INVALID_CAST);
    dnd_exception_clear();
    assert(!dnd_array_store_scalar(access_refs, 0, 42, 4));
    assert(dnd_exception_kind() == DND_EXCEPTION_INVALID_CAST);
    dnd_exception_clear();

    /* Substring must preserve its source across an allocation-triggered GC. */
    dnd_gc_set_stress(false);
    DndString *substring_source = dnd_string_from_utf8(&heap, "abcdef");
    assert(substring_source);
    dnd_gc_set_stress(true);
    DndString *substring_stress = dnd_string_substring(&heap, substring_source, 2, 3);
    assert(substring_stress && substring_stress->length == 3);
    assert(substring_stress->chars[0] == 'c' && substring_stress->chars[2] == 'e');
    dnd_gc_set_stress(false);

    /* Iterative marking must retain deep linked graphs and terminate on cycles.
       Collection is deliberately triggered with only the head rooted. */
    dnd_exception_clear();
    dnd_gc_collect(&heap, NULL);
    TestNode *deep_head = (TestNode *)dnd_object_new(&heap, &NODE_TYPE);
    assert(deep_head);
    DndObject *deep_root = (DndObject *)deep_head;
    DndObject **deep_slots[] = { &deep_root };
    DndGcFrame deep_frame;
    dnd_gc_frame_push(&deep_frame, deep_slots, 1);
    TestNode *deep_tail = deep_head;
    for (int i = 1; i < 120; i++) {
        TestNode *next = (TestNode *)dnd_object_new(&heap, &NODE_TYPE);
        assert(next);
        deep_tail->child = (DndObject *)next;
        deep_tail = next;
    }
    deep_tail->value = 12345;
    deep_tail->child = deep_root;
    dnd_gc_collect(&heap, NULL);
    TestNode *walk = (TestNode *)deep_root;
    for (int i = 1; i < 120; i++) {
        assert(walk && walk->object.type == &NODE_TYPE);
        walk = (TestNode *)walk->child;
    }
    assert(walk == deep_tail && walk->value == 12345 && walk->child == deep_root);
    deep_tail->child = NULL;
    dnd_gc_frame_pop(&deep_frame);
    dnd_gc_collect(&heap, NULL);

    /* Registered root sets survive independent collections, providing the
       bookkeeping required before multiple managed threads can be supported. */
    DndObject *external = dnd_object_new(&heap, &NODE_TYPE);
    assert(external);
    DndObject **external_slots[] = { &external };
    DndRootSet external_roots;
    dnd_roots_init(&external_roots, external_slots, 1);
    assert(dnd_root_add(&external_roots, &external));
    DndGcRootRegistration registration = {0};
    assert(dnd_gc_register_roots(&registration, &external_roots));
    assert(!dnd_gc_register_roots(&registration, &external_roots));
    dnd_gc_collect(&heap, NULL);
    assert(external->type == &NODE_TYPE);
    dnd_gc_unregister_roots(&registration);
    assert(!registration.registered);
    dnd_gc_collect(&heap, NULL);

    /* Contexts keep pending exception state isolated when execution is
       transferred sequentially at an EH-free boundary. */
    dnd_exception_clear();
    DndExecutionContext main_context = {0}, other_context = {0};
    dnd_exception_throw(DND_EXCEPTION_INVALID_OPERATION, "main context");
    assert(dnd_context_switch(&main_context, &other_context));
    assert(!dnd_exception_pending());
    dnd_exception_throw(DND_EXCEPTION_ARGUMENT, "other context");
    assert(dnd_exception_kind() == DND_EXCEPTION_ARGUMENT);
    assert(dnd_context_switch(&other_context, &main_context));
    assert(dnd_exception_kind() == DND_EXCEPTION_INVALID_OPERATION);
    assert(dnd_context_switch(&main_context, &other_context));
    assert(dnd_exception_kind() == DND_EXCEPTION_ARGUMENT);
    assert(dnd_context_switch(&other_context, &main_context));
    dnd_exception_clear();
    assert(!dnd_context_switch(NULL, &other_context));
    assert(!dnd_context_switch(&main_context, &main_context));
    /* Pending exceptions in suspended contexts survive a collection. */
    DndObject *saved_exception = dnd_object_new(&heap, &DND_TYPE_EXCEPTION);
    assert(saved_exception);
    DndExecutionContext saved_context = {0}, working_context = {0};
    dnd_exception_throw_object(saved_exception);
    assert(dnd_context_switch(&saved_context, &working_context));
    assert(dnd_context_register(&saved_context));
    assert(!dnd_context_register(&saved_context));
    dnd_gc_collect(&heap, NULL);
    assert(saved_exception->type == &DND_TYPE_EXCEPTION);
    assert(dnd_context_switch(&working_context, &saved_context));
    assert(dnd_exception_object() == saved_exception);
    dnd_exception_clear();
    dnd_context_unregister(&saved_context);
    assert(!saved_context.registered);

    /* An inactive continuation may hold more than one nested GC frame.
       Ensure collection from another sequential context preserves both. */
    dnd_exception_clear();
    dnd_gc_collect(&heap, NULL);
    DndExecutionContext suspended = {0}, executing = {0};
    DndObject *outer_root = dnd_object_new(&heap, &NODE_TYPE);
    DndObject **outer_slots[] = { &outer_root };
    DndGcFrame outer_frame;
    dnd_gc_frame_push(&outer_frame, outer_slots, 1);
    DndObject *inner_root = dnd_object_new(&heap, &NODE_TYPE);
    DndObject **inner_slots[] = { &inner_root };
    DndGcFrame inner_frame;
    dnd_gc_frame_push(&inner_frame, inner_slots, 1);
    assert(dnd_context_switch(&suspended, &executing));
    assert(dnd_context_register(&suspended));
    dnd_gc_collect(&heap, NULL);
    assert(outer_root->type == &NODE_TYPE);
    assert(inner_root->type == &NODE_TYPE);
    assert(dnd_context_switch(&executing, &suspended));
    /* Registration of currently active saved frames must be rejected. */
    DndExecutionContext active_alias = {0};
    active_alias.gc_frames = &inner_frame;
    assert(!dnd_context_register(&active_alias));
    active_alias.gc_frames = &outer_frame;
    assert(!dnd_context_register(&active_alias));
    dnd_gc_frame_pop(&inner_frame);
    dnd_gc_frame_pop(&outer_frame);
    dnd_context_unregister(&suspended);
    dnd_gc_collect(&heap, NULL);

    /* Managed basic block hook defaults to no-op; an installed native
       rendezvous callback runs only when explicitly enabled at startup. */
    dnd_gc_safepoint();
    dnd_gc_poll();
    assert(safepoint_calls == 0);
    dnd_gc_set_safepoint_hook(count_safepoint, &safepoint_calls);
    dnd_gc_poll();
    dnd_gc_safepoint();
    assert(safepoint_calls == 2);
    dnd_gc_set_safepoint_hook(NULL, NULL);
    dnd_gc_safepoint();
    dnd_gc_poll();
    assert(safepoint_calls == 2);
    /* The collector may run only while every registered mutator is stopped.
       A one-thread rendezvous is also useful for validating API ownership. */
    DndStwCoordinator *stw = dnd_stw_create();
    assert(stw);
    int collector_slot = dnd_stw_register(stw);
    assert(collector_slot >= 0);
    assert(!dnd_gc_collect_stopped(stw, collector_slot + 1, &heap, NULL));
    DndObject *coordinated_root = dnd_object_new(&heap, &NODE_TYPE);
    assert(coordinated_root);
    DndObject **coordinated_slots[] = { &coordinated_root };
    DndRootSet coordinated_roots;
    dnd_roots_init(&coordinated_roots, coordinated_slots, 1);
    assert(dnd_root_add(&coordinated_roots, &coordinated_root));
    size_t collections_before = heap.collections;
    assert(dnd_gc_collect_stopped(stw, collector_slot, &heap, &coordinated_roots));
    assert(heap.collections == collections_before + 1);
    assert(coordinated_root->type == &NODE_TYPE);
    dnd_stw_unregister(stw, collector_slot);
    dnd_stw_destroy(stw);
    puts("managed runtime + core BCL tests passed");
    return 0;
}
