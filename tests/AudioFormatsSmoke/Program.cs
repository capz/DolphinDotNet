using System;
using System.IO;
using System.Threading;
using System.Threading.Tasks;
using Dolphin.Audio;
using Dolphin.Storage;
using Scheduler=Dolphin.Threading.Tasks.Scheduler;

class Program
{
    static async Task<int> Main()
    {
        if(!Storage.Mount(StorageDevice.SdSerialPort2))return 1;
        if(!Dolphin.Memory.Aram.Initialize())return 20;
        Audio.Initialize();
        using(var pcm=Dolphin.Memory.Aram.Allocate(4096))
        {
            await pcm.WriteAsync(new byte[4096],0,0,4096);
            if(!AramMusic.TryPlay(pcm,AramMusicFormat.Stereo16,1024,32000))return 21;
            AramMusic.Stop();
            if(!AramMusic.TryPlayLoopAt(pcm,2048,AramMusicFormat.Stereo16,512,32000,7,512))return 24;
            using(var clip=AramSound.TryCreatePcm8(new byte[512],16000)){
                if(clip==null||clip.NativeBytes!=0||clip.LengthBytes!=512)return 25;
                using(var effect=clip.Play()){}
            }
            AramMusic.Stop();
            if(!AramMusic.TryPlayLoop(pcm,AramMusicFormat.Stereo16,1024,32000,137,961))return 23;
        }
        if(AramMusic.Underruns!=0)return 22;
        AramMusic.Stop();
        var hps=Sound.LoadAsync("sd:/audio/tone.hps");
        var waves=Sound.LoadAsync("sd:/audio/wave-1.aaf",AudioFormat.JAudioWaveBank,"sd:/audio/wave-1.aw");
        var re4=Sound.LoadAsync("sd:/audio/tone.sbh",AudioFormat.ResidentEvil4Stream,"sd:/audio/tone.sbb");
        var rw=Sound.LoadAsync("sd:/audio/tone.rws");
        var awd=Sound.LoadAsync("sd:/audio/tone.awd",AudioFormat.RenderWareWaveDictionary);
        await Task.WhenAll(new Task[]{hps,waves,re4,rw,awd});
        using(var dictionary=await awd){if(dictionary.SampleCount!=28)return 15;}
        using(var h=await hps)using(var w=await waves)using(var r=await re4)using(var s=await rw)
        {
            if(!Scheduler.IsApplicationThread||h.SampleRate!=22050||h.Channels!=2||h.SampleCount!=28||h.LengthBytes!=112||!h.HasLoop||h.LoopStartSample!=14||h.LoopEndSample!=28)return 2;
            if(w.SampleCount!=32||r.SampleCount!=28||s.Channels!=2||h.NativeBytes<224)return 3;
            using(var one=h.Play(true))using(var two=h.Play(true))
            {
                if(!one.IsPlaying||!two.IsPlaying)return 4;
                one.Volume=.5f;two.Pitch=1.25f;one.Stop();if(one.IsPlaying||!two.IsPlaying)return 5;
            }
        }
        using(var music=await Music.LoadAsync("sd:/audio/tone.afs",entryIndex:1))
        {
            music.Play();if(!music.IsPlaying)return 6;
            music.PlayLoop(3,40);if(!music.IsPlaying)return 19;
            try{music.PlayLoop(40,3);return 20;}catch(ArgumentOutOfRangeException){}
            if(!music.IsPlaying)return 21;
            music.Volume=.3f;music.Pitch=.8f;music.Stop();if(music.IsPlaying)return 7;
        }
        try{await Sound.LoadAsync("sd:/audio/bad-predictor.dsp",AudioFormat.Dsp);return 8;}catch(IOException){}
        try{await Sound.LoadAsync("sd:/audio/tone.sbh",AudioFormat.ResidentEvil4Stream,"sd:/audio/missing.sbb");return 9;}catch(IOException){}
        using(var cancel=new CancellationTokenSource())
        {
            cancel.Cancel();var task=Sound.LoadAsync("sd:/audio/tone.hps",cancellationToken:cancel.Token);
            try{await task;return 10;}catch(OperationCanceledException){}
            if(!task.IsCanceled||!Scheduler.IsApplicationThread)return 11;
        }
        // Cancel between native read/validation slices; ownership must be released.
        using(var cancel=new CancellationTokenSource())
        {
            var task=Sound.LoadAsync("sd:/audio/large.dsp",AudioFormat.Dsp,cancellationToken:cancel.Token);
            await Task.Yield();cancel.Cancel();
            try{using(var unexpected=await task){}return 12;}catch(OperationCanceledException){}
        }
        using(var recovered=await Sound.LoadAsync("sd:/audio/tone.dsp",AudioFormat.Dsp))
        using(var channel=recovered.Play()){if(!channel.IsPlaying)return 13;}
        using(var background=await Task.Run(()=>Sound.LoadAsync("sd:/audio/tone.adx").Result))
        {
            if(!Scheduler.IsApplicationThread||background.Channels!=2)return 14;
            using(var one=background.PlayLoop(1,33))using(var two=background.PlayLoop(31,64))
            {
                if(!one.IsPlaying||!two.IsPlaying||background.LoopStartSample!=3||background.LoopEndSample!=40)return 22;
                try{background.PlayLoop(-1,33);return 23;}catch(ArgumentOutOfRangeException){}
                try{background.PlayLoop(0,65);return 24;}catch(ArgumentOutOfRangeException){}
                try{background.PlayLoop(3,3);return 25;}catch(ArgumentOutOfRangeException){}
                one.Stop();if(!two.IsPlaying)return 26;
                int worker=await Task.Run(()=>{try{background.PlayLoop(3,40);return 1;}catch(InvalidOperationException){return 0;}});
                if(worker!=0)return 27;
            }
        }
        using(var sync=Sound.Load("sd:/audio/tone.dsp",AudioFormat.Dsp))
        {
            if(sync.SampleCount!=28)return 16;
            int worker=await Task.Run(()=>{try{sync.Play();return 1;}catch(InvalidOperationException){return 0;}});
            if(worker!=0)return 17;
        }
        using(var wav=await Sound.LoadAsync("sd:/audio/tone.wav",CancellationToken.None))
        {
            if(wav.SampleRate!=22050||wav.Channels!=1||wav.SampleCount!=32)return 18;
            try{wav.PlayLoop(1,20);return 28;}catch(NotSupportedException){}
        }
        using(var wav=Sound.Load("sd:/audio/tone.wav",AudioFormat.Wav))
        {if(wav.SampleCount!=32)return 29;}
        using(var bank=await SoundBank.LoadAsync("sd:/audio/tone.dndsound"))
        using(var player=bank.CreateArrangement("ride"))
        using(var loop=bank.Play("bell",true))
        {
            player.SetNumber("passes",3);
            player.SetBool("rain",false);
            player.SetNumber("zone",1);
            if(player.GetNumber("passes")!=3||player.GetBool("rain"))return 30;
            player.SetLoopInfinite("verse");
            player.Play();
            if(!player.IsPlaying||!loop.IsPlaying||player.CurrentSample.Length==0)return 31;
            if(!player.GetLoopState("verse").Active||!player.RequestLoopExit("verse"))return 32;
            player.Stop();
            player.ResetVariables();
            player.ClearLoopOverride("verse");
            player.SetLoopCount("verse",2);
            player.Play();
            player.Volume=.5f;
            player.Pitch=1.1f;
        }
        return 0;
    }
}
