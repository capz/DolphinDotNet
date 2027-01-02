__attribute__((weak)) void dnd_fs_close(int token){(void)token;assert(!"Unexpected file handle.");}
/* Decode real GX command bytes, including XF row addresses, big-endian
 * attribute indices and the padding GX consumes as NOPs. */
static unsigned list_calls,list_joints,list_copies[16];
static float list_x[16][10];
void GX_CallDispList(void *data,u32 size) {
  const unsigned char *p=data,*end=p+size;
  assert(palette_selector&&packed_normals&&!vertex_colors);
  assert(!((uintptr_t)p%32)&&size&&!(size%32)&&*p++==0x91);
  unsigned count=256*p[0]+p[1];p+=2;
  assert(count&&count%3==0&&count*list_joints<=30&&list_calls<16);
  list_copies[list_calls]=count/3;
  assert(indexed_arrays[GX_VA_NRM]==indexed_arrays[GX_VA_POS]+12);
  assert(indexed_arrays[GX_VA_TEX0]==indexed_arrays[GX_VA_POS]+16);
  for(unsigned i=0;i<count;i++){
    unsigned vertex=i%3,copy=i/3,bone=vertex==0?0:list_joints-1;
    unsigned slot=copy*list_joints+bone;
    assert(p+7<=end&&*p++==3*slot);
    for(int a=0;a<3;a++){assert(*p++==0);assert(*p++==vertex);}
    assert(fabsf(palette_normals[slot][2][2]-64.f/127.f)<.00001f);
    if(vertex==1)list_x[list_calls][copy]=palette_positions[slot][0][3];
  }
  while(p<end)assert(*p++==0);
  list_calls++;
}

