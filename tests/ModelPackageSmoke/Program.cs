using Dolphin.Graphics;
using Dolphin.Storage;

// This application must link without any runtime source-format importers.
internal static class Program
{
    private static int Main()
    {
        if (!Storage.Mount(StorageDevice.SdSerialPort2)) return 1;
        const string path = "sd:/animated.dndmodel";
        using (var model = Model.LoadAsync(path).Result)
        {
            if (model.Animations.Count != 5 || !model.IsResident) return 2;
        }
        using (var model = Model.FromPackage(Dolphin.IO.File.ReadAllBytes(path)))
        {
            if (model.Animations.Count != 5 || !model.IsResident) return 3;
        }
        return 0;
    }
}
