using System;
using System.Collections.Generic;
using System.Threading;
using System.Threading.Tasks;
namespace Dolphin.Storage;
public enum StorageDevice { SdSlotA, SdSlotB, SdSerialPort2, DvdDrive, MemoryCardSlotA, MemoryCardSlotB, GcLoader, FlippyDrive, WiikeyFusion, FlippyFlash }
public enum StorageMedia { None, SdCard, SdSerialPort1, Mmce, GcLoader, FlippyDrive, WiikeyFusion, FlippyFlash }
public enum DiscFormat { Iso9660=1, Fst=2 }
/// <summary>Streaming create-new writer. Only Complete publishes the file;
/// disposing without Complete discards staged bytes. The file's final
/// length must be known before allocation.</summary>
public sealed class ContiguousFileWriter : IDisposable
{
    private int handle;
    private bool completing;
    internal ContiguousFileWriter(string path,long expectedLength)
    {
        if(path==null)throw new ArgumentNullException("path");
        if(expectedLength<0)throw new ArgumentOutOfRangeException("expectedLength");
        handle=NativeStorage.ContiguousBegin(path,expectedLength);
    }
    public void Write(byte[] buffer,int offset,int count)
    {
        if(handle==0)throw new ObjectDisposedException("ContiguousFileWriter");
        if(completing)throw new InvalidOperationException("File verification is in progress.");
        NativeStorage.ContiguousWrite(handle,buffer,offset,count);
    }
    public void Complete()
    {
        if(handle==0)throw new ObjectDisposedException("ContiguousFileWriter");
        if(completing)throw new InvalidOperationException("File verification is in progress.");
        NativeStorage.ContiguousComplete(handle);
        handle=0;
    }
    /// <summary>Verify staged bytes in 16 KiB steps, yielding between steps so
    /// the application can render and cancel. Cancellation/failure discards the
    /// staging file. Once publication succeeds, cancellation cannot undo it.
    /// Await the task or keep the normal application loop running.</summary>
    public async Task CompleteAsync(CancellationToken cancellationToken=default)
    {
        if(handle==0)throw new ObjectDisposedException("ContiguousFileWriter");
        if(completing)throw new InvalidOperationException("File verification is in progress.");
        completing=true;
        try{
            while(true){
                cancellationToken.ThrowIfCancellationRequested();
                if(handle==0)throw new ObjectDisposedException("ContiguousFileWriter");
                if(NativeStorage.ContiguousCompleteStep(handle)==1){handle=0;return;}
                await Task.Yield();
            }
        }catch{Dispose();throw;}
        finally{completing=false;}
    }
    public void Dispose()
    {
        if(handle!=0) {
            int old=handle;
            handle=0;
            NativeStorage.ContiguousAbort(old);
        }
    }
}
public static partial class Storage
{
    public static bool Mount(StorageDevice device)=>NativeStorage.Mount((int)device);
    /// <summary>Reserve contiguous clusters before streaming a new file.
    /// Throws when the device is unsupported or no contiguous extent fits.
    /// Existing files are never overwritten. Requires a mounted SD volume.</summary>
    public static ContiguousFileWriter CreateContiguousFile(StorageDevice device,string path,long expectedLength)
        =>new ContiguousFileWriter(GetPath(device,path),expectedLength);
    public static ContiguousFileWriter CreateContiguousFile(string fullPath,long expectedLength)
        =>new ContiguousFileWriter(fullPath,expectedLength);
    /// <summary>Mount a physical disc (or ODE-provided disc) at dvd:/.</summary>
    public static bool MountDisc(DiscFormat format)=>NativeStorage.MountDisc((int)format);
    /// <summary>Mount a plain GameCube ISO/GCM by full mounted-volume path as dvd:/.</summary>
    public static bool MountDisc(string imagePath)
    {
        if(imagePath==null)throw new ArgumentNullException("imagePath");
        return NativeStorage.MountDiscImage(imagePath);
    }
    /// <summary>Select a contiguous plain GameCube ISO/GCM on GC Loader's
    /// physical disc interface and verify its complete boot header by reading
    /// that interface. Requires the GC Loader volume already mounted, dvd:/
    /// unmounted, and all writers closed. Unlike MountDisc(string), this
    /// changes the hardware mapping. Throws on unsupported hardware or failure.
    /// On failure retain both images; a drive timeout can reset the mapping.
    /// Do not modify the selected image or remount GC Loader before launching.</summary>
    public static void SelectGcLoaderDiscImage(string imagePath)
    {
        if(imagePath==null)throw new ArgumentNullException("imagePath");
        NativeStorage.SelectGcLoaderDiscImage(imagePath);
    }
    /// <summary>Mount the currently loaded game disc or ODE-selected game.</summary>
    public static bool MountDisc()=>MountDisc(DiscFormat.Fst);
    /// <summary>Read the mounted GameCube boot header and optional opening.bnr
    /// artwork/text. Works for real media, ODE-loaded discs and ISO-backed dvd:/.
    /// Use the selected PAL language for BNR2; BNR1 has one language record.
    /// Throws if dvd:/ is unmounted or not a GameCube FST mount.</summary>
    public static DiscIdentity GetMountedDiscIdentity(
        DiscBannerLanguage language = DiscBannerLanguage.English)
    {
        if ((int)language < 0 || (int)language > 5)
            throw new ArgumentOutOfRangeException("language");
        byte[] header = NativeStorage.DiscHeader();
        DiscBanner? banner = null;
        if (FileExists(StorageDevice.DvdDrive, "opening.bnr"))
        {
            byte[] raw = ReadAllBytes(StorageDevice.DvdDrive, "opening.bnr");
            banner = DiscBanner.TryParse(raw, language);
        }
        return DiscIdentity.ParseHeader(header, banner);
    }
    public static bool IsMounted(StorageDevice device)=>NativeStorage.IsMounted((int)device);
    /// <summary>Physical block interface backing the current filesystem mount.
    /// Returns None for unmounted devices, DVD filesystems and native saves.</summary>
    public static StorageMedia GetMountedMedia(StorageDevice device)=>(StorageMedia)NativeStorage.MountedMedia((int)device);
    public static void Unmount(StorageDevice device)=>NativeStorage.Unmount((int)device);
    public static string GetPath(StorageDevice device,string path)=>NativeStorage.GetPath((int)device,path);
    public static bool FileExists(StorageDevice device,string path)=>IO.File.Exists(GetPath(device,path));
    public static bool DirectoryExists(StorageDevice device,string path)=>IO.Directory.Exists(GetPath(device,path));
    public static byte[] ReadAllBytes(StorageDevice device,string path)=>IO.File.ReadAllBytes(GetPath(device,path));
    public static void WriteAllBytes(StorageDevice device,string path,byte[] data)=>IO.File.WriteAllBytes(GetPath(device,path),data);
    public static IO.DirectoryInfo CreateDirectory(StorageDevice device,string path)=>IO.Directory.CreateDirectory(GetPath(device,path));
    public static IEnumerable<string> EnumerateFiles(StorageDevice device,string path)=>IO.Directory.EnumerateFiles(GetPath(device,path));
    public static IEnumerable<string> EnumerateDirectories(StorageDevice device,string path)=>IO.Directory.EnumerateDirectories(GetPath(device,path));
    public static string[] GetFiles(StorageDevice device,string path)=>IO.Directory.GetFiles(GetPath(device,path));
    public static string[] GetDirectories(StorageDevice device,string path)=>IO.Directory.GetDirectories(GetPath(device,path));
    public static IO.FileStream Open(StorageDevice device,string path,global::System.IO.FileMode mode,global::System.IO.FileAccess access,global::System.IO.FileShare share)=>IO.File.Open(GetPath(device,path),mode,access,share);
    public static void DeleteFile(StorageDevice device,string path)=>IO.File.Delete(GetPath(device,path));
    public static void DeleteDirectory(StorageDevice device,string path,bool recursive)=>IO.Directory.Delete(GetPath(device,path),recursive);
}
public sealed class MemoryCardIdentity
{
    public string GameCode {get;}
    public string CompanyCode {get;}
    public MemoryCardIdentity(string gameCode,string companyCode){GameCode=gameCode;CompanyCode=companyCode;}
}
public sealed class MemoryCardEntry
{
    public string Name {get;}
    public int Length {get;}
    internal MemoryCardEntry(string name,int length){Name=name;Length=length;}
}
public sealed class MemoryCardSaveOptions
{
    public string Title {get;set;}="";
    public string Comment {get;set;}="";
    /// <summary>Optional 96x32 tiled RGB5A3 image (6144 bytes).</summary>
    public byte[]? Banner {get;set;}
    /// <summary>Optional 32x32 tiled RGB5A3 image (2048 bytes).</summary>
    public byte[]? Icon {get;set;}
}
public sealed class MemoryCard : IDisposable
{
    private readonly StorageDevice device;
    private readonly int session;
    private bool disposed;
    private MemoryCard(StorageDevice device,int session){this.device=device;this.session=session;}
    public static MemoryCard Mount(StorageDevice device,MemoryCardIdentity identity)
    {
        if(identity==null)throw new ArgumentNullException("identity");
        if(!NativeStorage.CardMount((int)device,identity.GameCode,identity.CompanyCode))throw new global::System.IO.IOException("Memory card unavailable.");
        int session=0;
        try{
            // Capture the acquired lease even if the card was just removed.
            // Reads validate freshness; cleanup only releases this generation.
            session=MemoryCardManager.Check(NativeStorage.CardSession((int)device));
            if(session==0)throw new global::System.IO.IOException("Memory card mount has no active session.");
            return new MemoryCard(device,session);
        }catch{if(session>0)NativeStorage.CardRelease((int)device,session);throw;}
    }
    private void CheckDisposed(){if(disposed)throw new ObjectDisposedException("MemoryCard");}
    private void Check(){CheckDisposed();MemoryCardManager.Check(NativeStorage.CardValidateSession((int)device,session));}
    private byte[] ReadSerialData(int fields)
    {
        CheckDisposed();
        if(!Dolphin.Threading.Tasks.Scheduler.IsApplicationThread)throw new InvalidOperationException("Read memory card serials on the application executor.");
        Check();
        var bytes=new byte[MemoryCardSerials.NativeBytes];
        MemoryCardManager.Check(NativeStorage.CardReadSerials((int)device,session,fields,bytes));
        return bytes;
    }
    /// <summary>Read the twelve-byte device flash ID from this mounted card.
    /// Requires the application executor; unsupported host backends throw.</summary>
    public MemoryCardFlashId ReadDeviceSerial()=>MemoryCardFlashId.FromBytes(ReadSerialData(1));
    /// <summary>Read the formatted-container serial. This is separate from
    /// the device flash ID and can change when the card is formatted.</summary>
    public ulong ReadContainerSerial()=>MemoryCardSerials.ContainerFromNative(ReadSerialData(2));
    /// <summary>Read both serials from the same mounted-card session.
    /// A removed or replaced card invalidates this handle.</summary>
    public MemoryCardSerials ReadSerials()=>MemoryCardSerials.FromNative(ReadSerialData(3));
    internal void CheckRecordOwner()=>Check();
    public byte[] ReadAllBytes(string name){Check();return NativeStorage.CardRead((int)device,name);}
    public MemoryCardBlocks OpenRecordBlocks(string name,int blocks,MemoryCardSaveOptions options,int identity)
    {Check();return new MemoryCardBlocks(this,(int)device,name,blocks,options,identity);}
    public CardRecordStore OpenRecordStore(string name,int blocks,MemoryCardSaveOptions options,int identity)
    {return new CardRecordStore(OpenRecordBlocks(name,blocks,options,identity),true);}
    public void WriteAllBytes(string name,byte[] data){Check();NativeStorage.CardWrite((int)device,name,data);}
    public void Delete(string name){Check();NativeStorage.CardDelete((int)device,name);}
    public void WriteSave(string name,byte[] data,MemoryCardSaveOptions options)
    {
        Check();if(options==null)throw new ArgumentNullException("options");
        NativeStorage.CardWriteSave((int)device,name,data,options.Title,options.Comment,options.Banner,options.Icon);
    }
    public MemoryCardEntry[] GetEntries()
    {
        Check();var names=NativeStorage.CardEntries((int)device);var entries=new MemoryCardEntry[names.Length];
        for(var i=0;i<names.Length;i++)entries[i]=new MemoryCardEntry(names[i],NativeStorage.CardLength((int)device,names[i]));
        return entries;
    }
    public void Dispose(){if(!disposed){disposed=true;NativeStorage.CardRelease((int)device,session);}}
}
