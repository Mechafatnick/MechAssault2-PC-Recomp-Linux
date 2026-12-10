/* win32_host_audio.c -- XAudio2 over SDL3's audio (include/xaudio2.h).
 *
 * An engine's mastering voice is an SDL audio stream on the default output device; SDL asks it for samples on its
 * audio thread, and the engine mixes its running source voices into them there, calling the voices' and the
 * engine's callbacks from that thread, as XAudio2 calls them from its own. A source voice plays the buffers queued
 * on it in order, reading them in place (the caller keeps them until OnBufferEnd), at its rate times its frequency
 * ratio, resampled linearly to the output rate. SDL follows the default device when it changes, so no engine ever
 * reports a lost device. */
#include <windows.h>
#include <xaudio2.h>
#include <SDL3/SDL.h>
#include <pthread.h>

typedef struct Engine Engine;

enum { V_SOURCE, V_SUBMIX, V_MASTER };

typedef struct Voice {
    union {                               /* first: what the caller holds a pointer to */
        IXAudio2SourceVoice source;
        IXAudio2SubmixVoice submix;
        IXAudio2MasteringVoice master;
    } iface;
    int kind;
    Engine *eng;
    struct Voice *next;
    UINT32 flags;
    float volume;
    /* source voices */
    IXAudio2VoiceCallback *cb;
    WORD tag, channels, bits, block;
    UINT32 rate;
    float ratio, max_ratio;
    int running;
    XAUDIO2_BUFFER q[XAUDIO2_MAX_QUEUED_BUFFERS];
    int qh, qn;
    double pos;                           /* frames into the current buffer's play region */
    UINT32 loops_done;
    int began;                            /* OnBufferStart sent for the current buffer */
    double played;
} Voice;

struct Engine {
    IXAudio2 iface;
    volatile LONG ref;
    SDL_Mutex *mx;
    SDL_AudioStream *stream;
    Voice *voices;
    Voice *master;
    IXAudio2EngineCallback *cbs[8];
    int ncbs;
    int out_rate, out_ch;
    float *mix;
    int mix_frames;
    UINT32 last_pass_frames;
};

static volatile int s_process_mute;

void w32_audio_set_process_mute(int mute)
{
    __atomic_store_n(&s_process_mute, mute ? 1 : 0, __ATOMIC_RELAXED);
}

/* ---- Starting SDL's audio, on the UI thread when there is one ------------------------------------------------- */
extern int w32_ui_ensure(void) __attribute__((weak));
extern void w32_ui_call(void (*fn)(void *), void *arg) __attribute__((weak));
static pthread_once_t s_audio_once = PTHREAD_ONCE_INIT;
static int s_audio_ok;

static void audio_init_cb(void *unused)
{
    (void)unused;
    s_audio_ok = SDL_InitSubSystem(SDL_INIT_AUDIO);
    if (!s_audio_ok) fprintf(stderr, "[XA2] SDL3 audio did not start: %s\n", SDL_GetError());
    else fprintf(stderr, "[XA2] SDL3 audio driver %s\n", SDL_GetCurrentAudioDriver() ? SDL_GetCurrentAudioDriver() : "?");
}

static void audio_init(void)
{
    if (w32_ui_ensure && w32_ui_call && w32_ui_ensure()) w32_ui_call(audio_init_cb, NULL);
    else audio_init_cb(NULL);
}

/* ---- Reading source frames ------------------------------------------------------------------------------------ */
static float sample_at(const Voice *v, const BYTE *p)
{
    switch (v->bits) {
    case 8:  return ((int)p[0] - 128) / 128.0f;
    case 16: return (int16_t)(p[0] | p[1] << 8) / 32768.0f;
    case 24: return (float)((int32_t)((uint32_t)p[0] << 8 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 24) >> 8) / 8388608.0f;
    case 32:
        if (v->tag == WAVE_FORMAT_IEEE_FLOAT) { float f; memcpy(&f, p, 4); return f; }
        { int32_t i; memcpy(&i, p, 4); return (float)i / 2147483648.0f; }
    }
    return 0.0f;
}

