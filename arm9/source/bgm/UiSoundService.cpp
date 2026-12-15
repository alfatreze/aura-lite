#include "common.h"
#include <nds/arm9/cache.h>
#include <libtwl/ipc/ipcFifoSystem.h>
#include <../../libtwl7/include/libtwl/sound/soundChannel.h>
#include "ipcChannels.h"
#include "soundIpcCommand.h"
#include "UiSoundService.h"

namespace
{
    constexpr u32 SAMPLE_RATE = 16000;
    constexpr u32 SOUND_TIMER = static_cast<u32>(-((33513982 + SAMPLE_RATE) / (SAMPLE_RATE * 2)));
    constexpr u32 FIRST_UI_CHANNEL = 4;
    constexpr u32 UI_CHANNEL_COUNT = 4;
    constexpr u32 MIN_TICK_INTERVAL_MS = 45;

    constexpr u32 LEN_TICK = 160;
    constexpr u32 LEN_DRAWER = 896;
    constexpr u32 LEN_FAVORITE = 1152;
    constexpr u32 LEN_CONFIRM = 640;
    constexpr u32 LEN_CANCEL = 640;
    constexpr u32 LEN_ZOOM = 512;
    constexpr u32 LEN_UNWRAP = 1792;

    s16 sTickWave[LEN_TICK] alignas(32);
    s16 sDrawerWave[LEN_DRAWER] alignas(32);
    s16 sFavoriteWave[LEN_FAVORITE] alignas(32);
    s16 sConfirmWave[LEN_CONFIRM] alignas(32);
    s16 sCancelWave[LEN_CANCEL] alignas(32);
    s16 sZoomInWave[LEN_ZOOM] alignas(32);
    s16 sZoomOutWave[LEN_ZOOM] alignas(32);
    s16 sUnwrapWave[LEN_UNWRAP] alignas(32);

    struct alignas(32) UiSoundCmdList
    {
        u32 cmdCount;
        u32 stopChannels;
        snd_ipc_cmd_setup_channel_t setup;
        u32 startChannels;
    };

    UiSoundCmdList sCmdLists[UI_CHANNEL_COUNT] alignas(32);

    void synthToneSegment(s16* dst, u32 startSample, u32 sampleCount, u32 freqHz, s32 ampPeak, u32 attackSamples)
    {
        const u32 phaseStep = (freqHz * 65536U) / SAMPLE_RATE;
        u32 phase = 0;
        for (u32 i = 0; i < sampleCount; ++i)
        {
            s32 env = 4096;
            if (i < attackSamples && attackSamples > 0)
            {
                env = static_cast<s32>((i * 4096U) / attackSamples);
            }
            else
            {
                u32 rem = sampleCount - 1 - i;
                env = static_cast<s32>((rem * 4096U) / (sampleCount - attackSamples + 1));
                env = (env * env) >> 12;
            }
            // Fundamental + soft 2nd harmonic gives a warm marimba/sakura chime
            s32 s1 = gSinTable.Sin(static_cast<u16>(phase)).GetRawValue();
            s32 s2 = gSinTable.Sin(static_cast<u16>(phase * 2)).GetRawValue() >> 3;
            s32 sample = ((s1 + s2) * ampPeak) >> 14;
            dst[startSample + i] = static_cast<s16>((sample * env) >> 12);
            phase += phaseStep;
        }
    }

