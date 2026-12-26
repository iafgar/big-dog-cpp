#pragma once

// Demo MP3 visualizer: opens an audio file with the platform dialog, decodes it
// completely with Audio_LoadClip (WAV/MP3), plays it through the audio API and
// draws a live spectrum + whole-track waveform using only render2d primitives.
// Decode storage lives in its own arena so loading another file can reset it
// after stopping the active voice.

#define AUDIO_VIZ_FFT_SIZE     2048
#define AUDIO_VIZ_BAND_COUNT   64
#define AUDIO_VIZ_WAVE_COLS    512
#define AUDIO_VIZ_ARENA_BYTES  Mebibyte(256)
#define AUDIO_VIZ_PI           3.14159265358979323846f

typedef struct AudioVizState
{
    Arena clip_arena;
    B8 arena_ready;

    AudioClip clip;
    AudioHandle handle;
    B8 has_file;
    B32 loop;
    F32 volume_db;
    String8 file_name;
    char status[256];
    U32 status_len;

    U64 playhead_frame;

    // Whole-track waveform envelope (mono, -1..1) sampled in WAVE_COLS buckets.
    F32 wave_min[AUDIO_VIZ_WAVE_COLS];
    F32 wave_max[AUDIO_VIZ_WAVE_COLS];

    // Live spectrum.
    F32 fft_re[AUDIO_VIZ_FFT_SIZE];
    F32 fft_im[AUDIO_VIZ_FFT_SIZE];
    F32 hann[AUDIO_VIZ_FFT_SIZE];
    F32 bands[AUDIO_VIZ_BAND_COUNT];
    F32 peaks[AUDIO_VIZ_BAND_COUNT];
    F32 peak_hold[AUDIO_VIZ_BAND_COUNT];
    B8 window_ready;
} AudioVizState;

global_var AudioVizState g_audio_viz = {};

function void
DemoAudioViz_SetStatus(String8 text)
{
    USize len = text.len;
    if(len > sizeof(g_audio_viz.status) - 1)
    {
        len = sizeof(g_audio_viz.status) - 1;
    }
    if(len && text.data)
    {
        Platform_MemCopy(g_audio_viz.status, text.data, len);
    }
    g_audio_viz.status[len] = 0;
    g_audio_viz.status_len = (U32)len;
}

function String8
DemoAudioViz_Status(void)
{
    return String8_FromCString(g_audio_viz.status);
}

function String8
DemoAudioViz_Basename(String8 path)
{
    String8 result = path;
    for(USize i = 0; i < path.len; i += 1)
    {
        if(path.data[i] == '\\' || path.data[i] == '/')
        {
            result = String8_Skip(path, i + 1);
        }
    }
    return result;
}

function F32
DemoAudioViz_MonoSample(const AudioClip *clip, U64 index)
{
    if(!clip || !clip->samples || index >= (U64)clip->frame_count)
    {
        return 0.0f;
    }
    if(clip->channels == 1)
    {
        return (F32)clip->samples[index] / 32768.0f;
    }
    S16 left = clip->samples[index * 2 + 0];
    S16 right = clip->samples[index * 2 + 1];
    return ((F32)left + (F32)right) * 0.5f / 32768.0f;
}

function void
DemoAudioViz_BuildWaveform(void)
{
    AudioClip *clip = &g_audio_viz.clip;
    U32 cols = AUDIO_VIZ_WAVE_COLS;
    for(U32 c = 0; c < cols; c += 1)
    {
        U64 start = (U64)c * (U64)clip->frame_count / (U64)cols;
        U64 end = (U64)(c + 1) * (U64)clip->frame_count / (U64)cols;
        if(end <= start)
        {
            end = start + 1;
        }
        if(end > (U64)clip->frame_count)
        {
            end = (U64)clip->frame_count;
        }

        F32 mn = 1.0f;
        F32 mx = -1.0f;
        for(U64 i = start; i < end; i += 1)
        {
            F32 v = DemoAudioViz_MonoSample(clip, i);
            if(v < mn) mn = v;
            if(v > mx) mx = v;
        }
        if(start >= (U64)clip->frame_count)
        {
            mn = 0.0f;
            mx = 0.0f;
        }
        g_audio_viz.wave_min[c] = mn;
        g_audio_viz.wave_max[c] = mx;
    }
}

