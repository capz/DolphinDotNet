# KeyboardInput

Feed each port's SI reports in order with Sample(port, report), including zero on disconnect. The first connected report establishes a baseline. Each report contains three scan codes (bits 16, 8 and 0) and bit 24 for presence. The transport owns SI polling. Call BeginFrame once before sampling, then Advance per port with elapsed milliseconds. CancelRepeat on focus changes.

Read indices below Count in order. Releases precede presses within a report. Character is zero for releases, shortcuts and non-text keys except Enter, Escape and Backspace. Code returns the raw scan code. US printable translation includes Shift and Caps Lock. On overflow the oldest 196 events survive and IsHeld still reflects the final report.

The last eligible key on each port repeats after 450 ms and every 50 ms thereafter by default. Advance emits at most one repeat per call and skips missed repeats after a stall. Deadlines stay relative to the original press, so a first repeat delivered at 466 ms leaves 34 ms until the next one. Set RepeatInterval to zero to disable repeat.

## Run the US keyboard test

```sh
dotnet run --project tests/KeyboardInputTests -c Release
```

The test feeds synthetic reports through the public SDK at 30, 60 and 120 Hz and with uneven frame times. It checks all 85 [GameCube scan codes](https://github.com/dolphin-emu/dolphin/blob/master/Source/Core/InputCommon/KeyboardStatus.h) and all 95 printable US ASCII characters. The protocol has no distinct codes for the numeric keypad, Pause, right Ctrl or left Alt. The test starts at Sample and does not verify how a physical adapter maps those keys.