static void rigid_checks(DndArray *camera,DndTexture *texture,unsigned joints,unsigned copies,
                         int budget,bool blended) {
  unsigned char data[3*32]={0},indices[]={0,0,0,1,0,2},binds[10*68]={0};
  DndNode nodes[10]={0};
  for(unsigned j=0;j<joints;j++){
    nodes[j].parent=-1;nodes[j].rest.q[3]=1;nodes[j].rest.t[0]=2;
    for(int k=0;k<3;k++)nodes[j].rest.s[k]=1;
    unsigned char *p=binds+68*j;
    p[3]=(unsigned char)j;
    for(int k=0;k<16;k+=5){p[4+4*k]=0x3f;p[5+4*k]=0x80;}
    p[4+4*12]=0xbf;p[5+4*12]=0x80; /* inverse bind translation -1 */
  }
  for(unsigned i=0;i<3;i++){
    unsigned char *v=data+32*i;
    v[14]=127;v[24+i]=i?joints-1:0;v[28+i]=255;
  }
  DndSkin skin={.count=(int)joints,.data=binds};
  DndMesh mesh={.vertices=3,.indices=3,.index=indices,.data=data,.stride=32,
                .small_indices=true,.uniform_color=true,.unit_normals=true,.color={1,1,1,1}};
  DndMaterial mat={.color={1,1,1,1},.mode=blended?4:0};
  DndModel model={.token=101,.ready=true,.refs=1,.budget=65536,.nodes=joints,.node=nodes,.skins=1,
                  .skin=&skin,.meshes=1,.mesh=&mesh,.materials=1,.material=&mat,.textures=1,.texture=texture};
  assert(!dnd_models[0]);dnd_models[0]=&model;
  int cpu=dnd_model_instance(model.token,8192);assert(cpu);
  assert(!dnd_model_prepare_rigid_skin(model.token,budget));
  assert(!dnd_model_instance_dispose(cpu));
  data[28]=128;data[29]=127;
  assert(!dnd_model_prepare_rigid_skin(model.token,budget));data[28]=255;data[29]=0;
  skin.count=0;assert(!dnd_model_prepare_rigid_skin(model.token,budget));
  skin.count=11;assert(!dnd_model_prepare_rigid_skin(model.token,budget));skin.count=(int)joints;
  assert(!dnd_model_prepare_rigid_skin(model.token,95)&&!model.rigid&&!model.bytes);
  assert(dnd_model_prepare_rigid_skin(model.token,budget)==(int)joints);
  unsigned bytes=model.bytes;
  assert(bytes<= (unsigned)budget&&model.rigid->bytes==bytes&&dnd_model_stat(model.token,11)==(int)copies);
  assert(dnd_model_prepare_rigid_skin(model.token,budget)==(int)joints&&model.bytes==bytes);

  unsigned n=copies+1;
  DndArray *tokens=calloc(1,sizeof(*tokens)+n*sizeof(int));
  DndArray *worlds=calloc(1,sizeof(*worlds)+n*sizeof(DndArray*));
  DndArray *offset=identity();assert(tokens&&worlds);
  tokens->length=worlds->length=n;tokens->element_size=4;
  worlds->element_size=sizeof(DndArray*);worlds->elements_are_references=1;
  int *ids=(int*)tokens->data;
  DndArray **matrices=(DndArray**)worlds->data;
  offset->length=10;
  DndPose *pose=(DndPose*)offset->data;
  *pose=(DndPose){.q={0,0,0,1},.s={1,1,1}};
  for(unsigned i=0;i<n;i++){
    matrices[i]=identity();float *world=(float*)matrices[i]->data;
    world[12]=10*i;world[14]=-(float)i;
    ids[i]=dnd_model_instance(model.token,8192);
    DndInstance *in=dnd_instance_find(ids[i]);assert(in&&!in->vertices&&!in->workspace);
    pose->t[0]=(float)i;
    assert(!dnd_model_node_offset(ids[i],joints-1,offset));
    float vertex[6];
    assert(!dnd_model_vertex(ids[i],0,1,vertex)&&vertex[0]==1+i&&vertex[5]==1);
    dnd_model_drop_vertices(in);
    DndSkinPrepareProgress progress={0};
    assert(dnd_model_skin_prepare_step(in,&progress,1)==1&&!in->vertices&&!in->workspace);
  }
  list_joints=joints;list_calls=0;
  assert(!dnd_model_frame_begin(camera,camera));
  size_t before=allocations;
  matrices[n-1]->length=15;
  assert(dnd_model_draw_rigid_models(tokens,worlds,n)<0&&!list_calls);matrices[n-1]->length=16;
  assert(!dnd_model_draw_rigid_models(tokens,worlds,n));
  assert(list_calls==2&&list_copies[0]==copies&&list_copies[1]==1);
  for(unsigned i=0;i<copies;i++)assert(list_x[0][i]==1+11*(blended?1:i));
  assert(list_x[1][0]==1+11*(blended?0:copies));
  assert(!dnd_model_draw(ids[0],matrices[0])&&list_calls==3&&list_copies[2]==1);
  if(copies==2){
    ((float*)matrices[1]->data)[0]=-1;
    assert(!dnd_model_draw_rigid_models(tokens,worlds,2)&&list_calls==5);
    assert(list_copies[3]==1&&list_copies[4]==1&&state.cull==GX_CULL_FRONT);
    ((float*)matrices[1]->data)[0]=1;
    dnd_instance_find(ids[1])->tint_rgba=0xff0000ff;
    assert(!dnd_model_draw_rigid_models(tokens,worlds,3)&&list_calls==7);
    assert(list_copies[5]==2&&list_x[5][1]==23&&list_copies[6]==1);
  }
  assert(allocations==before);
  assert(!dnd_model_frame_end());
  /* A half turn around Z reflects the inverse-bind translation before the
   * joint translation, then the camera shifts the result by another four. */
  pose->t[0]=0;pose->q[2]=1;pose->q[3]=0;
  assert(!dnd_model_node_offset(ids[0],joints-1,offset));
  DndArray *view=identity();((float*)view->data)[12]=4;
  custom_scene_active=true;
  int lights=scene_lights;
  assert(!dnd_model_frame_begin(view,camera));
  assert(!dnd_model_draw(ids[0],matrices[0]));
  assert(list_x[list_calls-1][0]==7&&scene_lights==lights+1);
  assert(fabsf(palette_normals[joints-1][0][0]+64.f/127.f)<.00001f);
  assert(!dnd_model_frame_end());
  custom_scene_active=false;free(view);
  for(unsigned i=0;i<n;i++){assert(!dnd_model_instance_dispose(ids[i]));free(matrices[i]);}
  free(tokens);free(worlds);free(offset);
  assert(model.refs==1);dnd_model_free(model.rigid,&model.bytes);assert(!model.bytes);
  dnd_models[0]=NULL;
}
