using System;

internal struct Holder
{
    internal int Sentinel;
    internal byte[] Values;
    internal int AllocateAndRead()
    {
        var pressure=new byte[12000];pressure[0]=3;
        return Sentinel+Values[0]+pressure[0];
    }
}
internal sealed class HolderOwner { internal Holder Value; }
internal interface IEmptyReceiver { int Allocate(); }
internal struct EmptyReceiver : IEmptyReceiver
{
    public int Allocate(){var pressure=new byte[12000];pressure[0]=23;return pressure[0];}
}
internal static class Program
{
    private static int Length(byte[] bytes)=>bytes.Length;
    private static byte[] Bytes(int length,int first)
    {var bytes=new byte[length];bytes[0]=(byte)first;return bytes;}

    // Both arrays fit independently in the host's 1 MiB heap. A dead SSA root
    // for the first allocation must not prevent admission of the second.
    private static int Sequential()
    {int first=Length(new byte[700000]);return new byte[700000].Length==first?0:1;}

    private static int ReassignedLocal()
    {
        var bytes=Bytes(700000,17);int first=bytes[0];
        bytes=Bytes(700000,25);return first+bytes[0];
    }

    private static int Branch(bool left)
    {
        var bytes=left?Bytes(12000,17):Bytes(12000,25);
        var pressure=Bytes(12000,3);
        return bytes[0]+pressure[0];
    }

    private static int Loop()
    {
        var kept=Bytes(12000,42);int result=0;
        for(int i=0;i<80;i++)
        {
            var next=Bytes(12000,i);result=next[0]+kept[0];
        }
        return result;
    }

    // Address-taken storage and references embedded in structs keep the
    // conservative frame until alias lifetimes are represented by the IR.
    private static int InteriorReference()
    {
        var bytes=Bytes(12000,42);ref byte first=ref bytes[0];
        var pressure=Bytes(12000,3);return first+pressure[0];
    }

    private static int StructReference()
    {
        var holder=new Holder { Values=Bytes(12000,42) };
        var pressure=Bytes(12000,3);return holder.Values[0]+pressure[0];
    }

    private static int HeapStructReceiver()
    {
        var owner=new HolderOwner();owner.Value.Sentinel=17;owner.Value.Values=Bytes(12000,42);
        for(int i=0;i<40;i++)if(owner.Value.AllocateAndRead()!=62)return 1;
        return owner.Value.Sentinel==17&&owner.Value.Values[0]==42?0:2;
    }

    private static int Exceptional()
    {
        var kept=Bytes(12000,42);int result=0;
        try {var pressure=Bytes(12000,3);throw new InvalidOperationException();}
        catch(InvalidOperationException) {result=kept[0];}
        finally {var pressure=Bytes(12000,3);result+=pressure[0]+kept[0];}
        return result;
    }

    private static int Main()
    {
        if(Sequential()!=0||ReassignedLocal()!=42)return 1;
        if(Branch(true)!=20||Branch(false)!=28||Loop()!=121)return 2;
        if(InteriorReference()!=45||StructReference()!=45||Exceptional()!=87)return 3;
        if(HeapStructReceiver()!=0)return 4;
        IEmptyReceiver empty=new EmptyReceiver();if(empty.Allocate()!=23)return 5;
        return 0;
    }
}