/* Frame n of buffer b as stereo. */
static void frame_at(const Voice *v, const XAUDIO2_BUFFER *b, UINT32 n, float *l, float *r)
{
    const BYTE *p = b->pAudioData + (size_t)n * v->block;
    int bytes = v->bits / 8;
    if ((size_t)(n + 1) * v->block > b->AudioBytes) { *l = *r = 0.0f; return; }
    *l = sample_at(v, p);
    *r = v->channels > 1 ? sample_at(v, p + bytes) : *l;
}

static UINT32 play_length(const Voice *v, const XAUDIO2_BUFFER *b)
{
    UINT32 total = v->block ? b->AudioBytes / v->block : 0;
    if (b->PlayBegin >= total) return 0;
    if (b->PlayLength && b->PlayBegin + b->PlayLength <= total) return b->PlayLength;
    return total - b->PlayBegin;
}

/* The current buffer is done: tell the caller and move to the next. Engine lock held. */
static void buffer_done(Voice *v)
{
    XAUDIO2_BUFFER b = v->q[v->qh];
    v->qh = (v->qh + 1) % XAUDIO2_MAX_QUEUED_BUFFERS;
    v->qn--;
    v->began = 0;
    v->loops_done = 0;
    if (v->cb) {
        v->cb->lpVtbl->OnBufferEnd(v->cb, b.pContext);
        if (b.Flags & XAUDIO2_END_OF_STREAM) v->cb->lpVtbl->OnStreamEnd(v->cb);
    }
}

static void mix_voice(Engine *e, Voice *v, float *out, int frames)
{
    double step = (double)v->rate * v->ratio / (double)e->out_rate;
    float vol = v->volume;
    int i;
    if (v->cb) v->cb->lpVtbl->OnVoiceProcessingPassStart(v->cb, (UINT32)(frames * step + 1) * v->block);
    for (i = 0; i < frames && v->qn; i++) {
        XAUDIO2_BUFFER *b = &v->q[v->qh];
        UINT32 len = play_length(v, b), limit, idx;
        int looping = b->LoopCount && v->loops_done < b->LoopCount;
        UINT32 loop_begin = 0, loop_end = len;
        float l0, r0, l1, r1, f;
        if (!v->began) {
            v->began = 1;
            if (v->cb) v->cb->lpVtbl->OnBufferStart(v->cb, b->pContext);
        }
        if (looping) {
            loop_begin = b->LoopBegin > b->PlayBegin ? b->LoopBegin - b->PlayBegin : 0;
            loop_end = b->LoopLength ? loop_begin + b->LoopLength : len;
            if (loop_end > len) loop_end = len;
        }
        limit = looping ? loop_end : len;
        if (!len || v->pos >= limit) {
            if (looping && loop_end > loop_begin) {
                v->pos -= (double)(loop_end - loop_begin);
                if (b->LoopCount != XAUDIO2_LOOP_INFINITE) v->loops_done++;
                if (v->cb) v->cb->lpVtbl->OnLoopEnd(v->cb, b->pContext);
            } else {
                v->pos = len ? v->pos - (double)len : 0.0;
                buffer_done(v);
            }
            i--;              /* this output frame comes from where the voice is now */
            continue;
        }
        idx = (UINT32)v->pos;
        f = (float)(v->pos - idx);
        frame_at(v, b, b->PlayBegin + idx, &l0, &r0);
        if (idx + 1 < limit) frame_at(v, b, b->PlayBegin + idx + 1, &l1, &r1);
        else { l1 = l0; r1 = r0; }
        out[i * e->out_ch] += (l0 + (l1 - l0) * f) * vol;
        if (e->out_ch > 1) out[i * e->out_ch + 1] += (r0 + (r1 - r0) * f) * vol;
        v->pos += step;
        v->played += step;
    }
    if (v->cb) v->cb->lpVtbl->OnVoiceProcessingPassEnd(v->cb);
}

