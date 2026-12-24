# Audio (GameCube)

## Echo sound banks

Export a `.dndsound` bank from Echo in the TexelDolphin repository. Mount storage
and initialize ARAM first if the game uses it. Keep the bank alive until all
dependent players and channels have finished.

```cs
using Dolphin.Audio;
using var bank = await SoundBank.LoadAsync("sd:/audio/island.dndsound");
using var theme = bank.CreateArrangement("Town theme");
theme.SetNumber("passes", 3);
theme.SetNumber("zone", 0);
theme.SetBool("festival", false);
theme.Play();

// From gameplay events on the application thread
theme.SetNumber("zone", 1);
theme.SetBool("festival", true);
using var effect = bank.Play("harbor", loop: false);
```

`Play(name)` honors the sample's default. The bool overload overrides looping.
Each trigger starts at the named frame. A linked inner loop plays the lead-in
once. Arrangement Play nodes always traverse their source once. If and Switch
read their inputs when the next decision is rendered. Queued audio stays intact.
Players have independent volume, pitch, typed variables and counters.

Use `SetLoopCount("Verse", 3)` for three total passes, `SetLoopInfinite("Verse")`
for continuous repetition or `ClearLoopOverride("Verse")` for the authored policy.
Count targets are whole numbers from 0 to 16777215. A variable target is checked
on entry and on each return. Zero skips the body. `RequestLoopExit("Verse")`
requests Done at the next End pass. `Stop()` stops immediately. `GetLoopState`
reports completed passes and the number left including the current pass.
`CurrentSample` and `GetLoopState` allocate managed results for inspection.

An End pass can also have its own Break destination. **If** uses the same
Boolean or numeric comparisons as an If node. **Always** exits whenever that
End pass is reached. A taken Break counts the pass and leaves the innermost
loop immediately, including on its final pass or a simultaneous exit request.
Otherwise the normal pass count and exit rules apply. Break consumes no frames.

Each bank holds one copy of interleaved big-endian PCM16 or unencrypted ADX
in native main memory. ADX validation captures 16 bytes of predictor history per
sample start. NativeBytes reports resident bank cost. Each active arrangement
uses an additional voice, a decoder and independent state. This uses the AESND
streaming callback. Direct ARAM music is a separate fixed-loop API.
The loader uses the existing 8 MiB default budget with a 16 MiB ceiling.
The renderer caps control work per buffer and fails closed on broken links.
See `tests/generate_audio_fixtures.py` for a small DNB1 writer and
`tests/audio_formats_test.c` for frame-exact native playback checks.

### Adaptive Echo arrangements

Adaptive Play, variable blocks, Set, Arithmetic, Break and typed inputs use DNB2.
Existing DNB1 banks and named sample playback keep their original behavior.
Open a player as above and use the IDs saved in the project. Renames keep IDs.

```cs
theme.SetBoolById("combat", true);
theme.SetIntegerById("passes", 3);
theme.SetFloatById("tension", 0.6f);
theme.SetEnumById("intensity", "alert");
```

These example IDs must match the actual definitions. Integer inputs are exact
from −16,777,215 to 16,777,215. Floats are finite binary32. Counts cannot be
negative. Invalid IDs, types, enum options and out-of-range writes throw.
Set and Arithmetic run without consuming audio. Each player owns its values.
Arithmetic updates a numeric target in place with +, −, × or ÷ and a signed
literal or numeric variable. The calculation uses single precision. A zero
divisor, overflow, out-of-range result or fractional result for an integer
leaves the target unchanged and follows Next. Fixed zero divisors are rejected
when the bank loads.

ResetVariables restores defaults. Play restarts the frame clock.

