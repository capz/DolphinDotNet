#include "dnd_managed.h"
#include <string.h>

const DndType DND_TYPE_OBJECT = {"System.Object", NULL, sizeof(DndObject), 0, NULL, 0, NULL, 0, 0, NULL, 0, NULL};
const DndType DND_TYPE_STRING = {"System.String", &DND_TYPE_OBJECT, sizeof(DndString), 0, NULL, 0, NULL, 0, 0, NULL, 0, NULL};
const DndType DND_TYPE_ARRAY = {"System.Array", &DND_TYPE_OBJECT, sizeof(DndArray), 0, NULL, 0, NULL, DND_TYPE_FLAG_ARRAY, 0, NULL, 0, NULL};
static const uint32_t delegate_refs[] = {(uint32_t)offsetof(DndDelegate, target)};
const DndType DND_TYPE_DELEGATE = {"System.Delegate", &DND_TYPE_OBJECT, sizeof(DndDelegate), 0, NULL, 1, delegate_refs, 0, 0, NULL, 0, NULL};
typedef struct { DndObject object; int32_t value; } DndBoxedInt32;
const DndType DND_TYPE_BOXED_INT32 = {"System.Int32", &DND_TYPE_OBJECT, sizeof(DndBoxedInt32), 0, NULL, 0, NULL, DND_TYPE_FLAG_VALUE_TYPE, 0, NULL, 0, NULL};
#define DND_SCALAR_TYPE(symbol,name,size) const DndType symbol = {name, &DND_TYPE_OBJECT, sizeof(DndObject)+(size), 0, NULL, 0, NULL, DND_TYPE_FLAG_VALUE_TYPE, 0, NULL, 0, NULL}
DND_SCALAR_TYPE(DND_TYPE_BOOLEAN,"System.Boolean",1);
DND_SCALAR_TYPE(DND_TYPE_BYTE,"System.Byte",1);
DND_SCALAR_TYPE(DND_TYPE_SBYTE,"System.SByte",1);
DND_SCALAR_TYPE(DND_TYPE_CHAR,"System.Char",2);
DND_SCALAR_TYPE(DND_TYPE_INT16,"System.Int16",2);
DND_SCALAR_TYPE(DND_TYPE_UINT16,"System.UInt16",2);
DND_SCALAR_TYPE(DND_TYPE_UINT32,"System.UInt32",4);
DND_SCALAR_TYPE(DND_TYPE_INT64,"System.Int64",8);
DND_SCALAR_TYPE(DND_TYPE_UINT64,"System.UInt64",8);
DND_SCALAR_TYPE(DND_TYPE_SINGLE,"System.Single",4);
DND_SCALAR_TYPE(DND_TYPE_DOUBLE,"System.Double",8);

static const uint32_t exception_refs[] = {(uint32_t)offsetof(DndException, message)};
const DndType DND_TYPE_EXCEPTION = {"System.Exception", &DND_TYPE_OBJECT, sizeof(DndException), 0, NULL, 1, exception_refs, 0, 0, NULL, 0, NULL};
const DndType DND_TYPE_SYSTEM_EXCEPTION = {"System.SystemException", &DND_TYPE_EXCEPTION, sizeof(DndException), 0, NULL, 0, NULL, 0, 0, NULL, 0, NULL};
const DndType DND_TYPE_ARITHMETIC_EXCEPTION = {"System.ArithmeticException", &DND_TYPE_SYSTEM_EXCEPTION, sizeof(DndException), 0, NULL, 0, NULL, 0, 0, NULL, 0, NULL};
const DndType DND_TYPE_DIVIDE_BY_ZERO_EXCEPTION = {"System.DivideByZeroException", &DND_TYPE_ARITHMETIC_EXCEPTION, sizeof(DndException), 0, NULL, 0, NULL, 0, 0, NULL, 0, NULL};
const DndType DND_TYPE_FORMAT_EXCEPTION = {"System.FormatException", &DND_TYPE_SYSTEM_EXCEPTION, sizeof(DndException), 0, NULL, 0, NULL, 0, 0, NULL, 0, NULL};
const DndType DND_TYPE_TIMEOUT_EXCEPTION = {"System.TimeoutException", &DND_TYPE_SYSTEM_EXCEPTION, sizeof(DndException), 0, NULL, 0, NULL, 0, 0, NULL, 0, NULL};
const DndType DND_TYPE_OVERFLOW_EXCEPTION = {"System.OverflowException", &DND_TYPE_ARITHMETIC_EXCEPTION, sizeof(DndException), 0, NULL, 0, NULL, 0, 0, NULL, 0, NULL};
const DndType DND_TYPE_PLATFORM_NOT_SUPPORTED_EXCEPTION = {"System.PlatformNotSupportedException", &DND_TYPE_NOT_SUPPORTED_EXCEPTION, sizeof(DndException), 0, NULL, 0, NULL, 0, 0, NULL, 0, NULL};
const DndType DND_TYPE_INVALID_OPERATION_EXCEPTION = {"System.InvalidOperationException", &DND_TYPE_SYSTEM_EXCEPTION, sizeof(DndException), 0, NULL, 0, NULL, 0, 0, NULL, 0, NULL};
const DndType DND_TYPE_ARGUMENT_EXCEPTION = {"System.ArgumentException", &DND_TYPE_SYSTEM_EXCEPTION, sizeof(DndException), 0, NULL, 0, NULL, 0, 0, NULL, 0, NULL};
const DndType DND_TYPE_OPERATION_CANCELED_EXCEPTION = {"System.OperationCanceledException", &DND_TYPE_SYSTEM_EXCEPTION, sizeof(DndException), 0, NULL, 0, NULL, 0, 0, NULL, 0, NULL};
const DndType DND_TYPE_ENCODER_FALLBACK_EXCEPTION = {"System.Text.EncoderFallbackException", &DND_TYPE_ARGUMENT_EXCEPTION, sizeof(DndException), 0, NULL, 0, NULL, 0, 0, NULL, 0, NULL};
const DndType DND_TYPE_DECODER_FALLBACK_EXCEPTION = {"System.Text.DecoderFallbackException", &DND_TYPE_ARGUMENT_EXCEPTION, sizeof(DndException), 0, NULL, 0, NULL, 0, 0, NULL, 0, NULL};
const DndType DND_TYPE_ARGUMENT_NULL_EXCEPTION = {"System.ArgumentNullException", &DND_TYPE_ARGUMENT_EXCEPTION, sizeof(DndException), 0, NULL, 0, NULL, 0, 0, NULL, 0, NULL};
const DndType DND_TYPE_ARGUMENT_OUT_OF_RANGE_EXCEPTION = {"System.ArgumentOutOfRangeException", &DND_TYPE_ARGUMENT_EXCEPTION, sizeof(DndException), 0, NULL, 0, NULL, 0, 0, NULL, 0, NULL};
const DndType DND_TYPE_INDEX_OUT_OF_RANGE_EXCEPTION = {"System.IndexOutOfRangeException", &DND_TYPE_SYSTEM_EXCEPTION, sizeof(DndException), 0, NULL, 0, NULL, 0, 0, NULL, 0, NULL};
const DndType DND_TYPE_NULL_REFERENCE_EXCEPTION = {"System.NullReferenceException", &DND_TYPE_SYSTEM_EXCEPTION, sizeof(DndException), 0, NULL, 0, NULL, 0, 0, NULL, 0, NULL};
const DndType DND_TYPE_INVALID_CAST_EXCEPTION = {"System.InvalidCastException", &DND_TYPE_SYSTEM_EXCEPTION, sizeof(DndException), 0, NULL, 0, NULL, 0, 0, NULL, 0, NULL};
const DndType DND_TYPE_KEY_NOT_FOUND_EXCEPTION = {"System.Collections.Generic.KeyNotFoundException", &DND_TYPE_SYSTEM_EXCEPTION, sizeof(DndException), 0, NULL, 0, NULL, 0, 0, NULL, 0, NULL};
const DndType DND_TYPE_NOT_SUPPORTED_EXCEPTION = {"System.NotSupportedException", &DND_TYPE_SYSTEM_EXCEPTION, sizeof(DndException), 0, NULL, 0, NULL, 0, 0, NULL, 0, NULL};
const DndType DND_TYPE_OUT_OF_MEMORY_EXCEPTION = {"System.OutOfMemoryException", &DND_TYPE_SYSTEM_EXCEPTION, sizeof(DndException), 0, NULL, 0, NULL, 0, 0, NULL, 0, NULL};
const DndType DND_TYPE_IO_EXCEPTION = {"System.IO.IOException", &DND_TYPE_SYSTEM_EXCEPTION, sizeof(DndException), 0, NULL, 0, NULL, 0, 0, NULL, 0, NULL};
const DndType DND_TYPE_INVALID_DATA_EXCEPTION = {"System.IO.InvalidDataException", &DND_TYPE_SYSTEM_EXCEPTION, sizeof(DndException), 0, NULL, 0, NULL, 0, 0, NULL, 0, NULL};
const DndType DND_TYPE_END_OF_STREAM_EXCEPTION = {"System.IO.EndOfStreamException", &DND_TYPE_IO_EXCEPTION, sizeof(DndException), 0, NULL, 0, NULL, 0, 0, NULL, 0, NULL};
const DndType DND_TYPE_FILE_NOT_FOUND_EXCEPTION = {"System.IO.FileNotFoundException", &DND_TYPE_IO_EXCEPTION, sizeof(DndException), 0, NULL, 0, NULL, 0, 0, NULL, 0, NULL};
const DndType DND_TYPE_DIRECTORY_NOT_FOUND_EXCEPTION = {"System.IO.DirectoryNotFoundException", &DND_TYPE_IO_EXCEPTION, sizeof(DndException), 0, NULL, 0, NULL, 0, 0, NULL, 0, NULL};
const DndType DND_TYPE_UNAUTHORIZED_EXCEPTION = {"System.UnauthorizedAccessException", &DND_TYPE_SYSTEM_EXCEPTION, sizeof(DndException), 0, NULL, 0, NULL, 0, 0, NULL, 0, NULL};
const DndType DND_TYPE_DRIVE_NOT_FOUND_EXCEPTION = {"System.IO.DriveNotFoundException", &DND_TYPE_IO_EXCEPTION, sizeof(DndException), 0, NULL, 0, NULL, 0, 0, NULL, 0, NULL};
const DndType DND_TYPE_PATH_TOO_LONG_EXCEPTION = {"System.IO.PathTooLongException", &DND_TYPE_IO_EXCEPTION, sizeof(DndException), 0, NULL, 0, NULL, 0, 0, NULL, 0, NULL};
const DndType DND_TYPE_OBJECT_DISPOSED_EXCEPTION = {"System.ObjectDisposedException", &DND_TYPE_INVALID_OPERATION_EXCEPTION, sizeof(DndException), 0, NULL, 0, NULL, 0, 0, NULL, 0, NULL};
// Keep caught native exception types stable across errors raised by cleanup.
static DndException builtin_exceptions[DND_EXCEPTION_DIVIDE_BY_ZERO + 1];
/* Emergency diagnostics must also work when the managed and native heaps are
 * exhausted. Match the static-string layout used by generated literals, and
 * retain separate storage for each already-reused builtin exception kind. */
