#pragma once

// XAudio2 playback backend. Owns the engine/mastering voice and a fixed pool
// of source voices allocated from the arena passed to Audio_Init. The app only
// sees the backend-neutral API declared in audio.h.

// The framework TU defines CINTERFACE/COBJMACROS for the D3D11 C API, but
// XAudio2 only exposes C++ virtual interfaces. Undefine them just for this
// header and restore afterward. The windows headers were already parsed, so
// the redefinition of their COM helper macros is expected and harmless here.
#ifdef CINTERFACE
#define AUDIO_XAUDIO2_RESTORE_CINTERFACE
#undef CINTERFACE
#endif
#ifdef COBJMACROS
#define AUDIO_XAUDIO2_RESTORE_COBJMACROS
#undef COBJMACROS
#endif
#pragma warning(push)
#pragma warning(disable : 4005) // macro redefinition in basetyps.h
#include <xaudio2.h>
#pragma warning(pop)
#ifdef AUDIO_XAUDIO2_RESTORE_CINTERFACE
#define CINTERFACE
#undef AUDIO_XAUDIO2_RESTORE_CINTERFACE
#endif
#ifdef AUDIO_XAUDIO2_RESTORE_COBJMACROS
#define COBJMACROS
#undef AUDIO_XAUDIO2_RESTORE_COBJMACROS
#endif

#include "base.h"
#include "audio.h"

#pragma comment(lib, "xaudio2.lib")
#pragma comment(lib, "ole32.lib")

typedef struct AudioVoice
{
    IXAudio2SourceVoice *source;
    U16 generation;
} AudioVoice;

typedef struct AudioState
{
    IXAudio2 *engine;
    IXAudio2MasteringVoice *mastering;
    AudioVoice *voices;
    U32 voice_cap;
    B8 available;
    B8 com_initialized;
    B8 pool_full_warned;
    F32 master_volume_db;
} AudioState;

global_var AudioState g_audio = {};

//
// Helpers
//

function F32
Audio_ClampDb(F32 db)
{
    if(db < APP_CONF_AUDIO_VOLUME_DB_MIN) db = APP_CONF_AUDIO_VOLUME_DB_MIN;
    if(db > APP_CONF_AUDIO_VOLUME_DB_MAX) db = APP_CONF_AUDIO_VOLUME_DB_MAX;
    return db;
}

function F32
Audio_ClampSemitones(F32 semitones)
{
    if(semitones < APP_CONF_AUDIO_PITCH_SEMITONES_MIN) semitones = APP_CONF_AUDIO_PITCH_SEMITONES_MIN;
    if(semitones > APP_CONF_AUDIO_PITCH_SEMITONES_MAX) semitones = APP_CONF_AUDIO_PITCH_SEMITONES_MAX;
    return semitones;
}

function F32
Audio_DbToGain(F32 db)
{
    return powf(10.0f, Audio_ClampDb(db) / 20.0f);
}

function F32
Audio_SemitonesToRatio(F32 semitones)
{
    return powf(2.0f, Audio_ClampSemitones(semitones) / 12.0f);
}

function void
Audio_DestroySource(IXAudio2SourceVoice **source)
{
    if(source && *source)
    {
        (*source)->DestroyVoice();
        *source = null;
    }
}

function AudioVoice *
Audio_VoiceFromHandle(AudioHandle handle)
{
    if(handle == AUDIO_HANDLE_INVALID || !g_audio.voices)
    {
        return null;
    }

    U32 index = (handle & 0xFFFFu) - 1;
    U16 generation = (U16)(handle >> 16);
    if(index >= g_audio.voice_cap)
    {
        return null;
    }

    AudioVoice *voice = &g_audio.voices[index];
    if(!voice->source || voice->generation != generation)
    {
        return null;
    }
    return voice;
}

function void
Audio_ReapFinished(void)
{
    if(!g_audio.voices)
    {
        return;
    }

    for(U32 i = 0; i < g_audio.voice_cap; i += 1)
    {
        AudioVoice *voice = &g_audio.voices[i];
        if(!voice->source)
        {
            continue;
        }

        XAUDIO2_VOICE_STATE state = {};
        voice->source->GetState(&state, XAUDIO2_VOICE_NOSAMPLESPLAYED);
        if(state.BuffersQueued == 0)
        {
            Audio_DestroySource(&voice->source);
        }
    }
}

//
// Lifecycle
//

