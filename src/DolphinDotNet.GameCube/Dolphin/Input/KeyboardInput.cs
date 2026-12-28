namespace Dolphin.Input;

/// <summary>GameCube SI scan codes. Text events carry the translated US character separately.</summary>
public static class KeyboardKey
{
    public const int Home=6, End=7, PageUp=8, PageDown=9, F1=64, F12=75,
        Escape=76, Delete=78, Backspace=80, Tab=81, CapsLock=83,
        LeftShift=84, RightShift=85, Control=86, Alt=87, Space=89,
        Left=92, Down=93, Up=94, Right=95, Enter=97;
}

/// <summary>Feed ordered SI reports after BeginFrame. Call Advance once per port after draining it.</summary>
public sealed class KeyboardInput
{
    private readonly int[] previous=new int[4], repeating=new int[4], remaining=new int[4];
    private readonly bool[] caps=new bool[4];
    private readonly int[] events=new int[196];
    private readonly char[] text=new char[196];
    private int connected;
    public bool Connected=>connected!=0;
    public int Count {get;private set;}
    public bool Overflow {get;private set;}
    public int RepeatDelay {get;set;}=450;
    public int RepeatInterval {get;set;}=50;
    public int Code(int index)=>events[index]&255;
    public int Port(int index)=>(events[index]>>8)&3;
    public bool Shift(int index)=>(events[index]&1024)!=0;
    public bool Control(int index)=>(events[index]&2048)!=0;
    public bool Alt(int index)=>(events[index]&4096)!=0;
    public bool Released(int index)=>(events[index]&8192)!=0;
    public bool Repeat(int index)=>(events[index]&16384)!=0;
    public char Character(int index)=>text[index];
    public bool IsHeld(int port,int key)=>key>0&&Held(previous[port],key);
    public void BeginFrame(){Count=0;Overflow=false;}
    public void CancelRepeat(){for(int i=0;i<4;i++)repeating[i]=0;}
    private static bool Held(int report,int key)=>(report&255)==key||((report>>8)&255)==key||((report>>16)&255)==key;
    private static bool Duplicate(int report,int offset,int key)=>offset<16&&Held(report>>(offset+8),key);
    private void Emit(int port,int key,int report,int flags)
    {
        if(Count==events.Length){Overflow=true;return;}
        bool shift=Held(report,84)||Held(report,85);
        bool ctrl=Held(report,86),alt=Held(report,87);
        events[Count]=key|(port<<8)|flags|(shift?1024:0)|(ctrl?2048:0)|(alt?4096:0);
        text[Count++]=ctrl||alt||flags==8192?'\0':Decode(key,shift,caps[port]);
    }
    // A nonzero idle report has bit 24 set. Zero means disconnected.
    public void Sample(int port,int report)
    {
        int old=previous[port];previous[port]=report;
        if(report==0){connected&=~(1<<port);caps[port]=false;repeating[port]=0;}
        else connected|=1<<port;
        if(old==0||report==old)return;
        if(!Held(report,repeating[port]))repeating[port]=0;
        if(Held(report,83)&&!Held(old,83))caps[port]=!caps[port];
        for(int offset=16;offset>=0;offset-=8){
            int key=(old>>offset)&255;
            if(key!=0&&!Held(report,key)&&!Duplicate(old,offset,key))Emit(port,key,report,8192);
        }
        for(int offset=16;offset>=0;offset-=8){
            int key=(report>>offset)&255;
            if(key==0||Held(old,key)||Duplicate(report,offset,key))continue;
            Emit(port,key,report,0);
            if(key==78||key==80||(key>=92&&key<=95)||(!Held(report,86)&&!Held(report,87)&&Decode(key,false,false)>=' ')){
                repeating[port]=key;remaining[port]=RepeatDelay;
            }
        }
    }
    public void Advance(int port,int elapsedMilliseconds)
    {
        int key=repeating[port];
        if(key==0||elapsedMilliseconds<=0||RepeatInterval<=0)return;
        remaining[port]-=elapsedMilliseconds;
        if(remaining[port]>0)return;
        // Keep the original cadence across fractional frames. Skip missed repeats after a stall.
        remaining[port]=RepeatInterval + remaining[port] % RepeatInterval;
        Emit(port,key,previous[port],16384);
    }
    private static char Decode(int code,bool shift,bool capsLock)
    {
        if(code>=0x10&&code<=0x29)return (char)(((shift!=capsLock)?'A':'a')+code-0x10);
        if(code>=0x2a&&code<=0x3f&&code!=0x36){
            const string normal="1234567890-= [];'\\,./\\";
            const string shifted="!@#$%^&*()_+ {}:\"|<>?|";
            return (shift?shifted:normal)[code-0x2a];
        }
        if(code==0x4f)return shift?'~':'`';
        if(code==0x59)return ' ';
        if(code==0x50)return '\b';
        if(code==0x4c)return '\u001b';
        if(code==0x61)return '\r';
        return '\0';
    }
}