function void
DemoAudioViz_ClearAnalysis(void)
{
    Platform_MemZero(g_audio_viz.wave_min, sizeof(g_audio_viz.wave_min));
    Platform_MemZero(g_audio_viz.wave_max, sizeof(g_audio_viz.wave_max));
    Platform_MemZero(g_audio_viz.bands, sizeof(g_audio_viz.bands));
    Platform_MemZero(g_audio_viz.peaks, sizeof(g_audio_viz.peaks));
    Platform_MemZero(g_audio_viz.peak_hold, sizeof(g_audio_viz.peak_hold));
    g_audio_viz.playhead_frame = 0;
}

function void
DemoAudioViz_Stop(void)
{
    if(g_audio_viz.handle != AUDIO_HANDLE_INVALID)
    {
        Audio_Stop(g_audio_viz.handle);
        g_audio_viz.handle = AUDIO_HANDLE_INVALID;
    }
    g_audio_viz.playhead_frame = 0;
}

function void
DemoAudioViz_Play(void)
{
    AudioVizState *state = &g_audio_viz;
    if(!state->has_file)
    {
        return;
    }

    DemoAudioViz_Stop();
    if(!Audio_IsAvailable())
    {
        DemoAudioViz_SetStatus(S("Audio desactivado: no se puede reproducir."));
        return;
    }

    AudioPlayDesc desc = {};
    desc.volume_db = state->volume_db;
    desc.loop = (B8)(state->loop != 0);
    state->handle = Audio_Play(&state->clip, desc);
    if(state->handle == AUDIO_HANDLE_INVALID)
    {
        DemoAudioViz_SetStatus(S("No se pudo iniciar la reproduccion."));
    }
    else
    {
        DemoAudioViz_SetStatus(S(""));
    }
    Host_RequestFrame();
}

function void
DemoAudioViz_OpenError(ErrorStatus *err)
{
    String8 message = ErrorStatus_Message(err);
    String8 line = String8_Format(g_ui.frame_arena, "Error: %.*s",
                                  (int)message.len, (char *)message.data);
    DemoAudioViz_SetStatus(line);
    Log_WriteF(LogLevel_Warn, "[audio_viz] failed to load file: %.*s",
               (int)message.len, (char *)message.data);
}

function void
DemoAudioViz_LoadFile(String8 path)
{
    AudioVizState *state = &g_audio_viz;
    if(!state->arena_ready)
    {
        return;
    }

    DemoAudioViz_Stop();
    state->clip = {};
    state->has_file = false;
    state->file_name = {};
    DemoAudioViz_ClearAnalysis();
    state->clip_arena.pos = 0;

    ErrorStatus err = {};
    if(!Audio_LoadClip(&state->clip_arena, path, &state->clip, &err))
    {
        DemoAudioViz_OpenError(&err);
        Host_RequestFrame();
        return;
    }

    state->has_file = true;
    String8 name = DemoAudioViz_Basename(path);
    state->file_name = String8_Clone(&state->clip_arena, name);
    DemoAudioViz_BuildWaveform();
    DemoAudioViz_ClearAnalysis();

    DemoAudioViz_Play();

    if(state->handle != AUDIO_HANDLE_INVALID)
    {
        F32 seconds = state->clip.sample_rate > 0
                          ? (F32)state->clip.frame_count / (F32)state->clip.sample_rate
                          : 0.0f;
        String8 line = String8_Format(g_ui.frame_arena,
                                      "Cargado: %.1f s, %u Hz, %s",
                                      (double)seconds, (unsigned)state->clip.sample_rate,
                                      state->clip.channels == 1 ? "mono" : "estereo");
        DemoAudioViz_SetStatus(line);
    }
}