#define BUILTIN_MESSAGE_CAPACITY 192u
typedef struct {
    DndObject object;
    uint32_t length;
    uint16_t chars[BUILTIN_MESSAGE_CAPACITY];
} BuiltinExceptionMessage;
_Static_assert(offsetof(BuiltinExceptionMessage, chars) == offsetof(DndString, chars),
               "Builtin diagnostic must have the managed UTF-16 string layout");
static BuiltinExceptionMessage builtin_messages[DND_EXCEPTION_DIVIDE_BY_ZERO + 1];

typedef struct DndHeapBlock {
    uint32_t size;
    uint8_t marked;
    uint8_t free;
    uint16_t reserved;
    /* Physical blocks are contiguous. This link belongs to the free list
       while free, and to the mark worklist while allocated and discovered. */
    struct DndHeapBlock *next;
} DndHeapBlock;

static DndGcFrame *gc_frames;
static DndGcRootRegistration *registered_roots;
static DndExecutionContext *registered_contexts;
static bool gc_stress;
DndGcSafepointHook dnd_gc_safepoint_hook;
static void *gc_safepoint_context;

/* Hooks are installed during runtime startup, never concurrently with
   managed execution. The hook itself may block but must not allocate or
   raise a managed exception. */
void dnd_gc_set_safepoint_hook(DndGcSafepointHook hook, void *context) {
    gc_safepoint_context = context;
    dnd_gc_safepoint_hook = hook;
}

void dnd_gc_safepoint(void) {
    if (dnd_gc_safepoint_hook) dnd_gc_safepoint_hook(gc_safepoint_context);
}

static DndExceptionKind exception_kind;
static bool exception_is_pending;
static DndObject *exception_object;
static DndEhFrame *eh_frames;
static const char *exception_text;

void dnd_context_suspend(DndExecutionContext *context) {
    context->gc_frames = gc_frames;
    context->eh_frames = eh_frames;
    context->exception_object = exception_object;
    context->exception_text = exception_text;
    context->exception_kind = exception_kind;
    context->exception_pending = exception_is_pending;
    gc_frames = NULL;
    eh_frames = NULL;
    exception_object = NULL;
    exception_text = NULL;
    exception_kind = DND_EXCEPTION_NONE;
    exception_is_pending = false;
    /* Only called with the execution gate held. The saved native stack is
       blocked and remains valid until this context resumes. */
    context->next_registered = registered_contexts;
    registered_contexts = context;
    context->registered = true;
}

void dnd_context_resume(DndExecutionContext *context) {
    dnd_context_unregister(context);
    gc_frames = context->gc_frames;
    eh_frames = context->eh_frames;
    exception_object = context->exception_object;
    exception_text = context->exception_text;
    exception_kind = context->exception_kind;
    exception_is_pending = context->exception_pending;
}

static size_t align8(size_t n) { return (n + 7u) & ~(size_t)7u; }
static size_t block_header_size(void) { return align8(sizeof(DndHeapBlock)); }
static DndHeapBlock *first_block(const DndManagedHeap *heap) { return (DndHeapBlock *)heap->blocks; }
static DndHeapBlock *next_block(const DndManagedHeap *heap, const DndHeapBlock *block) {
    uint8_t *next = (uint8_t *)block + block_header_size() + block->size;
    return next < heap->start + heap->used ? (DndHeapBlock *)next : NULL;
}
DndManagedHeapStats dnd_managed_heap_stats(const DndManagedHeap *heap) {
    DndManagedHeapStats stats = {0};
    if (!heap) return stats;
    stats.tail_bytes = heap->capacity - heap->used;
    for (const DndHeapBlock *block = first_block(heap); block; block = next_block(heap, block)) {
        const size_t span = block_header_size() + block->size;
        if (block->free) {
            stats.hole_bytes += span;
            stats.hole_blocks++;
        } else {
            stats.live_bytes += span;
            stats.live_blocks++;
        }
    }
    return stats;
}

static DndObject *block_object(DndHeapBlock *block) { return (DndObject *)((uint8_t *)block + block_header_size()); }
static DndHeapBlock *object_block(DndObject *object) { return (DndHeapBlock *)((uint8_t *)object - block_header_size()); }

static bool in_heap(const DndManagedHeap *heap, const DndObject *object) {
    const uint8_t *p = (const uint8_t *)object;
    return heap && p >= heap->start + block_header_size() && p < heap->start + heap->used;
}

static void rebuild_free_list(DndManagedHeap *heap) {
    heap->free_list = NULL;
    DndHeapBlock *last_free = NULL;
    DndHeapBlock *block = first_block(heap);
    while (block) {
        DndHeapBlock *next = next_block(heap, block);
        if (block->free) {
            while (next && next->free) {
                block->size += (uint32_t)(block_header_size() + next->size);
                next = next_block(heap, block);
            }
            /* A free physical tail becomes bump-allocation space again. */
            if (!next) {
                heap->used = (size_t)((uint8_t *)block - heap->start);
                if (!heap->used) heap->blocks = NULL;
                break;
            }
            if (last_free) last_free->next = block;
            else heap->free_list = block;
            block->next = NULL;
            last_free = block;
        }
        block = next;
    }
}

static DndObject *prepare_block(DndHeapBlock *block, const DndType *type) {
    block->free = 0;
    block->marked = 0;
    block->next = NULL;
    DndObject *object = block_object(block);
    memset(object, 0, block->size);
    object->type = type;
    return object;
}

static DndObject *allocate_from_free(DndManagedHeap *heap, const DndType *type, size_t bytes) {
    DndHeapBlock *previous = NULL;
    for (DndHeapBlock *block = (DndHeapBlock *)heap->free_list; block; block = block->next) {
        if (block->size >= bytes) {
            DndHeapBlock *replacement = block->next;
            size_t minimum_tail = block_header_size() + align8(sizeof(DndObject) + 8);
            if (block->size - bytes >= minimum_tail) {
                DndHeapBlock *tail = (DndHeapBlock *)((uint8_t *)block + block_header_size() + bytes);
                memset(tail, 0, block_header_size());
                tail->size = (uint32_t)(block->size - bytes - block_header_size());
                tail->free = 1;
                tail->next = replacement;
                replacement = tail;
                block->size = (uint32_t)bytes;
            }
            if (previous) previous->next = replacement;
            else heap->free_list = replacement;
            return prepare_block(block, type);
        }
        previous = block;
    }
    return NULL;
}

