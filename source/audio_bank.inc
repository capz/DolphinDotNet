/* Echo DNB1 bank reader and serial arrangement renderer. Included after
 * audio_formats.inc, also compiled for the editor's WebAssembly preview.
 * Tables stay in the immutable input. All offsets are checked at load time. */
enum { SB_END, SB_PLAY, SB_IF, SB_SWITCH, SB_LOOP, SB_RETURN };
typedef struct SoundBankData {
  const uint8_t *sample, *graph, *var, *node, *cases, *names, *pcm;
  unsigned ns, ng, nv, nn, nc, nk, rate, channels, frames;
  DndAudioSource adx;
  int (*history)[2][2];
  unsigned checkpoint;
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
    if (!sb_named(b, sb_word(p, 0)) || t > 2 || !isfinite(f) ||
        (!t && f != 0 && f != 1) || (t == 2 && !sb_count(f)))
      return false;
  }
  for (unsigned i = first; i < first + count; i++) {
    const uint8_t *n = b->node + i * 32;
    unsigned x = sb_word(n, 1), y = sb_word(n, 2), z = sb_word(n, 3);
    switch (sb_word(n, 0)) {
    case SB_END:
      break;
    case SB_PLAY:
      if (x >= b->ns || !sb_in(y, first, count))
        return false;
      break;
    case SB_IF: {
      unsigned rhs = sb_word(n, 6);
      if (!sb_in(x, v, nv) || y > 5 || !sb_in(sb_word(n, 4), first, count) ||
          !sb_in(sb_word(n, 5), first, count) ||
          (rhs ? !sb_in(rhs - 1, v, nv) : !isfinite(sb_float(z))))
        return false;
      break;
    }
    case SB_SWITCH:
      if (!sb_in(x, v, nv) || z > 128 || y > b->nc || z > b->nc - y ||
          !sb_in(sb_word(n, 4), first, count))
        return false;
      for (unsigned j = y; j < y + z; j++)
        if (!isfinite(sb_float(sb_word(b->cases + j * 8, 0))) ||
            !sb_in(sb_word(b->cases + j * 8, 1), first, count))
          return false;
      break;
    case SB_LOOP: {
      unsigned exit = sb_word(n, 6);
      if (!sb_named(b, x) || y > 2 || (!y && z > 16777215) ||
          (y == 1 && (!sb_in(z, v, nv) || sb_word(b->var + z * 12, 1) != 2)) ||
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
  if (length < 64 || memcmp(p, "DNB1", 4) || budget < sizeof(SoundBankData))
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
  if (bytes > length || !b->ns || b->ns > 4096 || b->ng > 128 || b->nv > 4096 ||
      b->nn > 16384 || b->nc > 32768 || b->nk > 32768 ||
      bytes != 64 + 20 * b->ns + 24 * b->ng + 12 * b->nv + 32 * b->nn +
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
    unsigned cost = sizeof(*b) + b->ns * sizeof(*b->history);
    if (budget < cost)
      goto invalid;
    AudioView adx = {p + bytes, length - bytes, 0}, empty = {0};
    if (!ac_parse(&b->adx, &adx, &empty, 2, 0, budget - cost) ||
        b->adx.samples != b->frames || b->adx.channels != b->channels ||
        b->adx.rate != b->rate)
      goto invalid;
    b->history = calloc(b->ns, sizeof(*b->history));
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
    while (b->checkpoint < b->ns) {
      unsigned at = sb_word(b->sample + b->checkpoint * 20, 1) & ~31u;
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
typedef struct BankPlayer {
  const SoundBankData *bank;
  const uint8_t *graph;
  volatile float *values;
  BankLoop *loops;
  unsigned first, first_var, pc, top, direct, repeat;
  volatile unsigned current, position, serial, last_node;
  unsigned end;
  DndAudioDecoder decoder;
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
static void sb_seek(BankPlayer *s, unsigned sample) {
  const SoundBankData *b = s->bank;
  const uint8_t *r = b->sample + 20 * sample;
  s->current = sample + 1;
  s->position = sb_word(r, 1);
  s->end = sb_word(r, 2);
  s->serial++;
  if (!b->pcm) {
    dnd_audio_decoder_init(&s->decoder, &b->adx, false);
    s->decoder.state.position = s->position;
    memcpy(s->decoder.state.history, b->history[sample],
           sizeof(s->decoder.state.history));
  }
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
static bool sb_advance(BankPlayer *s, unsigned *fuel) {
  if (!s->graph) {
    if (!s->current)
      sb_seek(s, s->direct);
    else if (s->repeat)
      sb_seek(s, s->repeat - 1);
    else
      return false;
    if (s->repeat)
      s->end = sb_word(s->bank->sample + (s->repeat - 1) * 20, 2);
    return true;
  }
  while (*fuel) {
    --*fuel;
    unsigned i = s->pc;
    const uint8_t *n = s->bank->node + i * 32;
    unsigned x = sb_word(n, 1), y = sb_word(n, 2), z = sb_word(n, 3);
    switch (sb_word(n, 0)) {
    case SB_PLAY:
      s->last_node = i;
      sb_seek(s, x);
      s->pc = y;
      return true;
    case SB_IF: {
      unsigned rhs = sb_word(n, 6);
      s->pc = sb_word(n, sb_compare(sb_value(s, x), y,
                                    rhs ? sb_value(s, rhs - 1) : sb_float(z))
                             ? 4
                             : 5);
      break;
    }
    case SB_SWITCH: {
      float f = sb_value(s, x);
      s->pc = sb_word(n, 4);
      for (unsigned k = 0; k < z; k++) {
        if (!*fuel)
          return false;
        --*fuel;
        const uint8_t *c = s->bank->cases + (y + k) * 8;
        if (f == sb_float(sb_word(c, 0))) {
          s->pc = sb_word(c, 1);
          break;
        }
      }
      break;
    }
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
    case SB_RETURN: {
      if (s->top != x + 1)
        return false;
      BankLoop *l = s->loops + (x - s->first);
      const uint8_t *loop = s->bank->node + x * 32;
      unsigned test = sb_word(loop, 6);
      int count = sb_limit(s, x);
      if (l->completed < INT_MAX)
        l->completed++;
      if (l->exit || (test && sb_value(s, test - 1) != 0) ||
          (count >= 0 && l->completed >= (unsigned)count)) {
        l->active = 0;
        s->top = l->parent;
        s->pc = sb_word(loop, 5);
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
static unsigned sb_render(void *ctx, uint8_t *dst, unsigned frames) {
  BankPlayer *s = ctx;
  const SoundBankData *b = s->bank;
  unsigned made = 0, bytes = b->channels * 2, fuel = 4096;
  if (!s->output.samples)
    return 0;
  while (made < frames) {
    if (s->position == s->end && !sb_advance(s, &fuel)) {
      s->output.samples = 0;
      s->current = 0;
      break;
    }
    unsigned n = s->end - s->position;
    if (n > frames - made)
      n = frames - made;
    if (b->pcm)
      memcpy(dst + made * bytes, b->pcm + s->position * bytes, n * bytes);
    else if (dnd_audio_decode(&s->decoder, dst + made * bytes, n) != n) {
      s->output.samples = 0;
      break;
    }
    made += n;
    s->position += n;
  }
  return made;
}
static void sb_rewind(BankPlayer *s) {
  s->top = s->end = s->position = s->serial = s->current = 0;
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
  for (unsigned i = 0; i < sb_word(s->graph, 5); i++)
    s->values[i] = sb_float(sb_word(s->bank->var + (s->first_var + i) * 12, 2));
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
  unsigned type = sb_word(s->bank->var + 12 * (s->first_var + index), 1);
  if ((type == 0) != (kind == 0) || (!type && value != 0 && value != 1) ||
      (type == 2 && !sb_count(value)))
    return 0;
  s->values[index] = value;
  return 1;
}