    void synthAllWaves()
    {
        // Soft glassy scroll tick (~10 ms)
        synthToneSegment(sTickWave, 0, LEN_TICK, 1180, 6200, 12);
        // Airy 2-note rising drawer slide (~56 ms)
        synthToneSegment(sDrawerWave, 0, 448, 660, 7200, 24);
        synthToneSegment(sDrawerWave, 448, 448, 990, 7600, 24);
        // Sparkling 3-note favorite chime (~72 ms)
        synthToneSegment(sFavoriteWave, 0, 384, 784, 7200, 20);
        synthToneSegment(sFavoriteWave, 384, 384, 988, 7600, 20);
        synthToneSegment(sFavoriteWave, 768, 384, 1318, 8200, 20);
        // Crisp confirm chime (~40 ms)
        synthToneSegment(sConfirmWave, 0, 320, 659, 7200, 20);
        synthToneSegment(sConfirmWave, 320, 320, 988, 7800, 20);
        // Gentle descending cancel tone (~40 ms)
        synthToneSegment(sCancelWave, 0, 320, 659, 6800, 20);
        synthToneSegment(sCancelWave, 320, 320, 440, 6400, 20);
        // 3DS Grid Zoom-In pop (rising 587 -> 880 Hz)
        synthToneSegment(sZoomInWave, 0, 256, 587, 7400, 16);
        synthToneSegment(sZoomInWave, 256, 256, 880, 7800, 16);
        // 3DS Grid Zoom-Out pop (descending 880 -> 587 Hz)
        synthToneSegment(sZoomOutWave, 0, 256, 880, 7400, 16);
        synthToneSegment(sZoomOutWave, 256, 256, 587, 7200, 16);
        // 3DS Gift Unwrap major-9th arpeggio fanfare
        synthToneSegment(sUnwrapWave, 0, 448, 659, 7600, 24);
        synthToneSegment(sUnwrapWave, 448, 448, 830, 8000, 24);
        synthToneSegment(sUnwrapWave, 896, 448, 988, 8400, 24);
        synthToneSegment(sUnwrapWave, 1344, 448, 1480, 9000, 24);

        DC_FlushRange(sTickWave, sizeof(sTickWave));
        DC_FlushRange(sDrawerWave, sizeof(sDrawerWave));
        DC_FlushRange(sFavoriteWave, sizeof(sFavoriteWave));
        DC_FlushRange(sConfirmWave, sizeof(sConfirmWave));
        DC_FlushRange(sCancelWave, sizeof(sCancelWave));
        DC_FlushRange(sZoomInWave, sizeof(sZoomInWave));
        DC_FlushRange(sZoomOutWave, sizeof(sZoomOutWave));
        DC_FlushRange(sUnwrapWave, sizeof(sUnwrapWave));
    }
}

UiSoundService gUiSoundService;

void UiSoundService::Initialize()
{
    if (_initialized)
        return;

    synthAllWaves();
    _initialized = true;
}

void UiSoundService::Play(UiSound sound)
{
    if (!_enabled)
        return;

    if (!_initialized)
        Initialize();

    if (sound == UiSound::ScrollTick)
    {
        u64 now = gTickCounter.GetValue();
        u64 diff = now - _lastTickSoundTime;
        if (diff < 1000000ULL && TickCounter::TicksToMilliSeconds(static_cast<u32>(diff)) < MIN_TICK_INTERVAL_MS)
            return;
        _lastTickSoundTime = now;
    }

    const s16* wave = nullptr;
    u32 sampleCount = 0;
    u32 volume = 92;
    switch (sound)
    {
        case UiSound::ScrollTick:
            wave = sTickWave;
            sampleCount = LEN_TICK;
            volume = 68;
            break;
        case UiSound::DrawerSlide:
            wave = sDrawerWave;
            sampleCount = LEN_DRAWER;
            volume = 86;
            break;
        case UiSound::FavoriteToggle:
            wave = sFavoriteWave;
            sampleCount = LEN_FAVORITE;
            volume = 92;
            break;
        case UiSound::Confirm:
            wave = sConfirmWave;
            sampleCount = LEN_CONFIRM;
            volume = 88;
            break;
        case UiSound::Cancel:
            wave = sCancelWave;
            sampleCount = LEN_CANCEL;
            volume = 80;
            break;
        case UiSound::ZoomIn:
            wave = sZoomInWave;
            sampleCount = LEN_ZOOM;
            volume = 86;
            break;
        case UiSound::ZoomOut:
            wave = sZoomOutWave;
            sampleCount = LEN_ZOOM;
            volume = 84;
            break;
        case UiSound::Unwrap:
            wave = sUnwrapWave;
            sampleCount = LEN_UNWRAP;
            volume = 96;
            break;
        default:
            return;
    }

    u32 slot = _nextChannelSlot;
    _nextChannelSlot = static_cast<u8>((_nextChannelSlot + 1) % UI_CHANNEL_COUNT);
    u32 hwChannel = FIRST_UI_CHANNEL + slot;
    u32 chBit = 1u << hwChannel;

    auto& cmd = sCmdLists[slot];
    cmd.cmdCount = 3;
    cmd.stopChannels = (chBit << 8) | SND_IPC_CMD_STOP_CHANNELS;
    cmd.setup.cmd = SND_IPC_CMD_SETUP_CHANNEL;
    cmd.setup.channel = hwChannel;
    cmd.setup.sourceAddress = wave;
    cmd.setup.timer = SOUND_TIMER;
    cmd.setup.loopStart = 0;
    cmd.setup.length = (sampleCount * sizeof(s16)) >> 2;
    cmd.setup.control = SOUNDCNT_VOLUME(volume) | SOUNDCNT_PAN(64) | SOUNDCNT_MODE_ONCE | SOUNDCNT_FORMAT_PCM16;
    cmd.startChannels = (chBit << 8) | SND_IPC_CMD_START_CHANNELS;

    DC_FlushRange(&cmd, sizeof(cmd));
    ipc_sendFifoMessage(IPC_CHANNEL_SOUND, reinterpret_cast<u32>(&cmd));
}