static DndObject *allocate(DndManagedHeap *heap, const DndType *type, size_t bytes) {
    if (!heap || !type) return NULL;
    if (bytes > SIZE_MAX - 7u || bytes > UINT32_MAX - 7u) {
        dnd_exception_throw(DND_EXCEPTION_OUT_OF_MEMORY, "Managed allocation size overflow.");
        return NULL;
    }
    bytes = align8(bytes < sizeof(DndObject) ? sizeof(DndObject) : bytes);
    if (gc_stress && heap->blocks) dnd_gc_collect(heap, NULL);
    DndObject *reused = allocate_from_free(heap, type, bytes);
    if (reused) return reused;

    size_t total = block_header_size() + bytes;
    if (total > heap->capacity - heap->used) {
        dnd_gc_collect(heap, NULL);
        reused = allocate_from_free(heap, type, bytes);
        if (reused) return reused;
        if (total > heap->capacity - heap->used) {
            dnd_exception_throw(DND_EXCEPTION_OUT_OF_MEMORY, "Managed heap exhausted.");
            return NULL;
        }
    }

    DndHeapBlock *block = (DndHeapBlock *)(heap->start + heap->used);
    memset(block, 0, block_header_size());
    block->size = (uint32_t)bytes;
    if (!heap->blocks) heap->blocks = block;
    heap->used += total;
    return prepare_block(block, type);
}

void dnd_managed_heap_init(DndManagedHeap *heap, void *memory, size_t size) {
    heap->start = memory;
    heap->capacity = size;
    heap->used = 0;
    heap->blocks = NULL;
    heap->free_list = NULL;
    heap->collections = 0;
}

DndObject *dnd_object_new(DndManagedHeap *heap, const DndType *type) {
    if (!type) { dnd_exception_throw(DND_EXCEPTION_ARGUMENT, "Object type is null."); return NULL; }
    size_t size = type->instance_size < sizeof(DndObject) ? sizeof(DndObject) : type->instance_size;
    return allocate(heap, type, size);
}

/* Invalid UTF-8 sequences consume one byte and become U+FFFD. */
static uint32_t utf8_next(const unsigned char **cursor) {
    const unsigned char *p=*cursor;
    uint32_t c=*p++;
    if(c<0x80) { *cursor=p; return c; }
    uint32_t cp=0, min=0; int extra=0;
    if(c>=0xc2 && c<=0xdf) {cp=c&31u;min=0x80;extra=1;}
    else if(c>=0xe0 && c<=0xef) {cp=c&15u;min=0x800;extra=2;}
    else if(c>=0xf0 && c<=0xf4) {cp=c&7u;min=0x10000;extra=3;}
    else { *cursor=p;return 0xfffd; }
    const unsigned char *q=p;
    for(int i=0;i<extra;i++) {
        if(!*q || (*q&0xc0)!=0x80) { *cursor=p;return 0xfffd; }
        cp=(cp<<6)|(*q++&63u);
    }
    if(cp<min || cp>0x10ffff || (cp>=0xd800 && cp<=0xdfff)) { *cursor=p;return 0xfffd; }
    *cursor=q;return cp;
}
DndString *dnd_string_from_utf16(DndManagedHeap *heap,const uint16_t *chars,uint32_t length) {
    if(length>(UINT32_MAX-sizeof(DndString)-7u)/2u-1u){dnd_exception_throw(DND_EXCEPTION_OUT_OF_MEMORY,"String is too large.");return NULL;}
    DndString *s=(DndString*)allocate(heap,&DND_TYPE_STRING,sizeof(DndString)+((size_t)length+1)*2);
    if(s){s->length=length;if(length)memcpy(s->chars,chars,(size_t)length*2);s->chars[length]=0;}return s;
}
DndString *dnd_string_from_utf8(DndManagedHeap *heap, const char *text) {
    if(!text)return NULL;
    const unsigned char *p=(const unsigned char *)text;
    size_t units=0;
    while(*p) {uint32_t cp=utf8_next(&p);units+=cp>0xffff?2u:1u;}
    if (units > (UINT32_MAX - sizeof(DndString) - 7u) / sizeof(uint16_t) - 1u) {
        dnd_exception_throw(DND_EXCEPTION_OUT_OF_MEMORY, "UTF-16 string allocation size overflow.");
        return NULL;
    }
    DndString *result=(DndString *)allocate(heap,&DND_TYPE_STRING,sizeof(DndString)+(units+1)*sizeof(uint16_t));
    if(!result)return NULL;
    result->length=(uint32_t)units;
    p=(const unsigned char *)text;
    size_t i=0;
    while(*p) {
        uint32_t cp=utf8_next(&p);
        if(cp<=0xffff)result->chars[i++]=(uint16_t)cp;
        else {cp-=0x10000;result->chars[i++]=(uint16_t)(0xd800+(cp>>10));result->chars[i++]=(uint16_t)(0xdc00+(cp&1023));}
    }
    result->chars[i]=0;return result;
}

static DndString *string_from_ascii_buffer(DndManagedHeap *heap, const char *buffer, uint32_t length) {
    DndString *result=(DndString *)allocate(heap,&DND_TYPE_STRING,sizeof(DndString)+(size_t)(length+1)*sizeof(uint16_t));
    if (!result) return NULL;
    result->length=length;
    for(uint32_t i=0;i<length;i++) result->chars[i]=(uint8_t)buffer[i];
    result->chars[length]=0;
    return result;
}
DndString *dnd_string_from_u64(DndManagedHeap *heap, uint64_t value) {
    char buffer[21]; uint32_t p=21; do { buffer[--p]=(char)('0'+value%10); value/=10; } while(value);
    return string_from_ascii_buffer(heap,buffer+p,21-p);
}
DndString *dnd_string_from_i64(DndManagedHeap *heap, int64_t value) {
    char buffer[21]; uint32_t p=21; uint64_t magnitude=value<0?(uint64_t)(-(value+1))+1u:(uint64_t)value;
    do { buffer[--p]=(char)('0'+magnitude%10); magnitude/=10; } while(magnitude);
    if(value<0) buffer[--p]='-';
    return string_from_ascii_buffer(heap,buffer+p,21-p);
}
DndString *dnd_string_from_bool(DndManagedHeap *heap, bool value) {
    return string_from_ascii_buffer(heap,value?"True":"False",value?4u:5u);
}
DndString *dnd_string_from_char(DndManagedHeap *heap, uint16_t value) {
    DndString *result=(DndString *)allocate(heap,&DND_TYPE_STRING,sizeof(DndString)+2*sizeof(uint16_t));
    if (!result) return NULL;
    result->length=1;
    result->chars[0]=value;
    result->chars[1]=0;
    return result;
}

DndString *dnd_string_repeat(DndManagedHeap *heap,int character,int count) {
    if(count<0){dnd_exception_throw(DND_EXCEPTION_ARGUMENT_OUT_OF_RANGE,"Negative repeat count.");return NULL;}
    if((uint32_t)count>(UINT32_MAX-sizeof(DndString)-7u)/2u-1u){dnd_exception_throw(DND_EXCEPTION_OUT_OF_MEMORY,"String is too large.");return NULL;}
    DndString *s=(DndString*)allocate(heap,&DND_TYPE_STRING,sizeof(DndString)+((size_t)count+1)*2);
    if(s){s->length=(uint32_t)count;for(int i=0;i<count;i++)s->chars[i]=(uint16_t)character;s->chars[count]=0;}return s;
}

DndString *dnd_string_concat(DndManagedHeap *heap, const DndString *a, const DndString *b) {
    uint32_t a_length = a ? a->length : 0;
    uint32_t b_length = b ? b->length : 0;
    if (a_length > UINT32_MAX - b_length ||
        (uint64_t)a_length + b_length > (UINT32_MAX - sizeof(DndString) - 7u) / sizeof(uint16_t) - 1u) {
        dnd_exception_throw(DND_EXCEPTION_OUT_OF_MEMORY, "String concatenation size overflow.");
        return NULL;
    }
    /* Allocation may collect: keep both input strings alive while it runs. */
    DndObject *left_root = (DndObject *)a, *right_root = (DndObject *)b;
    DndObject **root_slots[] = { &left_root, &right_root };
    DndGcFrame roots;
    dnd_gc_frame_push(&roots, root_slots, 2);
    DndString *string = (DndString *)allocate(heap, &DND_TYPE_STRING,
        sizeof(DndString) + ((size_t)a_length + b_length + 1) * sizeof(uint16_t));
    dnd_gc_frame_pop(&roots);
    if (!string) return NULL;
    string->length = a_length + b_length;
    if (a) memcpy(string->chars, a->chars, (size_t)a_length * sizeof(uint16_t));
    if (b) memcpy(string->chars + a_length, b->chars, (size_t)b_length * sizeof(uint16_t));
    string->chars[string->length] = 0;
    return string;
}

