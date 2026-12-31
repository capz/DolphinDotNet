using Dolphin.Graphics;
using Dolphin.Input;

internal static class Program
{
    private static void Main()
    {
        var device = GraphicsDevice.Default;
        while (true)
        {
            Controller.Update();
            device.BeginFrame(new Color32(12, 18, 31));
            device.EndFrame();
        }
    }
}
