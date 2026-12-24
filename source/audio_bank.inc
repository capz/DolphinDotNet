/* Echo DNB1/DNB2 bank reader and serial arrangement renderer. Included after
 * audio_formats.inc, also compiled for the editor's WebAssembly preview.
 * Tables stay in the immutable input. All offsets are checked at load time. */
#ifdef GEKKO
#include <ogc/machine/processor.h>
#endif
enum {
  SB_END,
  SB_PLAY,
  SB_IF,
  SB_SWITCH,
  SB_LOOP,
  SB_RETURN,
  SB_SET,
  SB_INPUT,
  SB_ARITHMETIC,
  SB_BREAK
};
enum { SB_ADD, SB_SUBTRACT, SB_MULTIPLY, SB_DIVIDE };
enum { SB_ARITHMETIC_ERROR = 3 };
typedef struct SoundBankData {
  const uint8_t *sample, *graph, *var, *node, *cases, *names, *pcm;
  unsigned ns, ng, nv, nn, nc, nk, rate, channels, frames;
  DndAudioSource adx;
  int (*history)[2][2];
  unsigned checkpoint, histories;
  const uint8_t *defs, *options, *music, *cues, *grids;
  unsigned no, nm, nq;
} SoundBankData;

static unsigned sb_word(const uint8_t *row, unsigned n) {
  const uint8_t *p = row + n * 4;
  return (unsigned)p[0] << 24 | (unsigned)p[1] << 16 | (unsigned)p[2] << 8 |
         p[3];
}
static float sb_float(unsigned bits) {
  float f;
  memcpy(&f, &bits, 4);
  return f;
}
static const uint8_t *sb_name(const SoundBankData *b, unsigned id) {
  return b->names + 128 * id;
}
static bool sb_named(const SoundBankData *b, unsigned id) { return id < b->nk; }
static bool sb_in(unsigned i, unsigned first, unsigned count) {
  return i >= first && i - first < count;
}
static bool sb_count(float f) {
  return isfinite(f) && f >= 0 && f <= 16777215 && f == (float)(unsigned)f;
}
/* DNB2 preserves the original operand and node tables. Supplemental rows
 * hold variable identities, constraints, enum options and musical timing. */
