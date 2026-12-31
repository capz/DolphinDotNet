# DolphinDotNet GameCube keyboard implementation handoff

## Assignment

Implement controller-port keyboard input in [capz/DolphinDotNet](https://github.com/capz/DolphinDotNet). Deliver the native driver, managed API, text translation, deterministic test input, diagnostic sample and documentation in one SDK PR. Start from current main, read applicable repository instructions and record the base SHA. Treat the API below as the proposed contract. Verify it through the GameCube compiler before publishing it.

The first use case is typing in AnimalTown chat and letters while controlling the player with a regular pad. Keep AnimalTown changes in a follow-up PR. The SDK owns physical input and conversion to text. The game owns focus, editing, validation, message length, submission and rendering.

### Target devices

Use one ASCII/Sammy-compatible Serial Interface (SI) driver. Target original hardware, Datel PowerBoard, Joypad USB2GC in keyboard mode, BlueRetro in keyboard mode and Dolphin's emulated GameCube keyboard. Treat these as test targets until verified. A keyboard mapped to gamepad buttons exposes only pad actions. USB HID and Bluetooth pairing belong to the adapter.

## 1. Trace the existing input path

| Area | Start here | Required work |
| --- | --- | --- |
| Platform lifecycle | `source/platform_gamecube.c`, `source/main.c`, `source/input.c` | Trace initialization, polling, synthetic overrides and shutdown. Establish who advances each snapshot. |
| Hardware | `source/input_gamecube.c`, `source/hardware.c`, `include/dnd_input.h` | Inspect PAD scanning, rumble alarms, SI probing and port ownership. Keep existing pad ABI and behavior. |
| Managed API | `src/DolphinDotNet.GameCube/Dolphin/Input/` | Follow Controller.cs, ControllerState.cs, NativeInput and the conventions in [controller-input.md](controller-input.md). Inspect InputFrame and InputRouter for duplicate sampling. |
| AOT | `tools/DolphinDotNet.Compiler/` | Trace InputUpdate and InputButtons through declarations, recognition, lowering, generated C and linking. Inspect NativeStorageBindings.cs and ValueCBackend.cs. Register keyboard calls through the same mechanisms. |
| Automation | `include/dnd_debug_automation.h`, [hardware-debug-automation.md](hardware-debug-automation.md) | Identify the existing test-only injection boundary and host tooling. Preserve legacy payloads. |
| Tests | `tests/input_gamecube_test.c`, `tests/input_sdk/gccore.h`, `tests/ControllerDolphinSmoke`, `scripts/dolphin_controller_test.py` | Reuse the native mocks, managed fixture pattern and headless logging. Check build source lists and test stubs for every target. |

Check the exact libogc/libogc2 revision used by CI. Inspect its keyboard facilities, SI transfer API, device constants, interrupt rules and PAD handling of non-pad devices. Prefer an existing compatible driver if it meets the contract. Verify which representation each probe returns before comparing device IDs. Record the chosen approach and library revision in the PR.

## 2. Native acquisition and decoding

1. Track four independent zero-based ports. Model unknown, other device, keyboard awaiting baseline and active keyboard. Probe at startup and on changes. Use bounded retries for absent devices. Keep SI transfers off blocking frame paths.
2. Coordinate with PAD and other SI clients. Never replace a global callback or polling mask in a way that drops other ports. Respect busy responses and library scheduling. Allow at most one keyboard request in flight per port. Keep transfer buffers alive through completion. Invalidate stale callbacks with a generation on device change and drain outstanding operations before freeing resources.
3. For raw transfers send bytes `54 00 00` in hex and expect eight response bytes. Decode as bytes to avoid host/PPC endianness differences. Bytes 4–6 contain up to three simultaneous GameCube key codes. Zero denotes an empty slot. Check the counter and XOR checksum against the references below and real fixtures. Confirm the counter placement and checksum inputs independently for raw transfers and library-normalized reports. Do not assume a particular counter increment per game tick.
4. Isolate the byte decoder from SI transport. Reject short and invalid reports before publication. Deduplicate key codes and compare sets so changing slot order produces no transitions. Preserve physical key identity, including distinct modifiers where the protocol exposes them. Ignore unknown codes safely and expose raw values for diagnostics.
5. Publish complete samples atomically to the application executor. A busy transfer or single bad packet must not generate a release, a new press or a disconnect. Mark stale input so text repeat pauses. On confirmed removal or bounded timeout clear held state, repeat and pending events. Document the timeout and test both sides of it. A port switching from pad to keyboard must retire pending rumble work safely.
6. Establish the first valid sample after attachment as a baseline. Keys already down appear held without triggering actions or starting repeat. On subsequent fresh samples derive pressed and released from set differences. On disconnect emit only the connection transition. Handle adapter mode changes as device replacement.

Keep physical acquisition separate from publication. A practical ABI uses per-port flags, a snapshot sequence and packed integer key slots for current and previous sets. Construct managed value snapshots from a consistent publication. Avoid native pointers in public types, per-frame allocations and mutable shared arrays.

## 3. Managed contract

Place public types under `Dolphin.Input`. Existing controller-only applications must continue to work. Calling both updates in the same tick must preserve both sets of transitions. One option is independent publication per service over coordinated native SI acquisition. Avoid implementing Keyboard.Update as another call that advances the pad state.

```csharp
Controller.Update();
Keyboard.Update();

var pad = Controller.GetState(0);
var keyboard = Keyboard.GetState(1);
if (keyboard.IsConnected && keyboard[Key.Enter].WasPressed)
    SubmitMessage();
```

- **Keyboard** exposes PortCount = 4, Update(), GetState(int port) and TryGetFirstConnected(out KeyboardState state). Select the lowest connected port deterministically and return false with a default snapshot when none are connected. Reject ports outside 0–3 with ArgumentOutOfRangeException.
- **KeyboardState** is an immutable value containing Port, IsConnected, WasConnected, WasDisconnected, Modifiers, freshness and a key indexer. Include an allocation-free way to enumerate up to three held codes. Repeated reads must preserve edges. Default state is disconnected. Enforce the existing application-executor rule for service calls and permit copied snapshots on either executor.
- **Key** represents physical positions with explicit mappings for letters, digits, punctuation, modifiers, locks, navigation, editing, function and Japanese-specific keys supported by the device. Document unsupported keys. **KeyState** exposes IsHeld, WasPressed and WasReleased. Reuse an existing compatible value type if possible.
- **KeyboardModifiers** includes Shift, Control, Alt and supported locks. Track software lock state per port and toggle only on a fresh press. Define reset behavior on reconnection. Avoid assuming hardware LED support.

## 4. Text translation

Provide one reusable KeyboardTextInput instance per focused consumer. Allocate any fixed buffers once. Make the following pattern compile on the GameCube target.

```csharp
// Construct once when creating the text input context.
var input = new KeyboardTextInput(KeyboardLayout.US);

// Each tick, after Keyboard.Update().
input.Update(Keyboard.GetState(1), elapsedSeconds);
while (input.TryReadCharacter(out char character))
    InsertCharacter(character);
```

Implement US and Japanese JIS Latin layouts with explicit unshifted and shifted tables. Use Shift XOR Caps Lock for letters. Test shifted digits and punctuation separately, including US Shift+2 versus JIS Shift+2. Verify physical mappings with reference data. Document any adapter-side remapping. Kana conversion, kanji composition and an IME are separate work.

Emit printable characters once per press. Apply modifiers from the same report before translating. Suppress ordinary text for Ctrl/Alt shortcuts. Keep Enter, Escape, Backspace, Delete, arrows, Home, End and function keys out of the printable queue. Provide an ordered event API for callers mixing text and editing actions, with a repeat flag. Define the character helper as a consuming convenience over that stream. Document that a caller chooses one drain method.

Use configurable repeat with initial defaults of 0.45 seconds and 0.05 seconds per repeat. Repeat the most recently pressed eligible held key, including Backspace, Delete and arrows. Never repeat submit, cancel, locks or modifiers. Use elapsed time, bound catch-up after stalls, and define deterministic simultaneous-key ordering. Guard against duplicate processing of the same update. Use a fixed queue with documented overflow handling and a test. Reset on focus loss, port changes and disconnect. Suppress held keys until released when focus is acquired.

## 5. Verification and deliverables

| Layer | Acceptance cases |
| --- | --- |
| Native decoder | Check in independently sourced, annotated report vectors for idle, A, Shift+A, three keys, reordered slots, counter wrap, malformed length and corrupt checksum. Verify on host and PPC. |
| SI lifecycle | Exercise busy, timeout, late completion, unplug during transfer, reconnect with held keys, adapter mode change, two keyboards, pad rumble on another port and shutdown. |
| Managed and AOT | Verify invalid ports, pre-update state, snapshots retained across updates, edge stability, executor rules and both controller/keyboard update orders. Compile, link and execute a fixture using every new binding. Confirm steady-state reads and updates allocate nothing. |
| Text | Test US/JIS differences, Caps Lock and Shift, modifier chords, editing order, repeat boundaries at 30 and 60 Hz, stalls, focus changes, stale input and overflow. |
| Synthetic automation | Add per-port connected state and up to three raw key codes through the existing test path. Distinguish an idle keyboard, a disconnected keyboard and clearing the override. Route samples through production state and translation logic. Reject malformed input. Test pad and keyboard injection together. |
| Dolphin | Use an emulated pad on port 1 and emulated keyboard on port 2. Verify discovery, typed text, held keys and simultaneous pad movement. Check whether the installed Dolphin backend can drive keyboard events. Record manual coverage separately if automation supports only pads. Rerun existing controller smoke tests. |
| Physical GameCube | Exercise an original or compatible keyboard and the RP2040-Zero USB2GC where available. Test cold boot, hot-plug, changing ports, sustained typing, three-key chords and pad coexistence. Record console, adapter firmware, keyboard layout and observed results. |

For a deterministic smoke sequence, attach idle, press Shift+A, hold briefly, release both, press B, release, press Backspace, release, then press Enter. Expect printable text `Ab`, one deletion and one submit of `A`. Repeat during pad movement. Disconnect with a key held and confirm no phantom edit after reconnect.

Add a minimal diagnostics sample using existing log output for port, connection, raw codes, modifiers, edges and translated events. Follow the project's mockup and approval process before adding any new visual UI. Update the API reference and input docs with setup, sample lifecycle, layout limits and reproducible test commands. Verify the commands against current workflows.

Open one implementation PR with the base and tested SHAs, toolchain versions, test commands, pass/fail results and untested hardware clearly identified. Keep synthetic, emulated and physical results separate. Follow repository merge rules. A green host suite alone cannot establish electrical compatibility.

## References

- [Joypad GameCube Joybus keyboard report](https://github.com/joypad-ai/joypad-os/blob/main/docs/protocols/GAMECUBE_JOYBUS.md)
- [Dolphin emulated keyboard implementation](https://github.com/dolphin-emu/dolphin/blob/master/Source/Core/Core/HW/SI/SI_DeviceKeyboard.cpp)
- [devkitPPC ASCII keyboard example](https://github.com/gered/gc-ascii-keyboard)
- [USB2GC keyboard mode](https://docs.joypad.ai/apps/usb2gc/) — Scroll Lock, F14 or Ctrl+Alt+K.
- [BlueRetro GameCube configuration](https://github.com/darthcloud/BlueRetro/wiki/BlueRetro-System-Specific-User-Manual#gamecube) — Keyboard output with the Default Gamepad/Keyboard mapping.

Use these as interoperability references. Verify licenses before reusing source code.
