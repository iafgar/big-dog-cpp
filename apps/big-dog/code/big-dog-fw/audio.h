#pragma once

// Audio clips (PCM S16 interleaved) and WAV decoding. The playback API is
// declared here without exposing backend types; audio_xaudio2.h implements it.
// Clips are immutable and owned by the arena passed to the loader.

#include "base.h"
#include "platform.h"

#ifndef DR_MP3_NO_STDIO
#define DR_MP3_NO_STDIO
#endif
#ifndef DR_MP3_IMPLEMENTATION
#define DR_MP3_IMPLEMENTATION
#endif
#include "deps/dr_mp3/dr_mp3.h"
#undef DR_MP3_IMPLEMENTATION

#define AUDIO_CLIP_MAX_CHANNELS 2

#define AUDIO_HANDLE_INVALID 0u

typedef struct AudioClip
{
    S16 *samples;       // interleaved PCM, frame_count * channels samples
    U32 frame_count;
    U32 sample_rate;
    U32 channels;       // 1 or 2
} AudioClip;

// Zero-initialized fields keep the original sound: 0 dB = unity gain and
// 0 semitones = original pitch. Non-zero values are clamped by the backend.
typedef struct AudioPlayDesc
{
    F32 volume_db;
    F32 pitch_semitones;
    B8 loop;
} AudioPlayDesc;

typedef U32 AudioHandle;

//
// Decoding (no audio device required)
//

