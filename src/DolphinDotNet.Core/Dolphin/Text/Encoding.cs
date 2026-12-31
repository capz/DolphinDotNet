using System;
namespace Dolphin.Text;
internal static class NativeText
{
    internal static int TextArrayLength(object value)=>throw new NotSupportedException("AOT intrinsic");
    internal static object? TextArrayItem(object value,int index)=>throw new NotSupportedException("AOT intrinsic");
    internal static string TextCase(string value,bool lowercase)=>throw new NotSupportedException("AOT intrinsic");
    internal static bool TextRangeEqual(string a,int startA,string b,int startB,int count,bool ignoreCase)=>throw new NotSupportedException("AOT intrinsic");
    internal static int TextCompare(string? a,string? b,bool ignoreCase)=>throw new NotSupportedException("AOT intrinsic");
    internal static int TextHash(string text,bool ignoreCase)=>throw new NotSupportedException("AOT intrinsic");
    internal static byte[] Encode(string text,int codePage,bool strict)=>throw new NotSupportedException("AOT intrinsic");
    internal static string Decode(byte[] data,int offset,int count,int codePage,bool strict)=>throw new NotSupportedException("AOT intrinsic");
    internal static string FromChars(char[] chars,int offset,int count)=>throw new NotSupportedException("AOT intrinsic");
    internal static int ByteCount(string text,int codePage,bool strict)=>throw new NotSupportedException("AOT intrinsic");
    internal static int CharsByteCount(char[] chars,int offset,int count,int codePage,bool strict)=>throw new NotSupportedException("AOT intrinsic");
    internal static byte[] EncodeChars(char[] chars,int offset,int count,int codePage,bool strict)=>throw new NotSupportedException("AOT intrinsic");
    internal static int EncodeInto(string text,int offset,int count,byte[] bytes,int byteOffset,int codePage,bool strict)=>throw new NotSupportedException("AOT intrinsic");
    internal static int CharCount(byte[] bytes,int offset,int count,int codePage,bool strict)=>throw new NotSupportedException("AOT intrinsic");
    internal static char[] DecodeChars(byte[] bytes,int offset,int count,int codePage,bool strict)=>throw new NotSupportedException("AOT intrinsic");
}
public class Encoding
{
    public int CodePage {get;}
    internal bool Strict {get;}
    private readonly bool bom;
    protected Encoding(int codePage,bool bom,bool strict){CodePage=codePage;this.bom=bom;Strict=strict;}
    public static Encoding UTF8=>new UTF8Encoding(true);
    public static Encoding Unicode=>new UnicodeEncoding(false,true);
    public static Encoding BigEndianUnicode=>new UnicodeEncoding(true,true);
    public static Encoding ASCII=>new Encoding(20127,false,false);
    public static Encoding GetEncoding(int codePage){if(codePage==65001)return UTF8;if(codePage==1200)return Unicode;if(codePage==1201)return BigEndianUnicode;if(codePage==20127)return ASCII;if(codePage==28591)return new Encoding(28591,false,false);throw new NotSupportedException("Encoding is not available.");}
    public static Encoding GetEncoding(string name){if(name==null)throw new ArgumentNullException("name");if(name=="utf-8"||name=="UTF-8")return UTF8;if(name=="utf-16"||name=="UTF-16")return Unicode;if(name=="ascii"||name=="ASCII")return ASCII;throw new NotSupportedException("Encoding is not available.");}
    public byte[] GetBytes(string text)=>NativeText.Encode(text,CodePage,Strict);
    public byte[] GetBytes(char[] chars)=>NativeText.EncodeChars(chars,0,chars==null?0:chars.Length,CodePage,Strict);
    public byte[] GetBytes(char[] chars,int index,int count)=>NativeText.EncodeChars(chars,index,count,CodePage,Strict);
    public int GetBytes(string text,int charIndex,int charCount,byte[] bytes,int byteIndex)=>NativeText.EncodeInto(text,charIndex,charCount,bytes,byteIndex,CodePage,Strict);
    public int GetByteCount(string text)=>NativeText.ByteCount(text,CodePage,Strict);
    public int GetByteCount(char[] chars)=>NativeText.CharsByteCount(chars,0,chars==null?0:chars.Length,CodePage,Strict);
    public string GetString(byte[] bytes)=>GetString(bytes,0,bytes==null?0:bytes.Length);
    public string GetString(byte[] bytes,int index,int count)=>NativeText.Decode(bytes,index,count,CodePage,Strict);
    public char[] GetChars(byte[] bytes)=>NativeText.DecodeChars(bytes,0,bytes==null?0:bytes.Length,CodePage,Strict);
    public int GetCharCount(byte[] bytes)=>NativeText.CharCount(bytes,0,bytes==null?0:bytes.Length,CodePage,Strict);
    public byte[] GetPreamble(){if(!bom)return new byte[0];if(CodePage==65001)return new byte[]{239,187,191};if(CodePage==1200)return new byte[]{255,254};if(CodePage==1201)return new byte[]{254,255};return new byte[0];}
}
public sealed class UTF8Encoding : Encoding
{
    public UTF8Encoding():this(false,false){}
    public UTF8Encoding(bool encoderShouldEmitUTF8Identifier):this(encoderShouldEmitUTF8Identifier,false){}
    public UTF8Encoding(bool encoderShouldEmitUTF8Identifier,bool throwOnInvalidBytes):base(65001,encoderShouldEmitUTF8Identifier,throwOnInvalidBytes){}
}
public sealed class UnicodeEncoding : Encoding
{
    public UnicodeEncoding():this(false,true,false){}
    public UnicodeEncoding(bool bigEndian,bool byteOrderMark):this(bigEndian,byteOrderMark,false){}
    public UnicodeEncoding(bool bigEndian,bool byteOrderMark,bool throwOnInvalidBytes):base(bigEndian?1201:1200,byteOrderMark,throwOnInvalidBytes){}
}
