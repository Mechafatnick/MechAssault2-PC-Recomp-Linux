/* <xaudio2.h> on Linux: XAudio2 2.9's interfaces, implemented over SDL3's audio (platform/linux/win32_host_audio.c).
 *
 * The same object is reachable from C (lpVtbl and the COBJMACROS-style IXAudio2_* macros) and from C++ (virtual
 * methods): both views are a pointer to the function table at the start of the object, in declaration order.
 * What is implemented: the engine with one mastering voice on the default output, source voices playing queued
 * PCM (8/16/24/32-bit integer or 32-bit float, any rate and channel count, frequency ratio, volume, loops), their
 * buffer and stream callbacks, the engine's pass callbacks, GetState and GetPerformanceData. Submix voices, effects
 * and filters are accepted and do nothing. */
#ifndef MA2_LINUX_XAUDIO2_H
#define MA2_LINUX_XAUDIO2_H
#include <windows.h>

#ifndef WAVE_FORMAT_IEEE_FLOAT
#define WAVE_FORMAT_IEEE_FLOAT 0x0003
#endif
#ifndef WAVE_FORMAT_EXTENSIBLE
#define WAVE_FORMAT_EXTENSIBLE 0xFFFE
#endif
typedef WAVEFORMATEX *PWAVEFORMATEX, *LPWAVEFORMATEX;
typedef struct {
    WAVEFORMATEX Format;
    union { WORD wValidBitsPerSample, wSamplesPerBlock, wReserved; } Samples;
    DWORD dwChannelMask;
    GUID SubFormat;
} WAVEFORMATEXTENSIBLE, *PWAVEFORMATEXTENSIBLE;

#define XAUDIO2_MAX_BUFFER_BYTES      0x80000000u
#define XAUDIO2_MAX_QUEUED_BUFFERS    64
#define XAUDIO2_MAX_FREQ_RATIO        1024.0f
#define XAUDIO2_DEFAULT_FREQ_RATIO    2.0f
#define XAUDIO2_COMMIT_NOW            0u
#define XAUDIO2_COMMIT_ALL            0u
#define XAUDIO2_NO_LOOP_REGION        0u
#define XAUDIO2_LOOP_INFINITE         255u
#define XAUDIO2_DEFAULT_CHANNELS      0u
#define XAUDIO2_DEFAULT_SAMPLERATE    0u
#define XAUDIO2_DEFAULT_PROCESSOR     0x00000001u
#define XAUDIO2_USE_DEFAULT_PROCESSOR 0x00000000u
#define XAUDIO2_ANY_PROCESSOR         0xFFFFFFFFu
#define XAUDIO2_DEBUG_ENGINE          0x0001u
#define XAUDIO2_VOICE_NOPITCH         0x0002u
#define XAUDIO2_VOICE_NOSRC           0x0004u
#define XAUDIO2_VOICE_USEFILTER       0x0008u
#define XAUDIO2_PLAY_TAILS            0x0020u
#define XAUDIO2_END_OF_STREAM         0x0040u
#define XAUDIO2_SEND_USEFILTER        0x0080u
#define XAUDIO2_VOICE_NOSAMPLESPLAYED 0x0100u
#define XAUDIO2_E_INVALID_CALL        ((HRESULT)0x88960001L)
#define XAUDIO2_E_XMA_DECODER_ERROR   ((HRESULT)0x88960002L)
#define XAUDIO2_E_DEVICE_INVALIDATED  ((HRESULT)0x88960004L)

typedef enum AUDIO_STREAM_CATEGORY {
    AudioCategory_Other = 0, AudioCategory_ForegroundOnlyMedia = 1, AudioCategory_Communications = 3,
    AudioCategory_Alerts = 4, AudioCategory_SoundEffects = 5, AudioCategory_GameEffects = 6,
    AudioCategory_GameMedia = 7, AudioCategory_GameChat = 8, AudioCategory_Speech = 9, AudioCategory_Movie = 10,
    AudioCategory_Media = 11
} AUDIO_STREAM_CATEGORY;