Adaptive Play repeats its declared region. A changed input evaluates its Next
path through If, Switch, Set and Arithmetic. The latest valid choice wins
through the first unrendered frame of the scheduled boundary. Variable
writes commit there.
Another Play in the same synchronization group retains phase. Other targets
start at their entry frame. Use a regular Play as a one-shot bridge or outro.
A linear crossfade keeps identical signals at unity and finishes before
processing more requests. End stops the arrangement. PlaybackError reports
invalid routing (1), decode failure (2) or a skipped arithmetic write (3).
A failed target seek keeps the current loop. A failed active decoder stops
the voice.

Scheduling uses a 64-bit rendered-frame clock. Beat and bar boundaries round
up from the absolute grid. A cue is relative to the Play entry and wraps
with its loop. Immediate means the next unrendered block. AESND requests
576 mono or 288 stereo frames per refill, plus queued buffers and device
latency. The renderer never seeks through an entire track in the callback.
Adaptive ADX banks store 16 bytes of predictor state per 256 source frames
at load time. Each player holds at most two decoder streams during a fade.
Bank memory limits still apply.

## Resident GameCube audio

For short sound effects, call `AramSound.TryCreatePcm8(samples, sampleRate)`
on the application thread after ARAM initialization. The unsigned mono PCM
and 32 bytes of silence live in one ARAM allocation. Release the input array
after upload. The result is a normal disposable `Sound`, or null if no slot
or ARAM range is available. Each `Play()` runs independently of music and
other effects. One-shots end on silence and `Play(true)` repeats only the
samples. No sample payload remains in native main memory.

PCM clips and voices reserve no codec state. Encoded clips use a temporary
decoder while loading and release it after validation. Each streaming voice
allocates its decoder together with its aligned 1,152-byte mix buffer. Both
are released on stop. No heap allocation occurs in the mixer callback.

Initialize `Dolphin.Memory.Aram` before audio, keeping the default reservation
or at least 73,728 bytes for AESND. Upload one loop with `AramBuffer.WriteAsync`.
Wait for the upload to finish, then call this on the application thread.

```cs
bool playing = AramMusic.TryPlay(buffer, AramMusicFormat.Stereo16, frames, 32000, 0.5f);
```

Use `AramMusic.TryPlayLoop(buffer, format, frames, sampleRate, start, end, volume)`
to play an intro once and then repeat `[start, end)`. Positions count sample
frames per channel. PCM uses the DSP current, restart and inclusive end
addresses. Stereo DSP ADPCM restores the decoder history and cached frame
at the marker, even inside a compressed frame or a DMA page. Neither path
requires a second copy of the intro or a managed callback.

To pack several tracks into one buffer, align each start to 32 bytes and
use `AramMusic.TryPlayLoopAt(buffer, byteOffset, format, frames, sampleRate,
start, end, volume)`. Stop the previous voice before switching. Keep the
buffer alive if you intend to start another track from the same allocation.

Pass the frame count per channel, excluding padding. Rates from 8 to 48 kHz
are accepted. One voice may run at a time. It holds the range until
`AramMusic.Stop()` or audio shutdown. You may dispose the buffer immediately
after a successful call. Never overwrite the range while it is playing.

Mono16 and Stereo16 use signed big-endian PCM. The stock libogc2 AESND DSP
reads and loops the held range directly. Only applications using this API
build the verified AESND overlay, which skips the usual CPU refill for that
voice. The DSP program is unchanged. Use DSP LLE for emulator validation.
Some Dolphin HLE versions output silence with this mixer.

StereoDspAdpcm uses pairs of 8-byte GameCube DSP ADPCM frames, 14 samples
per channel, with zero initial history. Pad the payload to 32 bytes. The
Q11 predictor pairs in order are (0,0), (2048,0), (4096,-2048), (3584,-1536),
(3072,-1024), (1536,0), (3840,-1824), (1856,-896). Two 4 KiB DMA pages feed
the CPU decoder, then AESND mixes PCM. `AramMusic.Underruns` counts silent
refills while the next page is unavailable or the source fails to decode.

