using System;
using Dolphin.Graphics;
using Dolphin.System;
using Dolphin.Input;
using Dolphin.Diagnostics;
using System.Threading.Tasks;

internal static class Program
{
    private static int Main()
    {
        var device=GraphicsDevice.Default;
        int initial=device.NativeBytes;
        using var font=Font.FromSystem();
        if(font.NativeBytes!=96*1024||font.CellWidth<1||font.CellHeight<1||font.LineHeight<1)return 1;
        if(device.NativeBytes!=initial+font.NativeBytes||font.Texture.Width!=512||font.Texture.Height!=192)return 11;
        var narrow=font.MeasureText("iiii");var wide=font.MeasureText("WWWW");if(wide.X<=0||narrow.X!=font.MeasureText("i").X*4)return 2;
        if(font.MeasureText("A\nB").Y!=font.CellHeight+font.LineHeight)return 3;
        try{font.MeasureText(null!);return 4;}catch(ArgumentNullException){}
        try{font.MeasureText("A",0);return 5;}catch(ArgumentOutOfRangeException){}
        using(var second=PlatformFont.Load(false))
        using(var facade=SystemFont.Load())
        {
            if(second.SharedFirmwareBytes!=font.SharedFirmwareBytes||device.NativeBytes!=initial+font.NativeBytes)return 6;
            second.Dispose();
            try{second.MeasureText("A");return 7;}catch(ObjectDisposedException){}
            if(facade.CellWidth!=font.CellWidth||facade.LineHeight!=font.LineHeight||facade.MeasureText("A").X!=font.MeasureText("A").X)return 10;
        }
        int before=device.NativeBytes;device.BeginFrame(Color32.Black);
        try{PlatformFont.Load();return 8;}catch(InvalidOperationException){}
        device.EndFrame();if(device.NativeBytes!=before)return 9;
        using var ui=new Draw2D(device,new Draw2DOptions{Width=640,Height=480,SpriteCapacity=16});
        DebugOverlay.WriteLine("IPL FONT READY");
        while(true){Controller.Update();if(Controller.GetState(0).Start.WasPressed)return 0;device.BeginFrame(new Color32(245,239,217));ui.Begin();ui.DrawText(font,"Native IPL firmware font",new Vector2(32,60),new Color32(35,75,55));ui.DrawText(font,"Proportional: iii WWW 123\nBackpack / Welcome home!",new Vector2(32,125),Color32.Black,.75f);ui.End();device.EndFrame();Task.Delay(1).GetAwaiter().GetResult();}
    }
}
