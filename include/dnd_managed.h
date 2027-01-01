#ifndef DND_MANAGED_H
#define DND_MANAGED_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#if defined(__GNUC__)
#define DND_COLD __attribute__((cold,noinline))
#else
#define DND_COLD
#endif
#if defined(__GNUC__) && defined(__OPTIMIZE__) && !defined(__NO_INLINE__)
#define DND_FAST_INLINE static inline __attribute__((always_inline))
#else
#define DND_FAST_INLINE static inline
#endif

/* Managed execution uses IEEE subnormals. libogc's native default sets NI. */
static inline uint64_t dnd_managed_fp_enter(void) {
#if defined(__powerpc__) || defined(__PPC__)
    union {double value;uint64_t bits;} saved,ieee;
    __asm__ volatile("mffs %0":"=f"(saved.value)::"memory");
    ieee.bits=saved.bits&~UINT64_C(4);
    __asm__ volatile("mtfsf 255,%0"::"f"(ieee.value):"memory");
    return saved.bits;
#else
    return 0;
#endif
}
static inline void dnd_managed_fp_leave(uint64_t bits) {
#if defined(__powerpc__) || defined(__PPC__)
    union {double value;uint64_t bits;} saved;saved.bits=bits;
    __asm__ volatile("mtfsf 255,%0"::"f"(saved.value):"memory");
#else
    (void)bits;
#endif
}
#include <setjmp.h>

typedef struct DndType DndType;
typedef struct DndObject DndObject;
typedef struct DndString DndString;
typedef struct DndArray DndArray;
typedef struct DndDelegate DndDelegate;
typedef struct DndException DndException;
typedef struct DndInterfaceEntry DndInterfaceEntry;

typedef void (*DndFinalizer)(DndObject *);
typedef void (*DndDelegateFn)(void *target, void *argument);
typedef intptr_t (*DndManagedMethod)(intptr_t *arguments);

enum {
    DND_TYPE_FLAG_NONE = 0,
    DND_TYPE_FLAG_ARRAY = 1u << 0,
    DND_TYPE_FLAG_VALUE_TYPE = 1u << 1
};

struct DndInterfaceEntry {
    const DndType *interface_type;
    uint16_t method_count;
    const DndManagedMethod *methods;
};

struct DndType {
    const char *name;
    const DndType *base_type;
    uint32_t instance_size;
    uint16_t interface_count;
    const DndType *const *interfaces;
    uint16_t reference_count;
    const uint32_t *reference_offsets;
    uint16_t flags;
    uint16_t vtable_count;
    const DndManagedMethod *vtable;
    uint16_t interface_map_count;
    const DndInterfaceEntry *interface_map;
};

struct DndObject {
    const DndType *type;
    uint32_t gc;
};

struct DndString {
    DndObject object;
    uint32_t length;
    uint16_t chars[];
};

struct DndArray {
    DndObject object;
    uint32_t length;
    uint32_t element_size;
    const DndType *element_type;
    uint8_t elements_are_references;
    uint8_t reserved[3];
    _Alignas(sizeof(void *)) uint8_t data[];
};

struct DndException {
    DndObject object;
    DndString *message;
};

struct DndDelegate {
    DndObject object;
    void *target;
    DndDelegateFn method;
    DndManagedMethod managed_method;
    uint8_t managed_has_target;
};

typedef struct {
    uint8_t *start;
    size_t capacity;
    size_t used;
    void *blocks;     /* Private: first physical block, or NULL. */
    void *free_list;  /* Private: free blocks only. */
    size_t collections;
} DndManagedHeap;

typedef struct {
    size_t live_bytes;     /* Occupied spans, including headers and alignment. */
    size_t live_blocks;
    size_t hole_bytes;     /* Interior free spans, including reusable headers. */
    size_t hole_blocks;
    size_t tail_bytes;     /* Untouched/reclaimed space after the physical extent. */
} DndManagedHeapStats;

typedef struct {
    DndObject ***slots;
    size_t count;
    size_t capacity;
} DndRootSet;

