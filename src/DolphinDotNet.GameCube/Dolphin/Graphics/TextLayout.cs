using System;
namespace Dolphin.Graphics;
public enum TextAlignment { Left,Center,Right }

/// <summary>Reusable, immutable glyph geometry. Borrows the font and pages.
/// Dispose before the font. Wrapping occurs at glyph boundaries.</summary>
public sealed class TextLayout : IDisposable
{
    private readonly Font font;
    private readonly Geometry2D[] runs;
    private bool disposed;
    public Vector2 Size {get;}
    public int GlyphCount {get;}
    public int LineCount {get;}
    public int NativeBytes
    {
        get{
            Check();int bytes=0;
            for(int i=0;i<runs.Length;i++)bytes+=runs[i].NativeBytes;
            return bytes;
        }
    }

    public TextLayout(Font font,string text,float wrapWidth=0,TextAlignment alignment=TextAlignment.Left,float scale=1)
    {
        if(font==null)throw new ArgumentNullException(nameof(font));
        font.Validate(text,scale);GraphicsMath.Finite(wrapWidth);
        if(wrapWidth<0||(int)alignment<0||(int)alignment>2||text.Length>10922)
            throw new ArgumentException("Invalid layout or text exceeds 10922 code units.");
        this.font=font;
        float limit=wrapWidth/scale;
        if(wrapWidth>0&&(limit==0||(font.IsFixed&&limit<font.CellWidth)))
            throw new ArgumentException("Wrap width is less than one cell.");

        // Measure once and build once. Keep adjacent pages together without
        // sorting glyphs that may overlap. No per-glyph position objects.
        float[]? widths=alignment==TextAlignment.Left?null:new float[text.Length*4+1];
        var counts=new int[font.PageCount==1?1:text.Length];
        int page=-1,count=0,visible=0;
        var pen=new TextCursor();
        for(int i=0;i<text.Length;i++){
            var glyph=pen.Step(font,text[i],limit,widths);
            if(glyph.Source.Width==0||glyph.Source.Height==0)continue;
            if(glyph.Page!=page){page=glyph.Page;count++;}
            counts[count-1]++;visible++;
        }
        GlyphCount=visible;LineCount=pen.Line+1;
        float width=wrapWidth==0?pen.Width*scale:wrapWidth;
        Size=new Vector2(width,(pen.Line*(float)font.LineHeight+font.CellHeight)*scale);
        runs=new Geometry2D[count];
        int built=0;
        try{
            pen=new TextCursor();
            Geometry2DBuilder? builder=null;
            for(int i=0;i<text.Length;i++){
                var glyph=pen.Step(font,text[i],limit);
                if(glyph.Source.Width==0||glyph.Source.Height==0)continue;
                var texture=font.GetPage(glyph.Page);
                if(builder==null)builder=new Geometry2DBuilder(counts[built]*6,texture);
                float extra=widths==null?0:width-widths[pen.Line]*scale;
                float left=alignment==TextAlignment.Center?extra*.5f:alignment==TextAlignment.Right?extra:0;
                var destination=glyph.Place(left+pen.X*scale,pen.Line*font.LineHeight*scale,scale);
                builder.AddSprite(new TextureRegion(texture,glyph.Source),destination,Color32.White);
                if(builder.VertexCount==counts[built]*6){
                    runs[built]=builder.Build();built++;builder=null;
                }
            }
        }catch{
            for(int i=0;i<built;i++)runs[i].Dispose();
            throw;
        }
    }

    private void Check(){if(disposed)throw new ObjectDisposedException(nameof(TextLayout));font.Check();}
    public void Draw(Draw2D batch,Vector2 position,Color32 color)
    {
        Check();
        if(batch==null)throw new ArgumentNullException(nameof(batch));
        for(int i=0;i<runs.Length;i++)batch.DrawGeometry(runs[i],position,color);
    }

    public void Dispose()
    {
        if(disposed)return;
        for(int i=0;i<runs.Length;i++)runs[i].Dispose();
        disposed=true;
    }
}