function void
DemoAudioViz_OpenDialog(void)
{
    Arena temp = Arena_Alloc(Kibibyte(64), 8);
    PlatformPathList paths = {};
    ErrorStatus err = {};
    B8 picked = Platform_DialogOpenFile(&temp, PlatformFileDialog_Audio, false, &paths, &err);
    if(picked && paths.count > 0)
    {
        DemoAudioViz_LoadFile(paths.paths[0]);
    }
    else if(!picked && !ErrorStatus_IsNone(&err))
    {
        DemoAudioViz_SetStatus(ErrorStatus_Message(&err));
        Log_WriteF(LogLevel_Warn, "[audio_viz] open dialog failed: %.*s",
                   (int)err.message_len, err.message);
    }
    Arena_Release(&temp);
}

function void
DemoAudioViz_FFT(F32 *re, F32 *im, U32 n)
{
    // Bit reversal permutation.
    for(U32 i = 1, j = 0; i < n; i += 1)
    {
        U32 bit = n >> 1;
        while(j & bit)
        {
            j ^= bit;
            bit >>= 1;
        }
        j ^= bit;
        if(i < j)
        {
            F32 tr = re[i]; re[i] = re[j]; re[j] = tr;
            F32 ti = im[i]; im[i] = im[j]; im[j] = ti;
        }
    }

    for(U32 len = 2; len <= n; len <<= 1)
    {
        F32 angle = -2.0f * AUDIO_VIZ_PI / (F32)len;
        F32 wlen_r = cosf(angle);
        F32 wlen_i = sinf(angle);
        U32 half = len >> 1;
        for(U32 i = 0; i < n; i += len)
        {
            F32 wr = 1.0f;
            F32 wi = 0.0f;
            for(U32 j = 0; j < half; j += 1)
            {
                U32 a = i + j;
                U32 b = a + half;
                F32 vr = re[b] * wr - im[b] * wi;
                F32 vi = re[b] * wi + im[b] * wr;
                re[b] = re[a] - vr;
                im[b] = im[a] - vi;
                re[a] += vr;
                im[a] += vi;

                F32 next_wr = wr * wlen_r - wi * wlen_i;
                F32 nwi = wr * wlen_i + wi * wlen_r;
                wr = next_wr;
                wi = nwi;
            }
        }
    }
}

function void
DemoAudioViz_AnalyzeAt(U64 frame_pos, F32 *target_bins)
{
    AudioVizState *state = &g_audio_viz;
    const AudioClip *clip = &state->clip;
    if(!state->window_ready)
    {
        for(U32 i = 0; i < AUDIO_VIZ_FFT_SIZE; i += 1)
        {
            state->hann[i] = 0.5f * (1.0f - cosf(2.0f * AUDIO_VIZ_PI * (F32)i /
                                                (F32)(AUDIO_VIZ_FFT_SIZE - 1)));
        }
        state->window_ready = true;
    }

    S64 total = (S64)clip->frame_count;
    S64 center = (S64)frame_pos;
    B8 looping = state->handle != AUDIO_HANDLE_INVALID && state->loop;
    for(U32 i = 0; i < AUDIO_VIZ_FFT_SIZE; i += 1)
    {
        S64 index = center - (S64)(AUDIO_VIZ_FFT_SIZE / 2) + (S64)i;
        F32 sample = 0.0f;
        if(looping && total > 0)
        {
            index %= total;
            if(index < 0) index += total;
            sample = DemoAudioViz_MonoSample(clip, (U64)index);
        }
        else if(index >= 0 && index < total)
        {
            sample = DemoAudioViz_MonoSample(clip, (U64)index);
        }
        state->fft_re[i] = sample * state->hann[i];
        state->fft_im[i] = 0.0f;
    }

    DemoAudioViz_FFT(state->fft_re, state->fft_im, AUDIO_VIZ_FFT_SIZE);

    F32 sample_rate = (F32)clip->sample_rate;
    F32 nyquist = sample_rate * 0.5f;
    F32 f_min = 40.0f;
    F32 f_max = Min(16000.0f, nyquist * 0.96f);
    if(f_max <= f_min * 1.5f)
    {
        f_max = nyquist * 0.9f;
    }
    F32 log_min = logf(f_min);
    F32 log_max = logf(f_max);
    F32 norm = 1.0f / ((F32)AUDIO_VIZ_FFT_SIZE * 0.25f);

    for(U32 b = 0; b < AUDIO_VIZ_BAND_COUNT; b += 1)
    {
        F32 t0 = (F32)b / (F32)AUDIO_VIZ_BAND_COUNT;
        F32 t1 = (F32)(b + 1) / (F32)AUDIO_VIZ_BAND_COUNT;
        F32 f0 = expf(log_min + (log_max - log_min) * t0);
        F32 f1 = expf(log_min + (log_max - log_min) * t1);

        U32 bin0 = (U32)(f0 * (F32)AUDIO_VIZ_FFT_SIZE / sample_rate);
        U32 bin1 = (U32)(f1 * (F32)AUDIO_VIZ_FFT_SIZE / sample_rate);
        if(bin0 < 1) bin0 = 1;
        if(bin1 <= bin0) bin1 = bin0 + 1;
        if(bin1 > AUDIO_VIZ_FFT_SIZE / 2) bin1 = AUDIO_VIZ_FFT_SIZE / 2;

        F32 peak = 0.0f;
        for(U32 k = bin0; k < bin1; k += 1)
        {
            F32 mag = sqrtf(state->fft_re[k] * state->fft_re[k] +
                            state->fft_im[k] * state->fft_im[k]) * norm;
            if(mag > peak) peak = mag;
        }

        F32 db = 20.0f * log10f(peak + 1e-8f);
        F32 value = Clamp(0.0f, (db + 62.0f) / 62.0f, 1.0f);
        // Slight high-frequency compensation so the log bands look balanced.
        value = Clamp(0.0f, value * (0.88f + 0.22f * t0), 1.0f);
        target_bins[b] = value;
    }
}

