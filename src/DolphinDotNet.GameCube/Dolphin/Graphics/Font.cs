using System;
using System.Threading;
using System.Threading.Tasks;
using Dolphin.Memory;

namespace Dolphin.Graphics;

/// <summary>Source rectangle in one atlas page, placement relative to the pen,
/// and distance to the next pen position. A blank glyph may still advance.</summary>
public readonly struct FontGlyph
{
    public readonly RectF Source;
    public readonly Vector2 Offset;
    public readonly float Advance;
    public readonly int Page;
    public readonly float Scale;

    public FontGlyph(RectF source,float advance,Vector2 offset=default,int page=0,float scale=1)
    {
        Source=source;Advance=advance;Offset=offset;Page=page;Scale=scale;
    }

    internal RectF Place(float x,float y,float scale,float stretch=1)
        =>new RectF(x+Offset.X*scale*stretch,y+Offset.Y*scale,Source.Width*Scale*scale*stretch,Source.Height*Scale*scale);
}

/// <summary>Fixed-cell, proportional, or firmware text. Load between frames.
/// All measurements use unscaled font pixels unless a scale is supplied.</summary>
public sealed class Font : IDisposable
{
    private sealed class Atlas
    {
        internal readonly Texture2D[] Pages;
        internal readonly bool Owned;
        internal int Users=1;

        internal Atlas(Texture2D[] pages,bool owned){Pages=pages;Owned=owned;}
    }

    private readonly Atlas atlas;
    private readonly int[]? firmware;
    private readonly FontGlyph[]? glyphs;
    private bool disposed;

    internal bool IsFixed=>firmware==null&&glyphs==null;
    public int FirstCharacter {get;}
    public int CharacterCount {get;}
    public int CellWidth {get;}
    public int CellHeight {get;}
    public int LineHeight {get;}
    public int Ascent=>firmware==null?CellHeight:firmware[2];
    public int Descent=>firmware==null?0:firmware[3];
    /// <summary>0 for ANSI, 1 for Shift-JIS, -1 for custom fonts.</summary>
    public int FirmwareEncoding=>firmware==null?-1:firmware[5];
    public int SharedFirmwareBytes=>firmware==null?0:firmware[6];
    public int PageCount=>atlas.Pages.Length;
    /// <summary>Borrowed first page. Dispose the owning font or external texture owner.</summary>
    public Texture2D Texture=>atlas.Pages[0];
    public Texture2D GetPage(int page)
    {
        if(disposed)throw new ObjectDisposedException(nameof(Font));
        var texture=atlas.Pages[page];
        texture.Check();
        return texture;
    }
    /// <summary>Texture payload across all pages. Count shared pages once across handles.</summary>
    public int NativeBytes
    {
        get
        {
            Check();int bytes=0;
            for(int i=0;i<atlas.Pages.Length;i++)bytes+=atlas.Pages[i].NativeBytes;
            return bytes;
        }
    }

    private Font(Atlas atlas,int first,int count,int width,int height,int lineHeight,
                 FontGlyph[]? glyphs,int[]? firmware)
    {
        this.atlas=atlas;this.glyphs=glyphs;this.firmware=firmware;
        FirstCharacter=first;CharacterCount=count;CellWidth=width;CellHeight=height;LineHeight=lineHeight;
    }

    /// <summary>Create another independently disposable handle to the same pages and metrics.</summary>
    public Font Share()
    {
        Check();
        var copy=new Font(atlas,FirstCharacter,CharacterCount,CellWidth,CellHeight,LineHeight,glyphs,firmware);
        atlas.Users++;
        return copy;
    }

    /// <summary>Proportional printable ASCII from the console firmware, with a shared IA4 atlas.</summary>
    public static Font FromSystem(bool linear=true)
    {
        var metrics=new int[8+95*5];
        var texture=Texture2D.CreatePlatformFont(metrics,linear);
        return new Font(new Atlas(new[]{texture},true),32,95,metrics[0],metrics[1],metrics[4],null,metrics);
    }

    /// <summary>Borrow a texture containing consecutive fixed-size cells in row-major order.</summary>
    public static Font FromTexture(Texture2D texture,int cellWidth,int cellHeight,int firstCharacter=32,int characterCount=96)
        =>Fixed(texture,cellWidth,cellHeight,firstCharacter,characterCount,false);

    private static Font Fixed(Texture2D texture,int w,int h,int first,int count,bool owned)
    {
        if(texture==null)throw new ArgumentNullException(nameof(texture));
        texture.Check();
        if(w<1||h<1||texture.Width%w!=0||texture.Height%h!=0||first<0||first>65535||
           count<1||count>65536-first||count>(texture.Width/w)*(texture.Height/h))
            throw new ArgumentException("Invalid bitmap font metrics.");
        return new Font(new Atlas(new[]{texture},owned),first,count,w,h,h,null,null);
    }

