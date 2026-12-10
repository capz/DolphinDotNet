#include "dnd_text.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>
static bool range(DndArray *a, int offset, int count, uint32_t size) {
  if (!a) {
    dnd_exception_throw(DND_EXCEPTION_ARGUMENT_NULL, "Null buffer.");
    return false;
  }
  if (offset < 0 || count < 0) {
    dnd_exception_throw(DND_EXCEPTION_ARGUMENT_OUT_OF_RANGE, "Negative range.");
    return false;
  }
  if (a->element_size != size || (uint32_t)offset > a->length ||
      (uint32_t)count > a->length - (uint32_t)offset) {
    dnd_exception_throw(DND_EXCEPTION_ARGUMENT, "Invalid buffer range.");
    return false;
  }
  return true;
}
DndString *dnd_text_from_chars(DndManagedHeap *h, DndArray *a, int offset,
                               int count) {
  if (!range(a, offset, count, 2))
    return NULL;
  DndObject **slots[] = {(DndObject **)&a};
  DndGcFrame frame;
  dnd_gc_frame_push(&frame, slots, 1);
  DndString *s =
      dnd_string_from_utf16(h, (uint16_t *)a->data + offset, (uint32_t)count);
  dnd_gc_frame_pop(&frame);
  return s;
}
static bool invalid(bool encode) {
  dnd_exception_throw(encode ? DND_EXCEPTION_ENCODER_FALLBACK
                             : DND_EXCEPTION_DECODER_FALLBACK,
                      "Invalid text encoding sequence.");
  return true;
}
/* Both passes share the same conversion state machine, including replacement
 * consumption. The counting pass validates strict input before allocation. */
