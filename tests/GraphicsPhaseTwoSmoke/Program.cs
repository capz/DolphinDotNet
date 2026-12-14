using System;
using Dolphin.Graphics;
internal static class Program
{
    private static void Equal(float a,float b)
    {if(float.IsNaN(a)||float.IsInfinity(a)||Math.Abs(a-b)>.001f)throw new Exception("Layout measurement mismatch.");}
    static int Main()
    {
        var device=GraphicsDevice.Default;
        device.ConfigureDisplay(new DisplayOptions());
        var sampler=new SamplerState(TextureMinFilter.LinearMipmapLinear,TextureMagFilter.Linear,
            maxLod:8,lodBias:-.5f,anisotropy:TextureAnisotropy.Four,biasClamp:true);
        device.ConfigureSampling(sampler);
        try{new SamplerState(TextureMinFilter.Linear,TextureMagFilter.Linear,minLod:2,maxLod:1);return 17;}catch(ArgumentException){}
        try{new SamplerState(TextureMinFilter.Linear,TextureMagFilter.Linear,lodBias:float.NaN);return 18;}catch(ArgumentException){}
        using var texture=Texture2D.Create(4,4,new byte[64]);
        var package=new byte[224];package[0]=68;package[1]=78;package[2]=84;package[3]=88;
        package[4]=2;package[8]=6;package[12]=package[16]=4;package[20]=192;package[24]=3;
        using var mip=Texture2D.FromPackage(package,true);if(mip.MipLevels!=3||mip.NativeBytes!=192)return 15;
        using var font=new BitmapFont(texture,1,1,64,16);
        using var layout=new BitmapTextLayout(font,"AB\tC\nD",4,TextAlignment.Center);
        Equal(layout.Size.X,4);Equal(layout.Size.Y,3);
        if(layout.LineCount!=3||layout.GlyphCount!=4||layout.NativeBytes!=4*6*36)return 1;
        using var tabs=new BitmapTextLayout(font,"\t\t",1);if(tabs.LineCount!=8)return 2;
        using var empty=new BitmapTextLayout(font,"");if(empty.GlyphCount!=0||empty.NativeBytes!=0)return 3;
        try{new BitmapTextLayout(font,"A",.5f);return 4;}catch(ArgumentException){}
        var ascii=new byte[]{65,64,65};
        using var mask=Font.FromAlpha(new byte[16],4,4,1,1,64,16);
        using var shared=mask.Share();
        mask.Dispose();
        try{mask.MeasureText("A");return 26;}catch(ObjectDisposedException){}
        if(shared.NativeBytes!=32||shared.MeasureText("A\tB").X!=6)return 27;
        var dnft=new byte[256];dnft[0]=68;dnft[1]=78;dnft[2]=70;dnft[3]=84;
        dnft[4]=dnft[8]=dnft[12]=1;dnft[16]=64;dnft[20]=16;dnft[24]=224;
        for(int i=0;i<package.Length;i++)dnft[32+i]=package[i];
        using var loaded=Font.FromPackage(dnft);
        if(loaded.NativeBytes!=192||loaded.Texture.MipLevels!=3)return 28;
        var glyphs=new FontGlyph[34];
        glyphs[0]=new FontGlyph(default,1);
        glyphs[31]=new FontGlyph(new RectF(0,0,1,2),2);
        glyphs[33]=new FontGlyph(new RectF(1,1,2,2),3,new Vector2(1,2),1,.5f);
        using var proportional=Font.FromAtlas(new[]{texture,loaded.Texture},glyphs,4,5);
        glyphs[33]=default;
        Equal(proportional.MeasureText("A@\t\r\nA").X,9);
        Equal(proportional.MeasureText("A@\t\r\nA").Y,9);
        var bounds=proportional.GlyphBounds(" A",2);
        Equal(bounds.X,4);Equal(bounds.Y,4);Equal(bounds.Width,2);Equal(bounds.Height,2);
        Equal(proportional.MeasureAscii(ascii,2,2).X,10);
        try{proportional.MeasureAscii(ascii,4);return 30;}catch(ArgumentOutOfRangeException){}
        using var paged=new TextLayout(proportional,"A@A",5,TextAlignment.Right);
        if(paged.LineCount!=2||paged.GlyphCount!=3||paged.NativeBytes!=3*6*36)return 29;
        var builder=new Geometry2DBuilder(1024);
        builder.AddGradient(new RectF(0,0,20,10),Color32.White,Color32.Black,Color32.White,Color32.Black);
        builder.AddCircle(new Vector2(30,30),5,Color32.White,8);
        builder.AddRoundedRectangle(new RectF(50,10,20,30),4,Color32.White,4);
        if(builder.VertexCount!=90)return 5;
        using var geometry=builder.Build();builder.Clear();if(geometry.NativeBytes!=90*36)return 6;
        builder.AddRectangle(new RectF(0,0,4,4),Color32.Black);
        using var rebuilt=builder.Build();builder.Clear();
        if(rebuilt.NativeBytes!=6*36||geometry.NativeBytes!=90*36)return 23;
        var prefix=new VertexPositionColorTexture[6];
        prefix[3].Position.X=float.NaN;
        using var prefixMesh=Mesh.Create(prefix,3,null,0);
        if(prefixMesh.NativeBytes!=3*36)return 24;
        try{Mesh.Create(prefix);return 25;}catch(ArgumentException){}
        var tiny=new Geometry2DBuilder(3);
        try{tiny.AddCircle(default,1,Color32.White,8);return 7;}catch(InvalidOperationException){}
        if(tiny.VertexCount!=0)return 8;
        try{builder.AddCircle(default,float.PositiveInfinity,Color32.White);return 9;}catch(ArgumentException){}
        using var plane=PrimitiveMeshes.Plane(2,3);using var box=PrimitiveMeshes.Box(2,3,4);using var sphere=PrimitiveMeshes.Sphere(1,8,4);
        if(plane.NativeBytes!=4*36+6*2||box.NativeBytes!=24*36+36*2||sphere.NativeBytes!=45*36+144*2)return 10;
        using var billboard=new Billboard();using var capture=new SceneCapture(device,4,4);
        using var rgbCapture=new SceneCapture(device,4,4,NativeTextureFormat.Rgb565);
        if(capture.NativeBytes!=64||rgbCapture.NativeBytes!=32)return 20;
        try{new SceneCapture(device,4,4,NativeTextureFormat.I8);return 21;}catch(ArgumentException){}
        var projected=new Material{Texture=rgbCapture.Texture,TextureCoordinates=TextureCoordinateMode.ScreenProjection};
        var camera=new Camera();var renderer=new Renderer();var material=new Material{Cull=CullMode.None,Sampler=sampler};var transform=new Transform();
        using var draw=new Draw2D(device,new Draw2DOptions{SpriteCapacity=2});
        device.BeginFrame(Color32.Black);
        try{device.ConfigureSampling(default);return 19;}catch(InvalidOperationException){}
        renderer.Begin3D(camera);renderer.DrawMesh(plane,material,transform);renderer.DrawMesh(box,material,transform);
        renderer.DrawMesh(sphere,material,transform);renderer.DrawBillboard(billboard,camera,Vector3.Zero,new Vector2(2,3),material);renderer.End3D();
        capture.Capture(new Viewport(0,0,8,8));rgbCapture.Capture(new Viewport(0,0,8,8));
        renderer.Begin3D(camera);renderer.DrawMesh(plane,projected,transform);renderer.End3D();
        var missingProjection=new Material{SecondaryTexture=texture,TextureCoordinates=TextureCoordinateMode.ScreenProjection};
        renderer.Begin3D(camera);try{renderer.DrawMesh(plane,missingProjection,transform);return 22;}catch(ArgumentException){}renderer.End3D();
        try{capture.Capture(new Viewport(1,0,4,4));return 11;}catch(ArgumentException){}
        try{capture.Capture(new Viewport(0,0,12,12));return 12;}catch(InvalidOperationException){}
        draw.Begin(new Camera2D{Zoom=2});draw.DrawGeometry(geometry,new Vector2(2,3),Color32.White);
        draw.SetSampler(sampler);
        draw.DrawText(proportional,"A@AB",default,Color32.White,2,35,new Vector2(2,2),3,.9f);
        draw.DrawText(proportional,ascii,2,default,Color32.White);
        paged.Draw(draw,default,Color32.White);
        layout.Draw(draw,new Vector2(5,5),Color32.White);empty.Draw(draw,default,Color32.White);
        draw.PushClip(0,0,0,0);draw.DrawGeometry(geometry);draw.PopClip();capture.Draw(draw,new RectF(0,0,4,4),Color32.White);draw.End();device.EndFrame();
        layout.Dispose();try{layout.Draw(draw,default,Color32.White);return 13;}catch(ObjectDisposedException){}
        geometry.Dispose();device.BeginFrame(Color32.Black);draw.Begin();
        try{draw.DrawGeometry(geometry);return 14;}catch(ObjectDisposedException){}
        draw.End();device.EndFrame();
        using var borrowed=new BitmapTextLayout(font,"AB");font.Dispose();
        try{borrowed.Draw(draw,default,Color32.White);return 16;}catch(ObjectDisposedException){}
        device.ConfigureSampling(default);
        return 0;
    }
}