    /// <summary>Borrow one or more textures and snapshot a consecutive BMP glyph table.
    /// Leave gaps at default for fallback to '?'. The caller owns the textures.</summary>
    public static Font FromAtlas(Texture2D[] pages,FontGlyph[] glyphs,int cellHeight,int lineHeight,int firstCharacter=32)
    {
        if(pages==null||glyphs==null)throw new ArgumentNullException();
        if(pages.Length<1||glyphs.Length<1||firstCharacter<0||firstCharacter>65535||
           glyphs.Length>65536-firstCharacter||cellHeight<1||lineHeight<1||cellHeight>65535||lineHeight>65535)
            throw new ArgumentException("Invalid font metrics.");
        var textures=new Texture2D[pages.Length];
        for(int i=0;i<pages.Length;i++){
            if(pages[i]==null)throw new ArgumentException("Missing font page.");
            pages[i].Check();textures[i]=pages[i];
        }
        var entries=new FontGlyph[glyphs.Length];
        int width=0;
        for(int i=0;i<entries.Length;i++){
            var g=glyphs[i];
            if(g.Scale==0)continue;
            if(g.Page<0||g.Page>=pages.Length||!(g.Advance>=0&&g.Advance<=65535)||!(g.Scale>0&&g.Scale<=1024))
                throw new ArgumentException("Invalid glyph metrics.");
            GraphicsMath.Finite(g.Offset.X);GraphicsMath.Finite(g.Offset.Y);
            _=new TextureRegion(pages[g.Page],g.Source);
            width=Math.Max(width,(int)Math.Ceiling(g.Source.Width*g.Scale));
            entries[i]=g;
        }
        return new Font(new Atlas(textures,false),firstCharacter,entries.Length,width,cellHeight,lineHeight,entries,null);
    }

    /// <summary>Pack a row-major 8-bit coverage mask into a tintable GX IA4 font.</summary>
    public static Font FromAlpha(byte[] alpha,int width,int height,int cellWidth,int cellHeight,
                                 int firstCharacter=32,int characterCount=96,bool linear=false)
    {
        if(alpha==null)throw new ArgumentNullException(nameof(alpha));
        if(width<1||width>1024||height<1||height>1024||alpha.Length!=width*height)
            throw new ArgumentException("Invalid font mask.");
        var pixels=new byte[((width+7)/8)*((height+3)/4)*32];
        int at=0;
        for(int y=0;y<height;y+=4)for(int x=0;x<width;x+=8)
        for(int row=y;row<y+4;row++)for(int col=x;col<x+8;col++){
            int a=row<height&&col<width?alpha[row*width+col]:0;
            pixels[at++]=(byte)(((a+8)/17<<4)|15);
        }
        var texture=Texture2D.CreateNative(width,height,NativeTextureFormat.Ia4,linear);
        try{
            texture.ReplaceNative(pixels);
            return Fixed(texture,cellWidth,cellHeight,firstCharacter,characterCount,true);
        }catch{texture.Dispose();throw;}
    }

    private static int Read(byte[] bytes,int offset)
        =>bytes[offset]|bytes[offset+1]<<8|bytes[offset+2]<<16|bytes[offset+3]<<24;

    /// <summary>Load a DNFT package including the embedded GX texture in its original format.</summary>
    public static Font FromPackage(byte[] bytes,bool linear=false)
    {
        if(bytes==null)throw new ArgumentNullException(nameof(bytes));
        if(bytes.Length<64||Read(bytes,0)!=0x54464e44||Read(bytes,4)!=1||Read(bytes,28)!=0||Read(bytes,24)!=bytes.Length-32)
            throw new ArgumentException("Invalid DNFT font package.");
        var texture=Texture2D.FromFontPackage(bytes,linear);
        try{return Fixed(texture,Read(bytes,8),Read(bytes,12),Read(bytes,16),Read(bytes,20),true);}
        catch{texture.Dispose();throw;}
    }

    public static async Task<Font> LoadAsync(string path,CancellationToken cancellationToken=default)
    {
        var bytes=await Dolphin.IO.File.ReadAllBytesAsync(path,cancellationToken);
        cancellationToken.ThrowIfCancellationRequested();
        return FromPackage(bytes);
    }

    /// <summary>Restore a DNFT package cached in caller-owned ARAM. The buffer may be reused after completion.</summary>
    public static async Task<Font> FromAramAsync(AramBuffer package,CancellationToken cancellationToken=default)
    {
        if(package==null)throw new ArgumentNullException(nameof(package));
        cancellationToken.ThrowIfCancellationRequested();
        var bytes=new byte[package.Length];
        await package.ReadAsync(0,bytes,0,bytes.Length,cancellationToken);
        cancellationToken.ThrowIfCancellationRequested();
        return FromPackage(bytes);
    }