bool dnd_string_equals(const DndString *a, const DndString *b) {
    if (a == b) return true;
    if (!a || !b || a->length != b->length) return false;
    return memcmp(a->chars, b->chars, (size_t)a->length * sizeof(uint16_t)) == 0;
}

uint16_t dnd_string_char_at(const DndString *value, int32_t index) {
    if (!value) { dnd_exception_throw(DND_EXCEPTION_NULL_REFERENCE, "String is null."); return 0; }
    if (index < 0 || (uint32_t)index >= value->length) { dnd_exception_throw(DND_EXCEPTION_INDEX_OUT_OF_RANGE, "String index out of range."); return 0; }
    return value->chars[index];
}

bool dnd_string_starts_with(const DndString *value, const DndString *prefix) {
    if (!value) { dnd_exception_throw(DND_EXCEPTION_NULL_REFERENCE, "String is null."); return false; }
    if (!prefix) { dnd_exception_throw(DND_EXCEPTION_ARGUMENT_NULL, "Prefix is null."); return false; }
    return prefix->length <= value->length && memcmp(value->chars, prefix->chars, (size_t)prefix->length * sizeof(uint16_t)) == 0;
}

bool dnd_string_ends_with(const DndString *value, const DndString *suffix) {
    if (!value) { dnd_exception_throw(DND_EXCEPTION_NULL_REFERENCE, "String is null."); return false; }
    if (!suffix) { dnd_exception_throw(DND_EXCEPTION_ARGUMENT_NULL, "Suffix is null."); return false; }
    return suffix->length <= value->length && memcmp(value->chars + value->length - suffix->length, suffix->chars, (size_t)suffix->length * sizeof(uint16_t)) == 0;
}

int32_t dnd_string_index_of(const DndString *value, const DndString *needle) {
    if (!value) { dnd_exception_throw(DND_EXCEPTION_NULL_REFERENCE, "String is null."); return -1; }
    if (!needle) { dnd_exception_throw(DND_EXCEPTION_ARGUMENT_NULL, "Search string is null."); return -1; }
    if (needle->length == 0) return 0;
    if (needle->length > value->length) return -1;
    uint32_t last = value->length - needle->length;
    const uint16_t first = needle->chars[0];
    for (uint32_t i = 0; i <= last; i++) {
        if (value->chars[i] != first) continue;
        if (needle->length == 1 || memcmp(value->chars + i + 1, needle->chars + 1,
            (size_t)(needle->length - 1) * sizeof(uint16_t)) == 0) return (int32_t)i;
    }
    return -1;
}

DndString *dnd_string_substring_from(DndManagedHeap *heap,const DndString *value,int32_t start){
    if(!value){dnd_exception_throw(DND_EXCEPTION_NULL_REFERENCE,"String is null.");return NULL;}
    if(start<0||(uint32_t)start>value->length){dnd_exception_throw(DND_EXCEPTION_ARGUMENT_OUT_OF_RANGE,"Substring range is invalid.");return NULL;}
    return dnd_string_substring(heap,value,start,(int32_t)(value->length-(uint32_t)start));
}

DndString *dnd_string_substring(DndManagedHeap *heap, const DndString *value, int32_t start, int32_t length) {
    if (!value) { dnd_exception_throw(DND_EXCEPTION_NULL_REFERENCE, "String is null."); return NULL; }
    if (start < 0 || length < 0 || (uint32_t)start > value->length || (uint32_t)length > value->length - (uint32_t)start) {
        dnd_exception_throw(DND_EXCEPTION_ARGUMENT_OUT_OF_RANGE, "Substring range is invalid."); return NULL;
    }
    /* Collection during allocation must not reclaim the source string. */
    DndObject *source_root = (DndObject *)value;
    DndObject **root_slots[] = { &source_root };
    DndGcFrame roots;
    dnd_gc_frame_push(&roots, root_slots, 1);
    DndString *result = (DndString *)allocate(heap, &DND_TYPE_STRING, sizeof(DndString) + ((size_t)length + 1) * sizeof(uint16_t));
    dnd_gc_frame_pop(&roots);
    if (!result) return NULL;
    result->length = (uint32_t)length;
    if (length) memcpy(result->chars, value->chars + start, (size_t)length * sizeof(uint16_t));
    result->chars[length] = 0;
    return result;
}

DndArray *dnd_managed_array_new_typed(DndManagedHeap *heap, uint32_t length,
    uint32_t element_size, const DndType *element_type, bool references) {
    if (references && element_size != sizeof(DndObject *)) {
        dnd_exception_throw(DND_EXCEPTION_ARGUMENT, "Reference array element size must match pointer size.");
        return NULL;
    }
    if (element_size == 0 && length != 0) {
        dnd_exception_throw(DND_EXCEPTION_ARGUMENT, "Nonempty array requires a nonzero element size.");
        return NULL;
    }
    if (element_size && ((size_t)length > (SIZE_MAX - sizeof(DndArray)) / element_size ||
        (size_t)length > (UINT32_MAX - sizeof(DndArray) - 7u) / element_size)) {
        dnd_exception_throw(DND_EXCEPTION_OUT_OF_MEMORY, "Array size overflow.");
        return NULL;
    }
    DndArray *array = (DndArray *)allocate(heap, &DND_TYPE_ARRAY,
        sizeof(DndArray) + (size_t)length * element_size);
    if (!array) return NULL;
    array->length = length;
    array->element_size = element_size;
    array->element_type = element_type;
    array->elements_are_references = references ? 1 : 0;
    return array;
}

/* reserved[0]==0 denotes a vector. Shaped arrays append pairs of lower bound
 * and length after their aligned payload, keeping vectors' ABI/footprint intact. */
static int32_t *array_shape(DndArray *array) {
    size_t bytes=(size_t)array->length*array->element_size;
    return (int32_t*)(void*)(array->data+((bytes+3u)&~(size_t)3u));
}
int32_t dnd_array_rank(DndArray *array) {
    if(!array){dnd_exception_throw(DND_EXCEPTION_NULL_REFERENCE,"Array is null.");return 0;}
    return array->reserved[0]?array->reserved[0]:1;
}
DndArray *dnd_managed_array_new_shaped(DndManagedHeap *heap,uint32_t rank,const int32_t *dimensions,bool bounds,uint32_t element_size,const DndType *element_type,bool references) {
    if(!rank||rank>32||!dimensions||!element_size||(references&&element_size!=sizeof(DndObject*))) {
        dnd_exception_throw(DND_EXCEPTION_ARGUMENT,"Invalid array shape or element layout.");return NULL;
    }
    uint64_t length=1;
    for(uint32_t i=0;i<rank;i++){
        int32_t size=dimensions[bounds?i*2+1:i];int32_t lower=bounds?dimensions[i*2]:0;
        if(size<0){dnd_exception_throw(DND_EXCEPTION_OVERFLOW,"Negative array length.");return NULL;}
        if(size>0&&(int64_t)lower+size-1>INT32_MAX){dnd_exception_throw(DND_EXCEPTION_ARGUMENT,"Array upper bound overflow.");return NULL;}
        length*=(uint32_t)size;if(length>INT32_MAX){dnd_exception_throw(DND_EXCEPTION_OUT_OF_MEMORY,"Array size overflow.");return NULL;}
    }
    uint64_t bytes=(length*element_size+3u)&~UINT64_C(3);uint64_t total=sizeof(DndArray)+bytes+rank*8u;
    if(total>UINT32_MAX-7u||total>SIZE_MAX){dnd_exception_throw(DND_EXCEPTION_OUT_OF_MEMORY,"Array size overflow.");return NULL;}
    DndArray *array=(DndArray*)allocate(heap,&DND_TYPE_ARRAY,(size_t)total);if(!array)return NULL;
    array->length=(uint32_t)length;array->element_size=element_size;array->element_type=element_type;array->elements_are_references=references?1:0;array->reserved[0]=(uint8_t)rank;
    int32_t *shape=array_shape(array);for(uint32_t i=0;i<rank;i++){shape[i*2]=bounds?dimensions[i*2]:0;shape[i*2+1]=dimensions[bounds?i*2+1:i];}return array;
}
DndArray *dnd_array_type_test(DndObject *object, uint32_t rank, bool vector,
    uint32_t element_size, const DndType *element_type, bool references, bool throw_on_failure) {
    if (!object) return NULL;
    if (object->type == &DND_TYPE_ARRAY) {
        DndArray *array = (DndArray *)object;
        bool same_shape = (uint32_t)dnd_array_rank(array) == rank &&
            (array->reserved[0] == 0) == vector;
        bool same_element = array->element_size == element_size &&
            (array->elements_are_references != 0) == references &&
            (references ? dnd_type_is_assignable_from(element_type, array->element_type) :
                element_type == array->element_type);
        if (same_shape && same_element) return array;
    }
    if (throw_on_failure) dnd_exception_throw(DND_EXCEPTION_INVALID_CAST, "Invalid array cast.");
    return NULL;
}

