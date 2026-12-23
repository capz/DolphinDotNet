using System;
using Dolphin.Memory;

namespace Dolphin.Audio;

/// <summary>GameCube sound effects played directly from ARAM. Initialize Aram
/// before audio and call on the application thread, outside a render pass.</summary>
public static class AramSound
{
    /// <summary>Upload unsigned mono PCM once. The returned sound owns the ARAM
    /// allocation until disposal. No main-memory sample copy is retained.
    /// Returns null if ARAM or a clip slot is unavailable.</summary>
    public static Sound? TryCreatePcm8(byte[] samples, int sampleRate = 22050)
    {
        if (samples == null) throw new ArgumentNullException("samples");
        if (samples.Length == 0) throw new ArgumentException("PCM must not be empty.", "samples");
        if (sampleRate < 8000 || sampleRate > 48000) throw new ArgumentOutOfRangeException("sampleRate");
        if (!Aram.IsAvailable || samples.Length > 16 * 1024 * 1024 - 32 ||
            !Aram.TryAllocate(samples.Length + 32, out var buffer)) return null;
        using (buffer)
        {
            Audio.Initialize();
            buffer.WriteAsync(samples, 0, 0, samples.Length).GetAwaiter().GetResult();
            // The accelerator wraps within a mix block. A one-shot wraps onto
            // unsigned silence until AESND retires it at the next block boundary.
            var tail = new byte[32];
            for (int i = 0; i < tail.Length; i++) tail[i] = 128;
            buffer.WriteAsync(tail, 0, samples.Length, tail.Length).GetAwaiter().GetResult();
            int token = NativeAudio.AudioAramCreatePcm8(buffer.NativeTransferToken, samples.Length, sampleRate);
            return token == 0 ? null : new Sound(token);
        }
    }
}
