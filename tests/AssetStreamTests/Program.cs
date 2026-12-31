using Dolphin.Graphics;
using Dolphin.Storage;
using Dolphin.Threading.Tasks;

static void Check(bool value,string label){if(!value)throw new Exception(label);}
string directory=System.IO.Path.Combine(System.IO.Path.GetTempPath(),"dnd-asset-"+Guid.NewGuid());
Directory.CreateDirectory(directory);
string path=System.IO.Path.Combine(directory,"asset.bin");
var source=new byte[20000];for(int i=0;i<source.Length;i++)source[i]=(byte)(i*13);
File.WriteAllBytes(path,source);
try{
    AssetStream.UseNativeReads=true;
    using(var warm=new AssetStream(path)){}
    long before=GC.GetAllocatedBytesForCurrentThread();
    var asset=new AssetStream(path);
    long allocated=GC.GetAllocatedBytesForCurrentThread()-before;
    Check(allocated<8192,"Native-only constructor must not reserve an 8 KiB managed workspace");
    Check(asset.Length==source.Length,"Length comes from the native handle");
    using(var target=new NativeBuffer(10000)){
        var read=asset.ReadAtAsync(7,target,0,10000);
        AssetStream.UseNativeReads=false; // Admission captures mode before dispatch.
        Scheduler.Drain();Check(read.Result==10000&&NativeGraphics.Reads==1,"Native mode is captured per request");
        Check(target.Bytes.SequenceEqual(source.Skip(7).Take(10000)),"Native read data");
        read=asset.ReadAtAsync(13,target,0,10000); // More than one legacy staging chunk.
        AssetStream.UseNativeReads=true;
        Scheduler.Drain();Check(read.Result==10000&&NativeGraphics.Reads==1,"Legacy mode survives a mode switch");
        Check(target.Bytes.SequenceEqual(source.Skip(13).Take(10000)),"Legacy chunk boundaries");
        read=asset.ReadAtAsync(3,target,0,10000);Scheduler.Drain();
        Check(read.Result==10000&&NativeGraphics.Reads==2,"Switch back to native reads");
        using var canceled=new CancellationTokenSource();canceled.Cancel();
        Check(asset.ReadAtAsync(0,target,0,1,canceled.Token).IsCanceled,"Canceled admission");
        Check(asset.ReadAtAsync(0,target,0,0).Result==0,"Zero-length read");
        read=asset.ReadAtAsync(0,target,0,1);
        bool busy=false;try{_ = asset.ReadAtAsync(0,target,0,1);}catch(InvalidOperationException){busy=true;}
        Check(busy,"One outstanding request");
        Scheduler.Step();int closes=NativeGraphics.Closes;asset.Dispose();
        Check(NativeGraphics.Closes==closes,"Pending publication retains native handle");
        Scheduler.Drain();Check(read.IsFaulted&&NativeGraphics.Closes==closes+1,"Disposal cancels publication and releases handles");
        asset.Dispose();Check(NativeGraphics.Closes==closes+1,"Repeated disposal is harmless");
    }
    // Lazy legacy opening must retain the constructor's relative-path meaning.
    string previous=Directory.GetCurrentDirectory();
    try{
        Directory.SetCurrentDirectory(directory);
        using var relative=new AssetStream("asset.bin");
        Directory.SetCurrentDirectory(previous);AssetStream.UseNativeReads=false;
        using var target=new NativeBuffer(64);
        var read=relative.ReadAtAsync(0,target,0,64);Scheduler.Drain();
        Check(read.Result==64&&target.Bytes.SequenceEqual(source.Take(64)),"Lazy open uses original resolved path");
    }finally{Directory.SetCurrentDirectory(previous);}
    int closed=NativeGraphics.Closes;
    NativeGraphics.InvalidLength=true;
    bool failed=false;try{new AssetStream(path);}catch(IOException){failed=true;}
    Check(failed&&NativeGraphics.Closes==closed+1,"Failed native length query closes the admitted handle");
    NativeGraphics.InvalidLength=false;
    Check(NativeGraphics.Live==0,"No native handles leaked");
    Console.WriteLine("AssetStream: lazy workspace, captured modes, multi-chunk reads, relative paths, cancellation and ownership passed.");
}finally{AssetStream.UseNativeReads=true;NativeGraphics.InvalidLength=false;File.Delete(path);Directory.Delete(directory);}

namespace Dolphin.Threading.Tasks
{
    internal static class Scheduler
    {
        private static readonly Queue<Action> queue=new();
        internal static void PostBackground(Action step)=>queue.Enqueue(step);
        internal static void Post(Action step,int delay)=>queue.Enqueue(step);
        internal static void Step()=>queue.Dequeue()();
        internal static void Drain(){while(queue.Count>0)Step();}
    }
}
namespace Dolphin.Graphics
{
    // Controlled native boundary: requests still use the real production AssetStream.
    public sealed class NativeBuffer : IDisposable
    {
        private static int next;
        internal static readonly Dictionary<int,NativeBuffer> Buffers=new();
        internal readonly byte[] Bytes;
        internal int Token {get;}=++next;
        public int Length=>Bytes.Length;
        internal NativeBuffer(int length){Bytes=new byte[length];Buffers.Add(Token,this);}
        internal long GetAddress(int offset)=>Token;
        internal void Write(byte[] source,int offset,int destination,int count)=>Array.Copy(source,offset,Bytes,destination,count);
        public void Dispose()=>Buffers.Remove(Token);
    }
    internal static class NativeGraphics
    {
        private static readonly Dictionary<int,FileStream> files=new();
        private static int next;
        internal static int Reads,Closes;
        internal static bool InvalidLength;
        internal static int Live=>files.Count;
        internal static int AssetOpen(string path){int token=++next;files.Add(token,File.OpenRead(path));return token;}
        internal static long AssetLength(int token)=>InvalidLength?-1:files[token].Length;
        internal static void AssetClose(int token){files[token].Dispose();files.Remove(token);Closes++;}
        internal static int AssetRead(int token,long offset,int buffer,int destination,int count){Reads++;var file=files[token];file.Position=offset;return file.Read(NativeBuffer.Buffers[buffer].Bytes,destination,count);}
        internal static void AssetReadQuantum(int bytes){}
        internal static void AssetResetStats(){}
        internal static void AssetSnapshot(long[] output){}
        internal static long AssetStat(int kind)=>0;
    }
}
