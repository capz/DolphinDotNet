using System;
namespace Dolphin.Graphics;

/// <summary>Compatibility API for the console firmware font. New code can use Font.FromSystem.</summary>
public sealed class PlatformFont : IDisposable
{
    internal readonly Font Value;
    private PlatformFont(Font font){Value=font;}
    public static PlatformFont Load(bool linear=true)=>new PlatformFont(Font.FromSystem(linear));
    public Texture2D Texture=>Value.Texture;
    public int CellWidth=>Value.CellWidth;
    public int CellHeight=>Value.CellHeight;
    public int Ascent=>Value.Ascent;
    public int Descent=>Value.Descent;
    public int LineHeight=>Value.LineHeight;
    public int FirmwareEncoding=>Value.FirmwareEncoding;
    public int SharedFirmwareBytes=>Value.SharedFirmwareBytes;
    public int NativeBytes=>Value.NativeBytes;
    public Vector2 MeasureText(string text,float scale=1)=>Value.MeasureText(text,scale);
    public void Dispose()=>Value.Dispose();
}