typedef enum {
    DND_EXCEPTION_NONE = 0,
    DND_EXCEPTION_NULL_REFERENCE,
    DND_EXCEPTION_INDEX_OUT_OF_RANGE,
    DND_EXCEPTION_INVALID_CAST,
    DND_EXCEPTION_OUT_OF_MEMORY,
    DND_EXCEPTION_ARGUMENT,
    DND_EXCEPTION_INVALID_OPERATION,
    DND_EXCEPTION_IO,
    DND_EXCEPTION_FILE_NOT_FOUND,
    DND_EXCEPTION_DIRECTORY_NOT_FOUND,
    DND_EXCEPTION_UNAUTHORIZED,
    DND_EXCEPTION_DRIVE_NOT_FOUND,
    DND_EXCEPTION_PATH_TOO_LONG,
    DND_EXCEPTION_ARGUMENT_NULL,
    DND_EXCEPTION_ARGUMENT_OUT_OF_RANGE,
    DND_EXCEPTION_OBJECT_DISPOSED,
    DND_EXCEPTION_OPERATION_CANCELED,
    DND_EXCEPTION_ENCODER_FALLBACK,
    DND_EXCEPTION_DECODER_FALLBACK,
    DND_EXCEPTION_NOT_SUPPORTED,
    DND_EXCEPTION_FORMAT,
    DND_EXCEPTION_OVERFLOW,
    DND_EXCEPTION_ARITHMETIC,
    DND_EXCEPTION_DIVIDE_BY_ZERO
} DndExceptionKind;

extern const DndType DND_TYPE_OBJECT;
extern const DndType DND_TYPE_STRING;
extern const DndType DND_TYPE_ARRAY;
extern const DndType DND_TYPE_DELEGATE;
extern const DndType DND_TYPE_BOXED_INT32;
extern const DndType DND_TYPE_BOOLEAN;
extern const DndType DND_TYPE_BYTE;
extern const DndType DND_TYPE_SBYTE;
extern const DndType DND_TYPE_CHAR;
extern const DndType DND_TYPE_INT16;
extern const DndType DND_TYPE_UINT16;
extern const DndType DND_TYPE_UINT32;
extern const DndType DND_TYPE_INT64;
extern const DndType DND_TYPE_UINT64;
extern const DndType DND_TYPE_SINGLE;
extern const DndType DND_TYPE_DOUBLE;
extern const DndType DND_TYPE_EXCEPTION;
extern const DndType DND_TYPE_SYSTEM_EXCEPTION;
extern const DndType DND_TYPE_FORMAT_EXCEPTION;
extern const DndType DND_TYPE_ARITHMETIC_EXCEPTION;
extern const DndType DND_TYPE_DIVIDE_BY_ZERO_EXCEPTION;
extern const DndType DND_TYPE_TIMEOUT_EXCEPTION;
extern const DndType DND_TYPE_OVERFLOW_EXCEPTION;
extern const DndType DND_TYPE_PLATFORM_NOT_SUPPORTED_EXCEPTION;
extern const DndType DND_TYPE_INVALID_OPERATION_EXCEPTION;
extern const DndType DND_TYPE_OPERATION_CANCELED_EXCEPTION;
extern const DndType DND_TYPE_ENCODER_FALLBACK_EXCEPTION;
extern const DndType DND_TYPE_DECODER_FALLBACK_EXCEPTION;
extern const DndType DND_TYPE_ARGUMENT_EXCEPTION;
extern const DndType DND_TYPE_ARGUMENT_NULL_EXCEPTION;
extern const DndType DND_TYPE_ARGUMENT_OUT_OF_RANGE_EXCEPTION;
extern const DndType DND_TYPE_INDEX_OUT_OF_RANGE_EXCEPTION;
extern const DndType DND_TYPE_NULL_REFERENCE_EXCEPTION;
extern const DndType DND_TYPE_INVALID_CAST_EXCEPTION;
extern const DndType DND_TYPE_NOT_SUPPORTED_EXCEPTION;
extern const DndType DND_TYPE_KEY_NOT_FOUND_EXCEPTION;
extern const DndType DND_TYPE_OUT_OF_MEMORY_EXCEPTION;

extern const DndType DND_TYPE_IO_EXCEPTION;
extern const DndType DND_TYPE_INVALID_DATA_EXCEPTION;
extern const DndType DND_TYPE_END_OF_STREAM_EXCEPTION;
extern const DndType DND_TYPE_FILE_NOT_FOUND_EXCEPTION;
extern const DndType DND_TYPE_DIRECTORY_NOT_FOUND_EXCEPTION;
extern const DndType DND_TYPE_UNAUTHORIZED_EXCEPTION;
extern const DndType DND_TYPE_DRIVE_NOT_FOUND_EXCEPTION;
extern const DndType DND_TYPE_PATH_TOO_LONG_EXCEPTION;
extern const DndType DND_TYPE_OBJECT_DISPOSED_EXCEPTION;

void dnd_managed_heap_init(DndManagedHeap *heap, void *memory, size_t size);
/* O(blocks), no allocation or collection. Call at a serialized/quiescent point.
 * "Live" means allocated since the last sweep, not necessarily reachable.
 * A NULL heap returns zero statistics. No private header/link ABI is exposed. */
