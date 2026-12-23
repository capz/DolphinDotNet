using System;
using Dolphin.Memory;

namespace Dolphin.Audio;

/// <summary>Big-endian samples or pairs of 8-byte DSP frames using the SDK predictor table.</summary>
public enum AramMusicFormat { Mono16 = 1, Stereo16 = 2, StereoDspAdpcm = 3 }

/// <summary>One looping music voice on GameCube. Call on the application thread.
/// Finish all writes before starting and keep the contents immutable until Stop.
/// The voice retains the allocation, so the caller may dispose its buffer immediately.</summary>
public static class AramMusic
{
    /// <summary>PCM plays directly from ARAM. ADPCM uses a bounded stereo decode buffer.
    /// Returns false if busy, unavailable or the buffer cannot cover the full loop.</summary>
    public static bool TryPlay(AramBuffer buffer, AramMusicFormat format, int frames, int sampleRate, float volume = 1f)
        => TryPlayLoop(buffer, format, frames, sampleRate, 0, frames, volume);

    /// <summary>Play an intro once, then repeat [loopStartSample, loopEndSample).
    /// All positions count sample frames per channel. The end is exclusive.</summary>
    public static bool TryPlayLoop(AramBuffer buffer, AramMusicFormat format, int frames, int sampleRate,
        int loopStartSample, int loopEndSample, float volume = 1f)
    {
        if (buffer == null) throw new ArgumentNullException("buffer");
        if (format < AramMusicFormat.Mono16 || format > AramMusicFormat.StereoDspAdpcm)
            throw new ArgumentOutOfRangeException("format");
        if (frames <= 0) throw new ArgumentOutOfRangeException("frames");
        if (loopStartSample < 0 || loopStartSample >= frames) throw new ArgumentOutOfRangeException("loopStartSample");
        if (loopEndSample <= loopStartSample || loopEndSample > frames) throw new ArgumentOutOfRangeException("loopEndSample");
        if (sampleRate < 8000 || sampleRate > 48000) throw new ArgumentOutOfRangeException("sampleRate");
        if (!(volume >= 0 && volume <= 1)) throw new ArgumentOutOfRangeException("volume");
        return NativeAudio.AudioAramPlayLoop(buffer.NativeTransferToken, (int)format, frames, sampleRate,
            (int)(volume * 256f + 0.5f), loopStartSample, loopEndSample) != 0;
    }

    public static int Underruns => NativeAudio.AudioAramUnderruns();
    public static void Stop() => NativeAudio.AudioAramStop();
}
