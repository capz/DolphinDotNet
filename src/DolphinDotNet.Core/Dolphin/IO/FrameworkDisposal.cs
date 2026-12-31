namespace Dolphin.IO;

// Compiler adapters for the final public System.IO disposal entry points.
// Keep these separate from genuine virtual/base calls to the Dolphin facades.
internal static class FrameworkDisposal
{
    internal static void DisposeStream(Stream receiver)=>receiver.Close();
    internal static void DisposeReader(TextReader receiver)=>receiver.Dispose();
    internal static void DisposeWriter(TextWriter receiver)=>receiver.Dispose();
}
