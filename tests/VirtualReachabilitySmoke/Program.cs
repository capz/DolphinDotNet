using System;
using System.Collections.Generic;
using System.IO;
using System.Threading.Tasks;

internal interface ICounter { int Read(); int Add(int value); }
internal interface IProducer<out T> { T Get(); }
internal interface IOverloaded { int Read(string text); }
internal sealed class Overloaded : IOverloaded
{
    public int Read(int value)=>value;
    public int Read(string text)=>text.Length;
}
internal sealed class Producer : IProducer<string> { public string Get()=>"label"; }
internal sealed class Label : IEquatable<Label>,IComparable<Label>
{
    private readonly int value;
    internal Label(int value){this.value=value;}
    public override string ToString()=>"label";
    public bool Equals(Label other)=>other!=null&&value==other.value;
    public override bool Equals(object other)=>other is Label label&&Equals(label);
    public override int GetHashCode()=>value;
    public int CompareTo(Label other)=>other==null?1:value-other.value;
}
internal class Counter
{
    public virtual int Read()=>11;
    // This slot is never invoked. Retaining its body would introduce tasks,
    // Scheduler and an unnecessary background thread into this sync program.
    public virtual Task<int> UnusedAsync()=>Task.Run(()=>1);
}
internal sealed class DerivedCounter : Counter,ICounter
{
    public override int Read()=>42;
    int ICounter.Add(int value)=>Read()+value;
}
internal sealed class OtherCounter : Counter
{
    public override int Read()=>7;
}
internal sealed class GenericCounter<T> : ICounter
{
    public int Read()=>17;
    public int Add(int value)=>Read()+value;
}
internal static class Program
{
    private static int Read(Counter counter)=>counter.Read();
    private static int Main()
    {
        var stream=new MemoryStream(new byte[]{23});
        if(stream.ReadByte()!=23)return 1;
        Counter counter=new DerivedCounter();
        if(Read(counter)!=42||Read(new OtherCounter())!=7)return 2;
        ICounter contract=(ICounter)counter;
        if(contract.Read()!=42||contract.Add(3)!=45)return 3;
        Func<int> callback=counter.Read;
        if(callback()!=42)return 4;
        ICounter generic=new GenericCounter<string>();
        if(generic.Read()!=17||generic.Add(3)!=20)return 5;
        IProducer<object> covariant=new Producer();
        if(!object.Equals(covariant.Get(),"label"))return 6;
        object boxed=new Label(23);
        if(boxed.ToString()!="label"||boxed.GetHashCode()!=23||!boxed.Equals(new Label(23)))return 7;
        if(!EqualityComparer<Label>.Default.Equals(new Label(23),new Label(23))||
            Comparer<Label>.Default.Compare(new Label(23),new Label(25))>=0)return 8;
        var overloaded=new Overloaded();IOverloaded overloadedContract=overloaded;
        if(overloaded.Read(9)!=9||overloadedContract.Read("label")!=5)return 9;
        stream.Dispose();
        return 0;
    }
}
