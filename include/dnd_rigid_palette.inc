/* Each rigid vertex uses one XF position/normal slot. Only the current
 * matrices cross the CPU/GX boundary, never a stream of transformed vertices.
 * The bind transform lives in the same model space as the ordinary CPU skin. */
static bool load_rigid_palette(const DndInstance *first,const DndMesh *mesh,
                               const float first_mv[16],bool lit) {
  const DndRigidSkin *rigid=first->model->rigid;
  unsigned copies=rigid_group?rigid->copies:1;
  for(unsigned copy=0;copy<copies;copy++) {
    const DndInstance *in=copy?rigid_group->instances[copy]:first;
    float other[16];
    if(copy)dnd_model_multiply(other,frame_view,rigid_group->worlds[copy]);
    for(unsigned j=0;j<rigid->joints;j++) {
      float pose[16],mv[16];
      dnd_rigid_matrix(pose,in,mesh,j);
      dnd_model_multiply(mv,copy?other:first_mv,pose);
      Mtx pos;
      for(int r=0;r<3;r++)for(int c=0;c<4;c++){
        pos[r][c]=mv[4*c+r];
        if(!isfinite(pos[r][c]))return false;
      }
      unsigned slot=3*(copy*rigid->joints+j);
      if(lit) {
        /* Cofactors are proportional to inverse-transpose. Normalize once
         * per rigid joint, correcting for reflection and GX's S8 normal scale.
         * Use uniform scales for exact unit-length lighting on GX. */
        Mtx normal;
        float largest=0;
        for(int c=0;c<3;c++){
          int a=(c+1)%3,b=(c+2)%3;
          float n2=0;
          for(int r=0;r<3;r++){
            int u=(r+1)%3,v=(r+2)%3;
            float n=pos[u][a]*pos[v][b]-pos[u][b]*pos[v][a];
            normal[r][c]=n;
            n2+=n*n;
          }
          if(!isfinite(n2))return false;
          if(n2>largest)largest=n2;
          normal[c][3]=0;
        }
        float det=pos[0][0]*normal[0][0]+pos[1][0]*normal[1][0]+pos[2][0]*normal[2][0];
        if(!isfinite(det)||det==0||!(largest>0))return false;
        float scale=(mesh->stride==32?64.f/127.f:1.f)/sqrtf(largest);
        if(det<0)scale=-scale;
        for(int r=0;r<3;r++)for(int c=0;c<3;c++)normal[r][c]*=scale;
        GX_LoadNrmMtxImm(normal,slot);
      }
      GX_LoadPosMtxImm(pos,slot);
    }
  }
  return true;
}
