/* Color views own only RGBA8 data and hold the original geometry allocation.
 * The owner may be disposed, but its held storage survives until the last view. */
static void stream_colors(Resource *r,DndArray *a) {
    const unsigned char *p=a->data;uint32_t *out=(uint32_t*)r->data;
    for(int i=0;i<r->vertices;i++,p+=4)out[i]=(uint32_t)p[0]<<24|(uint32_t)p[1]<<16|(uint32_t)p[2]<<8|p[3];
    r->mesh_color=out[0];r->uniform_color=true;
    for(int i=1;i<r->vertices;i++)if(out[i]!=r->mesh_color){r->uniform_color=false;break;}
    dnd_draw_backend_flush(r->data,r->bytes,0);dnd_draw_backend_mesh_changed();
}
int dnd_mesh_color_view(int token,DndArray *colors) {
    Resource *base=find(token,MESH);
    if(dnd_device_active()||!base||base->geometry||base->holds==INT_MAX||!colors||colors->elements_are_references||colors->element_size!=4||colors->length!=(unsigned)base->vertices)return 0;
    int id=create(MESH,base->vertices*4,32);Resource *r=find(id,MESH);if(!r)return 0;
    r->geometry=token;r->vertices=base->vertices;r->indices=base->indices;r->format=base->format;base->holds++;
    stream_colors(r,colors);return id;
}
int dnd_mesh_color_update(int token,DndArray *colors) {
    Resource *r=find(token,MESH);
    if(dnd_device_active()||!r||!r->geometry||!mesh_geometry(r)||!colors||colors->elements_are_references||colors->element_size!=4||colors->length!=(unsigned)r->vertices)return -1;
    stream_colors(r,colors);return 0;
}
/* One cached POS/TEX0 index stream, built outside frames for repeated passes.
 * Dynamic positions/UVs may change; topology and this command list do not. */
int dnd_mesh_prepare_passes(int token) {
    Resource *r=find(token,MESH);
    if(dnd_device_active()||!r||r->geometry)return -1;
    if(r->commands)return r->instance_layout?-1:0;
    int count=r->indices?r->indices:r->vertices;
    if(count<3||count>65535||count%3)return -1;
    int bytes=(3+count*4+31)&~31;if(bytes>BUDGET-total_bytes)return -1;
    void *allocation=malloc((unsigned)bytes+31);if(!allocation)return -1;
    unsigned char *p=(unsigned char*)(((uintptr_t)allocation+31)&~(uintptr_t)31);memset(p,0,(size_t)bytes);
    p[0]=0x90;p[1]=(unsigned)count>>8;p[2]=count;int at=3;
    const uint16_t *index=(const uint16_t*)(r->data+r->vertices*sizeof(DndDrawVertex));
    for(int i=0;i<count;i++){unsigned n=r->indices?index[i]:(unsigned)i;p[at++]=n>>8;p[at++]=n;p[at++]=n>>8;p[at++]=n;}
    r->command_allocation=allocation;r->commands=p;r->extra_bytes=bytes;total_bytes+=bytes;dnd_draw_backend_flush(p,bytes,0);return 0;
}

/* GX reads one 16-bit index per active attribute. One topology supports
 * dynamic color/position updates. A uniform-color change can alter the VAT
 * descriptors, so check the layout again on every submission. */