/* Array.Clone is shallow: copy the element layout, payload and shape, but
 * allocate a fresh object header so identity and GC state remain independent. */
DndArray *dnd_array_clone(DndManagedHeap *heap, DndArray *source) {
    if (!source) {
        dnd_exception_throw(DND_EXCEPTION_NULL_REFERENCE, "Array is null.");
        return NULL;
    }
    size_t payload = (size_t)source->length * source->element_size;
    if (source->reserved[0])
        payload = ((payload + 3u) & ~(size_t)3u) + source->reserved[0] * 8u;
    size_t bytes = sizeof(DndArray) + payload;
    DndObject *root = (DndObject *)source;
    DndObject **slots[] = { &root };
    /* This root lives for one synchronous allocation, like the other native
     * array helpers. Use the active frame stack rather than the persistent
     * registration list (which GCC diagnoses as an escaping local address). */
    DndGcFrame frame;
    dnd_gc_frame_push(&frame, slots, 1);
    DndArray *copy = (DndArray *)allocate(heap, &DND_TYPE_ARRAY, bytes);
    if (copy)
        memcpy((uint8_t *)copy + sizeof(DndObject),
            (uint8_t *)root + sizeof(DndObject), bytes - sizeof(DndObject));
    dnd_gc_frame_pop(&frame);
    return copy;
}

void *dnd_array_shaped_at(DndArray *array,uint32_t rank,const int32_t *indices) {
    if(!array){dnd_exception_throw(DND_EXCEPTION_NULL_REFERENCE,"Array is null.");return NULL;}
    if(!indices||rank!=(uint32_t)dnd_array_rank(array)){dnd_exception_throw(DND_EXCEPTION_ARGUMENT,"Array rank mismatch.");return NULL;}
    uint32_t offset=0;int32_t *shape=array->reserved[0]?array_shape(array):NULL;
    for(uint32_t i=0;i<rank;i++){
        int64_t index=(int64_t)indices[i]-(shape?shape[i*2]:0);uint32_t length=shape?(uint32_t)shape[i*2+1]:array->length;
        if(index<0||(uint64_t)index>=length){dnd_exception_throw(DND_EXCEPTION_INDEX_OUT_OF_RANGE,"Array index out of bounds.");return NULL;}
        offset=offset*length+(uint32_t)index;
    }
    return array->data+(size_t)offset*array->element_size;
}

void *dnd_array_shaped_reference_address(DndArray *array,uint32_t rank,const int32_t *indices,const DndType *exact_type) {
    void *address=dnd_array_shaped_at(array,rank,indices);if(!address)return NULL;
    if(!array->elements_are_references||array->element_type!=exact_type){dnd_exception_throw(DND_EXCEPTION_INVALID_CAST,"Writable array reference requires the exact element type.");return NULL;}
    return address;
}
bool dnd_array_shaped_store_ref(DndArray *array,uint32_t rank,const int32_t *indices,DndObject *value) {
    void *address=dnd_array_shaped_at(array,rank,indices);if(!address)return false;
    return dnd_array_store_ref(array,(uint32_t)(((uint8_t*)address-array->data)/array->element_size),value);
}

DndArray *dnd_managed_array_new(DndManagedHeap *heap, uint32_t length, uint32_t element_size) {
    return dnd_managed_array_new_typed(heap, length, element_size, NULL, false);
}

void *dnd_managed_array_at(DndArray *array, uint32_t index) {
    if (!array) {
        dnd_exception_throw(DND_EXCEPTION_NULL_REFERENCE, "Array is null.");
        return NULL;
    }
    if (index >= array->length) {
        dnd_exception_throw(DND_EXCEPTION_INDEX_OUT_OF_RANGE, "Array index out of range.");
        return NULL;
    }
    return array->data + (size_t)index * array->element_size;
}

void *dnd_array_element_address(DndArray *array, uint32_t index) { return dnd_managed_array_at(array, index); }

uint32_t dnd_array_length(DndArray *array) {
    if (!array) {
        dnd_exception_throw(DND_EXCEPTION_NULL_REFERENCE, "Array is null.");
        return 0;
    }
    return array->length;
}

uint64_t dnd_array_load_scalar(DndArray *array, uint32_t index, uint32_t size, bool sign_extend) {
    if (array && array->elements_are_references) {
        dnd_exception_throw(DND_EXCEPTION_INVALID_CAST, "Cannot read object references as scalar values.");
        return 0;
    }
    void *address = dnd_managed_array_at(array, index);
    if (!address || size == 0 || size > 8 || size > array->element_size) return 0;
    switch (size) {
        case 1: { uint8_t v; memcpy(&v, address, 1); return sign_extend ? (uint64_t)(int64_t)(int8_t)v : v; }
        case 2: { uint16_t v; memcpy(&v, address, 2); return sign_extend ? (uint64_t)(int64_t)(int16_t)v : v; }
        case 4: { uint32_t v; memcpy(&v, address, 4); return sign_extend ? (uint64_t)(int64_t)(int32_t)v : v; }
        case 8: { uint64_t v; memcpy(&v, address, 8); return v; }
        default: return 0;
    }
}

int32_t dnd_array_load_i32(DndArray *array, uint32_t index) {
    return (int32_t)dnd_array_load_scalar(array, index, 4u, true);
}

DndObject *dnd_array_load_ref(DndArray *array, uint32_t index) {
    if (array && !array->elements_are_references) {
        dnd_exception_throw(DND_EXCEPTION_INVALID_CAST, "Cannot read scalar values as object references.");
        return NULL;
    }
    void *address = dnd_managed_array_at(array, index);
    return address ? *(DndObject **)address : NULL;
}

bool dnd_array_store_scalar(DndArray *array, uint32_t index, uint64_t value, uint32_t size) {
    if (array && array->elements_are_references) {
        dnd_exception_throw(DND_EXCEPTION_INVALID_CAST, "Cannot overwrite object references with scalar values.");
        return false;
    }
    void *address = dnd_managed_array_at(array, index);
    if (!address || size == 0 || size > 8 || size > array->element_size) return false;
    switch (size) {
        case 1: { uint8_t v = (uint8_t)value; memcpy(address, &v, 1); break; }
        case 2: { uint16_t v = (uint16_t)value; memcpy(address, &v, 2); break; }
        case 4: { uint32_t v = (uint32_t)value; memcpy(address, &v, 4); break; }
        case 8: { uint64_t v = value; memcpy(address, &v, 8); break; }
        default: return false;
    }
    return true;
}

bool dnd_array_store_i32(DndArray *array, uint32_t index, int32_t value) {
    return dnd_array_store_scalar(array, index, (uint32_t)value, 4u);
}

bool dnd_array_store_ref(DndArray *array, uint32_t index, DndObject *value) {
    if (array && !array->elements_are_references) {
        dnd_exception_throw(DND_EXCEPTION_INVALID_CAST, "Cannot store object reference in scalar array.");
        return false;
    }
    void *address = dnd_managed_array_at(array, index);
    if (!address) return false;
    if (value && array->element_type && !dnd_type_is_assignable_from(array->element_type, value->type)) {
        dnd_exception_throw(DND_EXCEPTION_INVALID_CAST, "Array element type mismatch.");
        return false;
    }
    *(DndObject **)address = value;
    return true;
}

int64_t dnd_array_long_length(DndArray *array) { return (int64_t)dnd_array_length(array); }

static bool dnd_array_dimension_ok(DndArray *array, int32_t dimension) {
    if (!array) { dnd_exception_throw(DND_EXCEPTION_NULL_REFERENCE, "Array is null."); return false; }
    if (dimension < 0 || dimension >= dnd_array_rank(array)) { dnd_exception_throw(DND_EXCEPTION_INDEX_OUT_OF_RANGE, "Array dimension out of range."); return false; }
    return true;
}

int32_t dnd_array_get_length(DndArray *array, int32_t dimension) {
    return dnd_array_dimension_ok(array, dimension) ? (array->reserved[0]?array_shape(array)[dimension*2+1]:(int32_t)array->length) : 0;
}

int32_t dnd_array_get_lower_bound(DndArray *array, int32_t dimension) {
    return dnd_array_dimension_ok(array, dimension) && array->reserved[0]?array_shape(array)[dimension*2]:0;
}

