using System;

namespace Dolphin.Modules;

internal static class NativeModule
{
    private static Exception Unsupported() => new PlatformNotSupportedException("GameCube modules require a DolphinDotNet AOT build.");
    internal static int ModuleCheckThread() => throw Unsupported();
    internal static int ModuleLoad(string name, string path) => throw Unsupported();
    internal static int ModuleInfo(int token, int field) => throw Unsupported();
    internal static int ModuleEnter(int token, int ordinal) => throw Unsupported();
    internal static int ModuleLeave(int token) => throw Unsupported();
    internal static int ModuleDispose(int token) => throw Unsupported();
}
