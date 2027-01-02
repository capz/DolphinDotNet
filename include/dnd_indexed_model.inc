/* V3 attributes are immutable and already big-endian. The compact VAT uses
 * fixed-point UVs and optional snorm8 normals. Evaluated skins provide native
 * float position/normal pairs independently of the source attribute stride. */
static bool indexed_model(const DndMesh *mesh,const DndMaterial *material,
                          const float mv[16],const float normal[16],bool custom_scene,bool animated,const float *skin,unsigned bindings,
                          const DndRigidSkin *rigid,unsigned mi) {
  (void)bindings;
#if !defined(DND_INDEXED_MODELS) || DND_INDEXED_MODELS
  bool lit=!(material->mode&2);
  if(!rigid&&(!indexed_models_enabled||(mesh->skin>=0&&!skin)||mesh->vertices>65536||animated||custom_scene))return false;
  bool packed=mesh->stride!=80, mm=mesh->stride==16;
  bool colors=!mesh->uniform_color;
  if (colors) {
    if (!packed) return false;
    for (int c=0;c<4;c++) if (material->color[c]!=1) return false;
  }
  if (lit && mm) return false; /* Implicit +Y normal has no GX array. */
  float scale=1;
  if(lit&&!rigid){
    if(!skin&&!mesh->unit_normals)return false; /* Evaluated skin normals are normalized. */
    /* Rows of inverse(modelview) are columns of its normal matrix. Normalize
     * one common scale once, preserving mirrors. GX does not normalize input
     * normals for us. Nonuniform/sheared transforms retain exact CPU shading. */
    float length[3]={0};
    for(int r=0;r<3;r++)for(int c=0;c<3;c++)length[r]+=normal[r*4+c]*normal[r*4+c];
    if(!(length[0]>0)||!isfinite(length[0]))return false;
    float tolerance=length[0]*0.00001f;
    for(int r=1;r<3;r++)if(fabsf(length[r]-length[0])>tolerance)return false;
    for(int a=0;a<3;a++)for(int b=a+1;b<3;b++){
      float dot=0;for(int c=0;c<3;c++)dot+=normal[a*4+c]*normal[b*4+c];
      if(fabsf(dot)>tolerance)return false;
    }
    scale=1/sqrtf(length[0]);
  }
  /* GX decodes S8 normals with six fraction bits. Convert that scale
   * to the snorm8 convention before lighting. */
  if (packed && !skin) scale*=64.f/127.f;
  GXColor tint;
  // The ordinary mesh backend must not reuse cache assumptions across models.
  dnd_draw_backend_mesh_changed();
  u8 *channels=(u8*)&tint;
  for(int c=0;c<4;c++)channels[c]=(u8)(mesh->color[c]*material->color[c]*255);
  GX_SetChanMatColor(GX_COLOR0A0,tint);
  if(lit&&!custom_scene){
    if(!rigid){
      Mtx matrix;
      for(int r=0;r<3;r++)for(int c=0;c<4;c++)matrix[r][c]=c<3?normal[r*4+c]*scale:0;
      GX_LoadNrmMtxImm(matrix,GX_PNMTX0);
    }
    /* Equivalent camera-space diffuse headlight, within GX's 8-bit lighting
     * precision. RGB ambient/diffuse sum to 255; alpha is never lit. */
    if(!model_batch_active||!model_batch_light_ready){
    GXLightObj light={0};GX_InitLightPos(&light,0,0,1000000);
    GX_InitLightColor(&light,(GXColor){191,191,191,255});
    GX_InitLightAttn(&light,1,0,0,1,0,0);GX_LoadLightObj(&light,GX_LIGHT0);
    GX_SetChanAmbColor(GX_COLOR0A0,(GXColor){64,64,64,255});
    model_batch_light_ready=true;
    }
  }
  unsigned source=colors?GX_SRC_VTX:GX_SRC_REG;
  GX_SetChanCtrl(GX_COLOR0,lit?GX_ENABLE:GX_DISABLE,GX_SRC_REG,source,
                 lit?GX_LIGHT0:GX_LIGHTNULL,lit?GX_DF_CLAMP:GX_DF_NONE,GX_AF_NONE);
  GX_SetChanCtrl(GX_ALPHA0,GX_DISABLE,GX_SRC_REG,source,GX_LIGHTNULL,GX_DF_NONE,GX_AF_NONE);
  if(custom_scene)dnd_draw_backend_scene_source(lit,frame_view,!colors);
  GX_ClearVtxDesc();if(!model_batch_active||!model_batch_vertex_ready||batch_mesh!=mesh||batch_skin!=skin){GX_InvVtxCache();model_batch_vertex_ready=true;batch_mesh=mesh;batch_skin=skin;}
  unsigned fmt=packed?GX_VTXFMT1:GX_VTXFMT0;
  if(mm){
    Mtx matrix;
    for(int r=0;r<3;r++) for(int c=0;c<4;c++)
      matrix[r][c]=mv[4*c+r]*(c==3?1.f:.001f);
    GX_LoadPosMtxImm(matrix,GX_PNMTX0);
  }
  if(rigid)GX_SetVtxDesc(GX_VA_PTNMTXIDX,GX_DIRECT);
  GX_SetVtxDesc(GX_VA_POS,GX_INDEX16);
  GX_SetVtxAttrFmt(fmt,GX_VA_POS,GX_POS_XYZ,mm?GX_S16:GX_F32,0);
  GX_SetArray(GX_VA_POS,skin?(void*)skin:(void*)mesh->data,skin?24:mesh->stride);
  if(lit){
    GX_SetVtxDesc(GX_VA_NRM,GX_INDEX16);
    GX_SetVtxAttrFmt(fmt,GX_VA_NRM,GX_NRM_XYZ,packed&&!skin?GX_S8:GX_F32,0);
    GX_SetArray(GX_VA_NRM,skin?(void*)(skin+3):(void*)(mesh->data+12),skin?24:mesh->stride);
  }
  if(colors){
    GX_SetVtxDesc(GX_VA_CLR0,GX_INDEX16);
    GX_SetVtxAttrFmt(fmt,GX_VA_CLR0,GX_CLR_RGBA,GX_RGBA8,0);
    GX_SetArray(GX_VA_CLR0,(void*)(mesh->data+(mm?12:20)),mesh->stride);
  }
  bool textured=material->texture>=0||material->combiner;
  if(textured){
    if(packed){
      Mtx uv={{1.f/65535,0,0,0},{0,1.f/65535,0,0},{0,0,1,0}};
      GX_LoadTexMtxImm(uv,GX_TEXMTX9,GX_MTX2x4);
      GX_SetTexCoordGen(GX_TEXCOORD0,GX_TG_MTX2x4,GX_TG_TEX0,GX_TEXMTX9);
      if(material->combiner)GX_SetTexCoordGen(GX_TEXCOORD1,GX_TG_MTX2x4,GX_TG_TEX0,GX_TEXMTX9);
    }
    GX_SetVtxDesc(GX_VA_TEX0,GX_INDEX16);
    GX_SetVtxAttrFmt(fmt,GX_VA_TEX0,GX_TEX_ST,packed?GX_U16:GX_F32,0);
    GX_SetArray(GX_VA_TEX0,(void*)(mesh->data+(packed?(mm?8:16):24)),mesh->stride);
  }
  if(rigid){
    const DndRigidList *list=&rigid->lists[mi];
    const unsigned char *data=(const unsigned char*)rigid+list->offset;
    bool group=rigid_group!=NULL;
    GX_CallDispList((void*)(data+(group?list->single_bytes:0)),group?list->group_bytes:list->single_bytes);
    dnd_performance_add_draw(bindings);
  }else for(unsigned first=0;first<mesh->indices;){
    unsigned count=mesh->indices-first;if(count>65535)count=65535;
    GX_Begin(GX_TRIANGLES,fmt,(u16)count);
    dnd_performance_add_draw(first==0?bindings:0);
    for(unsigned j=0;j<count;j++){
      u16 index=(u16)dnd_mesh_index(mesh,first+j);
      GX_Position1x16(index);if(lit)GX_Normal1x16(index);if(colors)GX_Color1x16(index);if(textured)GX_TexCoord1x16(index);
    }
    GX_End();first+=count;
  }
  if(packed&&textured){
    GX_SetTexCoordGen(GX_TEXCOORD0,GX_TG_MTX2x4,GX_TG_TEX0,GX_IDENTITY);
    if(material->combiner)GX_SetTexCoordGen(GX_TEXCOORD1,GX_TG_MTX2x4,GX_TG_TEX0,GX_IDENTITY);
  }
  return true;
#else
  (void)rigid;(void)mi;(void)mv;(void)mesh;(void)material;(void)normal;(void)custom_scene;(void)animated;(void)skin;(void)bindings;return false;
#endif
}