function B8
Audio_Init(Arena *arena, U32 voice_cap, ErrorStatus *err)
{
    if(g_audio.available)
    {
        return true;
    }
    if(!arena || voice_cap == 0)
    {
        ErrorStatus_Set(err, ErrorCode_InvalidArgument, "Audio_Init: invalid argument");
        return false;
    }

    g_audio = {};

    B8 ok = false;
    HRESULT hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if(hr == RPC_E_CHANGED_MODE)
    {
        // COM is already initialized on this thread with another model; the
        // engine still works and we must not balance it with CoUninitialize.
    }
    else if(FAILED(hr))
    {
        ErrorStatus_SetHRESULT(err, ErrorCode_Audio_Device, hr, "CoInitializeEx failed");
        goto cleanup;
    }
    else
    {
        g_audio.com_initialized = true;
    }

    hr = XAudio2Create(&g_audio.engine, 0, XAUDIO2_DEFAULT_PROCESSOR);
    if(FAILED(hr))
    {
        ErrorStatus_SetHRESULT(err, ErrorCode_Audio_Device, hr, "XAudio2Create failed");
        goto cleanup;
    }

    hr = g_audio.engine->CreateMasteringVoice(&g_audio.mastering, 0, 0, 0, NULL, NULL, AudioCategory_GameEffects);
    if(FAILED(hr))
    {
        ErrorStatus_SetHRESULT(err, ErrorCode_Audio_Device, hr, "CreateMasteringVoice failed");
        goto cleanup;
    }

    g_audio.voices = PushArrayZero(arena, AudioVoice, voice_cap);
    g_audio.voice_cap = voice_cap;
    g_audio.master_volume_db = 0.0f;
    g_audio.available = true;
    ok = true;

cleanup:
    if(!ok)
    {
        if(g_audio.mastering)
        {
            g_audio.mastering->DestroyVoice();
            g_audio.mastering = null;
        }
        if(g_audio.engine)
        {
            g_audio.engine->Release();
            g_audio.engine = null;
        }
        if(g_audio.com_initialized)
        {
            CoUninitialize();
        }
        g_audio = {};
    }
    return ok;
}

function void
Audio_Shutdown(void)
{
    Audio_StopAll();

    if(g_audio.mastering)
    {
        g_audio.mastering->DestroyVoice();
        g_audio.mastering = null;
    }
    if(g_audio.engine)
    {
        g_audio.engine->Release();
        g_audio.engine = null;
    }
    if(g_audio.com_initialized)
    {
        CoUninitialize();
    }
    g_audio = {};
}

function B8
Audio_IsAvailable(void)
{
    return g_audio.available;
}

//
// Playback
//

function AudioHandle
Audio_Play(const AudioClip *clip, AudioPlayDesc desc)
{
    B8 clip_valid = clip && clip->samples && clip->frame_count > 0 &&
                    clip->channels >= 1 && clip->channels <= AUDIO_CLIP_MAX_CHANNELS &&
                    clip->sample_rate > 0;
    Assertion_Msg(clip_valid, "Audio_Play: invalid clip");
    if(!g_audio.available || !g_audio.engine || !clip_valid)
    {
        return AUDIO_HANDLE_INVALID;
    }

    U64 buffer_bytes_64 = (U64)clip->frame_count * (U64)clip->channels * sizeof(S16);
    Assertion_Msg(buffer_bytes_64 <= U32_Max, "Audio_Play: clip is too large for a single XAudio2 buffer");
    if(buffer_bytes_64 > U32_Max)
    {
        return AUDIO_HANDLE_INVALID;
    }

    Audio_ReapFinished();

    AudioVoice *slot = null;
    U32 slot_index = 0;
    for(U32 i = 0; i < g_audio.voice_cap; i += 1)
    {
        if(!g_audio.voices[i].source)
        {
            slot = &g_audio.voices[i];
            slot_index = i;
            break;
        }
    }

    if(!slot)
    {
        if(!g_audio.pool_full_warned)
        {
            g_audio.pool_full_warned = true;
            Log_WriteF(LogLevel_Warn, "[audio] voice pool full (%u voices); dropping sound",
                       (unsigned)g_audio.voice_cap);
        }
        return AUDIO_HANDLE_INVALID;
    }

    WAVEFORMATEX format = {};
    format.wFormatTag = WAVE_FORMAT_PCM;
    format.nChannels = (WORD)clip->channels;
    format.nSamplesPerSec = clip->sample_rate;
    format.wBitsPerSample = 16;
    format.nBlockAlign = (WORD)(format.nChannels * (format.wBitsPerSample / 8));
    format.nAvgBytesPerSec = format.nSamplesPerSec * format.nBlockAlign;
    format.cbSize = 0;

    IXAudio2SourceVoice *source = null;
    HRESULT hr = g_audio.engine->CreateSourceVoice(&source, &format, 0, 4.0f, NULL, NULL, NULL);
    if(FAILED(hr))
    {
        Log_WriteF(LogLevel_Warn, "[audio] CreateSourceVoice failed (hr=0x%08X)", (unsigned)hr);
        return AUDIO_HANDLE_INVALID;
    }

    hr = source->SetVolume(Audio_DbToGain(desc.volume_db), XAUDIO2_COMMIT_NOW);
    if(FAILED(hr))
    {
        Log_WriteF(LogLevel_Warn, "[audio] SetVolume failed (hr=0x%08X)", (unsigned)hr);
        Audio_DestroySource(&source);
        return AUDIO_HANDLE_INVALID;
    }

    F32 ratio = Audio_SemitonesToRatio(desc.pitch_semitones);
    if(ratio != 1.0f)
    {
        hr = source->SetFrequencyRatio(ratio, XAUDIO2_COMMIT_NOW);
        if(FAILED(hr))
        {
            Log_WriteF(LogLevel_Warn, "[audio] SetFrequencyRatio failed (hr=0x%08X)", (unsigned)hr);
            Audio_DestroySource(&source);
            return AUDIO_HANDLE_INVALID;
        }
    }

    XAUDIO2_BUFFER buffer = {};
    buffer.AudioBytes = (UINT32)buffer_bytes_64;
    buffer.pAudioData = (const BYTE *)clip->samples;
    if(desc.loop)
    {
        buffer.LoopCount = XAUDIO2_LOOP_INFINITE;
    }

    hr = source->SubmitSourceBuffer(&buffer, NULL);
    if(FAILED(hr))
    {
        Log_WriteF(LogLevel_Warn, "[audio] SubmitSourceBuffer failed (hr=0x%08X)", (unsigned)hr);
        Audio_DestroySource(&source);
        return AUDIO_HANDLE_INVALID;
    }

    hr = source->Start(0, XAUDIO2_COMMIT_NOW);
    if(FAILED(hr))
    {
        Log_WriteF(LogLevel_Warn, "[audio] Start failed (hr=0x%08X)", (unsigned)hr);
        Audio_DestroySource(&source);
        return AUDIO_HANDLE_INVALID;
    }

    U16 generation = (U16)(slot->generation + 1);
    if(generation == 0)
    {
        generation = 1;
    }
    slot->generation = generation;
    slot->source = source;
    g_audio.pool_full_warned = false;
    return ((U32)generation << 16) | (slot_index + 1);
}