static unsigned instance_layout(const Resource *r,int sets) {
    return 1u+(unsigned)sets+(r->uniform_color?0u:3u);
}
static int instance_bytes(int count,int attributes,int copies) {
    return (3+count*copies*(2*attributes+(copies>1))+31)&~31;
}
static void instance_commands(unsigned char *dst,const Resource *r,int count,int attributes,int copies) {
    const uint16_t *indices=(const uint16_t*)(r->data+r->vertices*sizeof(DndDrawVertex));
    *dst++=0x90; /* GX_TRIANGLES, GX_VTXFMT0 */
    *dst++=(count*copies)>>8;
    *dst++=count*copies;
    for(int slot=0;slot<copies;slot++){
        for(int i=0;i<count;i++){
            unsigned index=r->indices?indices[i]:(unsigned)i;
            if(copies>1)*dst++=3*slot; /* GX_PNMTX0..9, three rows each */
            for(int j=0;j<attributes;j++){
                *dst++=index>>8;
                *dst++=index;
            }
        }
    }
}
int dnd_mesh_prepare_instances(int token,int sets,int budget) {
    Resource *r=find(token,MESH);
    if(!r||r->geometry||dnd_device_active()||dnd_raw_depth()||sets<0||sets>2||budget<=0)return 0;
    int count=r->indices?r->indices:r->vertices;
    if(count<3||count>65535||count%3)return 0;
    int attributes=1+sets+!r->uniform_color;
    int single=instance_bytes(count,attributes,1);
    if(r->commands){
        if(r->instance_layout!=instance_layout(r,sets)||budget<r->extra_bytes)return 0;
        return r->extra_bytes>single?DND_MATRIX_SLOTS:1;
    }
    if(budget>BUDGET-total_bytes)budget=BUDGET-total_bytes;
    if(single>budget)return 0;
    int palette=instance_bytes(count,attributes,DND_MATRIX_SLOTS);
    if(count>65535/DND_MATRIX_SLOTS||palette>budget-single)palette=0;
    void *allocation=malloc((size_t)(single+palette)+31);
    if(!allocation&&palette){palette=0;allocation=malloc((size_t)single+31);}
    if(!allocation)return 0;
    unsigned char *p=aligned_data(allocation,32);
    memset(p,0,(size_t)(single+palette));
    instance_commands(p,r,count,attributes,1);
    if(palette)instance_commands(p+single,r,count,attributes,DND_MATRIX_SLOTS);
    r->command_allocation=allocation;r->commands=p;r->extra_bytes=single+palette;
    r->instance_layout=instance_layout(r,sets);
    total_bytes+=r->extra_bytes;
    dnd_draw_backend_flush(p,r->extra_bytes,0);
    return palette?DND_MATRIX_SLOTS:1;
}
static bool mirrored_world(const float *m) {
    return m[0]*(m[5]*m[10]-m[9]*m[6])-m[4]*(m[1]*m[10]-m[9]*m[2])+m[8]*(m[1]*m[6]-m[5]*m[2])<0;
}
/* Validation of the whole managed block has completed. Never reorder or
 * cross a change in mesh, cull direction or material to fill a palette. */
static int submit_instances(Resource *r,const int *ids,DndArray *const *worlds,int remaining,
                            const DndDrawTexture *texture,const DndDrawMaterial *material) {
    int count=r->indices?r->indices:r->vertices;
    int attributes=1+!r->uniform_color+(material->secondary?2:texture?1:0);
    int single=instance_bytes(count,attributes,1);
    DndMeshReplay replay={r->commands,single,1,worlds};
    if(r->extra_bytes>single&&remaining>=DND_MATRIX_SLOTS){
        bool cull=(material->flags&4)!=0;
        bool mirrored=cull&&mirrored_world((const float*)worlds[0]->data);
        int j=1;
        while(j<DND_MATRIX_SLOTS&&ids[j]==ids[0]&&
              (!cull||mirrored_world((const float*)worlds[j]->data)==mirrored))j++;
        if(j==DND_MATRIX_SLOTS){
            replay.commands+=single;
            replay.bytes=r->extra_bytes-single;
            replay.copies=DND_MATRIX_SLOTS;
        }
    }
    const DndDrawVertex *v=(const DndDrawVertex*)r->data;
    const uint16_t *index=r->indices?(const uint16_t*)(v+r->vertices):NULL;
    if(!dnd_draw_backend_instances(v,index,count,r->mesh_color,!r->uniform_color,texture,material,&replay))return 0;
    dnd_performance_add_triangles((uint32_t)(count/3)*replay.copies);
    return replay.copies;
}