    internal void Check()
    {
        if(disposed)throw new ObjectDisposedException(nameof(Font));
        Texture.Check();
    }

    public FontGlyph GetGlyph(char character)
    {
        Check();
        return Lookup(character);
    }

    internal FontGlyph Lookup(char c)
    {
        int i=c-FirstCharacter;
        if(i<0||i>=CharacterCount||(glyphs!=null&&glyphs[i].Scale==0))i='?'-FirstCharacter;
        if(i<0||i>=CharacterCount)return new FontGlyph(default,CellWidth);
        if(glyphs!=null)return glyphs[i];
        if(firmware!=null){
            int at=8+i*5;
            var region=i==0?default:new RectF(firmware[at],firmware[at+1],firmware[at+2],firmware[at+3]);
            return new FontGlyph(region,firmware[at+4]);
        }
        int columns=Texture.Width/CellWidth;
        return new FontGlyph(new RectF(i%columns*CellWidth,i/columns*CellHeight,CellWidth,CellHeight),CellWidth);
    }

    internal void Validate(string text,float scale)
    {
        Check();
        if(text==null)throw new ArgumentNullException(nameof(text));
        if(!(scale>0&&scale<=1024))throw new ArgumentOutOfRangeException(nameof(scale));
    }

    public Vector2 MeasureText(string text,float scale=1)
    {
        Validate(text,scale);
        var pen=new TextCursor();
        for(int i=0;i<text.Length;i++)pen.Step(this,text[i],0);
        return new Vector2(pen.Width*scale,(pen.Line*(float)LineHeight+CellHeight)*scale);
    }

    /// <summary>Measure a prefix of a reusable ASCII buffer without allocating a string.</summary>
    public Vector2 MeasureAscii(byte[] text,int length,float scale=1)
    {
        ValidateAscii(text,length,scale);
        var pen=new TextCursor();
        for(int i=0;i<length;i++)pen.Step(this,(char)text[i],0);
        return new Vector2(pen.Width*scale,(pen.Line*(float)LineHeight+CellHeight)*scale);
    }

    internal void ValidateAscii(byte[] text,int length,float scale)
    {
        Check();
        if(text==null)throw new ArgumentNullException(nameof(text));
        if(length<0||length>text.Length)throw new ArgumentOutOfRangeException(nameof(length));
        if(!(scale>0&&scale<=1024))throw new ArgumentOutOfRangeException(nameof(scale));
    }

    /// <summary>Bounds of visible quads, including glyph offsets and excluding blank advances.</summary>
    public RectF GlyphBounds(string text,float scale=1)
    {
        Validate(text,scale);
        float left=float.MaxValue,top=float.MaxValue,right=float.MinValue,bottom=float.MinValue;
        var pen=new TextCursor();
        for(int i=0;i<text.Length;i++){
            var g=pen.Step(this,text[i],0);
            if(g.Source.Width==0||g.Source.Height==0)continue;
            var r=g.Place(pen.X*scale,pen.Line*LineHeight*scale,scale);
            left=Math.Min(left,r.X);top=Math.Min(top,r.Y);
            right=Math.Max(right,r.X+r.Width);bottom=Math.Max(bottom,r.Y+r.Height);
        }
        return left==float.MaxValue?default:new RectF(left,top,right-left,bottom-top);
    }

    public void Dispose()
    {
        if(disposed)return;
        if(atlas.Users==1&&atlas.Owned)Texture.Dispose();
        atlas.Users--;disposed=true;
    }
}

/// <summary>All text paths share the same fallback, tab stops, advances and line breaks.</summary>
internal struct TextCursor
{
    internal int Line;
    internal float X,Width,Next;
    internal FontGlyph Step(Font font,char c,float wrapWidth,float[]? widths=null)
    {
        if(c=='\r')return default;
        if(c=='\n'){Line++;Next=0;return default;}
        bool tab=c=='\t';
        var glyph=font.Lookup(tab?' ':c);
        int steps=tab?4:1;
        for(int i=0;i<steps;i++){
            if(wrapWidth>0&&Next+glyph.Advance>wrapWidth){
                if(glyph.Advance>wrapWidth)throw new ArgumentException("Wrap width is less than one glyph.");
                Line++;Next=0;
            }
            X=Next;Next+=glyph.Advance;
            if(Next>Width)Width=Next;
            if(widths!=null)widths[Line]=Next;
        }
        return tab?default:glyph;
    }
}
