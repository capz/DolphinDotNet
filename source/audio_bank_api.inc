/* Name resolution and lifecycle run on the application executor. The voice
 * callback only reads validated table indices and aligned 32-bit controls. */
static bool sb_match(const SoundBankData *b, unsigned id,
                     const DndString *name) {
  if (!name)
    return false;
  const uint8_t *p = sb_name(b, id);
  if (name->length != p[1])
    return false;
  for (unsigned i = 0; i < name->length; i++) {
    if (name->chars[i] != (uint16_t)((p[2 + i * 2] << 8) | p[3 + i * 2]))
      return false;
  }
  return true;
}
static int next_player = 1;
int dnd_audio_bank_open(int clip, DndString *name, int mode) {
  Clip *c = find_clip(clip);
  if (!c || !c->ready || !c->bank || mode < 0 || mode > 3 ||
      next_player == INT_MAX)
    return 0;
  const SoundBankData *b = c->bank;
  bool graph = mode == 3;
  unsigned count = graph ? b->ng : b->ns;
  for (unsigned i = 0; i < count; i++) {
    const uint8_t *row = graph ? b->graph + 24 * i : b->sample + 20 * i;
    if (!sb_match(b, sb_word(row, 0), name))
      continue;
    BankPlayer *s = sb_player(b, i, graph);
    if (!s)
      return 0;
    if (graph) {
      s->token = next_player++;
      s->clip = clip;
      s->next = c->players;
      c->players = s;
      return s->token;
    }
    if (mode == 1 || (mode == 2 && (sb_word(row, 4) & 2))) {
      s->repeat = sb_word(row, 3);
      if (!s->repeat)
        s->repeat = i + 1;
    }
    int voice = play_clip(c, 0, 0, 0, 1, 1, s);
    if (!voice)
      free(s);
    return voice;
  }
  return -1;
}
int dnd_audio_bank_command(int clip, int player, int action, DndString *key,
                           float value) {
  Clip *c = find_clip(clip);
  if (!c || !c->ready || !c->bank)
    return -1;
  BankPlayer **link = &c->players;
  while (*link && (*link)->token != player)
    link = &(*link)->next;
  BankPlayer *s = *link;
  if (!s)
    return -1;
  const SoundBankData *b = c->bank;
  if (action == 0 || action == 1 || action == 2) {
    dnd_audio_voice_stop(s->voice);
    s->voice = 0;
    if (action == 0) {
      *link = s->next;
      free(s);
      return 1;
    }
    sb_rewind(s);
    if (action == 2)
      return 1;
    s->voice = play_clip(c, 0, 0, 0, 1, 1, s);
    return s->voice;
  }
  if (action == 3) {
    sb_defaults(s);
    return 1;
  }
  if (action >= 4 && action <= 7) {
    for (unsigned i = 0; i < sb_word(s->graph, 5); i++) {
      const uint8_t *v = b->var + (i + s->first_var) * 12;
      if (!sb_match(b, sb_word(v, 0), key))
        continue;
      if (sb_kind(sb_word(v, 1)) != (unsigned)(action & 1))
        return -1;
      if (action < 6)
        return sb_set(s, i, action - 4, value);
      float f = s->values[i];
      int bits;
      memcpy(&bits, &f, 4);
      return bits;
    }
    /* This bit pattern is a NaN and cannot be an authored value. */
    return -1;
  }
  // Typed DNB2 writes use stable IDs. Resolve the enum variable on the
  // application thread before looking up its option in the same definition.
  if (action == 22)
    return (int)s->error;
  if (action >= 17 && action <= 21 && b->defs) {
    unsigned count = sb_word(s->graph, 5);
    if (action == 21) {
      if (!sb_count(value) || value >= count)
        return -1;
      unsigned i = (unsigned)value;
      const uint8_t *d = b->defs + (s->first_var + i) * 24;
      for (unsigned j = 0; j < sb_word(d, 4); j++) {
        const uint8_t *o = b->options + 8 * (sb_word(d, 3) + j);
        if (sb_match(b, sb_word(o, 0), key))
          return sb_set(s, i, 5, (float)j);
      }
      return -1;
    }
    const unsigned kinds[] = {0, 3, 6, 5};
    unsigned kind = kinds[action - 17];
    for (unsigned i = 0; i < count; i++) {
      unsigned index = s->first_var + i;
      if (!sb_match(b, sb_word(b->defs + index * 24, 0), key))
        continue;
      if (sb_kind(sb_word(b->var + index * 12, 1)) != kind)
        return -1;
      return action == 20 ? (int)i : sb_set(s, i, kind, value);
    }
    return -1;
  }
  if (action == 8)
    return (int)s->current;
  if (action == 9) {
    if (!sb_count(value))
      return -1;
    unsigned at = (unsigned)value, index = at / 64, j = at % 64;
    if (index >= b->ns)
      return -1;
    const uint8_t *p = sb_name(b, sb_word(b->sample + index * 20, 0));
    return !j ? p[1] : j > p[1] ? -1 : (p[j * 2] << 8) | p[j * 2 + 1];
  }
  for (unsigned i = 0; i < sb_word(s->graph, 2); i++) {
    const uint8_t *n = b->node + (i + s->first) * 32;
    if (sb_word(n, 0) != SB_LOOP || !sb_match(b, sb_word(n, 1), key))
      continue;
    BankLoop *l = s->loops + i;
    switch (action) {
    case 10:
      if (!sb_count(value))
        return 0;
      l->policy = (int)value;
      return 1;
    case 11:
      l->policy = -1;
      return 1;
    case 12:
      l->policy = -2;
      return 1;
    case 13:
      if (!l->active || !dnd_audio_voice_stat(s->voice))
        return 0;
      l->exit = 1;
      return 1;
    case 14:
      return l->active && dnd_audio_voice_stat(s->voice);
    case 15:
      return (int)l->completed;
    case 16:
      return sb_limit(s, s->first + i) + 1;
    default:
      return -1;
    }
  }
  return -1;
}
