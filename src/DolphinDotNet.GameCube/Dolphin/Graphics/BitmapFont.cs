using System;
using System.Threading;
using System.Threading.Tasks;
namespace Dolphin.Graphics;

/// <summary>Compatibility API for fixed-cell fonts. New code can use Font.FromTexture or Font.LoadAsync.</summary>
public sealed class BitmapFont : IDisposable
{
    internal readonly Font Value;
    public Texture2D Texture=>Value.Texture;
    public int CellWidth=>Value.CellWidth;
    public int CellHeight=>Value.CellHeight;
    public int FirstCharacter=>Value.FirstCharacter;
    public int CharacterCount=>Value.CharacterCount;

    public BitmapFont(Texture2D texture,int cellWidth,int cellHeight,int firstCharacter=32,int characterCount=96)
        : this(Font.FromTexture(texture,cellWidth,cellHeight,firstCharacter,characterCount)) { }
    private BitmapFont(Font font){Value=font;}
    public static async Task<BitmapFont> LoadAsync(string path,CancellationToken cancellationToken=default)
        =>new BitmapFont(await Font.LoadAsync(path,cancellationToken));
    public Vector2 MeasureText(string text,float scale=1)=>Value.MeasureText(text,scale);
    public void Dispose()=>Value.Dispose();
}
