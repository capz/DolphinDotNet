/* Compile the same index layout bound in dnd_indexed_model.inc, plus a
 * position/normal matrix selector. Each primitive uses one GX VAT. */
static unsigned rigid_attributes(const DndMesh *mesh,const DndMaterial *mat) {
  return 1+!(mat->mode&2)+!mesh->uniform_color+(mat->texture>=0||mat->combiner);
}
static unsigned rigid_list_size(const DndMesh *mesh,const DndMaterial *mat,unsigned copies) {
  unsigned attrs=rigid_attributes(mesh,mat);
  return (3+mesh->indices*copies*(1+2*attrs)+31)&~31u;
}
static void rigid_list_write(unsigned char *dst,const DndMesh *mesh,
                             const DndMaterial *mat,unsigned joints,unsigned copies) {
  unsigned count=mesh->indices*copies;
  *dst++=mesh->stride==32 ? 0x91 : 0x90; /* GX_TRIANGLES with VAT 1 or 0 */
  *dst++=(unsigned char)(count>>8);
  *dst++=(unsigned char)count;
  unsigned attrs=rigid_attributes(mesh,mat);
  for(unsigned copy=0;copy<copies;copy++) {
    for(unsigned i=0;i<mesh->indices;i++) {
      unsigned index=dnd_mesh_index(mesh,i);
      int bone=dnd_rigid_selector(mesh,dnd_mesh_vertex(mesh,index));
      *dst++=(unsigned char)(3*(copy*joints+bone)); /* XF row, not matrix ordinal */
      for(unsigned j=0;j<attrs;j++) {
        *dst++=(unsigned char)(index>>8);
        *dst++=(unsigned char)index;
      }
    }
  }
}

int dnd_model_prepare_rigid_skin(int token,int command_budget) {
#if defined(DND_INDEXED_MODELS) && !DND_INDEXED_MODELS
  return 0;
#endif
  DndModel *m=dnd_model_find(token,false);
  if(!m||!m->ready||m->residency||m->restoring||m->authored||!m->meshes||
     command_budget<=0||dnd_model_frame_active||dnd_device_active())return 0;
  if(m->rigid)return m->rigid->bytes<=(unsigned)command_budget ? (int)m->rigid->joints : 0;
  if(m->refs!=1||m->bytes>=m->budget)return 0;
  unsigned budget=m->budget-m->bytes;
  if(budget>(unsigned)command_budget)budget=(unsigned)command_budget;
  unsigned header=(sizeof(DndRigidSkin)+m->meshes*sizeof(DndRigidList)+31)&~31u;
  unsigned single=header+32; /* Charge native allocation header as well. */
  unsigned grouped=0,joints=0,copies=0;
  if(single>budget)return 0;
  for(unsigned i=0;i<m->meshes;i++) {
    const DndMesh *mesh=&m->mesh[i];
    const DndMaterial *mat=&m->material[mesh->material];
    if(mesh->skin<0||!mesh->small_indices||mesh->indices>65535||
       (mesh->stride!=32&&mesh->stride!=80)||(!(mat->mode&2)&&!mesh->unit_normals))return 0;
    unsigned count=(unsigned)m->skin[mesh->skin].count;
    if((count!=1&&count!=5&&count!=10)||(joints&&joints!=count))return 0;
    joints=count;
    copies=DND_MATRIX_SLOTS/joints;
    if(!mesh->uniform_color) {
      if(mesh->stride!=32)return 0;
      for(int c=0;c<4;c++)if(mat->color[c]!=1)return 0;
    }
    for(unsigned j=0;j<mesh->vertices;j++)
      if((unsigned)dnd_rigid_selector(mesh,dnd_mesh_vertex(mesh,j))>=count)return 0;
    single+=rigid_list_size(mesh,mat,1);
    if(single>budget)return 0;
    if(copies>1&&!(mat->mode&4)&&mesh->indices<=65535/copies)
      grouped+=rigid_list_size(mesh,mat,copies);
  }
  DndRigidSkin *plan=NULL;
  if(grouped&&grouped<=budget-single)
    plan=dnd_model_alloc(single+grouped-32,&m->bytes,m->budget);
  if(!plan) {
    copies=1;
    grouped=0;
    plan=dnd_model_alloc(single-32,&m->bytes,m->budget);
    if(!plan)return 0;
  }
  plan->joints=joints;
  plan->copies=copies;
  plan->bytes=single+grouped;
  unsigned offset=header;
  for(unsigned i=0;i<m->meshes;i++) {
    const DndMesh *mesh=&m->mesh[i];
    const DndMaterial *mat=&m->material[mesh->material];
    DndRigidList *list=&plan->lists[i];
    list->offset=offset;
    list->single_bytes=rigid_list_size(mesh,mat,1);
    rigid_list_write((unsigned char*)plan+offset,mesh,mat,joints,1);
    offset+=list->single_bytes;
    if(copies>1&&!(mat->mode&4)&&mesh->indices<=65535/copies) {
      list->group_bytes=rigid_list_size(mesh,mat,copies);
      rigid_list_write((unsigned char*)plan+offset,mesh,mat,joints,copies);
      offset+=list->group_bytes;
    }
  }
#ifdef DND_GAMECUBE_STORAGE
  DCFlushRange(plan,offset);
#endif
  m->rigid=plan;
  return (int)joints;
}