static void SDLCALL mix_cb(void *ud, SDL_AudioStream *stream, int additional, int total)
{
    Engine *e = (Engine *)ud;
    int frames = additional / (int)(sizeof(float) * (size_t)e->out_ch), i;
    float master;
    Voice *v;
    (void)total;
    if (frames <= 0) return;
    SDL_LockMutex(e->mx);
    if (frames > e->mix_frames) {
        float *m = (float *)realloc(e->mix, (size_t)frames * e->out_ch * sizeof(float));
        if (!m) { SDL_UnlockMutex(e->mx); return; }
        e->mix = m;
        e->mix_frames = frames;
    }
    memset(e->mix, 0, (size_t)frames * e->out_ch * sizeof(float));
    for (i = 0; i < e->ncbs; i++) e->cbs[i]->lpVtbl->OnProcessingPassStart(e->cbs[i]);
    for (v = e->voices; v; v = v->next) if (v->kind == V_SOURCE && v->running) mix_voice(e, v, e->mix, frames);
    for (i = 0; i < e->ncbs; i++) e->cbs[i]->lpVtbl->OnProcessingPassEnd(e->cbs[i]);
    master = e->master ? e->master->volume : 1.0f;
    if (__atomic_load_n(&s_process_mute, __ATOMIC_RELAXED)) master = 0.0f;
    for (i = 0; i < frames * e->out_ch; i++) {
        float s = e->mix[i] * master;
        e->mix[i] = s > 1.0f ? 1.0f : s < -1.0f ? -1.0f : s;
    }
    e->last_pass_frames = (UINT32)frames;
    SDL_UnlockMutex(e->mx);
    SDL_PutAudioStreamData(stream, e->mix, frames * e->out_ch * (int)sizeof(float));
}

/* ---- Voices -------------------------------------------------------------------------------------------------- */
#define V(This) ((Voice *)(This))

static void STDMETHODCALLTYPE v_details(void *This, XAUDIO2_VOICE_DETAILS *d)
{
    Voice *v = V(This);
    if (!d) return;
    d->CreationFlags = v->flags;
    d->ActiveFlags = v->flags;
    d->InputChannels = v->kind == V_MASTER ? (UINT32)v->eng->out_ch : v->channels;
    d->InputSampleRate = v->kind == V_MASTER ? (UINT32)v->eng->out_rate : v->rate;
}
/* Sends, effects, filters and matrices: accepted, not applied. */
static HRESULT STDMETHODCALLTYPE v_sends(void *This, const XAUDIO2_VOICE_SENDS *s) { (void)This; (void)s; return S_OK; }
static HRESULT STDMETHODCALLTYPE v_chain(void *This, const XAUDIO2_EFFECT_CHAIN *c) { (void)This; (void)c; return S_OK; }
static HRESULT STDMETHODCALLTYPE v_effect(void *This, UINT32 i, UINT32 op) { (void)This; (void)i; (void)op; return S_OK; }
static HRESULT STDMETHODCALLTYPE v_set_effect(void *This, UINT32 i, const void *p, UINT32 n, UINT32 op)
{ (void)This; (void)i; (void)p; (void)n; (void)op; return S_OK; }
static HRESULT STDMETHODCALLTYPE v_set_filter(void *This, const XAUDIO2_FILTER_PARAMETERS *p, UINT32 op)
{ (void)This; (void)p; (void)op; return S_OK; }
static HRESULT STDMETHODCALLTYPE v_set_out_filter(void *This, IXAudio2Voice *d, const XAUDIO2_FILTER_PARAMETERS *p, UINT32 op)
{ (void)This; (void)d; (void)p; (void)op; return S_OK; }
static HRESULT STDMETHODCALLTYPE v_set_channel_volumes(void *This, UINT32 n, const float *v, UINT32 op)
{ (void)This; (void)n; (void)v; (void)op; return S_OK; }
static HRESULT STDMETHODCALLTYPE v_set_matrix(void *This, IXAudio2Voice *d, UINT32 s, UINT32 t, const float *m, UINT32 op)
{ (void)This; (void)d; (void)s; (void)t; (void)m; (void)op; return S_OK; }
static HRESULT STDMETHODCALLTYPE s_discontinuity(void *This) { (void)This; return S_OK; }
static void STDMETHODCALLTYPE v_effect_state(void *This, UINT32 i, BOOL *enabled) { (void)This; (void)i; if (enabled) *enabled = FALSE; }
static HRESULT STDMETHODCALLTYPE v_get_effect(void *This, UINT32 i, void *p, UINT32 n) { (void)This; (void)i; (void)p; (void)n; return XAUDIO2_E_INVALID_CALL; }
static void STDMETHODCALLTYPE v_get_filter(void *This, XAUDIO2_FILTER_PARAMETERS *p)
{
    (void)This;
    if (p) { p->Type = LowPassFilter; p->Frequency = 1.0f; p->OneOverQ = 1.0f; }
}
static void STDMETHODCALLTYPE v_get_out_filter(void *This, IXAudio2Voice *d, XAUDIO2_FILTER_PARAMETERS *p) { (void)d; v_get_filter(This, p); }

