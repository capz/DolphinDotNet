using System;
namespace Dolphin.Graphics;
public sealed partial class Renderer
{
    // All renderers share the single device/pass and therefore its sampler state.
    private static bool optionsActive;
    private readonly int[] meshTokens;
    private readonly float[][] meshWorlds;
    public void Begin3D(Camera camera,RenderSettings settings)
    {if(settings==null)throw new ArgumentNullException("settings");if(camera==null)throw new ArgumentNullException("camera");var snapshot=settings.Snapshot(camera.NearPlane,camera.FarPlane,camera.IsOrthographic);Begin3D(camera);GraphicsDevice.Check(NativeGraphics.RenderScene(snapshot),"Invalid render settings.");}
    public void BeginFrame(Camera camera,RenderSettings settings)
    {if(settings==null||camera==null)throw new ArgumentNullException();var snapshot=settings.Snapshot(camera.NearPlane,camera.FarPlane,camera.IsOrthographic);BeginFrame(camera);GraphicsDevice.Check(NativeGraphics.RenderScene(snapshot),"Invalid render settings.");}
    private void ApplyMaterial(Material material)
    {if(material.NativeOptions!=null||optionsActive){GraphicsDevice.Check(NativeGraphics.RenderMaterial(material.NativeOptions),"Invalid material sampling state.");optionsActive=material.NativeOptions!=null;}}
    /// <summary>One native block within the reserved capacity, preserving order and indexed storage. Adjacent copies of a prepared mesh can share a GX matrix palette.</summary>
    public void DrawMeshes(Mesh[] meshes,Transform[] transforms,Material material,int offset,int count)
    {
        if(!active)throw new InvalidOperationException("Begin a 3D pass first.");
        if(meshes==null||transforms==null||material==null)throw new ArgumentNullException();
        if(offset<0||count<0||count>meshTokens.Length||offset>meshes.Length-count||offset>transforms.Length-count)throw new ArgumentOutOfRangeException("count");
        material.Check();
        try {
            for(int i=0;i<count;i++){
                var mesh=meshes[offset+i];var transform=transforms[offset+i];
                if(mesh==null||transform==null)throw new ArgumentException("Null mesh or transform.");
                mesh.Check();meshTokens[i]=mesh.Token;meshWorlds[i]=transform.WorldMatrix;
            }
            if(count>0)DrawMeshTokens(meshTokens,meshWorlds,count,material);
        } finally {for(int i=0;i<count;i++)meshWorlds[i]=null!;}

    }
    /// <summary>Submit independently posed instances of prepared models using
    /// the reserved mesh capacity. Opaque meshes can use one palette per group.
    /// Blended meshes retain global back-to-front ordering.</summary>
    public void DrawRigidModels(ModelInstance[] instances,Transform[] transforms,int first,int count)
    {
        if(!active)throw new InvalidOperationException("Begin a 3D pass first.");
        if(instances==null||transforms==null)throw new ArgumentNullException();
        if(first<0||count<0||count>meshTokens.Length||first>instances.Length-count||first>transforms.Length-count)
            throw new ArgumentOutOfRangeException("count");
        if(count==0)return;
        try {
            for(int i=0;i<count;i++){
                var instance=instances[first+i];var transform=transforms[first+i];
                if(instance==null||transform==null)throw new ArgumentException("Null model instance or transform.");
                instance.Check();meshTokens[i]=instance.Token;meshWorlds[i]=transform.WorldMatrix;
            }
            if(optionsActive){GraphicsDevice.Check(NativeGraphics.RenderMaterial(null),"Cannot reset sampling.");optionsActive=false;}
            GraphicsDevice.Check(NativeModel.ModelDrawRigidModels(meshTokens,meshWorlds,count),
                "Invalid rigid batch. Prepare models before creating instances and submit at most 4096 meshes.");
        } finally {for(int i=0;i<count;i++)meshWorlds[i]=null!;}
    }
    /// <summary>Submit prepared ordered color/UV passes with one managed/native
    /// crossing. Keeps each GX draw and the caller's material state unchanged.</summary>
    public void DrawMeshPasses(MeshPasses passes,Material material,Transform transform)
    {
        if(!active)throw new InvalidOperationException("Begin a 3D pass first.");
        if(passes==null||material==null||transform==null)throw new ArgumentNullException();
        passes.Geometry.Check();material.Check();ApplyMaterial(material);
        GraphicsDevice.Check(NativeGraphics.MeshDrawPasses(passes.Geometry.Token,transform.WorldMatrix,passes.Colors,passes.Uv,passes.Count,material.TextureToken,material.SecondaryTextureToken,(int)material.Color.Packed,material.Flags,material.AlphaCutoff,material.EffectToken),"Repeated passes require single-texture unlit uniform-color geometry and valid prepared variants.");
    }
    internal void DrawMeshTokens(int[] tokens,float[][] worlds,int count,Material material)
    {material.Check();ApplyMaterial(material);GraphicsDevice.Check(NativeGraphics.MeshDrawMany(tokens,worlds,count,material.TextureToken,material.SecondaryTextureToken,material.Color.Packed,material.Flags,material.AlphaCutoff,material.EffectToken),"Invalid mesh batch, transform or material.");}
    internal void DrawModelTokens(int[] tokens,float[] worlds,int count)
    {if(!active)throw new InvalidOperationException("Begin a 3D pass first.");if(optionsActive){GraphicsDevice.Check(NativeGraphics.RenderMaterial(null),"Cannot reset sampling.");optionsActive=false;}GraphicsDevice.Check(NativeModel.ModelDrawModels(tokens,worlds,count),"Invalid model batch.");}
}
