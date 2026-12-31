using System;
namespace Dolphin.Graphics;

public sealed partial class Draw2D
{
    public void DrawText(PlatformFont font,string text,Vector2 position,Color32 color,float scale=1)
    {
        if(font==null)throw new ArgumentNullException(nameof(font));
        DrawText(font.Value,text,position,color,scale);
    }

    public void DrawText(BitmapFont font,string text,Vector2 position,Color32 color,float scale=1)
    {
        if(font==null)throw new ArgumentNullException(nameof(font));
        DrawText(font.Value,text,position,color,scale);
    }

    /// <summary>Draw a prefix or the entire string. The rotation origin is in scaled
    /// pixels relative to position. SpriteCapacity enables bulk submission in painter order.</summary>
    public void DrawText(Font font,string text,Vector2 position,Color32 color,float scale=1,
                         float rotationDegrees=0,Vector2 origin=default,int visibleCharacters=-1,float stretch=1)
    {
        Require();
        if(font==null)throw new ArgumentNullException(nameof(font));
        font.Validate(text,scale);
        GraphicsMath.Finite(rotationDegrees);
        int end=visibleCharacters<0?text.Length:Math.Min(visibleCharacters,text.Length);
        if(!(stretch>0&&stretch<=1024))throw new ArgumentOutOfRangeException(nameof(stretch));
        DrawGlyphs(font,text,null,end,position,color,scale,rotationDegrees,origin,stretch);
    }

    /// <summary>Draw a prefix of a reusable ASCII buffer without allocating a string.</summary>
    public void DrawText(Font font,byte[] text,int length,Vector2 position,Color32 color,float scale=1)
    {
        Require();
        if(font==null)throw new ArgumentNullException(nameof(font));
        font.ValidateAscii(text,length,scale);
        DrawGlyphs(font,null,text,length,position,color,scale,0,default,1);
    }

    private void DrawGlyphs(Font font,string? text,byte[]? ascii,int end,Vector2 position,Color32 color,
                            float scale,float rotationDegrees,Vector2 origin,float stretch)
    {
        float cosine=1,sine=0;
        if(rotationDegrees!=0){
            float angle=rotationDegrees*.01745329252f;
            cosine=NativeGraphics.DrawCos(angle);sine=NativeGraphics.DrawSin(angle);
        }
        var pen=new TextCursor();
        int used=0;
        for(int i=0;i<end;i++){
            var glyph=pen.Step(font,text!=null?text[i]:(char)ascii![i],0);
            if(glyph.Source.Width==0||glyph.Source.Height==0)continue;
            var page=font.GetPage(glyph.Page);
            var dest=glyph.Place(position.X+pen.X*scale*stretch,position.Y+pen.Line*font.LineHeight*scale,scale,stretch);
            if(spriteTextures.Length==0){
                var pivot=rotationDegrees==0?default:new Vector2(position.X+origin.X-dest.X,position.Y+origin.Y-dest.Y);
                DrawTexture(page,glyph.Source,dest,color,rotationDegrees,pivot);
                continue;
            }
            float x=dest.X,y=dest.Y,left=0,top=0;
            if(rotationDegrees!=0){
                x=position.X+origin.X;y=position.Y+origin.Y;
                left=dest.X-x;top=dest.Y-y;
            }
            var src=glyph.Source;
            StageSprite(used,x,y,left,top,left+dest.Width,top+dest.Height,cosine,sine,
                        src.X/page.Width,src.Y/page.Height,src.Width/page.Width,src.Height/page.Height);
            spriteTextures[used]=page.Token;spriteColors[used]=unchecked((int)color.Packed);
            if(++used==spriteTextures.Length){SubmitSprites(used);used=0;}
        }
        if(used!=0)SubmitSprites(used);
    }
}