function B8
Audio_WavDecode(Arena *arena, const void *bytes, USize size, AudioClip *out, ErrorStatus *err)
{
    if(out) *out = {};
    if(!arena || !out || !bytes || size < 12)
    {
        ErrorStatus_Set(err, ErrorCode_InvalidArgument, "Audio_WavDecode: invalid argument or truncated header");
        return false;
    }

    const U8 *data = (const U8 *)bytes;
    B8 has_riff = data[0] == 'R' && data[1] == 'I' && data[2] == 'F' && data[3] == 'F';
    B8 has_wave = data[8] == 'W' && data[9] == 'A' && data[10] == 'V' && data[11] == 'E';
    if(!has_riff || !has_wave)
    {
        ErrorStatus_Set(err, ErrorCode_Audio_UnsupportedFormat, "Audio data is not a RIFF/WAVE file");
        return false;
    }

    const U8 *fmt = null;
    U32 fmt_size = 0;
    const U8 *pcm = null;
    U32 pcm_size = 0;
    B8 saw_fmt = false;
    B8 saw_data = false;

    USize pos = 12;
    while(pos + 8 <= size)
    {
        const U8 *chunk = data + pos;
        U32 chunk_size = (U32)chunk[4] | ((U32)chunk[5] << 8) | ((U32)chunk[6] << 16) | ((U32)chunk[7] << 24);
        USize body = pos + 8;
        if((USize)chunk_size > size - body)
        {
            ErrorStatus_Set(err, ErrorCode_Audio_Decode,
                            "WAV chunk at byte %llu is truncated", (unsigned long long)pos);
            return false;
        }

        B8 is_fmt = chunk[0] == 'f' && chunk[1] == 'm' && chunk[2] == 't' && chunk[3] == ' ';
        B8 is_data = chunk[0] == 'd' && chunk[1] == 'a' && chunk[2] == 't' && chunk[3] == 'a';
        if(is_fmt && !saw_fmt)
        {
            fmt = chunk + 8;
            fmt_size = chunk_size;
            saw_fmt = true;
        }
        else if(is_data && !saw_data)
        {
            pcm = chunk + 8;
            pcm_size = chunk_size;
            saw_data = true;
        }

        pos = body + (USize)chunk_size;
        if((chunk_size & 1) && pos < size)
        {
            pos += 1;
        }
    }

    if(!saw_fmt || fmt_size < 16)
    {
        ErrorStatus_Set(err, ErrorCode_Audio_Decode, "WAV file has no valid 'fmt ' chunk");
        return false;
    }
    if(!saw_data)
    {
        ErrorStatus_Set(err, ErrorCode_Audio_Decode, "WAV file has no 'data' chunk");
        return false;
    }

    U32 format_tag = (U32)fmt[0] | ((U32)fmt[1] << 8);
    U32 channels = (U32)fmt[2] | ((U32)fmt[3] << 8);
    U32 sample_rate = (U32)fmt[4] | ((U32)fmt[5] << 8) | ((U32)fmt[6] << 16) | ((U32)fmt[7] << 24);
    U32 bits_per_sample = (U32)fmt[14] | ((U32)fmt[15] << 8);

    if(format_tag == 0xFFFEu) // WAVE_FORMAT_EXTENSIBLE: subformat starts at byte 24.
    {
        if(fmt_size < 40)
        {
            ErrorStatus_Set(err, ErrorCode_Audio_Decode, "WAV extensible 'fmt ' chunk is too small");
            return false;
        }
        format_tag = (U32)fmt[24] | ((U32)fmt[25] << 8);
    }

    B8 is_pcm = format_tag == 1;
    B8 is_float = format_tag == 3;
    B8 bits_supported = is_pcm ? (bits_per_sample == 8 || bits_per_sample == 16 ||
                                  bits_per_sample == 24 || bits_per_sample == 32)
                               : (is_float && bits_per_sample == 32);
    if((!is_pcm && !is_float) || !bits_supported)
    {
        ErrorStatus_Set(err, ErrorCode_Audio_UnsupportedFormat,
                        "Unsupported WAV format (tag=%u, bits=%u); expected PCM 8/16/24/32 or float 32",
                        (unsigned)format_tag, (unsigned)bits_per_sample);
        return false;
    }
    if(channels == 0 || channels > AUDIO_CLIP_MAX_CHANNELS)
    {
        ErrorStatus_Set(err, ErrorCode_Audio_UnsupportedFormat,
                        "Unsupported WAV channel count %u; only mono and stereo are supported",
                        (unsigned)channels);
        return false;
    }
    if(sample_rate == 0)
    {
        ErrorStatus_Set(err, ErrorCode_Audio_Decode, "WAV sample rate is zero");
        return false;
    }

    U32 bytes_per_sample = bits_per_sample / 8;
    U32 bytes_per_frame = bytes_per_sample * channels;
    if(pcm_size < bytes_per_frame)
    {
        ErrorStatus_Set(err, ErrorCode_Audio_Decode, "WAV 'data' chunk has no complete sample frame");
        return false;
    }

    U64 frame_count_64 = (U64)pcm_size / (U64)bytes_per_frame;
    if(frame_count_64 == 0 || frame_count_64 > U32_Max)
    {
        ErrorStatus_Set(err, ErrorCode_Audio_Decode,
                        "WAV frame count %llu is out of range", (unsigned long long)frame_count_64);
        return false;
    }
    U32 frame_count = (U32)frame_count_64;
    U64 sample_count_64 = frame_count_64 * (U64)channels;
    if(sample_count_64 > (U64)USize_Max / sizeof(S16))
    {
        ErrorStatus_Set(err, ErrorCode_Audio_Decode, "WAV sample data is too large");
        return false;
    }
    USize sample_count = (USize)sample_count_64;
    S16 *samples = PushArray(arena, S16, sample_count);

    for(USize i = 0; i < sample_count; i += 1)
    {
        const U8 *src = pcm + i * bytes_per_sample;
        S16 value = 0;
        if(is_float)
        {
            U32 bits = (U32)src[0] | ((U32)src[1] << 8) | ((U32)src[2] << 16) | ((U32)src[3] << 24);
            union { U32 u; F32 f; } convert;
            convert.u = bits;
            F32 f = convert.f;
            if(f != f) // NaN
            {
                value = 0;
            }
            else if(f <= -1.0f)
            {
                value = S16_Min;
            }
            else if(f >= 1.0f)
            {
                value = S16_Max;
            }
            else
            {
                F32 scaled = f * 32767.0f;
                S32 rounded = scaled >= 0.0f ? (S32)(scaled + 0.5f) : (S32)(scaled - 0.5f);
                value = (S16)rounded;
            }
        }
        else if(bits_per_sample == 8)
        {
            value = (S16)(((S32)src[0] - 128) * 256);
        }
        else if(bits_per_sample == 16)
        {
            U16 raw = (U16)((U16)src[0] | ((U16)src[1] << 8));
            value = (S16)raw;
        }
        else if(bits_per_sample == 24)
        {
            S32 raw = (S32)((U32)src[0] | ((U32)src[1] << 8) | ((U32)src[2] << 16));
            if(raw & 0x800000)
            {
                raw |= (S32)0xFF000000u;
            }
            value = (S16)(raw >> 8);
        }
        else // 32-bit PCM
        {
            U32 raw = (U32)src[0] | ((U32)src[1] << 8) | ((U32)src[2] << 16) | ((U32)src[3] << 24);
            value = (S16)((S32)raw >> 16);
        }
        samples[i] = value;
    }

    out->samples = samples;
    out->frame_count = frame_count;
    out->sample_rate = sample_rate;
    out->channels = channels;
    return true;
}

