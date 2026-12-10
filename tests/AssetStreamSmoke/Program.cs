using System;
using System.IO;
using System.Threading;
using Dolphin.Graphics;
using Dolphin.Storage;
static class Program
{
    static void Check(bool value,string label){if(!value)throw new InvalidOperationException(label);}
    static void Verify(NativeBuffer buffer,int offset,int length,int destination)
    {
        var bytes=new byte[length];buffer.Read(bytes,destination,0,length);
        for(int i=0;i<length;i++)Check(bytes[i]==(byte)((i+offset)*13),"Read content");
    }
    static int Main()
    {
        Check(Storage.Mount(StorageDevice.SdSerialPort2),"Mount SD");
        Directory.SetCurrentDirectory("sd:/assets");
        AssetStream.UseNativeReads=true;AssetStream.ResetReadStats();
        var asset=new AssetStream("data.bin");
        Check(asset.Length==20000,"Native length binding");
        Directory.SetCurrentDirectory("sd:/");
        Console.WriteLine("ASSET_NATIVE_ONLY");
        using(var target=NativeBuffer.Allocate(12000))
        {
            var read=asset.ReadAtAsync(7,target,5,10000);
            AssetStream.UseNativeReads=false;
            Check(read.GetAwaiter().GetResult()==10000,"Native captured mode");
            Verify(target,7,10000,5);Check(AssetStream.ReadStat(4)==1,"Native operation count");
            Console.WriteLine("ASSET_NATIVE_ONLY");
            read=asset.ReadAtAsync(13,target,3,10000);
            AssetStream.UseNativeReads=true;
            Check(read.GetAwaiter().GetResult()==10000,"Legacy captured mode and multiple chunks");
            Verify(target,13,10000,3);Check(AssetStream.ReadStat(4)==1,"Legacy avoids native read");
            Console.WriteLine("ASSET_LEGACY_OPEN");
            read=asset.ReadAtAsync(5,target,0,11000);
            Check(read.GetAwaiter().GetResult()==11000,"Return to native");
            Verify(target,5,11000,0);Check(AssetStream.ReadStat(4)==2,"Second native read");
            using(var canceled=new CancellationTokenSource())
            {
                canceled.Cancel();Check(asset.ReadAtAsync(0,target,0,1,canceled.Token).IsCanceled,"Canceled admission");
            }
            Check(asset.ReadAtAsync(0,target,0,0).GetAwaiter().GetResult()==0,"Zero-length read");
            read=asset.ReadAtAsync(0,target,0,64);
            bool busy=false;try{asset.ReadAtAsync(0,target,0,1);}catch(InvalidOperationException){busy=true;}
            Check(busy,"One read outstanding");asset.Dispose();
            Console.WriteLine("ASSET_PENDING_DISPOSE");
            bool disposed=false;try{read.GetAwaiter().GetResult();}catch(ObjectDisposedException){disposed=true;}
            Check(disposed,"Dispose rejects pending publication");asset.Dispose();
            Console.WriteLine("ASSET_CLOSED");
        }
        return 0;
    }
}
