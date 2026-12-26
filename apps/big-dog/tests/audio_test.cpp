// Audio decode tests (no audio device required).

#include "../code/big-dog-fw/base.h"
#define PLATFORM_CUSTOM_LOG
#include "../code/big-dog-fw/platform.h"
#include "../code/big-dog-fw/audio.h"

static int g_checks = 0;
static int g_failures = 0;

function void
Platform_LogWrite(LogLevel level, String8 message)
{
    (void)level;
    (void)message;
}

function void
Platform_ErrorDialog(String8 title, String8 message)
{
    (void)title;
    (void)message;
}

#define Check(expr) \
    do { \
        g_checks += 1; \
        if(!(expr)) { \
            g_failures += 1; \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr); \
        } \
    } while(false)

//
// WAV builders
//

function void
PutBytes(U8 *buf, USize *pos, const void *src, USize count)
{
    Platform_MemCopy(buf + *pos, (void *)src, count);
    *pos += count;
}

function void
PutU16(U8 *buf, USize *pos, U16 value)
{
    buf[(*pos)++] = (U8)(value & 0xFF);
    buf[(*pos)++] = (U8)((value >> 8) & 0xFF);
}

function void
PutU32(U8 *buf, USize *pos, U32 value)
{
    buf[(*pos)++] = (U8)(value & 0xFF);
    buf[(*pos)++] = (U8)((value >> 8) & 0xFF);
    buf[(*pos)++] = (U8)((value >> 16) & 0xFF);
    buf[(*pos)++] = (U8)((value >> 24) & 0xFF);
}

function void
PutTag(U8 *buf, USize *pos, const char *tag)
{
    PutBytes(buf, pos, tag, 4);
}

function USize
BuildWav(U8 *buf, USize cap, U32 format_tag, U32 channels, U32 sample_rate, U32 bits,
         const U8 *pcm, U32 pcm_size, B8 extensible, U32 junk_size)
{
    (void)cap;
    USize pos = 0;
    PutTag(buf, &pos, "RIFF");
    U32 riff_size_pos = (U32)pos;
    PutU32(buf, &pos, 0);
    PutTag(buf, &pos, "WAVE");

    if(junk_size > 0)
    {
        PutTag(buf, &pos, "JUNK");
        PutU32(buf, &pos, junk_size);
        USize junk_start = pos;
        Platform_MemSet(buf + pos, 0x5A, junk_size);
        pos += junk_size;
        if(junk_size & 1)
        {
            buf[pos++] = 0;
        }
        (void)junk_start;
    }

    PutTag(buf, &pos, "fmt ");
    U32 fmt_size = extensible ? 40u : 16u;
    PutU32(buf, &pos, fmt_size);
    U32 block_align = channels * (bits / 8);
    PutU16(buf, &pos, (U16)(extensible ? 0xFFFEu : format_tag));
    PutU16(buf, &pos, (U16)channels);
    PutU32(buf, &pos, sample_rate);
    PutU32(buf, &pos, sample_rate * block_align);
    PutU16(buf, &pos, (U16)block_align);
    PutU16(buf, &pos, (U16)bits);
    if(extensible)
    {
        PutU16(buf, &pos, 22);
        PutU16(buf, &pos, (U16)bits);
        PutU32(buf, &pos, 0);
        U8 guid[16] = { (U8)format_tag, 0, 0, 0, 0, 0, 0x10, 0, 0x80, 0, 0, 0xAA, 0, 0x38, 0x9B, 0x71 };
        PutBytes(buf, &pos, guid, 16);
    }

    PutTag(buf, &pos, "data");
    PutU32(buf, &pos, pcm_size);
    if(pcm_size > 0)
    {
        PutBytes(buf, &pos, pcm, pcm_size);
    }
    if(pcm_size & 1)
    {
        buf[pos++] = 0;
    }

    U32 riff_size = (U32)(pos - 8);
    buf[riff_size_pos + 0] = (U8)(riff_size & 0xFF);
    buf[riff_size_pos + 1] = (U8)((riff_size >> 8) & 0xFF);
    buf[riff_size_pos + 2] = (U8)((riff_size >> 16) & 0xFF);
    buf[riff_size_pos + 3] = (U8)((riff_size >> 24) & 0xFF);
    return pos;
}

