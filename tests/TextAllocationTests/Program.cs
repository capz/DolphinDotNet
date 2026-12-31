using MemoryStream = Dolphin.IO.MemoryStream;

// Measure the actual managed implementation, excluding constructors/JIT setup.
static long WriteBytes(MemoryStream stream)
{
    long before=GC.GetAllocatedBytesForCurrentThread();
    for(int i=0;i<32768;i++)stream.WriteByte((byte)i);
    return GC.GetAllocatedBytesForCurrentThread()-before;
}
WriteBytes(new MemoryStream(32768));
var stream=new MemoryStream(32768);
long allocated=WriteBytes(stream);
if(allocated!=0||stream.Length!=32768||stream.GetBuffer()[32767]!=255)
    throw new Exception("Preallocated byte writes must not allocate.");
var bytes=new byte[]{9,9,9,9,9,9};var sliced=new MemoryStream(bytes,2,3,true,true);
sliced.WriteByte(3);sliced.Position=2;sliced.WriteByte(4);
if(bytes[0]!=9||bytes[2]!=3||bytes[4]!=4||bytes[5]!=9)throw new Exception("Slice bounds changed.");
var gap=new MemoryStream(16);gap.WriteByte(1);gap.Position=4;gap.WriteByte(2);
if(gap.Length!=5||gap.GetBuffer()[1]!=0||gap.GetBuffer()[3]!=0||gap.GetBuffer()[4]!=2)
    throw new Exception("Gap was not cleared.");
Console.WriteLine("MemoryStream: 32,768 preallocated byte writes allocate 0 bytes; slice bounds and zero-filled gaps passed.");