typedef struct XAUDIO2_BUFFER {
    UINT32 Flags, AudioBytes;
    const BYTE *pAudioData;
    UINT32 PlayBegin, PlayLength, LoopBegin, LoopLength, LoopCount;
    void *pContext;
} XAUDIO2_BUFFER;
typedef struct XAUDIO2_BUFFER_WMA { const UINT32 *pDecodedPacketCumulativeBytes; UINT32 PacketCount; } XAUDIO2_BUFFER_WMA;
typedef struct XAUDIO2_VOICE_STATE { void *pCurrentBufferContext; UINT32 BuffersQueued; UINT64 SamplesPlayed; } XAUDIO2_VOICE_STATE;
typedef struct XAUDIO2_VOICE_DETAILS { UINT32 CreationFlags, ActiveFlags, InputChannels, InputSampleRate; } XAUDIO2_VOICE_DETAILS;
typedef struct XAUDIO2_PERFORMANCE_DATA {
    UINT64 AudioCyclesSinceLastQuery, TotalCyclesSinceLastQuery;
    UINT32 MinimumCyclesPerQuantum, MaximumCyclesPerQuantum, MemoryUsageInBytes, CurrentLatencyInSamples,
           GlitchesSinceEngineStarted, ActiveSourceVoiceCount, TotalSourceVoiceCount, ActiveSubmixVoiceCount,
           ActiveResamplerCount, ActiveMatrixMixCount, ActiveXmaSourceVoices, ActiveXmaStreams;
} XAUDIO2_PERFORMANCE_DATA;
typedef struct XAUDIO2_DEBUG_CONFIGURATION {
    UINT32 TraceMask, BreakMask; BOOL LogThreadID, LogFileline, LogFunctionName, LogTiming;
} XAUDIO2_DEBUG_CONFIGURATION;
typedef struct XAUDIO2_EFFECT_DESCRIPTOR { IUnknown *pEffect; BOOL InitialState; UINT32 OutputChannels; } XAUDIO2_EFFECT_DESCRIPTOR;
typedef struct XAUDIO2_EFFECT_CHAIN { UINT32 EffectCount; XAUDIO2_EFFECT_DESCRIPTOR *pEffectDescriptors; } XAUDIO2_EFFECT_CHAIN;
typedef enum XAUDIO2_FILTER_TYPE { LowPassFilter, BandPassFilter, HighPassFilter, NotchFilter } XAUDIO2_FILTER_TYPE;
typedef struct XAUDIO2_FILTER_PARAMETERS { XAUDIO2_FILTER_TYPE Type; float Frequency, OneOverQ; } XAUDIO2_FILTER_PARAMETERS;

#ifdef __cplusplus
struct IXAudio2Voice;
typedef struct XAUDIO2_SEND_DESCRIPTOR { UINT32 Flags; IXAudio2Voice *pOutputVoice; } XAUDIO2_SEND_DESCRIPTOR;
#else
typedef struct IXAudio2Voice IXAudio2Voice;
typedef struct XAUDIO2_SEND_DESCRIPTOR { UINT32 Flags; IXAudio2Voice *pOutputVoice; } XAUDIO2_SEND_DESCRIPTOR;
#endif
typedef struct XAUDIO2_VOICE_SENDS { UINT32 SendCount; XAUDIO2_SEND_DESCRIPTOR *pSends; } XAUDIO2_VOICE_SENDS;

