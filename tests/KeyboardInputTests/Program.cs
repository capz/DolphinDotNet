using System;
using Dolphin.Input;

internal static class Program
{
    private const int Idle = 1 << 24;
    private static readonly KeyboardInput Keys = new KeyboardInput();
    private static readonly int[] Jitter = { 0, 3, 42, 16, 8, 31, 49, 1, 25 };
    private static readonly bool[] Tested = new bool[256];
    private static readonly bool[] Printed = new bool[128];

    private static int Report(int first, int second = 0) => Idle | (first << 16) | (second << 8);

    private static void Connect(int port, int held = 0)
    {
        Keys.Sample(port, 0);
        Keys.BeginFrame();
        Keys.Sample(port, Report(held));
        Check(Keys.Count == 0 && Keys.Connected, "Connection baseline", held, port, 0);
    }

    private static void Check(bool ok, string step, int key, int port, int time)
    {
        if (!ok)
            throw new InvalidOperationException(step + " key=" + key + " port=" + port + " ms=" + time);
    }

    private static void CheckEvent(int index, int port, int key, char character, int time,
        bool repeat = false, bool released = false, bool shift = false)
    {
        Check(index < Keys.Count && Keys.Code(index) == key && Keys.Port(index) == port,
            "Missing or wrong event", key, port, time);
        Check(Keys.Repeat(index) == repeat && Keys.Released(index) == released && Keys.Shift(index) == shift,
            "Wrong flags", key, port, time);
        Check(Keys.Character(index) == character, "Wrong character", key, port, time);
    }

    private static void Exercise(int key, char character = '\0', bool repeats = false, int shift = 0)
    {
        Tested[key] = true;
        if (character >= ' ') Printed[character] = true;
        for (int port = 0; port < 4; port++)
        {
            // Start with a clean connection. The modifier, if any, is already held.
            Connect(port, shift);
            int report = Report(key, shift);
            Keys.Sample(port, report);
            bool shifted = shift != 0 || key == 0x54 || key == 0x55;
            Check(Keys.Count == 1 && Keys.IsHeld(port, key), "Press", key, port, 0);
            CheckEvent(0, port, key, character, 0, shift: shifted);
            Check(Keys.Control(0) == (key == 0x56) && Keys.Alt(0) == (key == 0x57),
                "Shortcut flags", key, port, 0);

            // Compare against absolute deadlines, independent of the SDK countdown.
            // Each frame here spans at most one interval. Stalls are tested separately.
            int hz = 30 << port;
            int elapsed = 0;
            int emitted = 0;
            for (int frame = 1; elapsed < 1000; frame++)
            {
                int now = port == 3 ? elapsed + Jitter[(frame - 1) % Jitter.Length] : frame * 1000 / hz;
                Keys.BeginFrame();
                Keys.Sample(port, report);
                Keys.Advance(port, now - elapsed);
                int due = repeats && now >= 450 ? 1 + (now - 450) / 50 : 0;
                Check(Keys.Count == due - emitted && Keys.IsHeld(port, key), "Repeat count", key, port, now);
                if (Keys.Count == 1)
                    CheckEvent(0, port, key, character, now, repeat: true, shift: shifted);
                emitted += Keys.Count;
                elapsed = now;
            }

            Keys.BeginFrame();
            Keys.Sample(port, Report(shift));
            Keys.Advance(port, 1000);
            Check(Keys.Count == 1 && !Keys.IsHeld(port, key), "Release", key, port, elapsed);
            CheckEvent(0, port, key, '\0', elapsed, released: true, shift: shift != 0);
            Keys.BeginFrame();
            Keys.Sample(port, report);
            Keys.Advance(port, 449);
            Check(Keys.Count == 1, "Re-press", key, port, 449);
            CheckEvent(0, port, key, character, 449, shift: shifted);
            Keys.BeginFrame();
            Keys.Advance(port, 1);
            Check(Keys.Count == (repeats ? 1 : 0), "Re-press delay", key, port, 450);
            if (repeats) CheckEvent(0, port, key, character, 450, repeat: true, shift: shifted);
            Keys.Sample(port, 0);
        }
    }

    private static void Row(int[] codes, string normal, string shifted)
    {
        if (codes.Length != normal.Length || codes.Length != shifted.Length)
            throw new InvalidOperationException("Incomplete US row");
        for (int i = 0; i < codes.Length; i++)
        {
            Exercise(codes[i], normal[i], true);
            Exercise(codes[i], shifted[i], true, 0x54);
            Exercise(codes[i], shifted[i], true, 0x55);
        }
    }