function void
DemoAudioViz_Update(F64 dt)
{
    AudioVizState *state = &g_audio_viz;
    F32 dtf = (F32)Clamp(0.0f, (F32)dt, 0.1f);
    B8 playing = state->has_file && Audio_IsPlaying(state->handle);

    if(playing && state->clip.sample_rate > 0 && state->clip.frame_count > 0)
    {
        U64 played = Audio_GetPlaybackFrames(state->handle);
        state->playhead_frame = played % (U64)state->clip.frame_count;
    }
    else if(!playing)
    {
        state->playhead_frame = 0;
    }

    F32 target[AUDIO_VIZ_BAND_COUNT] = {};
    if(playing)
    {
        DemoAudioViz_AnalyzeAt(state->playhead_frame, target);
    }

    F32 attack = 1.0f - expf(-dtf * 35.0f);
    F32 release = 1.0f - expf(-dtf * 8.0f);
    for(U32 b = 0; b < AUDIO_VIZ_BAND_COUNT; b += 1)
    {
        F32 goal = playing ? target[b] : 0.0f;
        F32 rate = goal > state->bands[b] ? attack : release;
        state->bands[b] += (goal - state->bands[b]) * rate;

        if(state->bands[b] >= state->peaks[b])
        {
            state->peaks[b] = state->bands[b];
            state->peak_hold[b] = 0.35f;
        }
        else if(state->peak_hold[b] > 0.0f)
        {
            state->peak_hold[b] -= dtf;
        }
        else
        {
            state->peaks[b] = Max(0.0f, state->peaks[b] - dtf * 0.55f);
            if(state->peaks[b] < state->bands[b])
            {
                state->peaks[b] = state->bands[b];
            }
        }
    }
}

function void
DemoAudioViz_Init(void)
{
    AudioVizState *state = &g_audio_viz;
    Platform_MemZero(state, sizeof(*state));
    state->clip_arena = Arena_Alloc(AUDIO_VIZ_ARENA_BYTES, 8);
    state->arena_ready = state->clip_arena.base != null;
    state->handle = AUDIO_HANDLE_INVALID;
    state->volume_db = -3.0f;
    state->loop = true;
    state->window_ready = false;
}

function void
DemoAudioViz_Shutdown(void)
{
    AudioVizState *state = &g_audio_viz;
    DemoAudioViz_Stop();
    if(state->arena_ready)
    {
        Arena_Release(&state->clip_arena);
    }
    Platform_MemZero(state, sizeof(*state));
}

function B8
DemoAudioViz_IsPlaying(void)
{
    return (B8)(g_audio_viz.has_file && Audio_IsPlaying(g_audio_viz.handle));
}