function void
Audio_Stop(AudioHandle handle)
{
    AudioVoice *voice = Audio_VoiceFromHandle(handle);
    if(!voice)
    {
        return;
    }

    voice->source->Stop(0, XAUDIO2_COMMIT_NOW);
    voice->source->FlushSourceBuffers();
    Audio_DestroySource(&voice->source);
}

function void
Audio_StopAll(void)
{
    if(!g_audio.voices)
    {
        return;
    }

    for(U32 i = 0; i < g_audio.voice_cap; i += 1)
    {
        AudioVoice *voice = &g_audio.voices[i];
        if(!voice->source)
        {
            continue;
        }
        voice->source->Stop(0, XAUDIO2_COMMIT_NOW);
        voice->source->FlushSourceBuffers();
        Audio_DestroySource(&voice->source);
    }
    g_audio.pool_full_warned = false;
}

function void
Audio_Update(void)
{
    Audio_ReapFinished();
}

function void
Audio_SetVolumeDb(AudioHandle handle, F32 volume_db)
{
    AudioVoice *voice = Audio_VoiceFromHandle(handle);
    if(!voice)
    {
        return;
    }

    HRESULT hr = voice->source->SetVolume(Audio_DbToGain(volume_db), XAUDIO2_COMMIT_NOW);
    if(FAILED(hr))
    {
        Log_WriteF(LogLevel_Warn, "[audio] SetVolume failed (hr=0x%08X)", (unsigned)hr);
    }
}

function void
Audio_SetPitchSemitones(AudioHandle handle, F32 semitones)
{
    AudioVoice *voice = Audio_VoiceFromHandle(handle);
    if(!voice)
    {
        return;
    }

    HRESULT hr = voice->source->SetFrequencyRatio(Audio_SemitonesToRatio(semitones), XAUDIO2_COMMIT_NOW);
    if(FAILED(hr))
    {
        Log_WriteF(LogLevel_Warn, "[audio] SetFrequencyRatio failed (hr=0x%08X)", (unsigned)hr);
    }
}

function void
Audio_SetMasterVolumeDb(F32 volume_db)
{
    g_audio.master_volume_db = Audio_ClampDb(volume_db);
    if(!g_audio.mastering)
    {
        return;
    }

    HRESULT hr = g_audio.mastering->SetVolume(Audio_DbToGain(g_audio.master_volume_db), XAUDIO2_COMMIT_NOW);
    if(FAILED(hr))
    {
        Log_WriteF(LogLevel_Warn, "[audio] master SetVolume failed (hr=0x%08X)", (unsigned)hr);
    }
}

function B8
Audio_IsPlaying(AudioHandle handle)
{
    AudioVoice *voice = Audio_VoiceFromHandle(handle);
    if(!voice)
    {
        return false;
    }

    XAUDIO2_VOICE_STATE state = {};
    voice->source->GetState(&state, XAUDIO2_VOICE_NOSAMPLESPLAYED);
    return state.BuffersQueued > 0;
}

function U64
Audio_GetPlaybackFrames(AudioHandle handle)
{
    AudioVoice *voice = Audio_VoiceFromHandle(handle);
    if(!voice)
    {
        return 0;
    }

    XAUDIO2_VOICE_STATE state = {};
    voice->source->GetState(&state, 0);
    return (U64)state.SamplesPlayed;
}