int32_t dnd_array_get_upper_bound(DndArray *array, int32_t dimension) {
    if(!dnd_array_dimension_ok(array,dimension))return -1;
    return (int32_t)((uint32_t)dnd_array_get_lower_bound(array,dimension)+(uint32_t)dnd_array_get_length(array,dimension)-1u);
}

bool dnd_array_clear(DndArray *array, int32_t index, int32_t length) {
    if (!array) { dnd_exception_throw(DND_EXCEPTION_NULL_REFERENCE, "Array is null."); return false; }
    if (index < 0 || length < 0 || (uint32_t)index > array->length || (uint32_t)length > array->length - (uint32_t)index) {
        dnd_exception_throw(DND_EXCEPTION_ARGUMENT, "Array range out of bounds."); return false;
    }
    memset(array->data + (size_t)(uint32_t)index * array->element_size, 0, (size_t)(uint32_t)length * array->element_size);
    return true;
}

bool dnd_array_copy(DndArray *source, int32_t source_index, DndArray *destination, int32_t destination_index, int32_t length) {
    if (!source || !destination) { dnd_exception_throw(DND_EXCEPTION_ARGUMENT, "Array is null."); return false; }
    if (source_index < 0 || destination_index < 0 || length < 0 ||
        (uint32_t)source_index > source->length || (uint32_t)length > source->length - (uint32_t)source_index ||
        (uint32_t)destination_index > destination->length || (uint32_t)length > destination->length - (uint32_t)destination_index ||
        source->element_size != destination->element_size) {
        dnd_exception_throw(DND_EXCEPTION_ARGUMENT, "Array copy range or element size mismatch."); return false;
    }
    if (source->elements_are_references && destination->elements_are_references && destination->element_type) {
        for (int32_t i = 0; i < length; i++) {
            DndObject *value = *(DndObject **)(source->data + (size_t)(source_index + i) * source->element_size);
            if (value && !dnd_type_is_assignable_from(destination->element_type, value->type)) {
                dnd_exception_throw(DND_EXCEPTION_INVALID_CAST, "Array element type mismatch."); return false;
            }
        }
    } else if (source->elements_are_references != destination->elements_are_references) {
        dnd_exception_throw(DND_EXCEPTION_INVALID_CAST, "Array element type mismatch."); return false;
    }
    memmove(destination->data + (size_t)(uint32_t)destination_index * destination->element_size,
            source->data + (size_t)(uint32_t)source_index * source->element_size,
            (size_t)(uint32_t)length * source->element_size);
    return true;
}

int32_t dnd_array_index_of(DndArray *array, uint64_t value, uint32_t size, bool reference, int32_t start, int32_t count) {
    if (!array) { dnd_exception_throw(DND_EXCEPTION_ARGUMENT, "Array is null."); return -1; }
    if (start < 0 || count < 0 || (uint32_t)start > array->length || (uint32_t)count > array->length - (uint32_t)start) {
        dnd_exception_throw(DND_EXCEPTION_ARGUMENT, "Array search range out of bounds."); return -1;
    }
    if (reference) {
        DndObject *needle = (DndObject *)(uintptr_t)value;
        for (int32_t i = 0; i < count; i++)
            if (*(DndObject **)(array->data + (size_t)(start + i) * array->element_size) == needle) return start + i;
        return -1;
    }
    if (size == 0 || size > 8 || size > array->element_size) return -1;
    uint8_t needle[8] = {0};
    switch (size) {
        case 1: { uint8_t v=(uint8_t)value; memcpy(needle,&v,1); break; }
        case 2: { uint16_t v=(uint16_t)value; memcpy(needle,&v,2); break; }
        case 4: { uint32_t v=(uint32_t)value; memcpy(needle,&v,4); break; }
        case 8: { uint64_t v=value; memcpy(needle,&v,8); break; }
        default: return -1;
    }
    for (int32_t i = 0; i < count; i++)
        if (memcmp(array->data + (size_t)(start + i) * array->element_size, needle, size) == 0) return start + i;
    return -1;
}

bool dnd_type_is_assignable_from(const DndType *target, const DndType *actual) {
    if (!target || !actual) return false;
    for (const DndType *type = actual; type; type = type->base_type)
        if (type == target) return true;
    for (const DndType *type = actual; type; type = type->base_type)
        for (uint16_t i = 0; i < type->interface_count; i++)
            if (type->interfaces[i] == target) return true;
    return false;
}

DndObject *dnd_isinst(DndObject *object, const DndType *target) {
    return object && dnd_type_is_assignable_from(target, object->type) ? object : NULL;
}

bool dnd_require_object(const DndObject *object) {
    if (object) return true;
    dnd_exception_throw(DND_EXCEPTION_NULL_REFERENCE, "Object reference is null.");
    return false;
}

DndObject *dnd_cast(DndObject *object, const DndType *target) {
    if (!object) return NULL;
    if (dnd_type_is_assignable_from(target, object->type)) return object;
    dnd_exception_throw(DND_EXCEPTION_INVALID_CAST, "Invalid managed cast.");
    return NULL;
}

DndObject *dnd_box_i32(DndManagedHeap *heap, int32_t value) {
    DndBoxedInt32 *boxed = (DndBoxedInt32 *)dnd_object_new(heap, &DND_TYPE_BOXED_INT32);
    if (boxed) boxed->value = value;
    return (DndObject *)boxed;
}

int32_t dnd_unbox_i32(DndObject *object) {
    if (!object) {
        dnd_exception_throw(DND_EXCEPTION_NULL_REFERENCE, "Cannot unbox null.");
        return 0;
    }
    if (object->type != &DND_TYPE_BOXED_INT32) {
        dnd_exception_throw(DND_EXCEPTION_INVALID_CAST, "Boxed value is not System.Int32.");
        return 0;
    }
    return ((DndBoxedInt32 *)object)->value;
}

DndObject *dnd_box_scalar(DndManagedHeap *heap, const DndType *type, uint64_t value, uint32_t size) {
    if (!type || size == 0 || size > 8) { dnd_exception_throw(DND_EXCEPTION_ARGUMENT, "Unsupported scalar box size."); return NULL; }
    DndObject *object = allocate(heap, type, sizeof(DndObject) + size);
    if (!object) return NULL;
    void *payload=(uint8_t*)object+sizeof(DndObject);
    switch(size){case 1:{uint8_t v=(uint8_t)value;memcpy(payload,&v,1);break;}case 2:{uint16_t v=(uint16_t)value;memcpy(payload,&v,2);break;}case 4:{uint32_t v=(uint32_t)value;memcpy(payload,&v,4);break;}case 8:memcpy(payload,&value,8);break;default:dnd_exception_throw(DND_EXCEPTION_ARGUMENT,"Unsupported scalar size.");return NULL;}
    return object;
}

bool dnd_unbox_value(DndObject *object,const DndType *type,void *destination,uint32_t size) {
    if(!object){dnd_exception_throw(DND_EXCEPTION_NULL_REFERENCE,"Cannot unbox null.");return false;}
    if(!type||object->type!=type||!destination||size!=type->instance_size-sizeof(DndObject)) {
        dnd_exception_throw(DND_EXCEPTION_INVALID_CAST,"Boxed value has a different type.");return false;
    }
    memcpy(destination,(const unsigned char*)object+sizeof(DndObject),size);return true;
}
uint64_t dnd_unbox_scalar(DndObject *object, const DndType *type, uint32_t size) {
    uint64_t value = 0;
    if (!object) { dnd_exception_throw(DND_EXCEPTION_NULL_REFERENCE, "Cannot unbox null."); return 0; }
    if (object->type != type || size == 0 || size > 8) { dnd_exception_throw(DND_EXCEPTION_INVALID_CAST, "Boxed scalar type mismatch."); return 0; }
    const void *payload=(uint8_t*)object+sizeof(DndObject);
    switch(size){case 1:{uint8_t v;memcpy(&v,payload,1);return v;}case 2:{uint16_t v;memcpy(&v,payload,2);return v;}case 4:{uint32_t v;memcpy(&v,payload,4);return v;}case 8:memcpy(&value,payload,8);return value;default:dnd_exception_throw(DND_EXCEPTION_ARGUMENT,"Unsupported scalar size.");return 0;}
}

DndManagedMethod dnd_virtual_resolve(const DndObject *object, uint16_t slot) {
    if (!object) {
        dnd_exception_throw(DND_EXCEPTION_NULL_REFERENCE, "Virtual call target is null.");
        return NULL;
    }
    if (!object->type || slot >= object->type->vtable_count || !object->type->vtable) {
        dnd_exception_throw(DND_EXCEPTION_ARGUMENT, "Invalid virtual method slot.");
        return NULL;
    }
    return object->type->vtable[slot];
}