function void DemoAudioViz_Draw(R_DrawList *dl, UI_Box *box, Rng2F32 rect, Rng2F32 clip,
                                void *user);

function void
DemoAudioViz_BuildMain(void)
{
    AudioVizState *state = &g_audio_viz;

    UI_SetNextWidth(UI_Fill(1.0f, 1.0f));
    UI_SetNextHeight(UI_Fill(1.0f, 1.0f));
    UI_SetNextPadding(UI_InsetsMake(18.0f, 14.0f, 18.0f, 18.0f));
    UI_SetNextGap(10.0f);
    UI_SetNextLayoutKind(UI_Layout_Column);
    UI_Box *page = UI_BoxMake(0, S("###audio_viz_page"));
    UI_Parent(page)
    {
        UI_TextSize(16.0f)
        {
            UI_Text(state->has_file ? state->file_name : S("Visualizador de audio"));
        }
        if(!state->has_file)
        {
            UI_TextSize(13.0f)
            {
                UI_TextColor(Theme_Muted)
                {
                    UI_Text(S("Abre un archivo MP3 o WAV desde la barra lateral para ver su espectro y forma de onda."));
                }
            }
        }

        UI_SetNextWidth(UI_Fill(1.0f, 1.0f));
        UI_SetNextHeight(UI_Fill(1.0f, 1.0f));
        UI_SetNextPad(0.0f);
        UI_SetNextCustomDraw(DemoAudioViz_Draw, null);
        UI_SetNextBorderColor(Theme_Line);
        UI_BoxMake(UI_BoxFlag_Clip | UI_BoxFlag_DrawBorder, S("###audio_viz_canvas"));
    }
}

function void
DemoAudioViz_BuildSidebar(void)
{
    AudioVizState *state = &g_audio_viz;

    UI_TextSize(22.0f)
    {
        UI_Text(S("Visualizador MP3"));
    }

    if(UI_SigClicked(Theme_ButtonPrimary(S("Abrir MP3..."), false)))
    {
        DemoAudioViz_OpenDialog();
    }

    UI_SetNextWidth(UI_Pct(1.0f, 1.0f));
    UI_SetNextHeight(UI_EmSize(1.4f, 0.0f));
    UI_SetNextPad(0.0f);
    UI_SetNextGap(UI_Em(0.5f));
    UI_Box *transport = UI_BoxMake(UI_BoxFlag_LayoutRow, S("###audio_viz_transport"));
    UI_Parent(transport)
    {
        if(UI_SigClicked(Theme_ButtonNeutral(S("Reproducir"), !state->has_file)))
        {
            DemoAudioViz_Play();
        }
        if(UI_SigClicked(Theme_ButtonNeutral(S("Detener"), !state->has_file)))
        {
            DemoAudioViz_Stop();
            DemoAudioViz_SetStatus(S(""));
            Host_RequestFrame();
        }
    }

    UI_Checkbox(&state->loop, S("Repetir (loop)"));

    F32 old_volume = state->volume_db;
    UI_Slider(&state->volume_db, -40.0f, 0.0f, S("###audio_viz_volume"));
    if(state->volume_db != old_volume && state->handle != AUDIO_HANDLE_INVALID)
    {
        Audio_SetVolumeDb(state->handle, state->volume_db);
    }
    UI_TextSize(13.0f)
    {
        UI_Text(String8_Format(g_ui.frame_arena, "Volumen: %.1f dB", (double)state->volume_db));
    }

    if(state->has_file)
    {
        U32 sample_rate = state->clip.sample_rate;
        U64 total_sec = sample_rate > 0 ? (U64)state->clip.frame_count / sample_rate : 0;
        U64 cur_sec = sample_rate > 0 ? state->playhead_frame / sample_rate : 0;
        UI_TextSize(14.0f)
        {
            UI_Text(state->file_name);
        }
        UI_TextSize(13.0f)
        {
            UI_Text(String8_Format(g_ui.frame_arena, "%02u:%02u / %02u:%02u  %u Hz  %s",
                                   (unsigned)(cur_sec / 60), (unsigned)(cur_sec % 60),
                                   (unsigned)(total_sec / 60), (unsigned)(total_sec % 60),
                                   (unsigned)sample_rate,
                                   state->clip.channels == 1 ? "mono" : "estereo"));
        }
    }
    else
    {
        UI_TextSize(14.0f)
        {
            UI_Text(S("Ningun archivo cargado."));
        }
    }

    if(state->status_len > 0)
    {
        UI_TextSize(13.0f)
        {
            UI_TextColor(state->has_file ? Theme_Muted : Theme_Danger)
            {
                UI_Text(DemoAudioViz_Status());
            }
        }
    }

    UI_TextSize(13.0f)
    {
        UI_TextColor(Theme_Muted)
        {
            UI_Text(S("Abre un .mp3 o .wav con el dialogo."));
            UI_Text(S("El espectro sigue la posicion de reproduccion."));
        }
    }
}