DndManagedHeapStats dnd_managed_heap_stats(const DndManagedHeap *heap);
DndObject *dnd_object_new(DndManagedHeap *heap, const DndType *type);
DndString *dnd_string_from_utf16(DndManagedHeap *heap,const uint16_t *chars,uint32_t length);
DndString *dnd_string_from_utf8(DndManagedHeap *heap, const char *text);
DndString *dnd_string_repeat(DndManagedHeap *,int,int);
DndString *dnd_string_concat(DndManagedHeap *heap, const DndString *a, const DndString *b);
DndString *dnd_string_from_i64(DndManagedHeap *heap, int64_t value);
DndString *dnd_string_from_u64(DndManagedHeap *heap, uint64_t value);
DndString *dnd_string_from_bool(DndManagedHeap *heap, bool value);
DndString *dnd_string_from_char(DndManagedHeap *heap, uint16_t value);
bool dnd_string_equals(const DndString *a, const DndString *b);
uint16_t dnd_string_char_at(const DndString *value, int32_t index);
bool dnd_string_starts_with(const DndString *value, const DndString *prefix);
bool dnd_string_ends_with(const DndString *value, const DndString *suffix);
int32_t dnd_string_index_of(const DndString *value, const DndString *needle);
DndString *dnd_string_substring_from(DndManagedHeap *,const DndString *,int32_t);
DndString *dnd_string_substring(DndManagedHeap *heap, const DndString *value, int32_t start, int32_t length);
DndArray *dnd_managed_array_new(DndManagedHeap *heap, uint32_t length, uint32_t element_size);
DndArray *dnd_managed_array_new_shaped(DndManagedHeap *heap,uint32_t rank,const int32_t *dimensions,bool bounds,uint32_t element_size,const DndType *element_type,bool references);
void *dnd_array_shaped_at(DndArray *array,uint32_t rank,const int32_t *indices);
void *dnd_array_shaped_reference_address(DndArray *array,uint32_t rank,const int32_t *indices,const DndType *exact_type);
bool dnd_array_shaped_store_ref(DndArray *array,uint32_t rank,const int32_t *indices,DndObject *value);
int32_t dnd_array_rank(DndArray *array);
DndArray *dnd_managed_array_new_typed(DndManagedHeap *heap, uint32_t length, uint32_t element_size, const DndType *element_type, bool elements_are_references);
void *dnd_managed_array_at(DndArray *array, uint32_t index);
uint32_t dnd_array_length(DndArray *array);
void *dnd_array_element_address(DndArray *array, uint32_t index);
int32_t dnd_array_load_i32(DndArray *array, uint32_t index);
uint64_t dnd_array_load_scalar(DndArray *array, uint32_t index, uint32_t size, bool sign_extend);
DndObject *dnd_array_load_ref(DndArray *array, uint32_t index);
bool dnd_array_store_i32(DndArray *array, uint32_t index, int32_t value);
bool dnd_array_store_scalar(DndArray *array, uint32_t index, uint64_t value, uint32_t size);
bool dnd_array_store_ref(DndArray *array, uint32_t index, DndObject *value);
int64_t dnd_array_long_length(DndArray *array);
int32_t dnd_array_get_length(DndArray *array, int32_t dimension);
int32_t dnd_array_get_lower_bound(DndArray *array, int32_t dimension);
int32_t dnd_array_get_upper_bound(DndArray *array, int32_t dimension);
bool dnd_array_clear(DndArray *array, int32_t index, int32_t length);
DndArray *dnd_array_type_test(DndObject *object, uint32_t rank, bool vector, uint32_t element_size, const DndType *element_type, bool references, bool throw_on_failure);
DndArray *dnd_array_clone(DndManagedHeap *heap, DndArray *source);
bool dnd_array_copy(DndArray *source, int32_t source_index, DndArray *destination, int32_t destination_index, int32_t length);
int32_t dnd_array_index_of(DndArray *array, uint64_t value, uint32_t size, bool reference, int32_t start, int32_t count);
bool dnd_type_is_assignable_from(const DndType *target, const DndType *actual);
DndObject *dnd_cast(DndObject *object, const DndType *target);
DndObject *dnd_isinst(DndObject *object, const DndType *target);
bool dnd_require_object(const DndObject *object);
DndObject *dnd_box_i32(DndManagedHeap *heap, int32_t value);
DndObject *dnd_box_scalar(DndManagedHeap *heap, const DndType *type, uint64_t value, uint32_t size);
uint64_t dnd_unbox_scalar(DndObject *object, const DndType *type, uint32_t size);
int32_t dnd_unbox_i32(DndObject *object);
bool dnd_unbox_value(DndObject *object,const DndType *type,void *destination,uint32_t size);
DndManagedMethod dnd_virtual_resolve(const DndObject *object, uint16_t slot);
DndManagedMethod dnd_interface_resolve(const DndObject *object, const DndType *interface_type, uint16_t slot);
DndDelegate *dnd_delegate_new(DndManagedHeap *heap, void *target, DndDelegateFn method);
void dnd_delegate_invoke(DndDelegate *delegate, void *argument);
DndDelegate *dnd_managed_delegate_new(DndManagedHeap *heap, DndObject *target, DndManagedMethod method, bool has_target);
intptr_t dnd_managed_delegate_invoke(DndDelegate *delegate, intptr_t *arguments, uint16_t argument_count);