static bool encoding_available(int code) {
  if (code == 65001 || code == 1200 || code == 1201 || code == 20127 || code == 28591)
    return true;
  dnd_exception_throw(DND_EXCEPTION_NOT_SUPPORTED, "Encoding is unavailable.");
  return false;
}
static bool encode_units(const uint16_t *chars, uint32_t length, int code,
                         bool strict, uint8_t *bytes, size_t *written) {
#define PUT_BYTE(value) do { if (bytes) bytes[n] = (value); n++; } while (0)
  size_t n = 0;
  for (uint32_t i = 0; i < length; i++) {
    uint32_t cp = chars[i];
    if (cp >= 0xd800 && cp <= 0xdbff) {
      if (i + 1 < length && chars[i + 1] >= 0xdc00 &&
          chars[i + 1] <= 0xdfff) {
        cp = 0x10000 + ((cp - 0xd800) << 10) + (chars[++i] - 0xdc00);
      } else {
        if (strict) {
          invalid(true);
          return false;
        }
        cp = 0xfffd;
      }
    } else if (cp >= 0xdc00 && cp <= 0xdfff) {
      if (strict) {
        invalid(true);
        return false;
      }
      cp = 0xfffd;
    }
    if (code == 65001) {
      if (cp < 0x80)
        PUT_BYTE((uint8_t)cp);
      else if (cp < 0x800) {
        PUT_BYTE((uint8_t)(0xc0 | (cp >> 6)));
        PUT_BYTE((uint8_t)(0x80 | (cp & 63)));
      } else if (cp < 0x10000) {
        PUT_BYTE((uint8_t)(0xe0 | (cp >> 12)));
        PUT_BYTE((uint8_t)(0x80 | ((cp >> 6) & 63)));
        PUT_BYTE((uint8_t)(0x80 | (cp & 63)));
      } else {
        PUT_BYTE((uint8_t)(0xf0 | (cp >> 18)));
        PUT_BYTE((uint8_t)(0x80 | ((cp >> 12) & 63)));
        PUT_BYTE((uint8_t)(0x80 | ((cp >> 6) & 63)));
        PUT_BYTE((uint8_t)(0x80 | (cp & 63)));
      }
    } else if (code == 1200 || code == 1201) {
      uint16_t units[2];
      unsigned c = 1;
      if (cp > 0xffff) {
        cp -= 0x10000;
        units[0] = (uint16_t)(0xd800 + (cp >> 10));
        units[1] = (uint16_t)(0xdc00 + (cp & 1023));
        c = 2;
      } else
        units[0] = (uint16_t)cp;
      for (unsigned j = 0; j < c; j++) {
        PUT_BYTE((uint8_t)(code == 1200 ? units[j] : units[j] >> 8));
        PUT_BYTE((uint8_t)(code == 1200 ? units[j] >> 8 : units[j]));
      }
    } else {
      uint32_t max = code == 20127 ? 127 : 255;
      if (cp > max) {
        if (strict) {
          invalid(true);
          return false;
        }
        cp = '?';
      }
      PUT_BYTE((uint8_t)cp);
    }
  }
  *written = n;
#undef PUT_BYTE
  return true;
}
static bool decode_units(const uint8_t *p, int count, int code, bool strict,
                         uint16_t *chars, size_t *written) {
#define PUT_UNIT(value) do { if (chars) chars[n] = (value); n++; } while (0)
  size_t pos = 0, n = 0;
  while (pos < (size_t)count) {
    uint32_t cp = p[pos++];
    bool bad = false;
    if (code == 65001 && cp >= 128) {
      unsigned need = cp >= 0xc2 && cp <= 0xdf   ? 1
                      : cp >= 0xe0 && cp <= 0xef ? 2
                      : cp >= 0xf0 && cp <= 0xf4 ? 3
                                                 : 0;
      uint32_t min = need == 1 ? 0x80 : need == 2 ? 0x800 : 0x10000;
      uint8_t first = (uint8_t)cp;
      cp &= need == 1 ? 31 : need == 2 ? 15 : 7;
      if (!need)
        bad = true;
      else
        for (unsigned j = 0; j < need; j++) {
          if (pos >= (size_t)count || p[pos] < 0x80 || p[pos] > 0xbf ||
              (j == 0 && ((first == 0xe0 && p[pos] < 0xa0) ||
                          (first == 0xed && p[pos] > 0x9f) ||
                          (first == 0xf0 && p[pos] < 0x90) ||
                          (first == 0xf4 && p[pos] > 0x8f)))) {
            bad = true;
            break;
          }
          cp = (cp << 6) | (p[pos++] & 63);
        }
      if (!bad && (cp < min || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)))
        bad = true;
    } else if (code == 1200 || code == 1201) {
      if (pos >= (size_t)count)
        bad = true;
      else {
        uint32_t second = p[pos++];
        cp = code == 1200 ? cp | (second << 8) : (cp << 8) | second;
        if (cp >= 0xd800 && cp <= 0xdbff) {
          if (pos + 1 < (size_t)count) {
            uint32_t low = code == 1200 ? p[pos] | ((uint32_t)p[pos + 1] << 8)
                                        : ((uint32_t)p[pos] << 8) | p[pos + 1];
            if (low >= 0xdc00 && low <= 0xdfff) {
              cp = 0x10000 + ((cp - 0xd800) << 10) + (low - 0xdc00);
              pos += 2;
            } else
              bad = true;
          } else
            bad = true;
        } else if (cp >= 0xdc00 && cp <= 0xdfff)
          bad = true;
      }
    } else if (code == 20127 && cp > 127) {
      bad = true;
    }
    if (bad) {
      if (strict) {
        invalid(false);
        return false;
      }
      cp = code == 20127 ? '?' : 0xfffd;
    }
    if (cp <= 0xffff)
      PUT_UNIT((uint16_t)cp);
    else {
      cp -= 0x10000;
      PUT_UNIT((uint16_t)(0xd800 + (cp >> 10)));
      PUT_UNIT((uint16_t)(0xdc00 + (cp & 1023)));
    }
  }
  *written = n;
