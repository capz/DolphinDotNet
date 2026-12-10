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
static void package_compaction_tests(void) {
  unsigned length,payload;unsigned char *package=compaction_package(&length,&payload);
  unsigned char *source=malloc(length);assert(source);memcpy(source,package,length);
  int a=load(source,length);memset(source,0,length);free(source);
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