static unsigned sb_kind(unsigned t) { return t == 2 || t == 4 ? t - 1 : t; }
static bool sb_numeric(unsigned kind) {
  return kind == 1 || kind == 3 || kind == 6;
}
static bool sb_accepts(const SoundBankData *b, unsigned i, float f) {
  unsigned t = sb_word(b->var + i * 12, 1);
  if (!isfinite(f) || (t == 0 && f != 0 && f != 1) ||
      ((t == 2 || t == 4) && !sb_count(f)) ||
      (t == 3 && !sb_count(f < 0 ? -f : f)))
    return false;
  if (!b->defs)
    return t <= 2;
  const uint8_t *d = b->defs + i * 24;
  if (t == 5)
    return sb_count(f) && f < sb_word(d, 4);
  return t <= 6 && f >= sb_float(sb_word(d, 1)) && f <= sb_float(sb_word(d, 2));
}
static bool sb_music_valid(const SoundBankData *b, unsigned row,
                           unsigned sample, const uint8_t *g) {
  if (!row)
    return true;
  if (row > b->nm)
    return false;
  const uint8_t *m = b->music + 40 * (row - 1), *r = b->sample + sample * 20;
  const uint8_t *grid = b->grids + 12 * ((g - b->graph) / 24);
  unsigned length = sb_word(r, 2) - sb_word(r, 1), entry = sb_word(m, 1),
           from = sb_word(m, 2), end = sb_word(m, 3), timing = sb_word(m, 4),
           cue = sb_word(m, 5), first = sb_word(m, 7), count = sb_word(m, 8);
  if (sb_word(m, 0) > b->nk || entry >= length || from >= end ||
      end > length - entry || timing > 3 || sb_word(m, 6) > end - from ||
      first > b->nq || count > 128 || count > b->nq - first || cue > count ||
      (timing == 3 && !cue) ||
      ((timing == 1 || timing == 2) &&
       (sb_word(grid, 0) < 1000 || sb_word(grid, 0) > 999000 ||
        !sb_word(grid, 1) || sb_word(grid, 1) > 32 ||
        sb_word(grid, 2) > INT_MAX)))
    return false;
  for (unsigned i = 0; i < count; i++) {
    const uint8_t *c = b->cues + 12 * (first + i);
    if (!sb_named(b, sb_word(c, 0)) || !sb_named(b, sb_word(c, 1)) ||
        sb_word(c, 2) >= end ||
        (timing == 3 && i + 1 == cue && sb_word(c, 2) < from))
      return false;
  }
  return true;
}
static bool sb_graph_valid(const SoundBankData *b, const uint8_t *g) {
  unsigned first = sb_word(g, 1), count = sb_word(g, 2), v = sb_word(g, 4),
           nv = sb_word(g, 5);
  if (!sb_named(b, sb_word(g, 0)) || !count || count > 512 || first > b->nn ||
      count > b->nn - first || !sb_in(sb_word(g, 3), first, count) ||
      nv > 128 || v > b->nv || nv > b->nv - v)
    return false;
  for (unsigned i = v; i < v + nv; i++) {
    const uint8_t *p = b->var + 12 * i;
    unsigned t = sb_word(p, 1);
    float f = sb_float(sb_word(p, 2));
    if (!sb_named(b, sb_word(p, 0)) || !sb_accepts(b, i, f))
      return false;
    if (b->defs) {
      const uint8_t *d = b->defs + i * 24;
      unsigned start = sb_word(d, 3), size = sb_word(d, 4);
      if (!sb_named(b, sb_word(d, 0)) || sb_word(d, 5) > b->nk ||
          start > b->no || size > 128 || size > b->no - start ||
          (t == 5) != (size != 0))
        return false;
      for (unsigned j = v; j < i; j++)
        if (sb_word(d, 0) == sb_word(b->defs + j * 24, 0))
          return false;
      for (unsigned j = start; j < start + size; j++) {
        const uint8_t *o = b->options + 8 * j;
        if (!sb_named(b, sb_word(o, 0)) || !sb_named(b, sb_word(o, 1)))
          return false;
        for (unsigned k = start; k < j; k++)
          if (sb_word(o, 0) == sb_word(b->options + 8 * k, 0))
            return false;
      }
    }
  }
  for (unsigned i = first; i < first + count; i++) {
    const uint8_t *n = b->node + i * 32;
    unsigned x = sb_word(n, 1), y = sb_word(n, 2), z = sb_word(n, 3);
    unsigned kind =
        sb_in(x, v, nv) ? sb_kind(sb_word(b->var + x * 12, 1)) : UINT_MAX;
    switch (sb_word(n, 0)) {
    case SB_SET:
      if (!b->defs || kind == UINT_MAX || !sb_accepts(b, x, sb_float(y)) ||
          !sb_in(z, first, count))
        return false;
      break;
    case SB_ARITHMETIC: {
      // A, operator, literal Y, Next, optional Y variable (index + 1).
      unsigned rhs = sb_word(n, 5);
      if (!b->defs || !sb_numeric(kind) || y > SB_DIVIDE ||
          !sb_in(sb_word(n, 4), first, count))
        return false;
      if (rhs) {
        if (!sb_in(rhs - 1, v, nv) ||
            !sb_numeric(sb_kind(sb_word(b->var + (rhs - 1) * 12, 1))))
          return false;
      } else if (!isfinite(sb_float(z)) || (y == SB_DIVIDE && sb_float(z) == 0))
        return false;
      break;
    }
    case SB_INPUT:
      if (!b->defs || kind == UINT_MAX)
        return false;
      break;
    case SB_END:
      break;
    case SB_PLAY:
      if (x >= b->ns || !sb_in(y, first, count) ||
          (b->defs && !sb_music_valid(b, z, x, g)))
        return false;
      break;
    case SB_IF:
    case SB_BREAK: {
      // Break stores the parent loop and the exit target in the two
      // destination slots of an If. UINT_MAX means break unconditionally.
      unsigned target = sb_word(n, 4), rhs = sb_word(n, 6);
      if (!sb_in(target, first, count) || !sb_in(sb_word(n, 5), first, count))
        return false;
      if (sb_word(n, 0) == SB_BREAK) {
        if (!b->defs || sb_word(b->node + 32 * target, 0) != SB_LOOP)
          return false;
        if (x == UINT_MAX) {
          if (y || z || rhs)
            return false;
          break;
        }
      }
      if (kind == UINT_MAX || kind == 5 || (!kind && y > 1) || y > 5 ||
          (rhs ? !sb_in(rhs - 1, v, nv) ||
                     sb_kind(sb_word(b->var + (rhs - 1) * 12, 1)) != kind
               : !isfinite(sb_float(z))))
        return false;
      break;
    }
    case SB_SWITCH:
      if (!sb_in(x, v, nv) || kind == 6 || z > 128 || y > b->nc ||
          z > b->nc - y || !sb_in(sb_word(n, 4), first, count))
        return false;
      for (unsigned j = y; j < y + z; j++) {
        float value = sb_float(sb_word(b->cases + j * 8, 0));
        if (!isfinite(value) ||
            (b->defs && kind != 1 && !sb_accepts(b, x, value)) ||
            !sb_in(sb_word(b->cases + j * 8, 1), first, count))
          return false;
        if (b->defs)
          for (unsigned k = y; k < j; k++)
            if (value == sb_float(sb_word(b->cases + k * 8, 0)))
              return false;
      }
      break;
    case SB_LOOP: {
      unsigned exit = sb_word(n, 6);
      if (!sb_named(b, x) || y > 2 || (!y && z > 16777215) ||
          (y == 1 &&
           (!sb_in(z, v, nv) || (sb_word(b->var + z * 12, 1) != 2 &&
                                 sb_word(b->var + z * 12, 1) != 4))) ||
          !sb_in(sb_word(n, 4), first, count) ||
          !sb_in(sb_word(n, 5), first, count) ||
          (exit && (!sb_in(exit - 1, v, nv) ||
                    sb_word(b->var + (exit - 1) * 12, 1) != 0)))
        return false;
      break;
    }
    case SB_RETURN:
      if (!sb_in(x, first, count) || sb_word(b->node + 32 * x, 0) != SB_LOOP)
        return false;
      break;
    default:
      return false;
    }
  }
  return true;
}
static void sb_free(SoundBankData *b) {
  if (b) {
    free(b->history);
    free(b->adx.span);
    free(b);
  }
}
static SoundBankData *sb_parse(const uint8_t *p, unsigned length,
                               unsigned budget) {
  if (length < 64 || (memcmp(p, "DNB1", 4) && memcmp(p, "DNB2", 4)) ||
      budget < sizeof(SoundBankData))
    return NULL;
  SoundBankData *b = calloc(1, sizeof(*b));
  if (!b)
    return NULL;
  unsigned bytes = sb_word(p, 1), codec = sb_word(p, 2);
  b->rate = sb_word(p, 3);
  b->channels = sb_word(p, 4);
  b->frames = sb_word(p, 5);
  b->ns = sb_word(p, 6);
  b->ng = sb_word(p, 7);
  b->nv = sb_word(p, 8);
  b->nn = sb_word(p, 9);
  b->nc = sb_word(p, 10);
  b->nk = sb_word(p, 11);
  unsigned extra = 0;
  if (p[3] == '2') {
    b->no = sb_word(p, 12);
    b->nm = sb_word(p, 13);
    b->nq = sb_word(p, 14);
    if (b->no > 32768 || b->nm > 16384 || b->nq > 32768)
      goto invalid;
    extra = 24 * b->nv + 8 * b->no + 40 * b->nm + 12 * b->nq + 12 * b->ng;
  }
  if (bytes > length || !b->ns || b->ns > 4096 || b->ng > 128 || b->nv > 4096 ||
      b->nn > 16384 || b->nc > 32768 || b->nk > 32768 ||
      bytes != 64 + extra + 20 * b->ns + 24 * b->ng + 12 * b->nv + 32 * b->nn +
                   8 * b->nc + 128 * b->nk ||
      b->rate < 5000 || b->rate > 48000 || !b->channels || b->channels > 2 ||
      !b->frames || b->frames > INT_MAX / 4u)
    goto invalid;
  b->sample = p + 64;
  b->graph = b->sample + 20 * b->ns;
  b->var = b->graph + 24 * b->ng;
  b->node = b->var + 12 * b->nv;
  b->cases = b->node + 32 * b->nn;
  b->names = b->cases + 8 * b->nc;
  if (p[3] == '2') {
    b->defs = b->names;
    b->options = b->defs + 24 * b->nv;
    b->music = b->options + 8 * b->no;
    b->cues = b->music + 40 * b->nm;
    b->grids = b->cues + 12 * b->nq;
    b->names += extra;
  }
  for (unsigned i = 0; i < b->nk; i++) {
    const uint8_t *k = sb_name(b, i);
    if (k[0] || !k[1] || k[1] > 63)
      goto invalid;
  }
  unsigned last = 0;
  for (unsigned i = 0; i < b->ns; i++) {
    const uint8_t *r = b->sample + i * 20;
    unsigned from = sb_word(r, 1), end = sb_word(r, 2), repeat = sb_word(r, 3);
    if (!sb_named(b, sb_word(r, 0)) || from < last || from >= end ||
        end > b->frames || repeat > b->ns || sb_word(r, 4) > 3)
      goto invalid;
    if (repeat) {
      const uint8_t *inner = b->sample + 20 * (repeat - 1);
      if (sb_word(inner, 1) < from || sb_word(inner, 2) > end)
        goto invalid;
    }
    last = from;
  }
  unsigned node = 0, var = 0;
  for (unsigned i = 0; i < b->ng; i++) {
    const uint8_t *g = b->graph + i * 24;
    if (sb_word(g, 1) != node || sb_word(g, 4) != var || !sb_graph_valid(b, g))
      goto invalid;
    node += sb_word(g, 2);
    var += sb_word(g, 5);
  }
  if (node != b->nn || var != b->nv)
    goto invalid;
  if (codec == 1) {
    if (length - bytes != b->frames * 2 * b->channels)
      goto invalid;
    b->pcm = p + bytes;
  } else if (codec == 2) {
    // Adaptive seeks may land anywhere. One predictor per 256 frames
    // limits warm-up to seven ADX blocks, independent of track duration.
    b->histories = b->nm ? (b->frames + 255) / 256 : b->ns;
    unsigned cost = sizeof(*b) + b->histories * sizeof(*b->history);
    if (budget < cost)
      goto invalid;
    AudioView adx = {p + bytes, length - bytes, 0}, empty = {0};
    if (!ac_parse(&b->adx, &adx, &empty, 2, 0, budget - cost) ||
        b->adx.samples != b->frames || b->adx.channels != b->channels ||
        b->adx.rate != b->rate)
      goto invalid;
    b->history = calloc(b->histories, sizeof(*b->history));
    if (!b->history)
      goto invalid;
  } else
    goto invalid;
  return b;
invalid:
  sb_free(b);
  return NULL;
}
/* Samples are ordered by start. Remember just the histories immediately
 * before each target block, even when the start is in the middle of a block. */