DndManagedMethod dnd_interface_resolve(const DndObject *object, const DndType *interface_type, uint16_t slot) {
    if (!object) {
        dnd_exception_throw(DND_EXCEPTION_NULL_REFERENCE, "Interface call target is null.");
        return NULL;
    }
    for (const DndType *type = object->type; type; type = type->base_type) {
        for (uint16_t i = 0; i < type->interface_map_count; i++) {
            const DndInterfaceEntry *entry = &type->interface_map[i];
            if (entry->interface_type == interface_type && slot < entry->method_count)
                return entry->methods[slot];
        }
    }
    dnd_exception_throw(DND_EXCEPTION_INVALID_CAST, "Interface method is not implemented.");
    return NULL;
}

DndDelegate *dnd_delegate_new(DndManagedHeap *heap, void *target, DndDelegateFn method) {
    if (!method) {
        dnd_exception_throw(DND_EXCEPTION_ARGUMENT, "Delegate method is null.");
        return NULL;
    }
    DndDelegate *delegate = (DndDelegate *)allocate(heap, &DND_TYPE_DELEGATE, sizeof(DndDelegate));
    if (delegate) {
        delegate->target = target;
        delegate->method = method;
    }
    return delegate;
}

void dnd_delegate_invoke(DndDelegate *delegate, void *argument) {
    if (!delegate || !delegate->method) {
        dnd_exception_throw(DND_EXCEPTION_NULL_REFERENCE, "Delegate is null.");
        return;
    }
    delegate->method(delegate->target, argument);
}

DndDelegate *dnd_managed_delegate_new(DndManagedHeap *heap, DndObject *target, DndManagedMethod method, bool has_target) {
    if (!method) { dnd_exception_throw(DND_EXCEPTION_ARGUMENT, "Delegate method is null."); return NULL; }
    DndDelegate *delegate = (DndDelegate *)allocate(heap, &DND_TYPE_DELEGATE, sizeof(DndDelegate));
    if (!delegate) return NULL;
    delegate->target = target; delegate->managed_method = method; delegate->managed_has_target = has_target ? 1 : 0;
    return delegate;
}

intptr_t dnd_managed_delegate_invoke(DndDelegate *delegate, intptr_t *arguments, uint16_t argument_count) {
    if (!delegate || !delegate->managed_method) { dnd_exception_throw(DND_EXCEPTION_NULL_REFERENCE, "Managed delegate is null."); return 0; }
    if (!delegate->managed_has_target) return delegate->managed_method(arguments);
    intptr_t call_args[argument_count + 1u]; call_args[0] = (intptr_t)delegate->target;
    for (uint16_t i=0;i<argument_count;i++) call_args[i+1u]=arguments[i];
    return delegate->managed_method(call_args);
}

void dnd_roots_init(DndRootSet *roots, DndObject ***storage, size_t capacity) {
    roots->slots = storage;
    roots->count = 0;
    roots->capacity = capacity;
}

bool dnd_root_add(DndRootSet *roots, DndObject **slot) {
    if (!roots || !slot || roots->count == roots->capacity) return false;
    roots->slots[roots->count++] = slot;
    return true;
}

bool dnd_gc_register_roots(DndGcRootRegistration *registration, const DndRootSet *roots) {
    if (!registration || !roots || registration->registered) return false;
    registration->roots = roots;
    registration->next = registered_roots;
    registration->registered = true;
    registered_roots = registration;
    return true;
}

void dnd_gc_unregister_roots(DndGcRootRegistration *registration) {
    if (!registration || !registration->registered) return;
    DndGcRootRegistration **entry = &registered_roots;
    while (*entry && *entry != registration) entry = &(*entry)->next;
    if (*entry == registration) *entry = registration->next;
    registration->registered = false;
    registration->roots = NULL;
    registration->next = NULL;
}

bool dnd_context_register(DndExecutionContext *context) {
    /* A context whose frames are currently active must not be registered as
       suspended. In particular, a running context's frame stack will change
       while the collector traverses it. */
    if (!context || context->registered) return false;
    for (DndGcFrame *active = gc_frames; active; active = active->previous)
        for (DndGcFrame *saved = context->gc_frames; saved; saved = saved->previous)
            if (active == saved) return false;
    context->next_registered = registered_contexts;
    context->registered = true;
    registered_contexts = context;
    return true;
}

void dnd_context_unregister(DndExecutionContext *context) {
    if (!context || !context->registered) return;
    DndExecutionContext **cursor = &registered_contexts;
    while (*cursor && *cursor != context) cursor = &(*cursor)->next_registered;
    if (*cursor == context) *cursor = context->next_registered;
    context->next_registered = NULL;
    context->registered = false;
}

bool dnd_context_switch(DndExecutionContext *from, DndExecutionContext *to) {
    /* A live exception handler may longjmp into the wrong context. */
    if (!from || !to || from == to || eh_frames) return false;
    from->gc_frames = gc_frames;
    from->exception_object = exception_object;
    from->exception_text = exception_text;
    from->exception_kind = exception_kind;
    from->exception_pending = exception_is_pending;
    gc_frames = to->gc_frames;
    exception_object = to->exception_object;
    exception_text = to->exception_text;
    exception_kind = to->exception_kind;
    exception_is_pending = to->exception_pending;
    return true;
}

void dnd_gc_frame_push(DndGcFrame *frame, DndObject ***slots, size_t count) {
    dnd_gc_frame_push_compact(frame, slots, count, NULL, 0);
}

void dnd_gc_frame_push_compact(DndGcFrame *frame, DndObject ***slots, size_t count,
                               const volatile intptr_t *references, size_t reference_count) {
    frame->slots = slots;
    frame->count = count;
    frame->references = references;
    frame->reference_count = reference_count;
    frame->previous = gc_frames;
    gc_frames = frame;
}

void dnd_gc_frame_pop(DndGcFrame *frame) {
    if (gc_frames == frame) gc_frames = frame->previous;
}

/* Marking uses the existing block links: it requires neither recursion nor
   allocation, and visits each discovered object once in any graph order. */
static void mark_object(DndManagedHeap *heap, DndObject *object, DndHeapBlock **pending) {
    if (!object || !in_heap(heap, object)) return;
    DndHeapBlock *block = object_block(object);
    if (block->free || block->marked || !object->type) return;
    block->marked = 1;
    block->next = *pending;
    *pending = block;
}

/* Embedded reference slots in packed values need not have host pointer alignment. */
static DndObject *read_reference(const void *slot){DndObject *value;memcpy(&value,slot,sizeof(value));return value;}
static void scan_object_references(DndManagedHeap *heap, DndHeapBlock *block, DndHeapBlock **pending) {
    DndObject *object = block_object(block);
    const DndType *type = object->type;
    for (const DndType *current = type; current; current = current->base_type) {
        for (uint16_t i = 0; i < current->reference_count; i++) {
            uint32_t offset = current->reference_offsets[i];
            if ((size_t)offset <= block->size && sizeof(void *) <= block->size - offset)
                mark_object(heap, read_reference((uint8_t *)object + offset), pending);
        }
    }
    if (type == &DND_TYPE_ARRAY) {
        DndArray *array = (DndArray *)object;
        if (array->elements_are_references) {
            for (uint32_t i = 0; i < array->length; i++)
                mark_object(heap, read_reference(array->data + (size_t)i * array->element_size), pending);
        } else if (array->element_type && array->element_type->reference_count) {
            for (uint32_t i = 0; i < array->length; i++)
                for (uint16_t r = 0; r < array->element_type->reference_count; r++) {
                    uint32_t offset = array->element_type->reference_offsets[r];
                    if (offset >= sizeof(DndObject) &&
                        (size_t)(offset - sizeof(DndObject)) <= array->element_size &&
                        sizeof(void *) <= array->element_size - (offset - sizeof(DndObject)))
                        mark_object(heap, read_reference(array->data + (size_t)i * array->element_size + offset - sizeof(DndObject)), pending);
                }
        }
    }
}

void dnd_gc_set_stress(bool enabled) { gc_stress = enabled; }

static void mark_frames(DndManagedHeap *heap, const DndGcFrame *frame, DndHeapBlock **pending) {
    for (; frame; frame = frame->previous) {
        for (size_t i = 0; i < frame->count; ++i)
            if (frame->slots[i]) mark_object(heap, read_reference(frame->slots[i]), pending);
        for (size_t i = 0; i < frame->reference_count; ++i)
            mark_object(heap, (DndObject *)frame->references[i], pending);
    }
}