void dnd_roots_init(DndRootSet *roots, DndObject ***storage, size_t capacity);
bool dnd_root_add(DndRootSet *roots, DndObject **slot);
void dnd_gc_collect(DndManagedHeap *heap, const DndRootSet *roots);
void dnd_gc_set_stress(bool enabled);
/* Optional cooperative safepoint invoked from generated AOT basic blocks.
 * Hooks must not allocate, collect or throw; they may park this registered
 * mutator while another thread performs stop-the-world GC. Disabled by default.
 * Install hooks only before managed threads are started or after all stop. */
typedef void (*DndGcSafepointHook)(void *context);
void dnd_gc_set_safepoint_hook(DndGcSafepointHook hook, void *context);
void dnd_gc_safepoint(void);
/* AOT block fast path. The execution gate protects hook publication; retain
 * the out-of-line entry point for native callers and coordinator semantics. */
extern DndGcSafepointHook dnd_gc_safepoint_hook;
DND_FAST_INLINE void dnd_gc_poll(void) {
    if (dnd_gc_safepoint_hook) dnd_gc_safepoint();
}


/* Explicit root registrations for future managed thread contexts. The runtime
 * is still single-managed-thread: registration and collection must be
 * serialized by the caller until a stop-the-world protocol is implemented.
 * A registration's root storage must outlive its registration. */
typedef struct DndGcRootRegistration {
    const DndRootSet *roots;
    struct DndGcRootRegistration *next;
    bool registered;
} DndGcRootRegistration;
bool dnd_gc_register_roots(DndGcRootRegistration *registration, const DndRootSet *roots);
void dnd_gc_unregister_roots(DndGcRootRegistration *registration);


typedef struct DndGcFrame {
    DndObject ***slots;
    size_t count;
    struct DndGcFrame *previous;
    /* SSA references are held directly, including volatile EH temporaries.
       The frame borrows both arrays until pop or exception unwinding. */
    const volatile intptr_t *references;
    size_t reference_count;
} DndGcFrame;
void dnd_gc_frame_push_compact(DndGcFrame *frame, DndObject ***slots, size_t count,
                               const volatile intptr_t *references, size_t reference_count);
void dnd_gc_frame_push(DndGcFrame *frame, DndObject ***slots, size_t count);
void dnd_gc_frame_pop(DndGcFrame *frame);

/* Sequential managed execution contexts. Switch only at quiescent boundaries,
 * with no active EH frames; NOT safe for concurrent managed threads yet. */
typedef struct DndExecutionContext {
    DndGcFrame *gc_frames;
    struct DndEhFrame *eh_frames;
    DndObject *exception_object;
    const char *exception_text;
    DndExceptionKind exception_kind;
    bool exception_pending;
    struct DndExecutionContext *next_registered;
    bool registered;
} DndExecutionContext;
bool dnd_context_switch(DndExecutionContext *from, DndExecutionContext *to);
/* Keep inactive sequential contexts visible to GC while their frames remain valid. */
bool dnd_context_register(DndExecutionContext *context);
void dnd_context_unregister(DndExecutionContext *context);
/* Execution-gate-only context handoff. Suspend roots the blocked native stack
 * and clears active globals; resume removes its registration and restores it.
 * The caller must serialize all managed execution for the entire handoff. */
void dnd_context_suspend(DndExecutionContext *context);
void dnd_context_resume(DndExecutionContext *context);


