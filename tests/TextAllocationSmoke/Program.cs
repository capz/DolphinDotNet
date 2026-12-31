using System;
using System.IO;
using System.Text;
using Dolphin.Threading.Tasks;

internal static class Program
{
    private static int phase;
    private sealed class Reader : TextReader
    {
        private readonly string text;private readonly int failAt;private int position;
        internal int Reads;
        internal Reader(string text,int failAt=-1){this.text=text;this.failAt=failAt;}
        public override int Peek()=>position==text.Length?-1:text[position];
        public override int Read(){if(position==failAt)throw new IOException("read failure");Reads++;return position==text.Length?-1:text[position++];}
    }
    private static void Check(bool value){if(!value)throw new InvalidOperationException("Text allocation contract failed.");}
    private static void Encodings()
    {
        string unicode="A\u00e9\u20ac\ud83d\ude00";
        int[] codes=new[]{65001,1200,1201,20127,28591};
        for(int i=0;i<codes.Length;i++){
            var encoding=Encoding.GetEncoding(codes[i]);
            string value=codes[i]==20127?"ABC":codes[i]==28591?"A\u00e9":unicode;
            byte[] bytes=encoding.GetBytes(value);char[] chars=value.ToCharArray();
            Check(encoding.GetByteCount(value)==bytes.Length&&encoding.GetByteCount(chars)==bytes.Length);
            byte[] fromChars=encoding.GetBytes(chars);Check(fromChars.Length==bytes.Length);
            var destination=new byte[bytes.Length+4];destination[0]=91;destination[destination.Length-1]=92;
            Check(encoding.GetBytes("!"+value+"!",1,value.Length,destination,2)==bytes.Length);
            for(int j=0;j<bytes.Length;j++)Check(fromChars[j]==bytes[j]&&destination[j+2]==bytes[j]);
            Check(destination[0]==91&&destination[1]==0&&destination[destination.Length-1]==92);
            Check(encoding.GetCharCount(bytes)==value.Length&&new string(encoding.GetChars(bytes))==value);
            Check(encoding.GetString(bytes)==value);
            Check(encoding.GetByteCount("")==0&&encoding.GetCharCount(new byte[0])==0);
        }
        var strict=new UTF8Encoding(false,true);var buffer=new byte[]{7,7,7,7};
        try{strict.GetBytes("\ud800",0,1,buffer,0);Check(false);}catch(EncoderFallbackException){}
        Check(buffer[0]==7&&buffer[3]==7);
        try{strict.GetByteCount("\ud800");Check(false);}catch(EncoderFallbackException){}
        try{strict.GetCharCount(new byte[]{0xe2,0x82});Check(false);}catch(DecoderFallbackException){}
        try{Encoding.UTF8.GetBytes("hello",0,5,buffer,0);Check(false);}catch(ArgumentException){}
        Check(buffer[0]==7&&buffer[3]==7);
        Check(Encoding.UTF8.GetString(new byte[]{0xe2,0x82})=="\ufffd");
    }
    private static void ByteWrites()
    {
        var stream=new MemoryStream(32768);
        for(int i=0;i<32768;i++)stream.WriteByte((byte)i);
        Check(stream.Length==32768&&stream.GetBuffer()[32767]==255);
        var region=new byte[]{9,9,9,9,9,9};var sliced=new MemoryStream(region,2,3,true,true);
        sliced.WriteByte(3);sliced.Position=2;sliced.WriteByte(4);
        Check(region[0]==9&&region[2]==3&&region[4]==4&&region[5]==9);
        var gap=new MemoryStream(16);gap.WriteByte(1);gap.Position=4;gap.WriteByte(2);
        Check(gap.Length==5&&gap.GetBuffer()[1]==0&&gap.GetBuffer()[3]==0&&gap.GetBuffer()[4]==2);
        try{new MemoryStream(new byte[1],false).WriteByte(1);Check(false);}catch(NotSupportedException){}
        var disposed=new MemoryStream();disposed.Dispose();
        try{disposed.WriteByte(1);Check(false);}catch(ObjectDisposedException){}
    }
    private static void AsyncReads()
    {
        string text=new string('x',32768);var reader=new Reader(text);
        var read=reader.ReadToEndAsync();Check(reader.Reads==0&&!read.IsCompleted);
        Check(Scheduler.Pump(1)==1&&reader.Reads==1024&&!read.IsCompleted);
        Check(read.GetAwaiter().GetResult()==text);
        reader=new Reader(new string('x',1023)+"\r\ntail");
        Check(reader.ReadLineAsync().GetAwaiter().GetResult()==new string('x',1023));
        Check(reader.ReadLineAsync().GetAwaiter().GetResult()=="tail");
        Check(reader.ReadLineAsync().GetAwaiter().GetResult()==null);
        reader=new Reader("\n");Check(reader.ReadLineAsync().GetAwaiter().GetResult()=="");
        Check(reader.ReadLineAsync().GetAwaiter().GetResult()==null);
        reader=new Reader("");Check(reader.ReadToEndAsync().GetAwaiter().GetResult()=="");
        reader=new Reader(new string('x',1023)+"\ud83d\ude00");
        Check(reader.ReadToEndAsync().GetAwaiter().GetResult()==new string('x',1023)+"\ud83d\ude00");
        reader=new Reader(text,2048);var failed=reader.ReadToEndAsync();
        try{failed.GetAwaiter().GetResult();Check(false);}catch(IOException){}
        Check(failed.IsFaulted&&reader.Reads==2048);
    }
    private static int Main()
    {
        try{phase=1;Encodings();phase=2;ByteWrites();phase=3;AsyncReads();return 0;}
        catch(Exception){return phase;}
    }
}