`Dolphin.Audio` provides a native AESND (libogc2) implementation with up to
32 simultaneous PCM output voices, including independent volume, pitch, clip looping,
and explicit stop/dispose. No custom application-side audio pump is required:
DSP processing runs independently of managed continuations.

## Example

```csharp
using Dolphin.Audio;
using Dolphin.Storage;

Storage.Mount(StorageDevice.SdSerialPort2);
Audio.Initialize();

using var effect = await Sound.LoadAsync("sd:/audio/click.wav");
using var music = Music.Load("sd:/audio/theme.wav");
music.Volume = 0.5f;
music.Play(loop: true);

using var playback = effect.Play();
playback.Volume = 0.8f;
playback.Pitch = 1.2f;
```

`Sound.Load` is synchronous; `Sound.LoadAsync` reads in 4096-byte slices
on the automatic background executor. Use `Audio.Initialize()` after initializing
`Dolphin.Memory.Aram` if ARAM is used, since DSP and ARAM resources must
be coordinated. Mount storage before loading.

`Load` and `LoadAsync` detect WAV, ADX, AFS, HPS, AST, RWS and AWD by signature.
Use `AudioFormat` for headerless or paired formats, for example
`Sound.LoadAsync(path, AudioFormat.Dsp)` or `AudioFormat.JAudioWaveBank`
with `dataPath`. `AudioFormat.Wav` explicitly selects PCM WAV. The default native
budget is 8 MiB, configurable up to 16 MiB; WAV budgets bound aligned PCM storage.

For ADX and other supported source codecs, use
`sound.PlayLoop(startSample, endSample)` or `music.PlayLoop(startSample, endSample)`
to play the intro and then repeat a custom range. Indices count sample frames per
channel; the end is exclusive. ADX ranges can start or end inside a compressed
frame. `Play(loop: true)` uses embedded loop points instead. See
[loop range details](gamecube-audio-formats.md) for validation and format limits.

## Self-contained generated sounds

An application can synthesize its own unsigned mono PCM8 and load it without
mounting a filesystem:

```csharp
var wave = new byte[2205]; // 100 ms at 22050 Hz
for (int i=0;i<wave.Length;i++)
    wave[i] = (byte)((i%32<16)?190:66);
using var beep = Sound.FromPcm8(wave,22050);
beep.Play();
```

`FromPcm8` copies the bytes into 32-byte-aligned native memory, so the managed
array can be collected or changed without affecting playback. Samples are
unsigned, with silence at 128, and require an 8000–48000 Hz sample rate.
See the [Pong sample](../samples/Pong/README.md) for three procedurally
generated, enveloped effects in a standalone DOL.

## Supported audio formats and limits

- RIFF/WAVE, uncompressed PCM, 8-bit unsigned or 16-bit signed,
  mono or stereo, 8000–48000 Hz; other WAV encodings are rejected.
  The same loading methods handle supported native codecs and banks.
- Native-aligned memory per clip, maximum 16 MiB WAV PCM.
  Loaded sounds are independent of managed garbage collection.
- Native clip slots: 16. Hardware playback slots: up to 32 total.
- Volume is 0–1, pitch is 0.25–3 times the source sampling rate
  (maximum hardware rate 144 kHz). Each playback has its own controls.
- `Sound.Dispose()` stops the sound's currently playing instances before
  releasing native PCM memory. Channels are invalidated upon finish/stop,
  and a stale channel cannot take control of a newly allocated voice.
- `Music` wraps a single `Sound` for a single looping/stoppable track.
  WAV music preloads PCM. `Music.LoadAsync` retains supported GameCube
  audio in compressed native memory and decodes bounded playback buffers.
  Disk streaming and MP3/Ogg/AHX decoding are not implemented. See
  [GameCube game audio formats](gamecube-audio-formats.md) for codecs, banks,
  loop regions, budgets and per-game coverage.