static int sb_validate_step(SoundBankData *b, DndAudioDecoder *d) {
  if (b->pcm)
    return 1;
  uint8_t scratch[1024];
  unsigned limit = d->state.position + 256;
  while (d->state.position < limit && d->state.position < b->frames) {
    unsigned pos = d->state.position,
             end = limit < b->frames ? limit : b->frames;
    while (b->checkpoint < b->histories) {
      unsigned at = b->nm ? b->checkpoint * 256
                          : sb_word(b->sample + b->checkpoint * 20, 1) & ~31u;
      if (at > pos) {
        if (at < end)
          end = at;
        break;
      }
      memcpy(b->history[b->checkpoint++], d->state.history,
             sizeof(d->state.history));
    }
    if (dnd_audio_decode(d, scratch, end - pos) != end - pos)
      return -1;
  }
  return d->state.position == b->frames;
}

typedef struct {
  volatile int policy; /* -2 authored, -1 infinite, otherwise total */
  volatile unsigned completed, exit, active;
  unsigned parent;
} BankLoop;
typedef struct {
  unsigned start, repeat, end, position;
  DndAudioDecoder decoder;
} BankStream;
typedef struct BankPlayer {
  const SoundBankData *bank;
  const uint8_t *graph;
  volatile float *values;
  float staged[128];
  volatile unsigned dirty, error;
  unsigned pending, fade, mixed, staged_error;
  uint64_t clock, due;
  const uint8_t *music;
  BankStream active, tail;
  BankLoop *loops;
  unsigned first, first_var, pc, top, direct, repeat;
  volatile unsigned current, position, serial, last_node;
  DndAudioSource output;
  int token, clip, voice;
  struct BankPlayer *next;
} BankPlayer;