#undef PUT_UNIT
  return true;
}
DndArray *dnd_text_encode(DndManagedHeap *h, DndString *s, int code,
                          bool strict) {
  if (!s) {
    dnd_exception_throw(DND_EXCEPTION_ARGUMENT_NULL, "Null text.");
    return NULL;
  }
  if (!encoding_available(code)) return NULL;
  if (s->length > INT_MAX / 4) {
    dnd_exception_throw(DND_EXCEPTION_OUT_OF_MEMORY, "Text is too large.");
    return NULL;
  }
  size_t n;
  if (!encode_units(s->chars, s->length, code, strict, NULL, &n)) return NULL;
  DndObject **slots[] = {(DndObject **)&s};
  DndGcFrame frame;
  dnd_gc_frame_push(&frame, slots, 1);
  DndArray *a = dnd_managed_array_new_typed(h, (uint32_t)n, 1, &DND_TYPE_BYTE, false);
  if (a) encode_units(s->chars, s->length, code, strict, a->data, &n);
  dnd_gc_frame_pop(&frame);
  return a;
}
DndString *dnd_text_decode(DndManagedHeap *h, DndArray *a, int offset,
                           int count, int code, bool strict) {
  if (!range(a, offset, count, 1) || !encoding_available(code)) return NULL;
  size_t n;
  if (!decode_units(a->data + offset, count, code, strict, NULL, &n)) return NULL;
  DndObject **slots[] = {(DndObject **)&a};
  DndGcFrame frame;
  dnd_gc_frame_push(&frame, slots, 1);
  DndString *s = dnd_string_repeat(h, 0, (int)n);
  if (s) decode_units(a->data + offset, count, code, strict, s->chars, &n);
  dnd_gc_frame_pop(&frame);
  return s;
}

static bool string_range(DndString *s, int offset, int count) {
  if (!s) {
    dnd_exception_throw(DND_EXCEPTION_ARGUMENT_NULL, "Null text.");
    return false;
  }
  if (offset < 0 || count < 0 || (uint32_t)offset > s->length ||
      (uint32_t)count > s->length - (uint32_t)offset) {
    dnd_exception_throw(DND_EXCEPTION_ARGUMENT_OUT_OF_RANGE, "Invalid text range.");
    return false;
  }
  return true;
}
int dnd_text_byte_count(DndString *s, int code, bool strict) {
  if (!s) { dnd_exception_throw(DND_EXCEPTION_ARGUMENT_NULL, "Null text."); return 0; }
  if (!encoding_available(code)) return 0;
  if (s->length > INT_MAX / 4) {
    dnd_exception_throw(DND_EXCEPTION_OUT_OF_MEMORY, "Text is too large."); return 0;
  }
  size_t n;
  return encode_units(s->chars, s->length, code, strict, NULL, &n) ? (int)n : 0;
}
int dnd_text_chars_byte_count(DndArray *a, int offset, int count, int code, bool strict) {
  if (!range(a, offset, count, 2) || !encoding_available(code)) return 0;
  if (count > INT_MAX / 4) {
    dnd_exception_throw(DND_EXCEPTION_OUT_OF_MEMORY, "Text is too large."); return 0;
  }
  size_t n;
  return encode_units((uint16_t *)a->data + offset, (uint32_t)count, code, strict, NULL, &n) ? (int)n : 0;
}
DndArray *dnd_text_encode_chars(DndManagedHeap *h, DndArray *a, int offset, int count,
                                int code, bool strict) {
  int n = dnd_text_chars_byte_count(a, offset, count, code, strict);
  if (dnd_exception_pending()) return NULL;
  DndObject **slots[] = {(DndObject **)&a};
  DndGcFrame frame;
  dnd_gc_frame_push(&frame, slots, 1);
  DndArray *result = dnd_managed_array_new_typed(h, (uint32_t)n, 1, &DND_TYPE_BYTE, false);
  size_t written;
  if (result) encode_units((uint16_t *)a->data + offset, (uint32_t)count,
                            code, strict, result->data, &written);
  dnd_gc_frame_pop(&frame);
  return result;
}
int dnd_text_encode_into(DndString *s, int offset, int count, DndArray *bytes,
                         int byte_offset, int code, bool strict) {
  if (!string_range(s, offset, count) || !encoding_available(code)) return 0;
  if (count > INT_MAX / 4) {
    dnd_exception_throw(DND_EXCEPTION_OUT_OF_MEMORY, "Text is too large."); return 0;
  }
  size_t n;
  if (!encode_units(s->chars + offset, (uint32_t)count, code, strict, NULL, &n) ||
      !range(bytes, byte_offset, (int)n, 1)) return 0;
  encode_units(s->chars + offset, (uint32_t)count, code, strict,
                bytes->data + byte_offset, &n);
  return (int)n;
}
int dnd_text_char_count(DndArray *a, int offset, int count, int code, bool strict) {
  if (!range(a, offset, count, 1) || !encoding_available(code)) return 0;
  size_t n;
  return decode_units(a->data + offset, count, code, strict, NULL, &n) ? (int)n : 0;
}
DndArray *dnd_text_decode_chars(DndManagedHeap *h, DndArray *a, int offset, int count,
                                int code, bool strict) {
  int n = dnd_text_char_count(a, offset, count, code, strict);
  if (dnd_exception_pending()) return NULL;
  DndObject **slots[] = {(DndObject **)&a};
  DndGcFrame frame;
  dnd_gc_frame_push(&frame, slots, 1);
  DndArray *result = dnd_managed_array_new_typed(h, (uint32_t)n, 2, &DND_TYPE_CHAR, false);
  size_t written;
  if (result) decode_units(a->data + offset, count, code, strict,
                            (uint16_t *)result->data, &written);
  dnd_gc_frame_pop(&frame);
  return result;
}