static HRESULT STDMETHODCALLTYPE v_set_volume(void *This, float vol, UINT32 op)
{
    Voice *v = V(This);
    (void)op;
    SDL_LockMutex(v->eng->mx);
    v->volume = vol;
    SDL_UnlockMutex(v->eng->mx);
    return S_OK;
}
static void STDMETHODCALLTYPE v_get_volume(void *This, float *vol) { if (vol) *vol = V(This)->volume; }
static void STDMETHODCALLTYPE v_get_channel_volumes(void *This, UINT32 n, float *vols)
{
    UINT32 i;
    (void)This;
    for (i = 0; vols && i < n; i++) vols[i] = 1.0f;
}
static void STDMETHODCALLTYPE v_get_matrix(void *This, IXAudio2Voice *d, UINT32 s, UINT32 t, float *m)
{
    UINT32 i, j;
    (void)This; (void)d;
    for (i = 0; m && i < t; i++) for (j = 0; j < s; j++) m[i * s + j] = (i == j || s == 1) ? 1.0f : 0.0f;
}

static void STDMETHODCALLTYPE v_destroy(void *This)
{
    Voice *v = V(This), **p;
    Engine *e = v->eng;
    SDL_AudioStream *stream = NULL;
    SDL_LockMutex(e->mx);
    for (p = &e->voices; *p; p = &(*p)->next) if (*p == v) { *p = v->next; break; }
    if (e->master == v) { e->master = NULL; stream = e->stream; e->stream = NULL; }
    SDL_UnlockMutex(e->mx);
    /* Not under the engine's lock: the stream's callback may be waiting for it. */
    if (stream) SDL_DestroyAudioStream(stream);
    free(v);
}