static float sb_value(BankPlayer *s, unsigned var) {
  return s->values[var - s->first_var];
}
static int sb_limit(BankPlayer *s, unsigned node) {
  BankLoop *l = s->loops + (node - s->first);
  int policy = l->policy;
  if (policy != -2)
    return policy;
  const uint8_t *n = s->bank->node + node * 32;
  unsigned mode = sb_word(n, 2), value = sb_word(n, 3);
  return mode == 2 ? -1 : mode == 1 ? (int)sb_value(s, value) : (int)value;
}
static bool sb_seek(const SoundBankData *b, BankStream *v, unsigned sample,
                    unsigned position) {
  v->position = position;
  if (b->pcm)
    return true;
  unsigned index = b->nm ? position / 256 : sample;
  DndAudioDecoder *d = &v->decoder;
  dnd_audio_decoder_init(d, &b->adx, false);
  d->state.position = b->nm ? index * 256 : position;
  memcpy(d->state.history, b->history[index], sizeof(d->state.history));
  uint8_t skip[128];
  while (position > d->state.position + 31) {
    if (dnd_audio_decode(d, skip, 32) != 32)
      return false;
  }
  d->state.position = position;
  return true;
}
static const uint8_t *sb_music(const SoundBankData *b, const uint8_t *n) {
  unsigned index = b->defs && n ? sb_word(n, 3) : 0;
  return index ? b->music + 40 * (index - 1) : NULL;
}
static bool sb_start(BankPlayer *s, unsigned sample, const uint8_t *node,
                     unsigned offset, unsigned fade) {
  const SoundBankData *b = s->bank;
  const uint8_t *r = b->sample + 20 * sample, *m = sb_music(b, node);
  BankStream v = {0};
  v.start = sb_word(r, 1) + (m ? sb_word(m, 1) : 0);
  v.repeat = v.start + (m ? sb_word(m, 2) : 0);
  v.end = m ? v.start + sb_word(m, 3) : sb_word(r, 2);
  if (offset >= v.end - v.start || fade > v.end - v.start ||
      !sb_seek(b, &v, sample, v.start + offset))
    return false;
  if (fade)
    s->tail = s->active;
  s->fade = fade;
  s->mixed = 0;
  s->active = v;
  s->music = m;
  s->current = sample + 1;
  s->position = v.position;
  s->serial++;
  if (node) {
    s->last_node = (unsigned)(node - b->node) / 32;
    s->pc = sb_word(node, 2);
  }
  return true;
}
static bool sb_compare(float a, unsigned op, float b) {
  switch (op) {
  case 0:
    return a == b;
  case 1:
    return a != b;
  case 2:
    return a < b;
  case 3:
    return a <= b;
  case 4:
    return a > b;
  default:
    return a >= b;
  }
}
static bool sb_condition(const BankPlayer *s, const uint8_t *n,
                         const volatile float *values) {
  unsigned rhs = sb_word(n, 6);
  float right = rhs ? values[rhs - 1 - s->first_var] : sb_float(sb_word(n, 3));
  return sb_compare(values[sb_word(n, 1) - s->first_var], sb_word(n, 2), right);
}
/* Follow only instantaneous operations. During a scheduled decision use
 * scratch values so writes and diagnostics commit together at the boundary. */