function void
DemoAudioViz_Draw(R_DrawList *dl, UI_Box *box, Rng2F32 rect, Rng2F32 clip, void *user)
{
    (void)box;
    (void)user;
    AudioVizState *state = &g_audio_viz;

    R_SetClip(dl, clip);

    F32 width = Rng2F32_Width(rect);
    F32 height = Rng2F32_Height(rect);
    if(width <= 2.0f || height <= 2.0f)
    {
        return;
    }

    //- background
    R_PushRectGradient(dl, rect,
                       V4(0.016f, 0.027f, 0.055f, 1.0f),
                       V4(0.016f, 0.027f, 0.055f, 1.0f),
                       V4(0.040f, 0.075f, 0.140f, 1.0f),
                       V4(0.040f, 0.075f, 0.140f, 1.0f));

    F32 pad = 24.0f;
    F32 content_x = rect.p0.x + pad;
    F32 content_w = Max(1.0f, width - pad * 2.0f);
    F32 baseline_y = rect.p0.y + height * 0.62f;
    F32 spec_top = rect.p0.y + pad;
    F32 spec_h = Max(1.0f, baseline_y - spec_top);

    //- subtle grid lines on the spectrum area
    for(U32 g = 1; g <= 3; g += 1)
    {
        F32 gy = baseline_y - spec_h * ((F32)g / 4.0f);
        R_PushRect(dl, Rng2F32_FromXYWH(content_x, gy, content_w, 1.0f),
                   V4(0.35f, 0.65f, 0.95f, 0.07f));
    }

    //- spectrum bars
    F32 step = content_w / (F32)AUDIO_VIZ_BAND_COUNT;
    F32 bar_w = Max(2.0f, step * 0.62f);
    Vec4F32 low_color = V4(0.09f, 0.42f, 0.86f, 0.95f);
    Vec4F32 mid_color = V4(0.18f, 0.77f, 0.95f, 1.0f);
    Vec4F32 high_color = V4(0.98f, 0.76f, 0.20f, 1.0f);

    for(U32 b = 0; b < AUDIO_VIZ_BAND_COUNT; b += 1)
    {
        F32 value = Clamp(0.0f, state->bands[b], 1.0f);
        F32 peak_value = Clamp(0.0f, state->peaks[b], 1.0f);
        F32 x0 = content_x + (F32)b * step + (step - bar_w) * 0.5f;

        // reflection below the baseline, fading out
        F32 refl_h = value * spec_h * 0.30f;
        if(refl_h > 0.5f)
        {
            R_PushRectGradient(dl, Rng2F32_FromXYWH(x0, baseline_y, bar_w, refl_h),
                               V4(0.16f, 0.58f, 0.90f, 0.20f),
                               V4(0.16f, 0.58f, 0.90f, 0.20f),
                               V4(0.16f, 0.58f, 0.90f, 0.0f),
                               V4(0.16f, 0.58f, 0.90f, 0.0f));
        }

        F32 bar_h = value * spec_h;
        if(bar_h > 0.5f)
        {
            Vec4F32 top = value < 0.55f
                              ? Vec4F32_Lerp(mid_color, Theme_Alpha(low_color, 0.95f), 0.0f)
                              : Vec4F32_Lerp(mid_color, high_color, (value - 0.55f) / 0.45f);
            Vec4F32 bottom = low_color;
            bottom.a = 0.92f;
            R_PushRectGradient(dl, Rng2F32_FromXYWH(x0, baseline_y - bar_h, bar_w, bar_h),
                               top, top, bottom, bottom);
        }

        // peak cap
        if(peak_value > 0.01f)
        {
            F32 py = baseline_y - peak_value * spec_h;
            F32 cap_w = bar_w + 2.0f;
            F32 cap_x = x0 - 1.0f;
            R_PushRoundRect(dl, Rng2F32_FromXYWH(cap_x, py - 2.0f, cap_w, 3.0f), 1.5f,
                            V4(0.95f, 0.98f, 1.0f, 0.95f));
        }
    }

    // baseline
    R_PushRect(dl, Rng2F32_FromXYWH(content_x, baseline_y, content_w, 1.0f),
               V4(0.35f, 0.65f, 0.95f, 0.22f));

    //- waveform strip
    F32 wave_top = baseline_y + 24.0f;
    F32 wave_h = Max(24.0f, rect.p1.y - pad - wave_top);
    if(wave_h < 16.0f)
    {
        wave_top = baseline_y + 8.0f;
        wave_h = Max(8.0f, rect.p1.y - pad - wave_top);
    }
    Rng2F32 wave_rect = Rng2F32_FromXYWH(content_x, wave_top, content_w, wave_h);
    R_PushRoundRect(dl, wave_rect, 6.0f, V4(0.035f, 0.065f, 0.120f, 0.88f));
    R_PushRoundRectOutline(dl, wave_rect, 6.0f, 1.0f, V4(0.35f, 0.60f, 0.92f, 0.18f));

    F32 center_y = wave_top + wave_h * 0.5f;
    F32 half_h = wave_h * 0.42f;
    R_PushRect(dl, Rng2F32_FromXYWH(content_x + 6.0f, center_y, content_w - 12.0f, 1.0f),
               V4(0.55f, 0.75f, 0.95f, 0.12f));

    if(state->has_file && state->clip.frame_count > 0)
    {
        F32 progress = (F32)((F64)state->playhead_frame / (F64)state->clip.frame_count);
        U32 played_cols = (U32)(Clamp(0.0f, progress, 1.0f) * (F32)AUDIO_VIZ_WAVE_COLS);
        F32 col_w = (content_w - 12.0f) / (F32)AUDIO_VIZ_WAVE_COLS;
        F32 wave_x = content_x + 6.0f;
        Vec4F32 played_color = V4(0.30f, 0.82f, 0.98f, 0.95f);
        Vec4F32 idle_color = V4(0.42f, 0.58f, 0.80f, 0.60f);

        for(U32 c = 0; c < AUDIO_VIZ_WAVE_COLS; c += 1)
        {
            F32 mx = state->wave_max[c];
            F32 mn = state->wave_min[c];
            if(mx <= mn)
            {
                mx = 0.0f;
                mn = 0.0f;
            }
            // boost quiet waveforms a bit while keeping bounds checked
            F32 y_top = center_y - Clamp(-1.0f, mx * 1.6f, 1.0f) * half_h;
            F32 y_bot = center_y - Clamp(-1.0f, mn * 1.6f, 1.0f) * half_h;
            if(y_bot - y_top < 1.0f)
            {
                y_top -= 0.5f;
                y_bot += 0.5f;
            }

            F32 cx0 = wave_x + (F32)c * col_w;
            F32 cx1 = cx0 + col_w + 0.35f;
            Rng2F32 col_rect = Rng2F32_FromXYWH(cx0, y_top, Max(1.0f, cx1 - cx0), y_bot - y_top);
            Vec4F32 color = c < played_cols ? played_color : idle_color;
            R_PushRect(dl, col_rect, color);
        }

        // playhead marker
        F32 px = wave_x + Clamp(0.0f, progress, 1.0f) * (content_w - 12.0f);
        R_PushRect(dl, Rng2F32_FromXYWH(px - 1.0f, wave_top, 2.0f, wave_h),
                   V4(0.98f, 0.98f, 1.0f, 0.85f));
    }
}