static HRESULT STDMETHODCALLTYPE s_start(void *This, UINT32 flags, UINT32 op)
{
    Voice *v = V(This);
    (void)flags; (void)op;
    SDL_LockMutex(v->eng->mx);
    v->running = 1;
    SDL_UnlockMutex(v->eng->mx);
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE s_stop(void *This, UINT32 flags, UINT32 op)
{
    Voice *v = V(This);
    (void)flags; (void)op;
    SDL_LockMutex(v->eng->mx);
    v->running = 0;
    SDL_UnlockMutex(v->eng->mx);
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE s_submit(void *This, const XAUDIO2_BUFFER *b, const XAUDIO2_BUFFER_WMA *wma)
{
    Voice *v = V(This);
    HRESULT hr = S_OK;
    (void)wma;
    if (!b || !b->pAudioData || !b->AudioBytes) return XAUDIO2_E_INVALID_CALL;
    SDL_LockMutex(v->eng->mx);
    if (v->qn >= XAUDIO2_MAX_QUEUED_BUFFERS) hr = XAUDIO2_E_INVALID_CALL;
    else {
        v->q[(v->qh + v->qn) % XAUDIO2_MAX_QUEUED_BUFFERS] = *b;
        if (!v->qn) { v->pos = 0.0; v->began = 0; v->loops_done = 0; }
        v->qn++;
    }
    SDL_UnlockMutex(v->eng->mx);
    return hr;
}
static HRESULT STDMETHODCALLTYPE s_flush(void *This)
{
    Voice *v = V(This);
    void *ctx[XAUDIO2_MAX_QUEUED_BUFFERS];
    int n = 0, keep;
    SDL_LockMutex(v->eng->mx);
    /* A started voice keeps the buffer it is playing. */
    keep = v->running && v->qn && v->began ? 1 : 0;
    while (v->qn > keep) {
        int last = (v->qh + v->qn - 1) % XAUDIO2_MAX_QUEUED_BUFFERS;
        ctx[n++] = v->q[last].pContext;
        v->qn--;
    }
    if (!v->qn) { v->pos = 0.0; v->began = 0; }
    if (v->cb) while (n--) v->cb->lpVtbl->OnBufferEnd(v->cb, ctx[n]);
    SDL_UnlockMutex(v->eng->mx);
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE s_exit_loop(void *This, UINT32 op)
{
    Voice *v = V(This);
    (void)op;
    SDL_LockMutex(v->eng->mx);
    if (v->qn) v->loops_done = v->q[v->qh].LoopCount;
    SDL_UnlockMutex(v->eng->mx);
    return S_OK;
}
static void STDMETHODCALLTYPE s_state(void *This, XAUDIO2_VOICE_STATE *st, UINT32 flags)
{
    Voice *v = V(This);
    if (!st) return;
    SDL_LockMutex(v->eng->mx);
    st->BuffersQueued = (UINT32)v->qn;
    st->pCurrentBufferContext = v->qn ? v->q[v->qh].pContext : NULL;
    st->SamplesPlayed = (flags & XAUDIO2_VOICE_NOSAMPLESPLAYED) ? 0 : (UINT64)v->played;
    SDL_UnlockMutex(v->eng->mx);
}
static HRESULT STDMETHODCALLTYPE s_set_ratio(void *This, float r, UINT32 op)
{
    Voice *v = V(This);
    (void)op;
    if (r < 1.0f / 1024.0f) r = 1.0f / 1024.0f;
    if (r > v->max_ratio) r = v->max_ratio;
    SDL_LockMutex(v->eng->mx);
    v->ratio = r;
    SDL_UnlockMutex(v->eng->mx);
    return S_OK;
}
static void STDMETHODCALLTYPE s_get_ratio(void *This, float *r) { if (r) *r = V(This)->ratio; }
static HRESULT STDMETHODCALLTYPE s_set_rate(void *This, UINT32 rate)
{
    Voice *v = V(This);
    if (!rate) return XAUDIO2_E_INVALID_CALL;
    SDL_LockMutex(v->eng->mx);
    v->rate = rate;
    SDL_UnlockMutex(v->eng->mx);
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE m_channel_mask(void *This, DWORD *mask)
{
    if (mask) *mask = V(This)->eng->out_ch == 1 ? 0x4 : 0x3;   /* SPEAKER_FRONT_CENTER / FRONT_LEFT | FRONT_RIGHT */
    return S_OK;
}

#define VOICE_ENTRIES \
    .GetVoiceDetails = (void *)v_details, .SetOutputVoices = (void *)v_sends, .SetEffectChain = (void *)v_chain, \
    .EnableEffect = (void *)v_effect, .DisableEffect = (void *)v_effect, .GetEffectState = (void *)v_effect_state, \
    .SetEffectParameters = (void *)v_set_effect, .GetEffectParameters = (void *)v_get_effect, \
    .SetFilterParameters = (void *)v_set_filter, .GetFilterParameters = (void *)v_get_filter, \
    .SetOutputFilterParameters = (void *)v_set_out_filter, .GetOutputFilterParameters = (void *)v_get_out_filter, \
    .SetVolume = (void *)v_set_volume, .GetVolume = (void *)v_get_volume, \
    .SetChannelVolumes = (void *)v_set_channel_volumes, \
    .GetChannelVolumes = (void *)v_get_channel_volumes, .SetOutputMatrix = (void *)v_set_matrix, \
    .GetOutputMatrix = (void *)v_get_matrix, .DestroyVoice = (void *)v_destroy

static IXAudio2SourceVoiceVtbl s_source_vtbl = {
    VOICE_ENTRIES,
    .Start = (void *)s_start, .Stop = (void *)s_stop, .SubmitSourceBuffer = (void *)s_submit,
    .FlushSourceBuffers = (void *)s_flush, .Discontinuity = (void *)s_discontinuity, .ExitLoop = (void *)s_exit_loop,
    .GetState = (void *)s_state, .SetFrequencyRatio = (void *)s_set_ratio, .GetFrequencyRatio = (void *)s_get_ratio,
    .SetSourceSampleRate = (void *)s_set_rate,
};
static IXAudio2SubmixVoiceVtbl s_submix_vtbl = { VOICE_ENTRIES };
static IXAudio2MasteringVoiceVtbl s_master_vtbl = { VOICE_ENTRIES, .GetChannelMask = (void *)m_channel_mask };

/* ---- The engine ---------------------------------------------------------------------------------------------- */
#define E(This) ((Engine *)(This))

static HRESULT STDMETHODCALLTYPE e_query(IXAudio2 *This, REFIID riid, void **out)
{
    (void)riid;
    if (!out) return E_POINTER;
    *out = This;
    InterlockedIncrement(&E(This)->ref);
    return S_OK;
}
static ULONG STDMETHODCALLTYPE e_addref(IXAudio2 *This) { return (ULONG)InterlockedIncrement(&E(This)->ref); }
static ULONG STDMETHODCALLTYPE e_release(IXAudio2 *This)
{
    Engine *e = E(This);
    LONG r = InterlockedDecrement(&e->ref);
    if (r) return (ULONG)r;
    if (e->stream) SDL_DestroyAudioStream(e->stream);
    while (e->voices) { Voice *v = e->voices; e->voices = v->next; free(v); }
    SDL_DestroyMutex(e->mx);
    free(e->mix);
    free(e);
    return 0;
}
static HRESULT STDMETHODCALLTYPE e_register(IXAudio2 *This, IXAudio2EngineCallback *cb)
{
    Engine *e = E(This);
    HRESULT hr = S_OK;
    if (!cb) return XAUDIO2_E_INVALID_CALL;
    SDL_LockMutex(e->mx);
    if (e->ncbs < (int)(sizeof e->cbs / sizeof e->cbs[0])) e->cbs[e->ncbs++] = cb;
    else hr = E_OUTOFMEMORY;
    SDL_UnlockMutex(e->mx);
    return hr;
}
static void STDMETHODCALLTYPE e_unregister(IXAudio2 *This, IXAudio2EngineCallback *cb)
{
    Engine *e = E(This);
    int i;
    SDL_LockMutex(e->mx);
    for (i = 0; i < e->ncbs; i++)
        if (e->cbs[i] == cb) { memmove(&e->cbs[i], &e->cbs[i + 1], (size_t)(e->ncbs - i - 1) * sizeof e->cbs[0]); e->ncbs--; break; }
    SDL_UnlockMutex(e->mx);
}

static Voice *new_voice(Engine *e, int kind)
{
    Voice *v = (Voice *)calloc(1, sizeof *v);
    if (!v) return NULL;
    v->kind = kind;
    v->eng = e;
    v->volume = 1.0f;
    v->ratio = 1.0f;
    v->iface.source.lpVtbl = kind == V_SOURCE ? &s_source_vtbl : NULL;
    if (kind == V_SUBMIX) v->iface.submix.lpVtbl = &s_submix_vtbl;
    if (kind == V_MASTER) v->iface.master.lpVtbl = &s_master_vtbl;
    return v;
}

static void link_voice(Engine *e, Voice *v)
{
    SDL_LockMutex(e->mx);
    v->next = e->voices;
    e->voices = v;
    SDL_UnlockMutex(e->mx);
}

static HRESULT STDMETHODCALLTYPE e_source(IXAudio2 *This, IXAudio2SourceVoice **out, const WAVEFORMATEX *fmt, UINT32 flags,
                                          float max_ratio, IXAudio2VoiceCallback *cb, const XAUDIO2_VOICE_SENDS *sends,
                                          const XAUDIO2_EFFECT_CHAIN *chain)
{
    Engine *e = E(This);
    Voice *v;
    WORD tag;
    (void)sends; (void)chain;
    if (!out || !fmt) return XAUDIO2_E_INVALID_CALL;
    *out = NULL;
    tag = fmt->wFormatTag;
    if (tag == WAVE_FORMAT_EXTENSIBLE && fmt->cbSize >= 22) {
        const WAVEFORMATEXTENSIBLE *x = (const WAVEFORMATEXTENSIBLE *)fmt;
        tag = (WORD)x->SubFormat.Data1;   /* KSDATAFORMAT_SUBTYPE_PCM / _IEEE_FLOAT carry the tag in Data1 */
    }
    if (!(tag == WAVE_FORMAT_PCM && (fmt->wBitsPerSample == 8 || fmt->wBitsPerSample == 16 ||
                                     fmt->wBitsPerSample == 24 || fmt->wBitsPerSample == 32)) &&
        !(tag == WAVE_FORMAT_IEEE_FLOAT && fmt->wBitsPerSample == 32))
        return XAUDIO2_E_INVALID_CALL;
    if (!fmt->nChannels || !fmt->nSamplesPerSec || !fmt->nBlockAlign) return XAUDIO2_E_INVALID_CALL;
    v = new_voice(e, V_SOURCE);
    if (!v) return E_OUTOFMEMORY;
    v->flags = flags;
    v->tag = tag;
    v->channels = fmt->nChannels;
    v->bits = fmt->wBitsPerSample;
    v->block = fmt->nBlockAlign;
    v->rate = fmt->nSamplesPerSec;
    v->max_ratio = max_ratio > 0 ? max_ratio : XAUDIO2_DEFAULT_FREQ_RATIO;
    v->cb = cb;
    link_voice(e, v);
    *out = &v->iface.source;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE e_submix(IXAudio2 *This, IXAudio2SubmixVoice **out, UINT32 ch, UINT32 rate, UINT32 flags,
                                          UINT32 stage, const XAUDIO2_VOICE_SENDS *sends, const XAUDIO2_EFFECT_CHAIN *chain)
{
    Engine *e = E(This);
    Voice *v;
    (void)stage; (void)sends; (void)chain;
    if (!out) return XAUDIO2_E_INVALID_CALL;
    v = new_voice(e, V_SUBMIX);
    if (!v) return E_OUTOFMEMORY;
    v->flags = flags; v->channels = (WORD)ch; v->rate = rate;
    link_voice(e, v);
    *out = &v->iface.submix;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE e_master(IXAudio2 *This, IXAudio2MasteringVoice **out, UINT32 ch, UINT32 rate, UINT32 flags,
                                          LPCWSTR device, const XAUDIO2_EFFECT_CHAIN *chain, AUDIO_STREAM_CATEGORY cat)
{
    Engine *e = E(This);
    SDL_AudioSpec spec;
    SDL_AudioStream *stream;
    Voice *v;
    (void)device; (void)chain; (void)cat;
    if (!out) return XAUDIO2_E_INVALID_CALL;
    *out = NULL;
    if (e->master) return XAUDIO2_E_INVALID_CALL;
    pthread_once(&s_audio_once, audio_init);
    if (!s_audio_ok) return XAUDIO2_E_DEVICE_INVALIDATED;
    e->out_ch = ch ? (int)(ch > 2 ? 2 : ch) : 2;
    e->out_rate = rate ? (int)rate : 48000;
    spec.format = SDL_AUDIO_F32;
    spec.channels = e->out_ch;
    spec.freq = e->out_rate;
    v = new_voice(e, V_MASTER);
    if (!v) return E_OUTOFMEMORY;
    v->flags = flags;
    stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, mix_cb, e);
    if (!stream) {
        fprintf(stderr, "[XA2] no output device: %s\n", SDL_GetError());
        free(v);
        return XAUDIO2_E_DEVICE_INVALIDATED;
    }
    SDL_LockMutex(e->mx);
    e->stream = stream;
    e->master = v;
    v->next = e->voices;
    e->voices = v;
    SDL_UnlockMutex(e->mx);
    SDL_ResumeAudioStreamDevice(stream);
    *out = &v->iface.master;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE e_start(IXAudio2 *This)
{
    Engine *e = E(This);
    if (e->stream) SDL_ResumeAudioStreamDevice(e->stream);
    return S_OK;
}
static void STDMETHODCALLTYPE e_stop(IXAudio2 *This)
{
    Engine *e = E(This);
    if (e->stream) SDL_PauseAudioStreamDevice(e->stream);
}
static HRESULT STDMETHODCALLTYPE e_commit(IXAudio2 *This, UINT32 op) { (void)This; (void)op; return S_OK; }
static void STDMETHODCALLTYPE e_perf(IXAudio2 *This, XAUDIO2_PERFORMANCE_DATA *p)
{
    Engine *e = E(This);
    Voice *v;
    if (!p) return;
    memset(p, 0, sizeof *p);
    SDL_LockMutex(e->mx);
    for (v = e->voices; v; v = v->next) {
        if (v->kind == V_SOURCE) { p->TotalSourceVoiceCount++; if (v->running) p->ActiveSourceVoiceCount++; }
        if (v->kind == V_SUBMIX) p->ActiveSubmixVoiceCount++;
    }
    p->CurrentLatencyInSamples = e->last_pass_frames;
    SDL_UnlockMutex(e->mx);
}
static void STDMETHODCALLTYPE e_debug(IXAudio2 *This, const XAUDIO2_DEBUG_CONFIGURATION *c, void *r) { (void)This; (void)c; (void)r; }

static IXAudio2Vtbl s_engine_vtbl = {
    e_query, e_addref, e_release, e_register, e_unregister, e_source, e_submix, e_master,
    e_start, e_stop, e_commit, e_perf, e_debug,
};

HRESULT XAudio2Create(IXAudio2 **out, UINT32 flags, UINT32 processor)
{
    Engine *e;
    (void)flags; (void)processor;
    if (!out) return E_POINTER;
    *out = NULL;
    e = (Engine *)calloc(1, sizeof *e);
    if (!e) return E_OUTOFMEMORY;
    e->iface.lpVtbl = &s_engine_vtbl;
    e->ref = 1;
    e->mx = SDL_CreateMutex();
    if (!e->mx) { free(e); return E_OUTOFMEMORY; }
    *out = &e->iface;
    return S_OK;
}

/* ---- winmm's PlaySound ---------------------------------------------------------------------------------------- */
/* One sound at a time, as PlaySound plays it: a WAV in memory (SND_MEMORY) or a file; NULL (or SND_PURGE) stops it.
 * Without SND_ASYNC the call returns when the sound has played. */
static pthread_mutex_t s_ps_lock = PTHREAD_MUTEX_INITIALIZER;
static SDL_AudioStream *s_ps_stream;

static void ps_stop(void)    /* s_ps_lock held */
{
    if (s_ps_stream) { SDL_DestroyAudioStream(s_ps_stream); s_ps_stream = NULL; }
}

static BOOL play_sound(const void *mem, const char *file, DWORD flags)
{
    SDL_AudioSpec spec;
    Uint8 *buf = NULL;
    Uint32 len = 0;
    SDL_IOStream *io;
    BOOL ok = FALSE;
    pthread_once(&s_audio_once, audio_init);
    pthread_mutex_lock(&s_ps_lock);
    ps_stop();
    if ((!mem && !file) || (flags & SND_PURGE) || !s_audio_ok) { pthread_mutex_unlock(&s_ps_lock); return mem || file ? FALSE : TRUE; }
    if (mem) {
        const BYTE *b = (const BYTE *)mem;
        Uint32 size = memcmp(b, "RIFF", 4) ? 0 : (Uint32)(b[4] | b[5] << 8 | b[6] << 16 | (Uint32)b[7] << 24) + 8;
        io = size ? SDL_IOFromConstMem(mem, size) : NULL;
    } else {
        io = SDL_IOFromFile(file, "rb");
    }
    if (io && SDL_LoadWAV_IO(io, true, &spec, &buf, &len)) {
        s_ps_stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL);
        if (s_ps_stream && SDL_PutAudioStreamData(s_ps_stream, buf, (int)len)) {
            SDL_FlushAudioStream(s_ps_stream);
            SDL_ResumeAudioStreamDevice(s_ps_stream);
            ok = TRUE;
        }
        SDL_free(buf);
    }
    if (!ok) ps_stop();
    pthread_mutex_unlock(&s_ps_lock);
    if (ok && !(flags & SND_ASYNC)) {
        for (;;) {
            int left;
            pthread_mutex_lock(&s_ps_lock);
            left = s_ps_stream ? SDL_GetAudioStreamQueued(s_ps_stream) : 0;
            pthread_mutex_unlock(&s_ps_lock);
            if (left <= 0) break;
            SDL_Delay(10);
        }
    }
    return ok;
}

BOOL PlaySoundA(LPCSTR sound, HMODULE mod, DWORD flags)
{
    char path[PATH_MAX];
    (void)mod;
    if (!sound || (flags & SND_MEMORY)) return play_sound(sound, NULL, flags);
    return play_sound(NULL, w32_path_resolve(sound, path, sizeof path) ? path : sound, flags);
}

BOOL PlaySoundW(LPCWSTR sound, HMODULE mod, DWORD flags)
{
    char path[PATH_MAX];
    if (!sound || (flags & SND_MEMORY)) return play_sound(sound, NULL, flags);
    if (!w32_path_resolve_w(sound, path, sizeof path)) return FALSE;
    (void)mod;
    return play_sound(NULL, path, flags);
}
