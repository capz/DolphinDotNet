using System;
namespace Dolphin.Graphics;

public class Mesh : IDisposable
{
    internal readonly int Token;
    private bool disposed;
    protected Mesh(int token){if(token==0)throw new ArgumentException("Invalid geometry, indices, memory budget or active frame.");Token=token;}
    public int NativeBytes {get{Check();return NativeGraphics.DrawBytes(Token);}}
    public static Mesh Create(VertexPositionColor[] vertices,ushort[]? indices=null) => new Mesh(NativeGraphics.MeshCreateColor(vertices,indices,0,0));
    public static Mesh Create(VertexPositionColorTexture[] vertices,ushort[]? indices=null) => new Mesh(NativeGraphics.MeshCreateTexture(vertices,indices,1,0));
    public static Mesh Create(VertexPositionNormalColorTexture[] vertices,ushort[]? indices=null) => new Mesh(NativeGraphics.MeshCreateNormal(vertices,indices,2,0));
    /// <summary>Copy the used prefix of reusable decode arrays into native geometry.
    /// The mesh retains neither array; unused capacity is not allocated or drawn.</summary>
    public static Mesh Create(VertexPositionNormalColorTexture[] vertices,int vertexCount,ushort[]? indices,int indexCount)
        => new Mesh(NativeGraphics.MeshCreateNormalRange(vertices,vertexCount,indices,indexCount,2,0));
    /// <summary>Copy only the used prefix into independent native geometry.</summary>
    public static Mesh Create(VertexPositionColorTexture[] vertices,int vertexCount,ushort[]? indices,int indexCount)
        => new Mesh(NativeGraphics.MeshCreateTextureRange(vertices,vertexCount,indices,indexCount,1,0));
    /// <summary>Prepare reusable GX commands outside a frame. DrawMeshes can replay one
    /// copy or groups of ten when the aligned lists fit the byte budget. Topology is
    /// immutable even for DynamicMesh. Incompatible materials use ordinary draws.
    /// Returns the prepared group size (0, 1 or 10). Storage belongs to this mesh.</summary>
    public int PrepareInstances(int textureSets,int commandBudgetBytes)
    {
        Check();
        if(textureSets<0||textureSets>2||commandBudgetBytes<0)throw new ArgumentOutOfRangeException();
        return NativeGraphics.MeshPrepareInstances(Token,textureSets,commandBudgetBytes);
    }
    internal void Check(){if(disposed)throw new ObjectDisposedException("Mesh");}
    public void Dispose(){if(disposed)return;GraphicsDevice.Check(NativeGraphics.DrawRelease(Token),"Cannot dispose mesh during a raw stream.");disposed=true;}
}
public sealed class DynamicMesh : Mesh
{
    private DynamicMesh(int token) : base(token) { }
    public static new DynamicMesh Create(VertexPositionColor[] vertices,ushort[]? indices=null) => new DynamicMesh(NativeGraphics.MeshCreateColor(vertices,indices,0,1));
    public static new DynamicMesh Create(VertexPositionColorTexture[] vertices,ushort[]? indices=null) => new DynamicMesh(NativeGraphics.MeshCreateTexture(vertices,indices,1,1));
    public static new DynamicMesh Create(VertexPositionNormalColorTexture[] vertices,ushort[]? indices=null) => new DynamicMesh(NativeGraphics.MeshCreateNormal(vertices,indices,2,1));
    public void SetVertices(VertexPositionColor[] vertices,int destinationOffset=0,int count=-1)
    {Check();if(vertices==null)throw new ArgumentNullException("vertices");if(count<0)count=vertices.Length;GraphicsDevice.Check(NativeGraphics.MeshUpdateColor(Token,vertices,destinationOffset,count,0),"Invalid dynamic geometry update or active frame.");}
    public void SetVertices(VertexPositionColorTexture[] vertices,int destinationOffset=0,int count=-1)
    {Check();if(vertices==null)throw new ArgumentNullException("vertices");if(count<0)count=vertices.Length;GraphicsDevice.Check(NativeGraphics.MeshUpdateTexture(Token,vertices,destinationOffset,count,1),"Invalid dynamic geometry update or active frame.");}
    public void SetVertices(VertexPositionNormalColorTexture[] vertices,int destinationOffset=0,int count=-1)
    {Check();if(vertices==null)throw new ArgumentNullException("vertices");if(count<0)count=vertices.Length;GraphicsDevice.Check(NativeGraphics.MeshUpdateNormal(Token,vertices,destinationOffset,count,2),"Invalid dynamic geometry update or active frame.");}
}
