# Native IPL font

`Font.FromSystem()` reads the console's firmware font through libogc `SYS_InitFont`
and `SYS_GetFontTexel`. There is no bundled font, ROM dump, or desktop font
dependency. When the firmware font is unavailable, loading fails explicitly.

```csharp
using var font = Font.FromSystem(); // application executor, between frames
using var ui = new Draw2D(GraphicsDevice.Default);
// Inside a device frame:
ui.Begin();
ui.DrawText(font, "Welcome home!", new Vector2(32, 40), Color32.Black, .75f);
ui.End();
```

The first version exposes printable ASCII (U+0020..U+007E), proportional widths,
line height, ascent and descent. Other code points render `?`; CR/LF and tabs
are handled by measurement and drawing. `FirmwareEncoding` reports ANSI or
Shift-JIS; it does not promise Japanese/Unicode text layout.

## Memory and lifetime

`Font.FromSystem()`, `PlatformFont.Load()` and `SystemFont.Load()` share a single 512×192 IA4 atlas
while any handle is live. Six rows of 32×32 cells fit all 95 glyphs. The
96 KiB texture preserves all four bits of firmware coverage and uses white
intensity so text can be tinted. Conversion uses one 512-byte I4 scratch cell.
Native clients can read 128×128 pages with `dnd_platform_font_page_read_ia4`
(16 KiB per page) or keep the IA8 `dnd_platform_font_page_read` API (32 KiB).

Each load has independent sampling, metrics and disposal. `NativeBytes` reports
the texture payload for that handle. `GraphicsDevice.NativeBytes` counts shared
pixels once. Both counters exclude metadata and firmware decode storage.
Replacing the entire texture with `ReplaceNative` gives the writer private
pixels and can require another 96 KiB. Dispose every handle. The last release
retires the atlas after any pending draws complete.

The shared firmware decode stays alive until graphics shutdown because libogc
retains pointers into it. `SharedFirmwareBytes` reports 131,360 bytes for ANSI
or 1,183,488 for Shift-JIS. `dnd_draw_shutdown` releases the decode.
Loading during an active frame or off the application executor is rejected.

`tests/platform_font_test.c` uses a synthetic provider, checks every extracted pixel
across tile boundaries, ANSI/Shift-JIS metadata, cache reuse/shutdown and failure
paths. `tests/PlatformFontSmoke` exercises managed measurement and batched rendering
on the AOT/native path. Emulator font availability depends on its configured
system font support; physical GameCube validation remains a separate check.
