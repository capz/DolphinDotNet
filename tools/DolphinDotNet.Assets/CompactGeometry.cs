using System.Buffers.Binary;

namespace DolphinDotNet.Assets;

// Convert one validated glTF primitive. Other sections and their indices are
// independent of the vertex layout. UVs outside the unit square must tile,
// so keep float attributes for those primitives rather than clamping them.
internal static class CompactGeometry
{
    static int Int(ReadOnlySpan<byte> data,int at) => BinaryPrimitives.ReadInt32BigEndian(data[at..]);
    static float Scalar(ReadOnlySpan<byte> data,int at) => BinaryPrimitives.ReadSingleBigEndian(data[at..]);

    static int Layout(ReadOnlySpan<byte> vertices,bool skin)
    {
        bool mm=!skin;
        for(int i=0;i<vertices.Length;i+=80)
        {
            var v=vertices[i..];
            for(int c=0;c<3;c++)
            {
                float x=Scalar(v,c*4), n=Scalar(v,12+c*4);
                if(n is < -1 or > 1)return 80;
                float units=MathF.Round(x*1000);
                if(units is < short.MinValue or > short.MaxValue || units*.001f!=x ||
                   n!=(c==1?1:0))mm=false;
            }
            for(int c=0;c<6;c++)if(Scalar(v,24+c*4) is < 0 or > 1)return 80;
            if(skin)for(int j=0;j<4;j++)if((uint)Int(v,48+j*4)>255)return 80;
        }
        return skin?32:mm?16:24;
    }

    static void Encode(ReadOnlySpan<byte> v,Span<byte> target)
    {
        int uv=16;
        if(target.Length==16)
        {
            uv=8;
            for(int c=0;c<3;c++)
                BinaryPrimitives.WriteInt16BigEndian(target[(2*c)..],(short)MathF.Round(Scalar(v,4*c)*1000));
        }
        else
        {
            v[..12].CopyTo(target);
            for(int c=0;c<3;c++)
                target[12+c]=unchecked((byte)(sbyte)MathF.Round(Scalar(v,12+4*c)*127));
        }
        for(int c=0;c<2;c++)
            BinaryPrimitives.WriteUInt16BigEndian(target[(uv+2*c)..],(ushort)MathF.Round(Scalar(v,24+4*c)*65535));
        for(int c=0;c<4;c++)
            target[uv+4+c]=(byte)MathF.Round(Scalar(v,32+4*c)*255);
        if(target.Length!=32)return;

        // Round cumulative weights so the byte weights always sum to 255.
        float sum=0;
        int previous=0;
        for(int j=0;j<4;j++)
        {
            target[24+j]=(byte)Int(v,48+j*4);
            sum+=Scalar(v,64+j*4);
            int next=j==3?255:Math.Min(255,(int)MathF.Round(sum*255));
            target[28+j]=(byte)(next-previous);
            previous=next;
        }
    }

    internal static void Write(BigWriter writer,byte[] primitive)
    {
        int count=Int(primitive,12), indices=Int(primitive,16);
        var vertices=primitive.AsSpan(44,checked(count*80));
        int stride=Layout(vertices,Int(primitive,4)>=0);
        writer.Bytes(primitive[..44]);
        writer.I(stride);
        writer.Align32();
        if(stride==80)writer.Bytes(vertices);
        else
        {
            Span<byte> packed=stackalloc byte[stride];
            packed.Clear();
            for(int i=0;i<count;i++)
            {
                Encode(vertices[(i*80)..],packed);
                writer.Bytes(packed);
            }
        }
        int start=44+vertices.Length;
        if(count>65536)writer.Bytes(primitive.AsSpan(start));
        else for(int i=0;i<indices;i++)writer.Bytes(primitive.AsSpan(start+i*4+2,2));
    }
}