function B8
Audio_Mp3Decode(Arena *arena, const void *bytes, USize size, AudioClip *out, ErrorStatus *err)
{
    if(out) *out = {};
    if(!arena || !out || !bytes || size < 4)
    {
        ErrorStatus_Set(err, ErrorCode_InvalidArgument, "Audio_Mp3Decode: invalid argument or truncated data");
        return false;
    }

    drmp3 mp3 = {};
    if(!drmp3_init_memory(&mp3, bytes, (size_t)size, null))
    {
        ErrorStatus_Set(err, ErrorCode_Audio_Decode, "MP3 data is malformed or has no decodable frames");
        return false;
    }

    B8 ok = false;
    if(mp3.channels == 0 || mp3.channels > AUDIO_CLIP_MAX_CHANNELS)
    {
        ErrorStatus_Set(err, ErrorCode_Audio_UnsupportedFormat,
                        "Unsupported MP3 channel count %u; only mono and stereo are supported",
                        (unsigned)mp3.channels);
        goto cleanup;
    }
    if(mp3.sampleRate == 0)
    {
        ErrorStatus_Set(err, ErrorCode_Audio_Decode, "MP3 sample rate is zero");
        goto cleanup;
    }

    drmp3_uint64 frame_count_64 = drmp3_get_pcm_frame_count(&mp3);
    if(frame_count_64 == 0)
    {
        ErrorStatus_Set(err, ErrorCode_Audio_Decode, "MP3 stream has no PCM frames");
        goto cleanup;
    }
    if(frame_count_64 > U32_Max)
    {
        ErrorStatus_Set(err, ErrorCode_Audio_Decode,
                        "MP3 frame count %llu is out of range", (unsigned long long)frame_count_64);
        goto cleanup;
    }

    U32 channels = (U32)mp3.channels;
    U64 sample_count_64 = frame_count_64 * (U64)channels;
    if(sample_count_64 > (U64)USize_Max / sizeof(S16))
    {
        ErrorStatus_Set(err, ErrorCode_Audio_Decode, "MP3 sample data is too large");
        goto cleanup;
    }

    S16 *samples = PushArray(arena, S16, (USize)sample_count_64);
    U64 frames_read = 0;
    while(frames_read < frame_count_64)
    {
        drmp3_uint64 remaining = frame_count_64 - frames_read;
        drmp3_uint64 got = drmp3_read_pcm_frames_s16(
            &mp3, remaining, samples + (USize)(frames_read * channels));
        if(got == 0)
        {
            break;
        }
        frames_read += got;
    }

    if(frames_read == 0)
    {
        ErrorStatus_Set(err, ErrorCode_Audio_Decode, "MP3 stream produced no PCM frames");
        goto cleanup;
    }

    out->samples = samples;
    out->frame_count = (U32)frames_read;
    out->sample_rate = (U32)mp3.sampleRate;
    out->channels = channels;
    ok = true;

cleanup:
    drmp3_uninit(&mp3);
    if(!ok) *out = {};
    return ok;
}

function B8
Audio_LoadClip(Arena *arena, String8 path, AudioClip *out, ErrorStatus *err)
{
    if(out) *out = {};
    if(!arena || !out || !path.data || path.len == 0)
    {
        ErrorStatus_Set(err, ErrorCode_InvalidArgument, "Audio_LoadClip: invalid argument");
        return false;
    }

    Arena temp = Arena_Alloc(0, 0);
    File file = {};
    B8 ok = false;
    if(!Platform_FileLoad(&temp, path, &file, err))
    {
        goto cleanup;
    }

    const U8 *data = file.content;
    B8 is_riff = file.size >= 12 &&
                 data[0] == 'R' && data[1] == 'I' && data[2] == 'F' && data[3] == 'F' &&
                 data[8] == 'W' && data[9] == 'A' && data[10] == 'V' && data[11] == 'E';
    B8 is_ogg = file.size >= 4 && data[0] == 'O' && data[1] == 'g' && data[2] == 'g' && data[3] == 'S';
    B8 has_id3 = file.size >= 3 && data[0] == 'I' && data[1] == 'D' && data[2] == '3';
    B8 has_mpeg_sync = file.size >= 2 && data[0] == 0xFF && (data[1] & 0xE0) == 0xE0;
    B8 is_mp3 = has_id3 || has_mpeg_sync;
    if(is_riff)
    {
        ok = Audio_WavDecode(arena, data, file.size, out, err);
    }
    else if(is_mp3)
    {
        ok = Audio_Mp3Decode(arena, data, file.size, out, err);
    }
    else if(is_ogg)
    {
        ErrorStatus_Set(err, ErrorCode_Audio_UnsupportedFormat,
                        "OGG Vorbis decoding is not implemented yet ('%.*s')",
                        (int)path.len, (char *)path.data);
    }
    else
    {
        ErrorStatus_Set(err, ErrorCode_Audio_UnsupportedFormat,
                        "Unrecognized audio file format ('%.*s')",
                        (int)path.len, (char *)path.data);
    }

cleanup:
    Arena_Release(&temp);
    return ok;
}

//
// Playback (implemented by audio_xaudio2.h; the host initializes the device)
//

function B8 Audio_Init(Arena *arena, U32 voice_cap, ErrorStatus *err);
function void Audio_Shutdown(void);
function B8 Audio_IsAvailable(void);
function void Audio_Update(void);
function AudioHandle Audio_Play(const AudioClip *clip, AudioPlayDesc desc);
function void Audio_Stop(AudioHandle handle);
function void Audio_StopAll(void);
function void Audio_SetVolumeDb(AudioHandle handle, F32 volume_db);
function void Audio_SetPitchSemitones(AudioHandle handle, F32 semitones);
function void Audio_SetMasterVolumeDb(F32 volume_db);
function B8 Audio_IsPlaying(AudioHandle handle);
// Presentation-only query: source sample frames played since the voice started
// (approximate; for syncing visualizers, not simulation logic).
function U64 Audio_GetPlaybackFrames(AudioHandle handle);