function void
TestWavPcm16Stereo(Arena *arena)
{
    U8 pcm[12];
    USize p = 0;
    PutU16(pcm, &p, (U16)(S16)-32768);
    PutU16(pcm, &p, 0);
    PutU16(pcm, &p, 12345);
    PutU16(pcm, &p, (U16)(S16)-1);
    PutU16(pcm, &p, 32767);
    PutU16(pcm, &p, 256);

    U8 wav[128];
    USize size = BuildWav(wav, sizeof(wav), 1, 2, 44100, 16, pcm, (U32)p, false, 0);
    AudioClip clip = {};
    ErrorStatus err = {};
    Check(Audio_WavDecode(arena, wav, size, &clip, &err));
    Check(ErrorStatus_IsNone(&err));
    Check(clip.frame_count == 3);
    Check(clip.channels == 2);
    Check(clip.sample_rate == 44100);
    Check(clip.samples != null);
    if(clip.samples)
    {
        Check(clip.samples[0] == -32768);
        Check(clip.samples[1] == 0);
        Check(clip.samples[2] == 12345);
        Check(clip.samples[3] == -1);
        Check(clip.samples[4] == 32767);
        Check(clip.samples[5] == 256);
    }
}

function void
TestWavPcm8Mono(Arena *arena)
{
    U8 pcm[4] = { 0, 127, 128, 255 };
    U8 wav[128];
    USize size = BuildWav(wav, sizeof(wav), 1, 1, 22050, 8, pcm, sizeof(pcm), false, 0);
    AudioClip clip = {};
    ErrorStatus err = {};
    Check(Audio_WavDecode(arena, wav, size, &clip, &err));
    Check(clip.frame_count == 4);
    Check(clip.channels == 1);
    Check(clip.sample_rate == 22050);
    if(clip.samples)
    {
        Check(clip.samples[0] == -32768);
        Check(clip.samples[1] == -256);
        Check(clip.samples[2] == 0);
        Check(clip.samples[3] == 32512);
    }
}

function void
TestWavPcm24Mono(Arena *arena)
{
    U8 pcm[9] = {
        0xFF, 0xFF, 0x7F, //  0x7FFFFF -> 32767
        0x00, 0x00, 0x80, // -0x800000 -> -32768
        0x03, 0x02, 0x01, //  0x010203 -> 0x0102
    };
    U8 wav[128];
    USize size = BuildWav(wav, sizeof(wav), 1, 1, 48000, 24, pcm, sizeof(pcm), false, 0);
    AudioClip clip = {};
    ErrorStatus err = {};
    Check(Audio_WavDecode(arena, wav, size, &clip, &err));
    Check(clip.frame_count == 3);
    if(clip.samples)
    {
        Check(clip.samples[0] == 32767);
        Check(clip.samples[1] == -32768);
        Check(clip.samples[2] == 0x0102);
    }
}

function void
TestWavPcm32Mono(Arena *arena)
{
    U8 pcm[12];
    USize p = 0;
    PutU32(pcm, &p, 0x40000000u);
    PutU32(pcm, &p, 0xC0000000u);
    PutU32(pcm, &p, 0x7FFFFFFFu);
    U8 wav[128];
    USize size = BuildWav(wav, sizeof(wav), 1, 1, 48000, 32, pcm, (U32)p, false, 0);
    AudioClip clip = {};
    ErrorStatus err = {};
    Check(Audio_WavDecode(arena, wav, size, &clip, &err));
    if(clip.samples)
    {
        Check(clip.samples[0] == 16384);
        Check(clip.samples[1] == -16384);
        Check(clip.samples[2] == 32767);
    }
}