- `System.Media` and `Dolphin.Sound` are not mapped; the bundler rejects
  those unsupported APIs.
- GameCube bundles without reachable networking APIs skip unnecessary native
network initialization on boot, so standalone audio games need no network.

The audio module targets libogc2 AESND on GameCube; standalone Wii builds
  remain experimental, and Wii U needs a separate native backend.

GameCube applications and bundles link `-laesnd` before `-logc`. There is
no desktop runtime for sound; host tests inject a fake DSP backend.

## MP3 to ADX with named loop sidecars

The host-side asset tool converts audio with FFmpeg (`ffmpeg` on PATH, including
MP3 decoding and the `adpcm_adx` encoder). For other offline conversions,
`AudioConverter.ReadAdxLoop(path, outputRate)` reads and rescales the
embedded ADX v3/v4 interval without requiring the original sidecar.

Keep a UTF-8 JSON sidecar beside the source: `forest.mp3.loops.json`.

```json
{
  "version": 1,
  "defaultLoop": "exploration",
  "loops": [
    { "name": "exploration", "startSeconds": 8.0, "endSeconds": 40.0 },
    { "name": "combat", "startSeconds": 42.0, "endSeconds": 74.0 }
  ]
}
```

```sh
dnd-assets audio forest.mp3 forest.adx
dnd-assets audio forest.mp3 forest-combat.adx --loop combat --sample-rate 48000
# Explicit sidecar and FFmpeg executable paths are also supported:
dnd-assets audio forest.mp3 forest.adx --loops forest.mp3.loops.json --ffmpeg /usr/bin/ffmpeg
```

- Source positions are seconds on the decoded, gapless-trimmed MP3 timeline,
  before codec block padding. No silence detection, trimming or normalization is
  applied. Other FFmpeg-readable sources, including WAV/FLAC, are accepted.
- Output is stereo ADX at 32000 Hz by default; `--sample-rate` accepts 8000–48000.
- Ranges are start-inclusive/end-exclusive. Decimal seconds are rounded to the
  nearest output sample frame, with midpoint ties rounded away from zero.
- Names are nonempty, unique and case-sensitive. Overlapping ranges are allowed.
  Unsupported versions, unknown JSON fields, invalid ranges, missing names and
  positions beyond decoded duration fail conversion before publishing outputs.
- ADX stores one built-in loop. `--loop` overrides `defaultLoop`; omitting both
  produces a nonlooping ADX. The complete track, including intro/outro, is kept.
- `forest.adx.loops.json` preserves every name with resolved `startSample` and
  `endSample`, plus `sampleRate`, `sampleCount` and the selected `defaultLoop`.
  Sample positions count frames, not individual interleaved channel values.
  Supply a selected pair to `Music.PlayLoop` or `AramMusic.TryPlayLoop` at
  the matching rate. ADX players only see the embedded loop.
- Sample indices are exact; seamless musical joins still require auditioning.
  The encoded blocks are not modified to force matching predictor history at a
  loop boundary. No crossfading or adaptive music transitions are generated.

Encoding is performed by your installed FFmpeg, so record its version alongside
release build tooling when reproducible encoded bytes matter.

### Authoring ranges in Audacity

Open the same source audio in Audacity, select a time range, and add a label at
that selection (Ctrl+B on Windows/Linux). Give each region a unique name. Export
labels as a standard tab-delimited text file, then use it directly:

```sh
dnd-assets audio forest.mp3 forest.adx --loops forest.labels.txt --loop exploration
```

Each exported row is `startSeconds<TAB>endSeconds<TAB>name`. Point labels are
ignored; spectral selection continuation rows are rejected. Text sidecars have
no default-loop field, so specify `--loop` to embed a loop. Keep the labels and
source audio on the same timeline: if you edit, trim or move the audio in
Audacity, export the edited audio (preferably WAV) and author labels against it.
Audacity labels alone do not embed looping instructions into ADX audio.