#include "dnd_unicode_upper.h"
#include "dnd_unicode_lower.h"
static uint32_t upper(uint32_t c) {
  if(c==0x131)return c; /* Invariant/ordinal casing preserves dotless i. */
  size_t low = 0,
         high = sizeof(dnd_unicode_upper) / sizeof(dnd_unicode_upper[0]);
  while (low < high) {
    size_t mid = low + (high - low) / 2;
    if (dnd_unicode_upper[mid].from < c)
      low = mid + 1;
    else
      high = mid;
  }
  return low < sizeof(dnd_unicode_upper) / sizeof(dnd_unicode_upper[0]) &&
                 dnd_unicode_upper[low].from == c
             ? dnd_unicode_upper[low].to
             : c;
}
static int next_unit_limit(DndString *s, uint32_t *index, int *pending, bool fold,uint32_t end) {
  if (*pending >= 0) {
    int c = *pending;
    *pending = -1;
    return c;
  }
  if (*index >= end)
    return -1;
  uint32_t c = s->chars[(*index)++];
  if (fold) {
    if (c >= 0xd800 && c <= 0xdbff && *index < end &&
        s->chars[*index] >= 0xdc00 && s->chars[*index] <= 0xdfff)
      c = 0x10000 + ((c - 0xd800) << 10) + (s->chars[(*index)++] - 0xdc00);
    c = upper(c);
    if (c > 0xffff) {
      c -= 0x10000;
      *pending = (int)(0xdc00 + (c & 1023));
      c = 0xd800 + (c >> 10);
    }
  }
  return (int)c;
}
static int next_unit(DndString *s,uint32_t *index,int *pending,bool fold){return next_unit_limit(s,index,pending,fold,s->length);}
bool dnd_text_range_equal(DndString *a,int start_a,DndString *b,int start_b,int count,bool fold) {
    if(!a||!b){dnd_exception_throw(DND_EXCEPTION_ARGUMENT_NULL,"Null comparison text.");return false;}
    if(start_a<0||start_b<0||count<0||(uint32_t)start_a>a->length||(uint32_t)count>a->length-(uint32_t)start_a||(uint32_t)start_b>b->length||(uint32_t)count>b->length-(uint32_t)start_b){dnd_exception_throw(DND_EXCEPTION_ARGUMENT_OUT_OF_RANGE,"Invalid comparison range.");return false;}
    uint32_t ai=(uint32_t)start_a,bi=(uint32_t)start_b;int ap=-1,bp=-1;
    for(;;){int ac=next_unit_limit(a,&ai,&ap,fold,(uint32_t)(start_a+count)),bc=next_unit_limit(b,&bi,&bp,fold,(uint32_t)(start_b+count));if(ac!=bc)return false;if(ac<0)return true;}
}
int dnd_text_compare(DndString *a, DndString *b, bool fold) {
  if (a == b)
    return 0;
  if (!a)
    return -1;
  if (!b)
    return 1;
  uint32_t ai = 0, bi = 0;
  int ap = -1, bp = -1;
  for (;;) {
    int ac = next_unit(a, &ai, &ap, fold), bc = next_unit(b, &bi, &bp, fold);
    if (ac != bc)
      return ac < bc ? -1 : 1;
    if (ac < 0)
      return 0;
  }
}
int dnd_text_hash(DndString *s, bool fold) {
  if (!s) {
    dnd_exception_throw(DND_EXCEPTION_ARGUMENT_NULL, "Null string.");
    return 0;
  }
  uint32_t i = 0, h = 2166136261u;
  int pending = -1, c;
  while ((c = next_unit(s, &i, &pending, fold)) >= 0)
    h = (h ^ (uint32_t)c) * 16777619u;
  return (int32_t)h;
}