function void
TestWavFloatMono(Arena *arena)
{
    F32 values[] = { 0.0f, 0.5f, -0.5f, 1.0f, -1.0f, 2.0f, -2.0f };
    U8 pcm[sizeof(values)];
    Platform_MemCopy(pcm, values, sizeof(values));
    U8 wav[128];
    USize size = BuildWav(wav, sizeof(wav), 3, 1, 44100, 32, pcm, (U32)sizeof(pcm), false, 0);
    AudioClip clip = {};
    ErrorStatus err = {};
    Check(Audio_WavDecode(arena, wav, size, &clip, &err));
    Check(clip.frame_count == ArrayCount(values));
    if(clip.samples)
    {
        Check(clip.samples[0] == 0);
        Check(clip.samples[1] == 16384);
        Check(clip.samples[2] == -16384);
        Check(clip.samples[3] == 32767);
        Check(clip.samples[4] == -32768);
        Check(clip.samples[5] == 32767);
        Check(clip.samples[6] == -32768);
    }
}

function void
TestWavChunksAndExtensible(Arena *arena)
{
    U8 pcm[4];
    USize p = 0;
    PutU16(pcm, &p, 1000);
    PutU16(pcm, &p, (U16)(S16)-1000);

    U8 wav[256];
    USize size = BuildWav(wav, sizeof(wav), 1, 1, 44100, 16, pcm, (U32)p, true, 5);
    AudioClip clip = {};
    ErrorStatus err = {};
    Check(Audio_WavDecode(arena, wav, size, &clip, &err));
    Check(clip.frame_count == 2);
    if(clip.samples)
    {
        Check(clip.samples[0] == 1000);
        Check(clip.samples[1] == -1000);
    }
}

function void
TestWavErrors(Arena *arena)
{
    AudioClip clip = {};
    ErrorStatus err = {};

    U8 tiny[4] = { 'R', 'I', 'F', 'F' };
    Check(!Audio_WavDecode(arena, tiny, sizeof(tiny), &clip, &err));
    Check(err.code == ErrorCode_InvalidArgument);
    Check(clip.samples == null && clip.frame_count == 0);

    U8 not_riff[16] = { 'N', 'O', 'P', 'E', 0, 0, 0, 0, 'W', 'A', 'V', 'E', 0, 0, 0, 0 };
    err = {};
    Check(!Audio_WavDecode(arena, not_riff, sizeof(not_riff), &clip, &err));
    Check(err.code == ErrorCode_Audio_UnsupportedFormat);

    U8 pcm2[4] = { 1, 0, 2, 0 };
    U8 wav[128];

    // Missing 'data' chunk: hand-built RIFF with only 'fmt '.
    USize pos = 0;
    PutTag(wav, &pos, "RIFF");
    PutU32(wav, &pos, 44);
    PutTag(wav, &pos, "WAVE");
    PutTag(wav, &pos, "fmt ");
    PutU32(wav, &pos, 16);
    PutU16(wav, &pos, 1);
    PutU16(wav, &pos, 1);
    PutU32(wav, &pos, 44100);
    PutU32(wav, &pos, 88200);
    PutU16(wav, &pos, 2);
    PutU16(wav, &pos, 16);
    err = {};
    Check(!Audio_WavDecode(arena, wav, pos, &clip, &err));
    Check(err.code == ErrorCode_Audio_Decode);

    // Unsupported format tag.
    USize size = BuildWav(wav, sizeof(wav), 2, 1, 44100, 16, pcm2, 4, false, 0);
    err = {};
    Check(!Audio_WavDecode(arena, wav, size, &clip, &err));
    Check(err.code == ErrorCode_Audio_UnsupportedFormat);

    // Unsupported bit depth.
    size = BuildWav(wav, sizeof(wav), 1, 1, 44100, 12, pcm2, 4, false, 0);
    err = {};
    Check(!Audio_WavDecode(arena, wav, size, &clip, &err));
    Check(err.code == ErrorCode_Audio_UnsupportedFormat);

    // Too many channels.
    size = BuildWav(wav, sizeof(wav), 1, 3, 44100, 16, pcm2, 4, false, 0);
    err = {};
    Check(!Audio_WavDecode(arena, wav, size, &clip, &err));
    Check(err.code == ErrorCode_Audio_UnsupportedFormat);

    // Zero sample rate.
    size = BuildWav(wav, sizeof(wav), 1, 1, 0, 16, pcm2, 4, false, 0);
    err = {};
    Check(!Audio_WavDecode(arena, wav, size, &clip, &err));
    Check(err.code == ErrorCode_Audio_Decode);

    // Incomplete frame.
    size = BuildWav(wav, sizeof(wav), 1, 2, 44100, 16, pcm2, 1, false, 0);
    err = {};
    Check(!Audio_WavDecode(arena, wav, size, &clip, &err));
    Check(err.code == ErrorCode_Audio_Decode);

    // Truncated data chunk: claim more bytes than the file holds.
    size = BuildWav(wav, sizeof(wav), 1, 1, 44100, 16, pcm2, 4, false, 0);
    USize data_size_pos = 0;
    for(USize i = 0; i + 4 <= size; i += 1)
    {
        if(wav[i] == 'd' && wav[i + 1] == 'a' && wav[i + 2] == 't' && wav[i + 3] == 'a')
        {
            data_size_pos = i + 4;
            break;
        }
    }
    wav[data_size_pos + 0] = 0xFF;
    wav[data_size_pos + 1] = 0x7F;
    wav[data_size_pos + 2] = 0;
    wav[data_size_pos + 3] = 0;
    err = {};
    Check(!Audio_WavDecode(arena, wav, size, &clip, &err));
    Check(err.code == ErrorCode_Audio_Decode);
    Check(clip.samples == null);
}

