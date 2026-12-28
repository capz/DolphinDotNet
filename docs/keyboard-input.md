# KeyboardInput

Feed each port's SI reports in order with Sample(port, report), including zero on disconnect. The first connected report establishes a baseline. Each report contains three scan codes (bits 16, 8 and 0) and bit 24 for presence. The transport owns SI polling. Call BeginFrame once before sampling, then Advance per port with elapsed milliseconds. CancelRepeat on focus changes.

Read indices below Count in order. Releases precede presses within a report. Character is zero for releases, shortcuts and non-text keys except Enter, Escape and Backspace. Code returns the raw scan code. US printable translation includes Shift and Caps Lock. Repeat uses the last eligible key per port, one event per update at most. Set RepeatInterval to zero to disable it. On overflow the oldest 196 events survive and IsHeld still reflects the final report.
