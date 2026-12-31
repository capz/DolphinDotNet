using System;
using System.IO;

internal class CloseStream : Stream
{
    internal int Closes;
    public override void Close(){Closes++;}
    public override bool CanRead=>true;
    public override bool CanWrite=>true;
    public override bool CanSeek=>true;
    public override long Length=>0;
    public override long Position {get=>0;set{}}
    public override int Read(byte[] buffer,int offset,int count)=>0;
    public override void Write(byte[] buffer,int offset,int count){}
    public override long Seek(long offset,SeekOrigin origin)=>0;
    public override void SetLength(long value){}
    public override void Flush(){}
}
internal sealed class CloseMemoryStream : MemoryStream
{
    internal int Closes;
    public override void Close(){Closes++;base.Close();}
}
internal sealed class FacadeStream : Dolphin.IO.Stream
{
    internal int Disposals;
    public override void Dispose(){Disposals++;base.Dispose();}
    // A genuine Dolphin base.Dispose() must not be remapped through Close.
    public override void Close(){throw new InvalidOperationException("Dolphin base dispatch changed.");}
    public override bool CanRead=>true;
    public override bool CanWrite=>true;
    public override bool CanSeek=>true;
    public override long Length=>0;
    public override long Position {get=>0;set{}}
    public override int Read(byte[] buffer,int offset,int count)=>0;
    public override void Write(byte[] buffer,int offset,int count){}
    public override long Seek(long offset,SeekOrigin origin)=>0;
    public override void SetLength(long value){}
    public override void Flush(){}
}
internal static class Program
{
    private static void Conditional(Stream stream)=>stream?.Dispose();
    private static void Virtual(Stream stream)=>stream.Dispose();
    private static void ConditionalReader(TextReader reader)=>reader?.Dispose();
    private static void ConditionalWriter(TextWriter writer)=>writer?.Dispose();
    private static int Main()
    {
        var first=new MemoryStream(new byte[8]);Conditional(first);
        if(first.CanRead)return 1;
        var second=new MemoryStream();Virtual(second);
        if(second.CanWrite)return 2;
        var third=new MemoryStream();using(third){}
        if(third.CanRead)return 3;
        Conditional(null);ConditionalReader(null);ConditionalWriter(null);
        var readerBuffer=new MemoryStream(new byte[8]);
        ConditionalReader(new StreamReader(readerBuffer));
        if(readerBuffer.CanRead)return 4;
        var writerBuffer=new MemoryStream();
        ConditionalWriter(new StreamWriter(writerBuffer));
        if(writerBuffer.CanWrite)return 5;
        var custom=new CloseStream();Conditional(custom);Virtual(custom);
        if(custom.Closes!=2)return 6;
        Action callback=custom.Dispose;callback();
        if(custom.Closes!=3)return 7;
        using(custom){}
        if(custom.Closes!=4)return 9;
        var derivedMemory=new CloseMemoryStream();using(derivedMemory){}
        if(derivedMemory.Closes!=1||derivedMemory.CanRead)return 10;
        var facade=new FacadeStream();facade.Dispose();
        if(facade.Disposals!=1)return 8;
        return 0;
    }
}
