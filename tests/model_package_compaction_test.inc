/* Included by model_residency_test.c to reuse its independent DNMD writer and
 * production ARAM fixture. Three differently sized payload holes exercise
 * descriptor relocation and source/cache snapshot boundaries. */
static unsigned char *compaction_package(unsigned *length,unsigned *payload) {
  unsigned base_length;unsigned char *base=fixture_package(true,&base_length);
  unsigned sizes[6],offsets[6],total=160;
  *payload=64+320+349504;
  for(unsigned i=0;i<6;i++) {
    sizes[i]=i==3?4+3*28+*payload:dnd_model_u32(base+16+i*16+8);
    offsets[i]=total;total=(total+sizes[i]+31)&~31u;
  }
  *length=total+13;
  unsigned char *p=calloc(1,*length);assert(p);memcpy(p,base,160);number(p,2,*length);
  for(unsigned i=0;i<6;i++) {
    if(i!=3)memcpy(p+offsets[i],base+dnd_model_u32(base+16+i*16+4),sizes[i]);
  }
  unsigned char *t=p+offsets[3];number(t,0,3);t+=4;
  const unsigned dimensions[3]={4,8,256},levels[3]={1,2,7},bytes[3]={64,320,349504};
  for(unsigned i=0;i<3;i++) {
    number(t,0,dimensions[i]);number(t,1,dimensions[i]);number(t,2,levels[i]);
    number(t,3,i);number(t,4,2-i);number(t,5,i&1);number(t,6,bytes[i]);
    for(unsigned j=0;j<bytes[i];j++)t[28+j]=(unsigned char)(j*17+i*31);
    t+=28+bytes[i];
  }
  memset(p+total,0xa7,13);
  for(unsigned i=0;i<6;i++) {
    unsigned char *d=p+16+i*16;number(d,1,offsets[i]);number(d,2,sizes[i]);
    number(d,3,dnd_model_hash(p+offsets[i],sizes[i]));
  }
  free(base);return p;
}
#ifdef DND_TEST_TRACK_MODEL_PEAK
/* Intercept only model.c's aligned native reservations. Include the
 * caller-owned input in that same measurement, never treating it as freed
 * just because the model has taken its own immutable copy. */
static struct { void *p; size_t bytes; } reservations[128];
static size_t live_bytes, peak_bytes;
void *dnd_test_model_aligned_alloc(size_t alignment,size_t bytes) {
  void *p=aligned_alloc(alignment,bytes);
  if(!p)return NULL;
  for(unsigned i=0;i<sizeof(reservations)/sizeof(reservations[0]);i++) {
    if(reservations[i].p)continue;
    reservations[i].p=p;reservations[i].bytes=bytes;
    live_bytes+=bytes;
    if(live_bytes>peak_bytes)peak_bytes=live_bytes;
    return p;
  }
  abort();
}
void dnd_test_model_free(void *p) {
  if(!p)return;
  for(unsigned i=0;i<sizeof(reservations)/sizeof(reservations[0]);i++) {
    if(reservations[i].p!=p)continue;
    live_bytes-=reservations[i].bytes;reservations[i].p=NULL;
    break;
  }
  free(p);
}
#endif

static void original_layout_matches(const DndModel *m,const unsigned char *p,unsigned length) {
  unsigned skin_offset=dnd_model_u32(p+16+4*16+4);
  assert(!m->package_compact && !memcmp(m->package,p,length));
  /* Skin is after the texture holes. Check the original file offset as well
   * as serialized bytes, since a reconstructed snapshot alone could pass. */
  assert(m->skins==1 && m->skin[0].data==m->package+skin_offset+8);
}