function void
TestLoadClip(Arena *arena)
{
    U8 pcm[4];
    USize p = 0;
    PutU16(pcm, &p, 100);
    PutU16(pcm, &p, (U16)(S16)-100);
    U8 wav[128];
    USize size = BuildWav(wav, sizeof(wav), 1, 1, 48000, 16, pcm, (U32)p, false, 0);

    ErrorStatus err = {};
    Check(Platform_FileWriteAtomic(S("audio_test_tmp.wav"), wav, size, &err));
    Check(ErrorStatus_IsNone(&err));

    AudioClip clip = {};
    err = {};
    Check(Audio_LoadClip(arena, S("audio_test_tmp.wav"), &clip, &err));
    Check(clip.frame_count == 2);
    Check(clip.sample_rate == 48000);
    if(clip.samples)
    {
        Check(clip.samples[0] == 100);
        Check(clip.samples[1] == -100);
    }
    remove("audio_test_tmp.wav");

    // Missing file propagates the platform error.
    clip = {};
    err = {};
    Check(!Audio_LoadClip(arena, S("audio_test_does_not_exist.wav"), &clip, &err));
    Check(err.code == ErrorCode_Platform_FileNotFound);

    // OGG is recognized but deferred to phase 2.
    U8 ogg_magic[4] = { 'O', 'g', 'g', 'S' };
    err = {};
    Check(Platform_FileWriteAtomic(S("audio_test_tmp.ogg"), ogg_magic, sizeof(ogg_magic), &err));
    err = {};
    Check(!Audio_LoadClip(arena, S("audio_test_tmp.ogg"), &clip, &err));
    Check(err.code == ErrorCode_Audio_UnsupportedFormat);
    remove("audio_test_tmp.ogg");

    // Unrecognized format.
    U8 garbage[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
    err = {};
    Check(Platform_FileWriteAtomic(S("audio_test_tmp.bin"), garbage, sizeof(garbage), &err));
    err = {};
    Check(!Audio_LoadClip(arena, S("audio_test_tmp.bin"), &clip, &err));
    Check(err.code == ErrorCode_Audio_UnsupportedFormat);
    remove("audio_test_tmp.bin");
}

function void
TestMp3Errors(Arena *arena)
{
    AudioClip clip = {};
    ErrorStatus err = {};

    // Too small for a header.
    U8 tiny[3] = { 'I', 'D', '3' };
    err = {};
    Check(!Audio_Mp3Decode(arena, tiny, sizeof(tiny), &clip, &err));
    Check(ErrorStatus_IsNone(&err) == false);

    // ID3 magic followed by garbage must fail as a decode error, not crash.
    U8 id3_junk[256] = {};
    id3_junk[0] = 'I'; id3_junk[1] = 'D'; id3_junk[2] = '3';
    id3_junk[3] = 4; id3_junk[4] = 0; id3_junk[5] = 0;
    id3_junk[6] = 0; id3_junk[7] = 0; id3_junk[8] = 0x20;
    Platform_MemSet(id3_junk + 10, 0x5A, sizeof(id3_junk) - 10);
    err = {};
    Check(!Audio_Mp3Decode(arena, id3_junk, sizeof(id3_junk), &clip, &err));
    Check(err.code == ErrorCode_Audio_Decode);
    Check(clip.samples == null);

    // MPEG sync magic with garbage payload also fails cleanly.
    U8 sync_junk[128] = {};
    sync_junk[0] = 0xFF; sync_junk[1] = 0xFB; sync_junk[2] = 0x90; sync_junk[3] = 0x00;
    err = {};
    Check(!Audio_Mp3Decode(arena, sync_junk, sizeof(sync_junk), &clip, &err));
    Check(err.code == ErrorCode_Audio_Decode || err.code == ErrorCode_Audio_UnsupportedFormat);
    Check(clip.samples == null);

    // Audio_LoadClip dispatches MP3 magic to the MP3 decoder.
    err = {};
    Check(Platform_FileWriteAtomic(S("audio_test_tmp.mp3"), id3_junk, sizeof(id3_junk), &err));
    err = {};
    Check(!Audio_LoadClip(arena, S("audio_test_tmp.mp3"), &clip, &err));
    Check(err.code == ErrorCode_Audio_Decode);
    remove("audio_test_tmp.mp3");
}

function void
TestAssetFiles(Arena *arena)
{
    static const char *files[] =
    {
        "assets/audio/kenney_ui_click1.wav",
        "assets/audio/kenney_interface_confirmation_001.wav",
        "assets/audio/bb_nice_arp_loop.wav",
        "assets/audio/bb_moist_alleyway_dampstep.mp3",
    };
    for(U32 i = 0; i < ArrayCount(files); i += 1)
    {
        AudioClip clip = {};
        ErrorStatus err = {};
        B8 ok = Audio_LoadClip(arena, String8_FromCString(files[i]), &clip, &err);
        Check(ok);
        Check(ErrorStatus_IsNone(&err));
        Check(clip.samples != null);
        Check(clip.frame_count > 0);
        Check(clip.sample_rate > 0);
        Check(clip.channels == 1 || clip.channels == 2);
    }
}

int main(void)
{
    Arena arena = Arena_Alloc(Mebibyte(16), 8);

    TestWavPcm16Stereo(&arena);
    TestWavPcm8Mono(&arena);
    TestWavPcm24Mono(&arena);
    TestWavPcm32Mono(&arena);
    TestWavFloatMono(&arena);
    TestWavChunksAndExtensible(&arena);
    TestWavErrors(&arena);
    TestLoadClip(&arena);
    TestMp3Errors(&arena);
    TestAssetFiles(&arena);

    Arena_Release(&arena);

    if(g_failures != 0)
    {
        printf("%d/%d checks failed\n", g_failures, g_checks);
        return 1;
    }

    printf("all %d checks passed\n", g_checks);
    return 0;
}
