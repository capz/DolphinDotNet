using System;
namespace Dolphin.Graphics;

/// <summary>Compatibility wrapper around TextLayout.</summary>
public sealed class BitmapTextLayout : IDisposable
{
    private readonly TextLayout layout;
    public Vector2 Size=>layout.Size;
    public int GlyphCount=>layout.GlyphCount;
    public int LineCount=>layout.LineCount;
    public int NativeBytes=>layout.NativeBytes;
    public BitmapTextLayout(BitmapFont font,string text,float wrapWidth=0,
                            TextAlignment alignment=TextAlignment.Left,float scale=1)
    {
        if(font==null)throw new ArgumentNullException(nameof(font));
        layout=new TextLayout(font.Value,text,wrapWidth,alignment,scale);
    }
    public void Draw(Draw2D batch,Vector2 position,Color32 color)=>layout.Draw(batch,position,color);
    public void Dispose()=>layout.Dispose();
}