static bool sb_step(BankPlayer *s, const uint8_t *n, unsigned *pc,
                    volatile float *values, unsigned *fuel,
                    volatile unsigned *error) {
  unsigned x = sb_word(n, 1) - s->first_var, y = sb_word(n, 2),
           z = sb_word(n, 3);
  switch (sb_word(n, 0)) {
  case SB_ARITHMETIC: {
    unsigned rhs = sb_word(n, 5);
    float a = values[x], b = rhs ? values[rhs - 1 - s->first_var] : sb_float(z);
    *pc = sb_word(n, 4);
    if (y == SB_DIVIDE && b == 0) {
      *error = SB_ARITHMETIC_ERROR;
      return true;
    }
    float result;
    switch (y) {
    case SB_ADD: result = a + b; break;
    case SB_SUBTRACT: result = a - b; break;
    case SB_MULTIPLY: result = a * b; break;
    default: result = a / b; break;
    }
    if (sb_accepts(s->bank, s->first_var + x, result))
      values[x] = result;
    else
      *error = SB_ARITHMETIC_ERROR;
    return true;
  }
  case SB_SET:
    values[x] = sb_float(y);
    *pc = z;
    return true;
  case SB_IF:
    *pc = sb_word(n, sb_condition(s, n, values) ? 4 : 5);
    return true;
  case SB_SWITCH:
    *pc = sb_word(n, 4);
    for (unsigned k = 0; k < z; k++) {
      if (!*fuel)
        return false;
      --*fuel;
      const uint8_t *c = s->bank->cases + (y + k) * 8;
      if (values[x] == sb_float(sb_word(c, 0))) {
        *pc = sb_word(c, 1);
        break;
      }
    }
    return true;
  default:
    return false;
  }
}
static bool sb_advance(BankPlayer *s, unsigned *fuel) {
  if (!s->graph) {
    if (s->current && !s->repeat)
      return false;
    if (!sb_start(s, s->current ? s->repeat - 1 : s->direct, NULL, 0, 0))
      return false;
    if (s->repeat)
      s->active.end = sb_word(s->bank->sample + (s->repeat - 1) * 20, 2);
    return true;
  }
  while (*fuel) {
    --*fuel;
    unsigned i = s->pc;
    const uint8_t *n = s->bank->node + i * 32;
    unsigned x = sb_word(n, 1);
    switch (sb_word(n, 0)) {
    case SB_PLAY:
      s->dirty = 0;
      return sb_start(s, x, n, 0, 0);
    case SB_IF:
    case SB_SWITCH:
    case SB_SET:
    case SB_ARITHMETIC:
      if (!sb_step(s, n, &s->pc, s->values, fuel, &s->error))
        return false;
      break;
    case SB_LOOP: {
      BankLoop *l = s->loops + (i - s->first);
      if (l->active)
        return false;
      l->completed = 0;
      l->exit = 0;
      if (sb_limit(s, i) == 0) {
        s->pc = sb_word(n, 5);
        break;
      }
      l->parent = s->top;
      l->active = 1;
      s->top = i + 1;
      s->pc = sb_word(n, 4);
      break;
    }
    case SB_RETURN:
    case SB_BREAK: {
      bool can_break = sb_word(n, 0) == SB_BREAK;
      unsigned parent = can_break ? sb_word(n, 4) : x;
      if (s->top != parent + 1)
        return false;
      bool take_break = can_break &&
                        (x == UINT_MAX || sb_condition(s, n, s->values));
      BankLoop *l = s->loops + (parent - s->first);
      const uint8_t *loop = s->bank->node + parent * 32;
      unsigned test = sb_word(loop, 6);
      int count = sb_limit(s, parent);
      if (l->completed < INT_MAX)
        l->completed++;
      if (take_break || l->exit || (test && sb_value(s, test - 1) != 0) ||
          (count >= 0 && l->completed >= (unsigned)count)) {
        l->active = 0;
        s->top = l->parent;
        s->pc = sb_word(take_break ? n : loop, 5);
      } else
        s->pc = sb_word(loop, 4);
      break;
    }
    default:
      return false;
    }
  }
  return false;
}
// Grid positions are rounded up from an absolute rational frame count.
// Reducing the clock first avoids drift and long-session overflow.
static uint64_t sb_boundary(const BankPlayer *s) {
  const uint8_t *m = s->music;
  unsigned timing = sb_word(m, 4);
  if (!timing)
    return s->clock;
  if (timing == 3) {
    unsigned index = sb_word(m, 7) + sb_word(m, 5) - 1;
    const BankStream *v = &s->active;
    unsigned cue = v->start + sb_word(s->bank->cues + 12 * index, 2);
    return s->clock + (cue > v->position
                           ? cue - v->position
                           : v->end - v->position + cue - v->repeat);
  }
  const uint8_t *g = s->bank->grids + 12 * ((s->graph - s->bank->graph) / 24);
  uint64_t period =
      (uint64_t)s->bank->rate * 60000 * (timing == 2 ? sb_word(g, 1) : 1);
  unsigned bpm = sb_word(g, 0), origin = sb_word(g, 2);
  if (s->clock < origin)
    return origin;
  uint64_t phase = ((s->clock - origin) % period) * bpm % period;
  return s->clock + (period - phase + bpm - 1) / bpm;
}
static void sb_schedule(BankPlayer *s, unsigned *fuel) {
  unsigned pc = s->pc, previous = s->pending;
  s->dirty = s->pending = s->staged_error = 0;
  for (unsigned i = 0; i < sb_word(s->graph, 5); i++)
    s->staged[i] = s->values[i];
  while (*fuel) {
    --*fuel;
    const uint8_t *n = s->bank->node + pc * 32;
    unsigned op = sb_word(n, 0);
    if (op == SB_PLAY || op == SB_END) {
      if (pc == s->last_node) {
        bool changed = false;
        for (unsigned i = 0; i < sb_word(s->graph, 5); i++)
          changed |= s->staged[i] != s->values[i];
        if (!changed && !s->staged_error)
          return;
      }
      s->pending = pc + 1;
      if (!previous)
        s->due = sb_boundary(s);
      return;
    }
    if (!sb_step(s, n, &pc, s->staged, fuel, &s->staged_error))
      break;
  }
  s->error = 1;
}
static bool sb_commit(BankPlayer *s) {
  unsigned pc = s->pending - 1;
  const uint8_t *n = s->bank->node + pc * 32;
  s->pending = 0;
  bool end = sb_word(n, 0) == SB_END;
  if (!end && pc != s->last_node) {
    const uint8_t *m = sb_music(s->bank, n);
    unsigned group = sb_word(s->music, 0), offset = 0;
    if (group && m && group == sb_word(m, 0)) {
      if (sb_word(m, 2) != sb_word(s->music, 2) ||
          sb_word(m, 3) != sb_word(s->music, 3)) {
        s->error = 1;
        return true;
      }
      offset = s->active.position - s->active.start;
    }
    if (!sb_start(s, sb_word(n, 1), n, offset, sb_word(s->music, 6))) {
      s->error = 2;
      return true;
    }
  }
  for (unsigned i = 0; i < sb_word(s->graph, 5); i++)
    s->values[i] = s->staged[i];
  if (s->staged_error)
    s->error = s->staged_error;
  return !end;
}
static bool sb_read(const SoundBankData *b, BankStream *v, uint8_t *dst,
                    unsigned frames) {
  if (b->pcm)
    memcpy(dst, b->pcm + v->position * (2 * b->channels),
           frames * (2 * b->channels));
  else if (dnd_audio_decode(&v->decoder, dst, frames) != frames)
    return false;
  v->position += frames;
  return true;
}
static int sb_pcm(const uint8_t *p) { return (int16_t)((p[0] << 8) | p[1]); }
static bool sb_mix(BankPlayer *s, uint8_t *dst, unsigned count) {
  uint8_t tail[128 * 4];
  const SoundBankData *b = s->bank;
  if (!sb_read(b, &s->tail, tail, count))
    return false;
  // Complementary linear gains keep correlated variants at unity.
  for (unsigned i = 0; i < count; i++) {
    float gain = (float)++s->mixed / s->fade;
    for (unsigned c = 0; c < b->channels; c++) {
      unsigned at = 2 * (i * b->channels + c);
      int a = sb_pcm(tail + at), z = sb_pcm(dst + at);
      unsigned value = (uint16_t)(int)(a + (z - a) * gain);
      dst[at] = (uint8_t)(value >> 8);
      dst[at + 1] = (uint8_t)value;
    }
  }
  if (s->mixed == s->fade)
    s->fade = 0;
  return true;
}
static unsigned sb_render(void *ctx, uint8_t *dst, unsigned frames) {
  BankPlayer *s = ctx;
  const SoundBankData *b = s->bank;
  unsigned made = 0, bytes = b->channels * 2, fuel = 4096;
  if (!s->output.samples)
    return 0;
  BankStream *v = &s->active;
  while (made < frames) {
    if (v->position == v->end) {
      if (!s->music) {
        if (!sb_advance(s, &fuel)) {
          if (!fuel)
            s->error = 1;
          goto stop;
        }
      } else if (!sb_seek(b, v, s->current - 1, v->repeat))
        goto failure;
    }
    if (s->music && s->dirty && !s->fade)
      sb_schedule(s, &fuel);
    if (s->pending && s->clock >= s->due && !sb_commit(s))
      goto stop;
    unsigned n = v->end - v->position;
    if (n > frames - made)
      n = frames - made;
    if (s->pending && n > s->due - s->clock)
      n = (unsigned)(s->due - s->clock);
    if (s->fade) {
      if (s->tail.position == s->tail.end &&
          !sb_seek(b, &s->tail, 0, s->tail.repeat))
        goto failure;
      if (n > s->tail.end - s->tail.position)
        n = s->tail.end - s->tail.position;
      if (n > s->fade - s->mixed)
        n = s->fade - s->mixed;
      if (n > 128)
        n = 128;
    }
    uint8_t *out = dst + made * bytes;
    if (!sb_read(b, v, out, n) || (s->fade && !sb_mix(s, out, n)))
      goto failure;
    made += n;
    s->clock += n;
    s->position = v->position;
  }
  return made;
failure:
  s->error = 2;
stop:
  s->output.samples = 0;
  s->current = 0;
  return made;
}
static void sb_rewind(BankPlayer *s) {
  s->music = NULL;
  s->active = (BankStream){0};
  s->dirty = s->pending = s->error = s->fade = 0;
  s->clock = 0;
  s->top = s->position = s->serial = s->current = 0;
  s->output = (DndAudioSource){.channels = s->bank->channels,
                               .rate = s->bank->rate,
                               .samples = s->bank->frames,
                               .render = sb_render,
                               .context = s};
  if (!s->graph)
    return;
  s->pc = sb_word(s->graph, 3);
  for (unsigned i = 0; i < sb_word(s->graph, 2); i++)
    s->loops[i].exit = s->loops[i].completed = s->loops[i].active = 0;
}
static void sb_defaults(BankPlayer *s) {
  // AESND runs in interrupt context on a single core. Publish the entire
  // reset (at most 128 floats) together, never a partial set of defaults.
#ifdef GEKKO
  unsigned level;
  _CPU_ISR_Disable(level);
#endif
  for (unsigned i = 0; i < sb_word(s->graph, 5); i++)
    s->values[i] = sb_float(sb_word(s->bank->var + (s->first_var + i) * 12, 2));
  s->dirty = 1;
#ifdef GEKKO
  _CPU_ISR_Restore(level);
#endif
}
static BankPlayer *sb_player(const SoundBankData *b, unsigned index,
                             bool graph) {
  if (index >= (graph ? b->ng : b->ns))
    return NULL;
  const uint8_t *g = graph ? b->graph + 24 * index : NULL;
  unsigned nodes = g ? sb_word(g, 2) : 0, vars = g ? sb_word(g, 5) : 0;
  BankPlayer *s =
      calloc(1, sizeof(*s) + nodes * sizeof(BankLoop) + vars * sizeof(float));
  if (!s)
    return NULL;
  s->bank = b;
  s->graph = g;
  if (g) {
    s->first = sb_word(g, 1);
    s->first_var = sb_word(g, 4);
    s->loops = (BankLoop *)(s + 1);
    s->values = (float *)(s->loops + nodes);
    for (unsigned i = 0; i < nodes; i++)
      s->loops[i].policy = -2;
    sb_defaults(s);
  } else
    s->direct = index;
  sb_rewind(s);
  return s;
}
static int sb_set(BankPlayer *s, unsigned index, unsigned kind, float value) {
  if (!s || !s->graph || index >= sb_word(s->graph, 5) || !isfinite(value))
    return 0;
  unsigned id = s->first_var + index;
  if (sb_kind(sb_word(s->bank->var + 12 * id, 1)) != kind ||
      !sb_accepts(s->bank, id, value))
    return 0;
#ifdef GEKKO
  unsigned level;
  _CPU_ISR_Disable(level);
#endif
  if (s->values[index] != value) {
    s->values[index] = value;
    s->dirty = 1;
  }
#ifdef GEKKO
  _CPU_ISR_Restore(level);
#endif
  return 1;
}