    private static void UsKeys()
    {
        // Physical US rows, using Dolphin's InputCommon/KeyboardStatus.h SI codes.
        Row(new[] { 0x4f, 0x2a, 0x2b, 0x2c, 0x2d, 0x2e, 0x2f, 0x30, 0x31, 0x32, 0x33, 0x34, 0x35 },
            "\u00601234567890-=", "~!@#$%^&*()_+");
        Row(new[] { 0x20, 0x26, 0x14, 0x21, 0x23, 0x28, 0x24, 0x18, 0x1e, 0x1f, 0x37, 0x38, 0x3b },
            "qwertyuiop[]\\", "QWERTYUIOP{}|");
        Row(new[] { 0x10, 0x22, 0x13, 0x15, 0x16, 0x17, 0x19, 0x1a, 0x1b, 0x39, 0x3a },
            "asdfghjkl;'", "ASDFGHJKL:\"");
        Row(new[] { 0x29, 0x27, 0x12, 0x25, 0x11, 0x1d, 0x1c, 0x3c, 0x3d, 0x3e },
            "zxcvbnm,./", "ZXCVBNM<>?");
        Row(new[] { 0x59, 0x3f }, " \\", " |"); // Space and the alternate backslash.

        for (int key = 0x06; key <= 0x0a; key++) Exercise(key); // Home through Scroll Lock
        Exercise(0x36); // Print Screen
        for (int key = 0x40; key <= 0x4b; key++) Exercise(key); // F1 through F12
        Exercise(0x4c, '\u001b');
        Exercise(0x4d); // Insert
        Exercise(0x4e, '\0', true); // Delete
        Exercise(0x50, '\b', true);
        Exercise(0x51); // Tab
        for (int key = 0x53; key <= 0x58; key++) Exercise(key); // Caps Lock, modifiers and left Windows
        Exercise(0x5a); // Right Windows
        Exercise(0x5b); // Menu
        for (int key = 0x5c; key <= 0x5f; key++) Exercise(key, '\0', true); // Arrows
        Exercise(0x61, '\r');

        int count = 0;
        for (int i = 0; i < Tested.Length; i++) if (Tested[i]) count++;
        if (count != 85) throw new InvalidOperationException("Incomplete SI code coverage");
        for (int i = 32; i <= 126; i++)
            if (!Printed[i]) throw new InvalidOperationException("Missing ASCII " + i);
    }

    private static void ChordsAndTaps()
    {
        const int a = 0x10, b = 0x11;
        Connect(0);
        Keys.Sample(0, Report(a));
        Keys.Sample(0, Idle);
        Keys.Sample(0, Report(a));
        Check(Keys.Count == 3, "Two taps in one frame", a, 0, 0);
        CheckEvent(0, 0, a, 'a', 0);
        CheckEvent(1, 0, a, '\0', 0, released: true);
        CheckEvent(2, 0, a, 'a', 0);

        Keys.BeginFrame();
        Keys.Sample(0, Report(a, b) | b);
        Keys.Sample(0, Report(b, a));
        Keys.Advance(0, 450);
        Check(Keys.Count == 2, "Duplicate or reordered slots", b, 0, 450);
        CheckEvent(0, 0, b, 'b', 0);
        CheckEvent(1, 0, b, 'b', 450, repeat: true);

        Connect(0);
        Keys.Sample(0, Report(a, KeyboardKey.CapsLock));
        CheckEvent(0, 0, a, 'A', 0);
        Keys.BeginFrame();
        Keys.Sample(0, Report(a, KeyboardKey.LeftShift));
        Keys.Advance(0, 450);
        Check(Keys.Count == 3, "Change modifiers while held", a, 0, 450);
        CheckEvent(0, 0, KeyboardKey.CapsLock, '\0', 0, released: true, shift: true);
        CheckEvent(1, 0, KeyboardKey.LeftShift, '\0', 0, shift: true);
        CheckEvent(2, 0, a, 'a', 450, repeat: true, shift: true);

        for (int modifier = KeyboardKey.Control; modifier <= KeyboardKey.Alt; modifier++)
        {
            Connect(0);
            Keys.Sample(0, Report(a, modifier));
            Keys.Advance(0, 1000);
            Check(Keys.Count == 2 && Keys.Control(0) == (modifier == KeyboardKey.Control)
                && Keys.Alt(0) == (modifier == KeyboardKey.Alt), "Shortcut", modifier, 0, 1000);
            CheckEvent(0, 0, a, '\0', 0);
        }
    }

    private static void RepeatSettings()
    {
        const int a = 0x10;
        Connect(0);
        Keys.RepeatDelay = 100;
        Keys.RepeatInterval = 30;
        Keys.Sample(0, Report(a));
        Keys.Advance(0, 99);
        Check(Keys.Count == 1, "Early repeat", a, 0, 99);
        Keys.BeginFrame();
        Keys.Advance(0, 216); // Deadlines 100 through 310 collapse to one event.
        Check(Keys.Count == 1, "Stall", a, 0, 315);
        CheckEvent(0, 0, a, 'a', 315, repeat: true);
        Keys.BeginFrame();
        Keys.Advance(0, 24);
        Check(Keys.Count == 0, "Backlog", a, 0, 339);
        Keys.BeginFrame();
        Keys.Advance(0, 1);
        CheckEvent(0, 0, a, 'a', 340, repeat: true);
        Keys.BeginFrame();
        Keys.CancelRepeat();
        Keys.Advance(0, 1000);
        Check(Keys.Count == 0 && Keys.IsHeld(0, a), "Cancel repeat", a, 0, 1340);
        Connect(0);
        Keys.RepeatInterval = 0;
        Keys.Sample(0, Report(a));
        Keys.Advance(0, 1000);
        Check(Keys.Count == 1, "Disabled repeat", a, 0, 1000);
        CheckEvent(0, 0, a, 'a', 0);
    }

    private static int Main()
    {
        try
        {
            Console.WriteLine("SDK keyboard test - synthetic SI reports");
            UsKeys();
            Console.WriteLine("PASS  85 keys and 95 printable US characters");
            Console.WriteLine("PASS  Press, hold, release and re-press");
            Console.WriteLine("PASS  Repeat at 30, 60, 120 Hz and uneven frames");
            ChordsAndTaps();
            Console.WriteLine("PASS  Fast taps, chords, Caps Lock and shortcuts");
            RepeatSettings();
            Console.WriteLine("PASS  Stalls, custom repeat and cancellation");
            return 0;
        }
        catch (Exception error)
        {
            Console.WriteLine(error.Message);
            return 1;
        }
    }
}
