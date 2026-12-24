using System;
using System.IO;
using System.Threading;
using System.Threading.Tasks;

namespace Dolphin.Audio;

/// <summary>A resident Echo bank. One native audio slot owns the shared payload.</summary>
public sealed class SoundBank : IDisposable
{
    private readonly Sound sound;
    private SoundBank(Sound sound) { this.sound = sound; }

    public static SoundBank Load(string path, int nativeBudgetBytes = 8 * 1024 * 1024)
        => new SoundBank(Sound.LoadBank(path, nativeBudgetBytes));

    public static async Task<SoundBank> LoadAsync(string path, CancellationToken cancellationToken = default,
        int nativeBudgetBytes = 8 * 1024 * 1024)
        => new SoundBank(await Sound.LoadBankAsync(path, cancellationToken, nativeBudgetBytes));

    public int NativeBytes => sound.NativeBytes;
    public int SampleRate => sound.SampleRate;
    public int Channels => sound.Channels;

    private int Open(string name, int mode)
    {
        if (name == null) throw new ArgumentNullException(nameof(name));
        int token = NativeAudio.AudioBankOpen(sound.BankToken, name, mode);
        if (token < 0) throw new ArgumentException("Unknown bank entry.", nameof(name));
        if (token == 0) throw new InvalidOperationException("No free voice or insufficient audio memory.");
        return token;
    }

    /// <summary>Use the sample's authored standalone playback mode.</summary>
    public SoundChannel Play(string sample) => new SoundChannel(Open(sample, 2), 1, 1);
    public SoundChannel Play(string sample, bool loop) => new SoundChannel(Open(sample, loop ? 1 : 0), 1, 1);

    /// <summary>Create an idle player so the initial variables can be set before the first branch.</summary>
    public ArrangementPlayer CreateArrangement(string name)
        => new ArrangementPlayer(sound.BankToken, Open(name, 3));

    public void Dispose() => sound.Dispose();
}

public sealed class LoopState
{
    public bool Active { get; }
    public bool Infinite { get; }
    public int Completed { get; }
    /// <summary>Includes the current pass. Zero for inactive and infinite loops.</summary>
    public int Remaining { get; }

    internal LoopState(bool active, int completed, int limit)
    {
        Active = active;
        Infinite = limit < 0;
        Completed = completed;
        Remaining = active && limit > completed ? limit - completed : 0;
    }
}

/// <summary>One independent serial voice. Controls apply at the next rendered decision.</summary>
public sealed class ArrangementPlayer : IDisposable
{
    private readonly int clip, player;
    private SoundChannel? channel;
    private float volume = 1, pitch = 1;
    private bool disposed;

    internal ArrangementPlayer(int clip, int player)
    {
        this.clip = clip;
        this.player = player;
    }

    private int Command(int action, string? name = null, float value = 0)
    {
        if (disposed) throw new ObjectDisposedException(nameof(ArrangementPlayer));
        int result = NativeAudio.AudioBankCommand(clip, player, action, name, value);
        if (result == -1) throw new ArgumentException("Unknown or incompatible bank input, or disposed bank.");
        return result;
    }

    public void SetBool(string name, bool value) => Command(4, name, value ? 1 : 0);
    public void SetNumber(string name, float value)
    {
        if (Command(5, name, value) == 0) throw new ArgumentOutOfRangeException(nameof(value));
    }
    public bool GetBool(string name) => Command(6, name) != 0;
    public float GetNumber(string name) => Dolphin.Numerics.BitConverter.Int32BitsToSingle(Command(7, name));
    /// <summary>DNB2 control IDs survive renames of variables and options.</summary>
    public void SetBoolById(string id, bool value) => Command(17, id, value ? 1 : 0);
    public void SetIntegerById(string id, int value)
    {
        if (value < -16777215 || value > 16777215 || Command(18, id, value) == 0)
            throw new ArgumentOutOfRangeException(nameof(value));
    }
    public void SetFloatById(string id, float value)
    {
        if (Command(19, id, value) == 0) throw new ArgumentOutOfRangeException(nameof(value));
    }
    public void SetEnumById(string id, string optionId) => Command(21, optionId, Command(20, id));
    /// <summary>0 for success, 1 for invalid routing, 2 for decoder failure, 3 for a skipped arithmetic write.</summary>
    public int PlaybackError => Command(22);
    public void ResetVariables() => Command(3);

    public void SetLoopCount(string loop, int count)
    {
        if (Command(10, loop, count) == 0) throw new ArgumentOutOfRangeException(nameof(count));
    }
    public void SetLoopInfinite(string loop) => Command(11, loop);
    public void ClearLoopOverride(string loop) => Command(12, loop);
    public bool RequestLoopExit(string loop) => Command(13, loop) == 1;
    public LoopState GetLoopState(string loop)
        => new LoopState(Command(14, loop) == 1, Command(15, loop), Command(16, loop) - 1);

    public string CurrentSample
    {
        get
        {
            int index = Command(8) - 1;
            if (index < 0 || !IsPlaying) return "";
            int offset = index * 64;
            char[] text = new char[Command(9, null, offset)];
            for (int i = 0; i < text.Length; i++) text[i] = (char)Command(9, null, offset + i + 1);
            return new string(text);
        }
    }

    public float Volume
    {
        get => volume;
        set { Sound.ValidateVolume(value); if (channel != null && channel.IsPlaying) channel.Volume = value; volume = value; }
    }
    public float Pitch
    {
        get => pitch;
        set { Sound.ValidatePitch(value); if (channel != null && channel.IsPlaying) channel.Pitch = value; pitch = value; }
    }
    public bool IsPlaying => channel != null && channel.IsPlaying;
    public void Play()
    {
        channel?.Stop();
        int voice = Command(1);
        if (voice == 0) throw new InvalidOperationException("No free voice or arrangement produced no audio.");
        channel = new SoundChannel(voice, 1, 1);
        if (volume != 1) channel.Volume = volume;
        if (pitch != 1) channel.Pitch = pitch;
    }
    public void Stop()
    {
        if (disposed) return;
        channel?.Stop();
        channel = null;
        Command(2);
    }
    public void Dispose()
    {
        if (disposed) return;
        channel?.Dispose();
        NativeAudio.AudioBankCommand(clip, player, 0, null, 0);
        disposed = true;
    }
}