#if defined(DND_MODEL_PACKAGE_COMPACTION) && DND_MODEL_PACKAGE_COMPACTION
static void package_compaction_tests(void) {
  unsigned length,payload;unsigned char *package=compaction_package(&length,&payload);
#ifdef DND_TEST_TRACK_MODEL_PEAK
  assert(!live_bytes);peak_bytes=0;
  unsigned char *source=dnd_test_model_aligned_alloc(32,(length+31u)&~31u);
#else
  unsigned char *source=malloc(length);
#endif
  assert(source);memcpy(source,package,length);
  int a=load(source,length);
#ifdef DND_TEST_TRACK_MODEL_PEAK
  size_t original_charge=(length+63u)&~31u;
  assert(peak_bytes==live_bytes+original_charge);
  printf("Opt-in package peak with source live: %zu bytes; aligned steady: %zu bytes.\n",peak_bytes,live_bytes);
#endif
  memset(source,0,length);
#ifdef DND_TEST_TRACK_MODEL_PEAK
  dnd_test_model_free(source);
#else
  free(source);
#endif
  int b=load(package,length);DndModel *first=dnd_model_find(a,false),*second=dnd_model_find(b,false);
  assert(first->package_compact&&second->package_compact);
  unsigned compact_bytes=first->bytes;
  assert(((const unsigned *)first->package)[-8]==((length-payload+63u)&~31u));
  for(unsigned i=0;i<first->textures;i++) {
    DndTexture *t=&first->texture[i];
    assert(t->data==second->texture[i].data&&!((uintptr_t)t->data&31));
    assert(!memcmp(t->data,package+t->package_offset,t->size));
  }
  snapshot_matches(a,package,length);snapshot_matches(b,package,length);
  /* Exact original admission remains valid if a second compact allocation
   * cannot fit alongside the immutable input. The original form is retained. */
  unsigned original_bytes=compact_bytes+payload;
  int tight=dnd_model_begin_data(package,length,(int)original_bytes);assert(tight);
  DndModel *uncompacted=dnd_model_find(tight,false);
  assert(!uncompacted->package_compact&&uncompacted->bytes==original_bytes);
  original_layout_matches(uncompacted,package,length);
  snapshot_matches(tight,package,length);assert(dnd_model_dispose(tight)==0);
  int physical=dnd_model_stat(b,6);assert(dnd_model_dispose(a)==0);
  assert(dnd_model_stat(b,6)==physical);snapshot_matches(b,package,length);

  int instance=dnd_model_instance(b,2*1024*1024);assert(instance);
  float expected[6];assert(dnd_model_vertex(instance,0,1,expected)==0);
  DndArray *part=array(513);
  assert(dnd_model_unload(b)==0&&dnd_model_restore_begin(b)==0);
  for(unsigned offset=0;offset<length;) {
    unsigned bytes=length-offset;if(bytes>part->length)bytes=part->length;
    memcpy(part->data,package+offset,bytes);
    assert(dnd_model_copy(b,(int)offset,part,(int)bytes,1)==0);offset+=bytes;
  }
  assert(dnd_model_restore_end(b,1)==0&&second->package_compact&&second->bytes==compact_bytes);
  snapshot_matches(b,package,length);free(part);
  int store=backing(length);
  const int cancellation_phases[]={COMPACT_BEGIN,COMPACT_COPY,COMPACT_REBASE,PUBLISH};
  for(unsigned i=0;i<sizeof(cancellation_phases)/sizeof(cancellation_phases[0]);i++) {
    begin(b,store,0);assert(finish(b,0)==1);unsigned cold=second->bytes;
    begin(b,store,1);phase(b,cancellation_phases[i]);
    /* Convert only the first mesh: skin pointers still reference staging. */
    if(cancellation_phases[i]==COMPACT_REBASE)assert(tick(b,0)==2);
    assert(finish(b,1)==-3&&second->bytes==cold&&second->residency_offsets);
    assert(!second->package&&!second->staged&&!second->package_compact);
    begin(b,store,1);assert(finish(b,0)==1);
    assert(second->package_compact&&second->bytes==compact_bytes);
    snapshot_matches(b,package,length);
    float actual[6];assert(dnd_model_vertex(instance,0,1,actual)==0);
    assert(!memcmp(actual,expected,sizeof(actual)));
  }
  /* Restrict scratch headroom to a 32-byte DMA span after workspace admission.
   * The implementation must adapt rather than insist on its 4 KiB preference. */
  begin(b,store,0);unsigned with_workspace=second->bytes;
  /* Existing preferred scratch is already admitted here; release/retry with
   * precisely its observed workspace charge plus only 64 additional bytes. */
  assert(finish(b,1)==-3);unsigned ready_bytes=second->bytes;
  unsigned budget=second->budget;
  second->budget=ready_bytes+(with_workspace-ready_bytes)-4096+32;
  assert(dnd_model_residency_begin(b,store,0)==0);
  assert(finish(b,0)==1);second->budget=budget;
  begin(b,store,1);assert(finish(b,0)==1);snapshot_matches(b,package,length);
  assert(dnd_model_instance_dispose(instance)==0&&dnd_model_dispose(b)==0);
  assert(dnd_aram_dispose(store)==0);no_leaks();free(package);
  printf("Model package compaction: %u pixel bytes removed per resident package; exact snapshots, shared lifetime, sliced cancellation and budgets passed.\n",payload);
}
#else
static void package_compaction_tests(void) {
  unsigned length,payload;
  unsigned char *package=compaction_package(&length,&payload);
#ifdef DND_TEST_TRACK_MODEL_PEAK
  assert(!live_bytes);peak_bytes=0;
  unsigned char *source=dnd_test_model_aligned_alloc(32,(length+31u)&~31u);
#else
  unsigned char *source=malloc(length);
#endif
  assert(source);memcpy(source,package,length);
  int model=load(source,length);
  DndModel *m=dnd_model_find(model,false);
  original_layout_matches(m,package,length);
#ifdef DND_TEST_TRACK_MODEL_PEAK
  assert(peak_bytes==live_bytes);
  printf("Default package peak with source live: %zu bytes (no second package).\n",peak_bytes);
  dnd_test_model_free(source);
#else
  free(source);
#endif
  snapshot_matches(model,package,length);
  DndArray *part=array(length);memcpy(part->data,package,length);
  assert(dnd_model_unload(model)==0 && dnd_model_restore_begin(model)==0);
  assert(dnd_model_copy(model,0,part,(int)length,1)==0 && dnd_model_restore_end(model,1)==0);
  original_layout_matches(m,package,length);
  int store=backing(length);
  begin(model,store,0);assert(finish(model,0)==1);
  begin(model,store,1);assert(finish(model,0)==1);
  original_layout_matches(m,package,length);
  snapshot_matches(model,package,length);
  assert(dnd_model_dispose(model)==0 && dnd_aram_dispose(store)==0);
  no_leaks();free(part);free(package);
#ifdef DND_TEST_TRACK_MODEL_PEAK
  assert(!live_bytes);
#endif
}
#endif
