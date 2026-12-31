using System;
using System.IO;
using Dolphin.Memory;

interface IProbe
{
    int First();
    int Second();
}

abstract class GenericBase<T>
{
    public virtual int Select() => -1;
}

sealed class Concrete : GenericBase<int>
{
    public override int Select() => 50;
}

class Base
{
    // Keep an unused slot before the slots invoked via callvirt and ldvirtftn.
    public virtual int Unused() => -1;
    public virtual int Called() => -1;
    public virtual int Callback() => -1;
    public virtual int First() => -1;
}

sealed class Derived : Base, IProbe
{
    public override int Unused() => -2;
    public override int Called() => 10;
    public override int Callback() => 20;
    int IProbe.Second() => 30;
    public override string ToString() => "probe";
    public override int GetHashCode() => 40;
}

static class Program
{
    static int Invoke(Base receiver)
    {
        Func<int> callback = receiver.Callback;
        if (receiver.Called() != 10 || callback() != 20) return 1;
        if (((IProbe)receiver).Second() != 30) return 2;
        object boxed = receiver;
        if (boxed.ToString() != "probe" || boxed.GetHashCode() != 40) return 3;
        return 0;
    }

    static int Main()
    {
        if (!Aram.Initialize()) return 4;
        GenericBase<int> concrete = new Concrete();
        if (concrete.Select() != 50) return 7;
        using (Stream stream = new MemoryStream(new byte[] { 17, 23 }))
        {
            if (stream.ReadByte() != 17) return 5;
#if EXERCISE_ASYNC
            var bytes = new byte[1];
            if (stream.ReadAsync(bytes, 0, 1).GetAwaiter().GetResult() != 1 || bytes[0] != 23) return 6;
#endif
        }
        return Invoke(new Derived());
    }
}