typedef struct DndEhFrame {
    jmp_buf environment;
    struct DndEhFrame *previous;
    DndGcFrame *gc_snapshot;
} DndEhFrame;
void dnd_eh_push(DndEhFrame *frame);
void dnd_eh_pop(DndEhFrame *frame);
bool dnd_exception_pending(void);
DndObject *dnd_exception_object(void);
DndException *dnd_exception_new(DndManagedHeap *heap, const DndType *type, DndString *message);
DndString *dnd_exception_get_message(DndException *exception);
bool dnd_exception_matches(const DndType *type);
void dnd_exception_begin_catch(void);
DND_COLD void dnd_exception_rethrow(void);
void dnd_exception_rethrow_current(void);

void dnd_exception_clear(void);
DND_COLD void dnd_exception_throw(DndExceptionKind kind, const char *message);
DND_COLD void dnd_exception_throw_object(DndObject *exception);
DndExceptionKind dnd_exception_kind(void);
const char *dnd_exception_message(void);

DND_FAST_INLINE bool dnd_require_object_fast(const DndObject *object) {
    if(object)return true;
    (void)dnd_require_object(object);return false;
}
DND_FAST_INLINE uint32_t dnd_array_length_fast(DndArray *array) {
    return array?array->length:dnd_array_length(array);
}


/* Typed AOT array access. Keep checks and native stride semantics, but expose
 * the common load/store to C optimization and avoid an integer ABI round trip
 * for floating-point values. Cold cases retain the original exception order. */
DND_FAST_INLINE bool dnd_array_scalar_fast(DndArray *array,uint32_t index,uint32_t size) {
    return array&&!array->elements_are_references&&index<array->length&&size<=array->element_size;
}
#define DND_ARRAY_INTEGER_ACCESS(SUFFIX,TYPE) \
DND_FAST_INLINE TYPE dnd_array_load_##SUFFIX##_fast(DndArray *array,uint32_t index) { \
    if(dnd_array_scalar_fast(array,index,sizeof(TYPE))){TYPE value;memcpy(&value,array->data+(size_t)index*array->element_size,sizeof(value));return value;} \
    return (TYPE)dnd_array_load_scalar(array,index,sizeof(TYPE),false); \
} \
DND_FAST_INLINE bool dnd_array_store_##SUFFIX##_fast(DndArray *array,uint32_t index,TYPE value) { \
    if(dnd_array_scalar_fast(array,index,sizeof(TYPE))){memcpy(array->data+(size_t)index*array->element_size,&value,sizeof(value));return true;} \
    return dnd_array_store_scalar(array,index,value,sizeof(TYPE)); \
}
DND_ARRAY_INTEGER_ACCESS(u1,uint8_t)
DND_ARRAY_INTEGER_ACCESS(u2,uint16_t)
DND_ARRAY_INTEGER_ACCESS(u4,uint32_t)
#undef DND_ARRAY_INTEGER_ACCESS
DND_FAST_INLINE float dnd_array_load_r4_fast(DndArray *array,uint32_t index) {
    if(dnd_array_scalar_fast(array,index,4)){float value;memcpy(&value,array->data+(size_t)index*array->element_size,4);return value;}
    uint32_t bits=(uint32_t)dnd_array_load_scalar(array,index,4,false);float value;memcpy(&value,&bits,4);return value;
}
DND_FAST_INLINE double dnd_array_load_r8_fast(DndArray *array,uint32_t index) {
    if(dnd_array_scalar_fast(array,index,8)){double value;memcpy(&value,array->data+(size_t)index*array->element_size,8);return value;}
    uint64_t bits=dnd_array_load_scalar(array,index,8,false);double value;memcpy(&value,&bits,8);return value;
}
DND_FAST_INLINE bool dnd_array_store_r4_fast(DndArray *array,uint32_t index,float value) {
    if(dnd_array_scalar_fast(array,index,4)){memcpy(array->data+(size_t)index*array->element_size,&value,4);return true;}
    uint32_t bits;memcpy(&bits,&value,4);return dnd_array_store_scalar(array,index,bits,4);
}
DND_FAST_INLINE bool dnd_array_store_r8_fast(DndArray *array,uint32_t index,double value) {
    if(dnd_array_scalar_fast(array,index,8)){memcpy(array->data+(size_t)index*array->element_size,&value,8);return true;}
    uint64_t bits;memcpy(&bits,&value,8);return dnd_array_store_scalar(array,index,bits,8);
}
DND_FAST_INLINE DndObject *dnd_array_load_ref_fast(DndArray *array,uint32_t index) {
    if(array&&array->elements_are_references&&index<array->length){DndObject *value;memcpy(&value,array->data+(size_t)index*array->element_size,sizeof(value));return value;}
    return dnd_array_load_ref(array,index);
}
#endif