void dnd_gc_collect(DndManagedHeap *heap, const DndRootSet *roots) {
    if (!heap) return;
    heap->collections++;
    DndHeapBlock *pending = NULL;
    for (DndHeapBlock *block = first_block(heap); block; block = next_block(heap, block)) block->marked = 0;
    if (roots)
        for (size_t i = 0; i < roots->count; i++)
            if (roots->slots[i]) mark_object(heap, read_reference(roots->slots[i]), &pending);
    /* Explicitly registered roots can outlive the immediate call stack.
       Future per-thread contexts will register their root sets here. */
    for (DndGcRootRegistration *registration = registered_roots;
         registration; registration = registration->next)
        if (registration->roots)
            for (size_t i = 0; i < registration->roots->count; ++i)
                if (registration->roots->slots[i])
                    mark_object(heap, read_reference(registration->roots->slots[i]), &pending);
    /* Inactive sequential contexts retain live frames and exception objects.
       The owner must unregister them before frame storage goes out of scope.
       Concurrent mutation is NOT supported without stop-the-world locking. */
    for (DndExecutionContext *context = registered_contexts;
         context; context = context->next_registered) {
        if (context->exception_pending) mark_object(heap, context->exception_object, &pending);
        mark_frames(heap, context->gc_frames, &pending);
    }
    /* A pending managed exception is a live root during stack unwinding. */
    if (exception_is_pending) mark_object(heap, exception_object, &pending);
    mark_frames(heap, gc_frames, &pending);

    while (pending) {
        DndHeapBlock *block = pending;
        pending = block->next;
        block->next = NULL;
        scan_object_references(heap, block, &pending);
    }

    for (DndHeapBlock *block = first_block(heap); block; block = next_block(heap, block))
        if (!block->free && !block->marked) {
            block->free = 1;
            block_object(block)->type = NULL;
        }

    rebuild_free_list(heap);
}

void dnd_eh_push(DndEhFrame *frame) {
    frame->previous = eh_frames;
    frame->gc_snapshot = gc_frames;
    eh_frames = frame;
}

void dnd_eh_pop(DndEhFrame *frame) {
    if (eh_frames == frame) eh_frames = frame->previous;
}

bool dnd_exception_pending(void) { return exception_is_pending; }
DndObject *dnd_exception_object(void) { return exception_object; }
DndException *dnd_exception_new(DndManagedHeap *heap, const DndType *type, DndString *message) {
    /* The message is a managed allocation input and must survive GC stress. */
    DndObject *message_root = (DndObject *)message;
    DndObject **root_slots[] = { &message_root };
    DndGcFrame roots;
    dnd_gc_frame_push(&roots, root_slots, 1);
    DndException *exception=(DndException *)allocate(heap,type?type:&DND_TYPE_EXCEPTION,sizeof(DndException));
    if(exception) exception->message=message;
    dnd_gc_frame_pop(&roots);
    return exception;
}
DndString *dnd_exception_get_message(DndException *exception) { return exception?exception->message:NULL; }
bool dnd_exception_matches(const DndType *type) { return exception_object && type && dnd_type_is_assignable_from(type, exception_object->type); }
void dnd_exception_begin_catch(void) { exception_is_pending = false; }

void dnd_exception_clear(void) { exception_kind = DND_EXCEPTION_NONE; exception_text = NULL; exception_object = NULL; exception_is_pending = false; }

void dnd_exception_rethrow(void) {
    if (exception_kind == DND_EXCEPTION_NONE) return;
    exception_is_pending = true;
    if (!eh_frames) return;
    DndEhFrame *target = eh_frames;
    eh_frames = target->previous;
    gc_frames = target->gc_snapshot;
    longjmp(target->environment, 1);
}

void dnd_exception_rethrow_current(void) { dnd_exception_rethrow(); }

void dnd_exception_throw_object(DndObject *exception) {
    if (!exception) { dnd_exception_throw(DND_EXCEPTION_NULL_REFERENCE, "Cannot throw null."); return; }
    exception_kind = DND_EXCEPTION_ARGUMENT;
    exception_text = exception->type ? exception->type->name : "System.Exception";
    exception_object = exception;
    exception_is_pending = true;
    dnd_exception_rethrow();
}

void dnd_exception_throw(DndExceptionKind kind, const char *message) {
    exception_kind = kind;
    exception_text = message;
    const DndType *type = kind==DND_EXCEPTION_NULL_REFERENCE?&DND_TYPE_NULL_REFERENCE_EXCEPTION:
        kind==DND_EXCEPTION_INDEX_OUT_OF_RANGE?&DND_TYPE_INDEX_OUT_OF_RANGE_EXCEPTION:
        kind==DND_EXCEPTION_INVALID_CAST?&DND_TYPE_INVALID_CAST_EXCEPTION:
        kind==DND_EXCEPTION_OUT_OF_MEMORY?&DND_TYPE_OUT_OF_MEMORY_EXCEPTION:
        kind==DND_EXCEPTION_ARGUMENT?&DND_TYPE_ARGUMENT_EXCEPTION:
        kind==DND_EXCEPTION_INVALID_OPERATION?&DND_TYPE_INVALID_OPERATION_EXCEPTION:
        kind==DND_EXCEPTION_IO?&DND_TYPE_IO_EXCEPTION:
        kind==DND_EXCEPTION_FILE_NOT_FOUND?&DND_TYPE_FILE_NOT_FOUND_EXCEPTION:
        kind==DND_EXCEPTION_DIRECTORY_NOT_FOUND?&DND_TYPE_DIRECTORY_NOT_FOUND_EXCEPTION:
        kind==DND_EXCEPTION_UNAUTHORIZED?&DND_TYPE_UNAUTHORIZED_EXCEPTION:
        kind==DND_EXCEPTION_DRIVE_NOT_FOUND?&DND_TYPE_DRIVE_NOT_FOUND_EXCEPTION:
        kind==DND_EXCEPTION_PATH_TOO_LONG?&DND_TYPE_PATH_TOO_LONG_EXCEPTION:
        kind==DND_EXCEPTION_ARGUMENT_NULL?&DND_TYPE_ARGUMENT_NULL_EXCEPTION:
        kind==DND_EXCEPTION_ARGUMENT_OUT_OF_RANGE?&DND_TYPE_ARGUMENT_OUT_OF_RANGE_EXCEPTION:
        kind==DND_EXCEPTION_OBJECT_DISPOSED?&DND_TYPE_OBJECT_DISPOSED_EXCEPTION:
        kind==DND_EXCEPTION_OPERATION_CANCELED?&DND_TYPE_OPERATION_CANCELED_EXCEPTION:
        kind==DND_EXCEPTION_ENCODER_FALLBACK?&DND_TYPE_ENCODER_FALLBACK_EXCEPTION:
        kind==DND_EXCEPTION_DECODER_FALLBACK?&DND_TYPE_DECODER_FALLBACK_EXCEPTION:
        kind==DND_EXCEPTION_FORMAT?&DND_TYPE_FORMAT_EXCEPTION:
        kind==DND_EXCEPTION_OVERFLOW?&DND_TYPE_OVERFLOW_EXCEPTION:
        kind==DND_EXCEPTION_ARITHMETIC?&DND_TYPE_ARITHMETIC_EXCEPTION:
        kind==DND_EXCEPTION_DIVIDE_BY_ZERO?&DND_TYPE_DIVIDE_BY_ZERO_EXCEPTION:
        kind==DND_EXCEPTION_NOT_SUPPORTED?&DND_TYPE_NOT_SUPPORTED_EXCEPTION:
        &DND_TYPE_EXCEPTION;
    unsigned slot = (unsigned)kind <= DND_EXCEPTION_DIVIDE_BY_ZERO ? (unsigned)kind : 0;
    DndException *builtin = &builtin_exceptions[slot];
    BuiltinExceptionMessage *text = &builtin_messages[slot];
    text->object.type = &DND_TYPE_STRING;
    text->object.gc = 0;
    uint32_t length = 0;
    const unsigned char *cursor = (const unsigned char *)(message ? message : "");
    while (*cursor && length + 1 < BUILTIN_MESSAGE_CAPACITY) {
        uint32_t cp = utf8_next(&cursor);
        if (cp > 0xffff) {
            if (length + 2 >= BUILTIN_MESSAGE_CAPACITY) break;
            cp -= 0x10000;
            text->chars[length++] = (uint16_t)(0xd800 + (cp >> 10));
            text->chars[length++] = (uint16_t)(0xdc00 + (cp & 1023));
        } else text->chars[length++] = (uint16_t)cp;
    }
    text->length = length;
    text->chars[length] = 0;
    builtin->object.type = type;
    builtin->message = (DndString *)text;
    exception_object = (DndObject *)builtin;
    exception_is_pending = true;
    dnd_exception_rethrow();
}
DndExceptionKind dnd_exception_kind(void) { return exception_kind; }
const char *dnd_exception_message(void) { return exception_text ? exception_text : ""; }