#ifdef __cplusplus
/* ---- C++ ------------------------------------------------------------------------------------------------------ */
struct IXAudio2VoiceCallback {
    virtual void OnVoiceProcessingPassStart(UINT32 BytesRequired) = 0;
    virtual void OnVoiceProcessingPassEnd() = 0;
    virtual void OnStreamEnd() = 0;
    virtual void OnBufferStart(void *pBufferContext) = 0;
    virtual void OnBufferEnd(void *pBufferContext) = 0;
    virtual void OnLoopEnd(void *pBufferContext) = 0;
    virtual void OnVoiceError(void *pBufferContext, HRESULT Error) = 0;
};
struct IXAudio2EngineCallback {
    virtual void OnProcessingPassStart() = 0;
    virtual void OnProcessingPassEnd() = 0;
    virtual void OnCriticalError(HRESULT Error) = 0;
};
struct IXAudio2Voice {
    virtual void GetVoiceDetails(XAUDIO2_VOICE_DETAILS *pVoiceDetails) = 0;
    virtual HRESULT SetOutputVoices(const XAUDIO2_VOICE_SENDS *pSendList) = 0;
    virtual HRESULT SetEffectChain(const XAUDIO2_EFFECT_CHAIN *pEffectChain) = 0;
    virtual HRESULT EnableEffect(UINT32 EffectIndex, UINT32 OperationSet = XAUDIO2_COMMIT_NOW) = 0;
    virtual HRESULT DisableEffect(UINT32 EffectIndex, UINT32 OperationSet = XAUDIO2_COMMIT_NOW) = 0;
    virtual void GetEffectState(UINT32 EffectIndex, BOOL *pEnabled) = 0;
    virtual HRESULT SetEffectParameters(UINT32 EffectIndex, const void *pParameters, UINT32 ParametersByteSize,
                                        UINT32 OperationSet = XAUDIO2_COMMIT_NOW) = 0;
    virtual HRESULT GetEffectParameters(UINT32 EffectIndex, void *pParameters, UINT32 ParametersByteSize) = 0;
    virtual HRESULT SetFilterParameters(const XAUDIO2_FILTER_PARAMETERS *pParameters,
                                        UINT32 OperationSet = XAUDIO2_COMMIT_NOW) = 0;
    virtual void GetFilterParameters(XAUDIO2_FILTER_PARAMETERS *pParameters) = 0;
    virtual HRESULT SetOutputFilterParameters(IXAudio2Voice *pDestinationVoice, const XAUDIO2_FILTER_PARAMETERS *pParameters,
                                              UINT32 OperationSet = XAUDIO2_COMMIT_NOW) = 0;
    virtual void GetOutputFilterParameters(IXAudio2Voice *pDestinationVoice, XAUDIO2_FILTER_PARAMETERS *pParameters) = 0;
    virtual HRESULT SetVolume(float Volume, UINT32 OperationSet = XAUDIO2_COMMIT_NOW) = 0;
    virtual void GetVolume(float *pVolume) = 0;
    virtual HRESULT SetChannelVolumes(UINT32 Channels, const float *pVolumes, UINT32 OperationSet = XAUDIO2_COMMIT_NOW) = 0;
    virtual void GetChannelVolumes(UINT32 Channels, float *pVolumes) = 0;
    virtual HRESULT SetOutputMatrix(IXAudio2Voice *pDestinationVoice, UINT32 SourceChannels, UINT32 DestinationChannels,
                                    const float *pLevelMatrix, UINT32 OperationSet = XAUDIO2_COMMIT_NOW) = 0;
    virtual void GetOutputMatrix(IXAudio2Voice *pDestinationVoice, UINT32 SourceChannels, UINT32 DestinationChannels,
                                 float *pLevelMatrix) = 0;
    virtual void DestroyVoice() = 0;
};
struct IXAudio2SourceVoice : public IXAudio2Voice {
    virtual HRESULT Start(UINT32 Flags = 0, UINT32 OperationSet = XAUDIO2_COMMIT_NOW) = 0;
    virtual HRESULT Stop(UINT32 Flags = 0, UINT32 OperationSet = XAUDIO2_COMMIT_NOW) = 0;
    virtual HRESULT SubmitSourceBuffer(const XAUDIO2_BUFFER *pBuffer, const XAUDIO2_BUFFER_WMA *pBufferWMA = NULL) = 0;
    virtual HRESULT FlushSourceBuffers() = 0;
    virtual HRESULT Discontinuity() = 0;
    virtual HRESULT ExitLoop(UINT32 OperationSet = XAUDIO2_COMMIT_NOW) = 0;
    virtual void GetState(XAUDIO2_VOICE_STATE *pVoiceState, UINT32 Flags = 0) = 0;
    virtual HRESULT SetFrequencyRatio(float Ratio, UINT32 OperationSet = XAUDIO2_COMMIT_NOW) = 0;
    virtual void GetFrequencyRatio(float *pRatio) = 0;
    virtual HRESULT SetSourceSampleRate(UINT32 NewSourceSampleRate) = 0;
};
struct IXAudio2SubmixVoice : public IXAudio2Voice {};
struct IXAudio2MasteringVoice : public IXAudio2Voice {
    virtual HRESULT GetChannelMask(DWORD *pChannelmask) = 0;
};
struct IXAudio2 : public IUnknown {
    virtual HRESULT RegisterForCallbacks(IXAudio2EngineCallback *pCallback) = 0;
    virtual void UnregisterForCallbacks(IXAudio2EngineCallback *pCallback) = 0;
    virtual HRESULT CreateSourceVoice(IXAudio2SourceVoice **ppSourceVoice, const WAVEFORMATEX *pSourceFormat,
                                      UINT32 Flags = 0, float MaxFrequencyRatio = XAUDIO2_DEFAULT_FREQ_RATIO,
                                      IXAudio2VoiceCallback *pCallback = NULL, const XAUDIO2_VOICE_SENDS *pSendList = NULL,
                                      const XAUDIO2_EFFECT_CHAIN *pEffectChain = NULL) = 0;
    virtual HRESULT CreateSubmixVoice(IXAudio2SubmixVoice **ppSubmixVoice, UINT32 InputChannels, UINT32 InputSampleRate,
                                      UINT32 Flags = 0, UINT32 ProcessingStage = 0,
                                      const XAUDIO2_VOICE_SENDS *pSendList = NULL,
                                      const XAUDIO2_EFFECT_CHAIN *pEffectChain = NULL) = 0;
    virtual HRESULT CreateMasteringVoice(IXAudio2MasteringVoice **ppMasteringVoice,
                                         UINT32 InputChannels = XAUDIO2_DEFAULT_CHANNELS,
                                         UINT32 InputSampleRate = XAUDIO2_DEFAULT_SAMPLERATE, UINT32 Flags = 0,
                                         LPCWSTR szDeviceId = NULL, const XAUDIO2_EFFECT_CHAIN *pEffectChain = NULL,
                                         AUDIO_STREAM_CATEGORY StreamCategory = AudioCategory_GameEffects) = 0;
    virtual HRESULT StartEngine() = 0;
    virtual void StopEngine() = 0;
    virtual HRESULT CommitChanges(UINT32 OperationSet) = 0;
    virtual void GetPerformanceData(XAUDIO2_PERFORMANCE_DATA *pPerfData) = 0;
    virtual void SetDebugConfiguration(const XAUDIO2_DEBUG_CONFIGURATION *pDebugConfiguration,
                                       void *pReserved = NULL) = 0;
};
extern "C" {
#else
/* ---- C ------------------------------------------------------------------------------------------------------- */
typedef struct IXAudio2 IXAudio2;
typedef struct IXAudio2SourceVoice IXAudio2SourceVoice;
typedef struct IXAudio2SubmixVoice IXAudio2SubmixVoice;
typedef struct IXAudio2MasteringVoice IXAudio2MasteringVoice;
typedef struct IXAudio2VoiceCallback IXAudio2VoiceCallback;
typedef struct IXAudio2EngineCallback IXAudio2EngineCallback;

typedef struct IXAudio2VoiceCallbackVtbl {
    void (STDMETHODCALLTYPE *OnVoiceProcessingPassStart)(IXAudio2VoiceCallback *This, UINT32 BytesRequired);
    void (STDMETHODCALLTYPE *OnVoiceProcessingPassEnd)(IXAudio2VoiceCallback *This);
    void (STDMETHODCALLTYPE *OnStreamEnd)(IXAudio2VoiceCallback *This);
    void (STDMETHODCALLTYPE *OnBufferStart)(IXAudio2VoiceCallback *This, void *pBufferContext);
    void (STDMETHODCALLTYPE *OnBufferEnd)(IXAudio2VoiceCallback *This, void *pBufferContext);
    void (STDMETHODCALLTYPE *OnLoopEnd)(IXAudio2VoiceCallback *This, void *pBufferContext);
    void (STDMETHODCALLTYPE *OnVoiceError)(IXAudio2VoiceCallback *This, void *pBufferContext, HRESULT Error);
} IXAudio2VoiceCallbackVtbl;
struct IXAudio2VoiceCallback { IXAudio2VoiceCallbackVtbl *lpVtbl; };

typedef struct IXAudio2EngineCallbackVtbl {
    void (STDMETHODCALLTYPE *OnProcessingPassStart)(IXAudio2EngineCallback *This);
    void (STDMETHODCALLTYPE *OnProcessingPassEnd)(IXAudio2EngineCallback *This);
    void (STDMETHODCALLTYPE *OnCriticalError)(IXAudio2EngineCallback *This, HRESULT Error);
} IXAudio2EngineCallbackVtbl;
struct IXAudio2EngineCallback { IXAudio2EngineCallbackVtbl *lpVtbl; };

#define MA2_XA2_VOICE_METHODS(T) \
    void (STDMETHODCALLTYPE *GetVoiceDetails)(T *This, XAUDIO2_VOICE_DETAILS *pVoiceDetails); \
    HRESULT (STDMETHODCALLTYPE *SetOutputVoices)(T *This, const XAUDIO2_VOICE_SENDS *pSendList); \
    HRESULT (STDMETHODCALLTYPE *SetEffectChain)(T *This, const XAUDIO2_EFFECT_CHAIN *pEffectChain); \
    HRESULT (STDMETHODCALLTYPE *EnableEffect)(T *This, UINT32 EffectIndex, UINT32 OperationSet); \
    HRESULT (STDMETHODCALLTYPE *DisableEffect)(T *This, UINT32 EffectIndex, UINT32 OperationSet); \
    void (STDMETHODCALLTYPE *GetEffectState)(T *This, UINT32 EffectIndex, BOOL *pEnabled); \
    HRESULT (STDMETHODCALLTYPE *SetEffectParameters)(T *This, UINT32 EffectIndex, const void *pParameters, \
                                                      UINT32 ParametersByteSize, UINT32 OperationSet); \
    HRESULT (STDMETHODCALLTYPE *GetEffectParameters)(T *This, UINT32 EffectIndex, void *pParameters, \
                                                      UINT32 ParametersByteSize); \
    HRESULT (STDMETHODCALLTYPE *SetFilterParameters)(T *This, const XAUDIO2_FILTER_PARAMETERS *pParameters, \
                                                      UINT32 OperationSet); \
    void (STDMETHODCALLTYPE *GetFilterParameters)(T *This, XAUDIO2_FILTER_PARAMETERS *pParameters); \
    HRESULT (STDMETHODCALLTYPE *SetOutputFilterParameters)(T *This, IXAudio2Voice *pDestinationVoice, \
                                                            const XAUDIO2_FILTER_PARAMETERS *pParameters, \
                                                            UINT32 OperationSet); \
    void (STDMETHODCALLTYPE *GetOutputFilterParameters)(T *This, IXAudio2Voice *pDestinationVoice, \
                                                         XAUDIO2_FILTER_PARAMETERS *pParameters); \
    HRESULT (STDMETHODCALLTYPE *SetVolume)(T *This, float Volume, UINT32 OperationSet); \
    void (STDMETHODCALLTYPE *GetVolume)(T *This, float *pVolume); \
    HRESULT (STDMETHODCALLTYPE *SetChannelVolumes)(T *This, UINT32 Channels, const float *pVolumes, \
                                                    UINT32 OperationSet); \
    void (STDMETHODCALLTYPE *GetChannelVolumes)(T *This, UINT32 Channels, float *pVolumes); \
    HRESULT (STDMETHODCALLTYPE *SetOutputMatrix)(T *This, IXAudio2Voice *pDestinationVoice, UINT32 SourceChannels, \
                                                  UINT32 DestinationChannels, const float *pLevelMatrix, \
                                                  UINT32 OperationSet); \
    void (STDMETHODCALLTYPE *GetOutputMatrix)(T *This, IXAudio2Voice *pDestinationVoice, UINT32 SourceChannels, \
                                               UINT32 DestinationChannels, float *pLevelMatrix); \
    void (STDMETHODCALLTYPE *DestroyVoice)(T *This);

typedef struct IXAudio2VoiceVtbl { MA2_XA2_VOICE_METHODS(IXAudio2Voice) } IXAudio2VoiceVtbl;
struct IXAudio2Voice { IXAudio2VoiceVtbl *lpVtbl; };

typedef struct IXAudio2SourceVoiceVtbl {
    MA2_XA2_VOICE_METHODS(IXAudio2SourceVoice)
    HRESULT (STDMETHODCALLTYPE *Start)(IXAudio2SourceVoice *This, UINT32 Flags, UINT32 OperationSet);
    HRESULT (STDMETHODCALLTYPE *Stop)(IXAudio2SourceVoice *This, UINT32 Flags, UINT32 OperationSet);
    HRESULT (STDMETHODCALLTYPE *SubmitSourceBuffer)(IXAudio2SourceVoice *This, const XAUDIO2_BUFFER *pBuffer,
                                                    const XAUDIO2_BUFFER_WMA *pBufferWMA);
    HRESULT (STDMETHODCALLTYPE *FlushSourceBuffers)(IXAudio2SourceVoice *This);
    HRESULT (STDMETHODCALLTYPE *Discontinuity)(IXAudio2SourceVoice *This);
    HRESULT (STDMETHODCALLTYPE *ExitLoop)(IXAudio2SourceVoice *This, UINT32 OperationSet);
    void (STDMETHODCALLTYPE *GetState)(IXAudio2SourceVoice *This, XAUDIO2_VOICE_STATE *pVoiceState, UINT32 Flags);
    HRESULT (STDMETHODCALLTYPE *SetFrequencyRatio)(IXAudio2SourceVoice *This, float Ratio, UINT32 OperationSet);
    void (STDMETHODCALLTYPE *GetFrequencyRatio)(IXAudio2SourceVoice *This, float *pRatio);
    HRESULT (STDMETHODCALLTYPE *SetSourceSampleRate)(IXAudio2SourceVoice *This, UINT32 NewSourceSampleRate);
} IXAudio2SourceVoiceVtbl;
struct IXAudio2SourceVoice { IXAudio2SourceVoiceVtbl *lpVtbl; };

typedef struct IXAudio2SubmixVoiceVtbl { MA2_XA2_VOICE_METHODS(IXAudio2SubmixVoice) } IXAudio2SubmixVoiceVtbl;
struct IXAudio2SubmixVoice { IXAudio2SubmixVoiceVtbl *lpVtbl; };

typedef struct IXAudio2MasteringVoiceVtbl {
    MA2_XA2_VOICE_METHODS(IXAudio2MasteringVoice)
    HRESULT (STDMETHODCALLTYPE *GetChannelMask)(IXAudio2MasteringVoice *This, DWORD *pChannelmask);
} IXAudio2MasteringVoiceVtbl;
struct IXAudio2MasteringVoice { IXAudio2MasteringVoiceVtbl *lpVtbl; };

typedef struct IXAudio2Vtbl {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(IXAudio2 *This, REFIID riid, void **ppvInterface);
    ULONG (STDMETHODCALLTYPE *AddRef)(IXAudio2 *This);
    ULONG (STDMETHODCALLTYPE *Release)(IXAudio2 *This);
    HRESULT (STDMETHODCALLTYPE *RegisterForCallbacks)(IXAudio2 *This, IXAudio2EngineCallback *pCallback);
    void (STDMETHODCALLTYPE *UnregisterForCallbacks)(IXAudio2 *This, IXAudio2EngineCallback *pCallback);
    HRESULT (STDMETHODCALLTYPE *CreateSourceVoice)(IXAudio2 *This, IXAudio2SourceVoice **ppSourceVoice,
                                                   const WAVEFORMATEX *pSourceFormat, UINT32 Flags,
                                                   float MaxFrequencyRatio, IXAudio2VoiceCallback *pCallback,
                                                   const XAUDIO2_VOICE_SENDS *pSendList,
                                                   const XAUDIO2_EFFECT_CHAIN *pEffectChain);
    HRESULT (STDMETHODCALLTYPE *CreateSubmixVoice)(IXAudio2 *This, IXAudio2SubmixVoice **ppSubmixVoice,
                                                   UINT32 InputChannels, UINT32 InputSampleRate, UINT32 Flags,
                                                   UINT32 ProcessingStage, const XAUDIO2_VOICE_SENDS *pSendList,
                                                   const XAUDIO2_EFFECT_CHAIN *pEffectChain);
    HRESULT (STDMETHODCALLTYPE *CreateMasteringVoice)(IXAudio2 *This, IXAudio2MasteringVoice **ppMasteringVoice,
                                                      UINT32 InputChannels, UINT32 InputSampleRate, UINT32 Flags,
                                                      LPCWSTR szDeviceId, const XAUDIO2_EFFECT_CHAIN *pEffectChain,
                                                      AUDIO_STREAM_CATEGORY StreamCategory);
    HRESULT (STDMETHODCALLTYPE *StartEngine)(IXAudio2 *This);
    void (STDMETHODCALLTYPE *StopEngine)(IXAudio2 *This);
    HRESULT (STDMETHODCALLTYPE *CommitChanges)(IXAudio2 *This, UINT32 OperationSet);
    void (STDMETHODCALLTYPE *GetPerformanceData)(IXAudio2 *This, XAUDIO2_PERFORMANCE_DATA *pPerfData);
    void (STDMETHODCALLTYPE *SetDebugConfiguration)(IXAudio2 *This, const XAUDIO2_DEBUG_CONFIGURATION *pDebugConfiguration,
                                                    void *pReserved);
} IXAudio2Vtbl;
struct IXAudio2 { IXAudio2Vtbl *lpVtbl; };

#define IXAudio2_QueryInterface(T, a, b)              ((T)->lpVtbl->QueryInterface(T, a, b))
#define IXAudio2_AddRef(T)                            ((T)->lpVtbl->AddRef(T))
#define IXAudio2_Release(T)                           ((T)->lpVtbl->Release(T))
#define IXAudio2_RegisterForCallbacks(T, a)           ((T)->lpVtbl->RegisterForCallbacks(T, a))
#define IXAudio2_UnregisterForCallbacks(T, a)         ((T)->lpVtbl->UnregisterForCallbacks(T, a))
#define IXAudio2_CreateSourceVoice(T, a, b, c, d, e, f, g) ((T)->lpVtbl->CreateSourceVoice(T, a, b, c, d, e, f, g))
#define IXAudio2_CreateSubmixVoice(T, a, b, c, d, e, f, g) ((T)->lpVtbl->CreateSubmixVoice(T, a, b, c, d, e, f, g))
#define IXAudio2_CreateMasteringVoice(T, a, b, c, d, e, f, g) ((T)->lpVtbl->CreateMasteringVoice(T, a, b, c, d, e, f, g))
#define IXAudio2_StartEngine(T)                       ((T)->lpVtbl->StartEngine(T))
#define IXAudio2_StopEngine(T)                        ((T)->lpVtbl->StopEngine(T))
#define IXAudio2_CommitChanges(T, a)                  ((T)->lpVtbl->CommitChanges(T, a))
#define IXAudio2_GetPerformanceData(T, a)             ((T)->lpVtbl->GetPerformanceData(T, a))
#define IXAudio2_SetDebugConfiguration(T, a, b)       ((T)->lpVtbl->SetDebugConfiguration(T, a, b))
#define IXAudio2Voice_GetVoiceDetails(T, a)           ((T)->lpVtbl->GetVoiceDetails(T, a))
#define IXAudio2Voice_SetVolume(T, a, b)              ((T)->lpVtbl->SetVolume(T, a, b))
#define IXAudio2Voice_GetVolume(T, a)                 ((T)->lpVtbl->GetVolume(T, a))
#define IXAudio2Voice_DestroyVoice(T)                 ((T)->lpVtbl->DestroyVoice(T))
#define IXAudio2SourceVoice_GetVoiceDetails(T, a)     ((T)->lpVtbl->GetVoiceDetails(T, a))
#define IXAudio2SourceVoice_SetVolume(T, a, b)        ((T)->lpVtbl->SetVolume(T, a, b))
#define IXAudio2SourceVoice_GetVolume(T, a)           ((T)->lpVtbl->GetVolume(T, a))
#define IXAudio2SourceVoice_DestroyVoice(T)           ((T)->lpVtbl->DestroyVoice(T))
#define IXAudio2SourceVoice_Start(T, a, b)            ((T)->lpVtbl->Start(T, a, b))
#define IXAudio2SourceVoice_Stop(T, a, b)             ((T)->lpVtbl->Stop(T, a, b))
#define IXAudio2SourceVoice_SubmitSourceBuffer(T, a, b) ((T)->lpVtbl->SubmitSourceBuffer(T, a, b))
#define IXAudio2SourceVoice_FlushSourceBuffers(T)     ((T)->lpVtbl->FlushSourceBuffers(T))
#define IXAudio2SourceVoice_Discontinuity(T)          ((T)->lpVtbl->Discontinuity(T))
#define IXAudio2SourceVoice_ExitLoop(T, a)            ((T)->lpVtbl->ExitLoop(T, a))
#define IXAudio2SourceVoice_GetState(T, a, b)         ((T)->lpVtbl->GetState(T, a, b))
#define IXAudio2SourceVoice_SetFrequencyRatio(T, a, b) ((T)->lpVtbl->SetFrequencyRatio(T, a, b))
#define IXAudio2SourceVoice_GetFrequencyRatio(T, a)   ((T)->lpVtbl->GetFrequencyRatio(T, a))
#define IXAudio2SourceVoice_SetSourceSampleRate(T, a) ((T)->lpVtbl->SetSourceSampleRate(T, a))
#define IXAudio2MasteringVoice_SetVolume(T, a, b)     ((T)->lpVtbl->SetVolume(T, a, b))
#define IXAudio2MasteringVoice_GetVolume(T, a)        ((T)->lpVtbl->GetVolume(T, a))
#define IXAudio2MasteringVoice_DestroyVoice(T)        ((T)->lpVtbl->DestroyVoice(T))
#define IXAudio2MasteringVoice_GetChannelMask(T, a)   ((T)->lpVtbl->GetChannelMask(T, a))
#endif

HRESULT XAudio2Create(IXAudio2 **ppXAudio2, UINT32 Flags, UINT32 XAudio2Processor);
/* This port: every engine's output muted, or heard again (what muting the process's audio sessions does on
 * Windows). */
void w32_audio_set_process_mute(int mute);

#ifdef __cplusplus
}
#endif
#endif