DndString *dnd_text_case(DndManagedHeap *heap,DndString *s,bool lowercase) {
    if(!s){dnd_exception_throw(DND_EXCEPTION_NULL_REFERENCE,"Null text.");return NULL;}
    uint16_t *units=malloc(((size_t)s->length+1)*sizeof(uint16_t));
    if(!units){dnd_exception_throw(DND_EXCEPTION_OUT_OF_MEMORY,"Casing buffer allocation failed.");return NULL;}
    uint32_t count=0;
    for(uint32_t i=0;i<s->length;i++){
        uint32_t cp=s->chars[i];
        if(cp>=0xd800&&cp<=0xdbff&&i+1<s->length&&s->chars[i+1]>=0xdc00&&s->chars[i+1]<=0xdfff){cp=0x10000+((cp-0xd800)<<10)+(s->chars[++i]-0xdc00);}
        if(lowercase){
            size_t low=0,high=sizeof(dnd_unicode_lower)/sizeof(dnd_unicode_lower[0]);
            while(low<high){size_t mid=low+(high-low)/2;if(dnd_unicode_lower[mid].from<cp)low=mid+1;else high=mid;}
            if(cp!=0x130&&low<sizeof(dnd_unicode_lower)/sizeof(dnd_unicode_lower[0])&&dnd_unicode_lower[low].from==cp)cp=dnd_unicode_lower[low].to;
        }else cp=upper(cp);
        if(cp>0xffff){cp-=0x10000;units[count++]=(uint16_t)(0xd800+(cp>>10));units[count++]=(uint16_t)(0xdc00+(cp&1023));}else units[count++]=(uint16_t)cp;
    }
    DndString *result=dnd_string_from_utf16(heap,units,count);free(units);return result;
}

int dnd_text_array_length(DndObject *value){return value&&(value->type->flags&DND_TYPE_FLAG_ARRAY)?(int)((DndArray*)value)->length:-1;}
DndObject *dnd_text_array_item(DndManagedHeap *heap,DndObject *value,int index){
    int count=dnd_text_array_length(value);if(index<0||index>=count){dnd_exception_throw(DND_EXCEPTION_ARGUMENT_OUT_OF_RANGE,"Invalid array index.");return NULL;}
    DndArray *array=(DndArray*)value;
    if(array->elements_are_references)return *(DndObject**)(array->data+(size_t)index*array->element_size);
    if(!array->element_type||array->element_type->instance_size<sizeof(DndObject)+array->element_size){dnd_exception_throw(DND_EXCEPTION_NOT_SUPPORTED,"Untyped array formatting is unavailable.");return NULL;}
    DndObject **slots[]={&value};DndGcFrame frame;dnd_gc_frame_push(&frame,slots,1);
    DndObject *box=dnd_object_new(heap,array->element_type);
    if(box)memcpy((uint8_t*)box+sizeof(DndObject),array->data+(size_t)index*array->element_size,array->element_size);
    dnd_gc_frame_pop(&frame);return box;
}

DndString *dnd_text_from_array(DndManagedHeap *heap,DndArray *chars){return chars?dnd_text_from_chars(heap,chars,0,(int)chars->length):dnd_string_from_utf8(heap,"");}
