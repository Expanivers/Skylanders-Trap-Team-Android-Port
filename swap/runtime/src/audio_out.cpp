// CoreAudio output (default output AudioUnit) pulling from a single-producer ring buffer.
// WWHD_AUDIO_DUMP=file.wav additionally records everything pushed by the game.
// WWHD_NO_AUDIO=1 skips opening the device (the mix still runs and can be dumped).
#include "audio_out.h"

#if defined(__APPLE__) && !defined(WWHD_SDL_HOST)
#include <AudioToolbox/AudioToolbox.h>
#else
#include <SDL3/SDL.h>
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <vector>

#include "platform/host.h"
#include "runtime.h"

namespace audio {
namespace {

constexpr int kCapacity = 1 << 15;  // frames (~680 ms)
// SWAP Force: the level to keep. At least 40 ms, more where the device fetches large pieces (Android:
// 21 ms at once), and 10 ms more after every short gap, up to 60 ms on top.
std::atomic<int> g_target{kRate * 40 / 1000};
int g_base_target = kRate * 40 / 1000;
std::atomic<uint32_t> g_gaps{0};
// consumer side: a gap neither starts nor ends with a jump
constexpr int kFade = kRate / 200;  // 5 ms
float g_tail[2] = {};               // the last sound, falling to silence
int g_fade = 0;                     // frames of the fade in that are left
bool g_waiting = true;              // silent until the queue is filled again
std::chrono::steady_clock::time_point g_last_gap;

int16_t g_ring[kCapacity * 2];
std::atomic<uint32_t> g_read{0}, g_write{0};
std::atomic<bool> g_started{false};
std::atomic<bool> g_flush{false};  // consumer skips everything queued
#if defined(__APPLE__) && !defined(WWHD_SDL_HOST)
AudioComponentInstance g_unit = nullptr;
#else
SDL_AudioStream* g_unit = nullptr;
#endif

std::atomic<uint64_t> g_underrun{0}, g_dropped{0};

FILE* g_dump = nullptr;
uint32_t g_dump_frames = 0;

void write_wav_header() {
    uint32_t data = g_dump_frames * 4;
    uint8_t h[44];
    auto u32 = [&](int o, uint32_t v) { memcpy(h + o, &v, 4); };
    auto u16 = [&](int o, uint16_t v) { memcpy(h + o, &v, 2); };
    memcpy(h, "RIFF", 4);
    u32(4, 36 + data);
    memcpy(h + 8, "WAVEfmt ", 8);
    u32(16, 16);
    u16(20, 1);
    u16(22, 2);
    u32(24, kRate);
    u32(28, kRate * 4);
    u16(32, 4);
    u16(34, 16);
    memcpy(h + 36, "data", 4);
    u32(40, data);
    long pos = ftell(g_dump);
    fseek(g_dump, 0, SEEK_SET);
    fwrite(h, 1, 44, g_dump);
    fseek(g_dump, pos, SEEK_SET);
    fflush(g_dump);
}

void pull(int16_t* out,uint32_t frames) {
    uint32_t r = g_read.load(std::memory_order_relaxed), w = g_write.load(std::memory_order_acquire);
    const int target = g_target.load(std::memory_order_relaxed);
    if (g_flush.exchange(false)) { r = w; g_waiting = true; }
    if ((int)(w - r) > target + kRate / 5) {  // the device was stopped (app in the background): no old sound
        r = w - (uint32_t)target;
        g_fade = kFade;
    }
    uint32_t avail = w - r, n = std::min<uint32_t>(avail, frames);
    if (g_waiting) {
        if ((int)avail >= target * 3 / 4) {
            g_waiting = false;
            g_fade = kFade;
            // a longer queue helps against short gaps only, not when the game stood still (save states)
            if (std::chrono::steady_clock::now() - g_last_gap < std::chrono::milliseconds(150))
                g_target = std::min(target + kRate / 100, g_base_target + kRate * 60 / 1000);
        }
        else n = 0;
    }
    for (uint32_t i = 0; i < frames; i++) {
        const uint32_t idx = (r + i) & (kCapacity - 1);
        const float in = i >= n ? 0.0f : g_fade > 0 ? 1.0f - (float)g_fade / kFade : 1.0f;
        if (i < n && g_fade > 0) g_fade--;
        for (int ch = 0; ch < 2; ch++) {
            if (i < n && in == 1.0f) {
                g_tail[ch] = out[i * 2 + ch] = g_ring[idx * 2 + ch];
            } else {
                g_tail[ch] *= 0.985f;
                const float v = g_tail[ch] + (i < n ? g_ring[idx * 2 + ch] * in : 0.0f);
                out[i * 2 + ch] = (int16_t)std::clamp(v, -32768.0f, 32767.0f);
            }
        }
    }
    if (n < frames) {
        g_underrun += frames - n;
        const auto now = std::chrono::steady_clock::now();
        if (!g_waiting) {  // a new gap
            g_waiting = true;
            g_gaps++;
            g_last_gap = now;
        }
    } else if (target > g_base_target && std::chrono::steady_clock::now() - g_last_gap > std::chrono::seconds(60)) {
        g_target = target - kRate / 100;
        g_last_gap = std::chrono::steady_clock::now();
    }
    g_read.store(r + n, std::memory_order_release);
}
#if defined(__APPLE__) && !defined(WWHD_SDL_HOST)
OSStatus render(void*,AudioUnitRenderActionFlags*,const AudioTimeStamp*,UInt32,UInt32 frames,AudioBufferList* io) {
    pull((int16_t*)io->mBuffers[0].mData,frames);return noErr;
}
#else
void SDLCALL render(void*,SDL_AudioStream* stream,int additional,int) {
    // SDL requests input bytes in our configured S16/stereo format. Keep the callback bounded.
    int16_t samples[1024*2];
    while(additional>0) { uint32_t frames=std::min(additional/4,1024);if(!frames)break;
      pull(samples,frames);if(!SDL_PutAudioStreamData(stream,samples,(int)frames*4))break;additional-=(int)frames*4;
    }
}
#endif

}  // namespace

void init() {
    if (g_started.exchange(true)) return;
    if (const char* p = getenv("WWHD_AUDIO_DUMP")) {
        g_dump = fopen(p, "wb");
        if (g_dump) {
            write_wav_header();
            fseek(g_dump, 44, SEEK_SET);
        }
    }
    if (getenv("WWHD_NO_AUDIO")) return;

#if defined(__APPLE__) && !defined(WWHD_SDL_HOST)
    AudioComponentDescription desc{};
    desc.componentType = kAudioUnitType_Output;
    desc.componentSubType = kAudioUnitSubType_DefaultOutput;
    desc.componentManufacturer = kAudioUnitManufacturer_Apple;
    AudioComponent comp = AudioComponentFindNext(nullptr, &desc);
    if (!comp || AudioComponentInstanceNew(comp, &g_unit) != noErr) {
        LOG("[audio] no output device");
        g_unit = nullptr;
        return;
    }
    AudioStreamBasicDescription fmt{};
    fmt.mSampleRate = kRate;
    fmt.mFormatID = kAudioFormatLinearPCM;
    fmt.mFormatFlags = kAudioFormatFlagIsSignedInteger | kAudioFormatFlagIsPacked;
    fmt.mChannelsPerFrame = 2;
    fmt.mBitsPerChannel = 16;
    fmt.mFramesPerPacket = 1;
    fmt.mBytesPerFrame = 4;
    fmt.mBytesPerPacket = 4;
    AudioUnitSetProperty(g_unit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0, &fmt, sizeof fmt);
    AURenderCallbackStruct cb{render, nullptr};
    AudioUnitSetProperty(g_unit, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0, &cb, sizeof cb);
    // debug: WWHD_AUDIO_VOLUME=0..1 scales the device volume (e.g. silent tests of the real output path)
    if (const char* v = getenv("WWHD_AUDIO_VOLUME"))
        AudioUnitSetParameter(g_unit, kHALOutputParam_Volume, kAudioUnitScope_Global, 0, (AudioUnitParameterValue)atof(v), 0);
    if (AudioUnitInitialize(g_unit) != noErr || AudioOutputUnitStart(g_unit) != noErr) {
        LOG("[audio] failed to start output unit");
        return;
    }
    LOG("[audio] CoreAudio output started (48 kHz stereo)");
#else
    if(!SDL_InitSubSystem(SDL_INIT_AUDIO)){LOG("[audio] SDL audio initialization: %s",SDL_GetError());return;}
    SDL_AudioSpec spec{SDL_AUDIO_S16,2,kRate};
    g_unit=SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK,&spec,render,nullptr);
    if(!g_unit){LOG("[audio] no output device: %s",SDL_GetError());return;}
    if(const char* v=getenv("WWHD_AUDIO_VOLUME"))SDL_SetAudioStreamGain(g_unit,(float)atof(v));
    SDL_AudioSpec dev{};int piece=0;
    if(SDL_GetAudioDeviceFormat(SDL_GetAudioStreamDevice(g_unit),&dev,&piece)&&dev.freq>0) {
      piece=(int)((int64_t)piece*kRate/dev.freq);
      g_base_target=std::clamp(piece+kRate*36/1000,kRate*40/1000,kRate*90/1000);g_target=g_base_target;
      LOG("[audio] device: %d Hz, %d channels, pieces of %.1f ms; queue %.1f ms",dev.freq,dev.channels,piece*1000.0/kRate,g_base_target*1000.0/kRate);
    }
    if(!SDL_ResumeAudioStreamDevice(g_unit)){LOG("[audio] failed to start: %s",SDL_GetError());SDL_DestroyAudioStream(g_unit);g_unit=nullptr;return;}
    LOG("[audio] SDL output started (48 kHz stereo)");
#endif
}

void push(const int16_t* stereo, int frames) {
    if (g_dump) {
        fwrite(stereo, 4, frames, g_dump);
        g_dump_frames += frames;
        if (g_dump_frames % kRate < (uint32_t)frames) write_wav_header();  // keep the file valid about once a second
    }
    if (!g_unit) return;
    uint32_t w = g_write.load(std::memory_order_relaxed), r = g_read.load(std::memory_order_acquire);
    if (w - r + frames > kCapacity) {  // device stalled: drop rather than overwrite
        g_dropped += frames;
        return;
    }
    for (int i = 0; i < frames; i++) {
        uint32_t idx = (w + i) & (kCapacity - 1);
        g_ring[idx * 2] = stereo[i * 2];
        g_ring[idx * 2 + 1] = stereo[i * 2 + 1];
    }
    g_write.store(w + frames, std::memory_order_release);
}

int buffered_frames() {
    if (!g_unit) return g_target;
    return (int)(g_write.load(std::memory_order_acquire) - g_read.load(std::memory_order_acquire));
}

int target_frames() { return g_target; }

uint32_t gaps() { return g_gaps; }

// for the threads that make the sound: Android's audio priority (apps may set it), above the game's threads
void thread_priority() {
    if (getenv("WWHD_NO_QOS")) return;
#if defined(_WIN32)
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
#elif defined(__linux__)
    if (setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), -16)) LOG("[audio] thread priority not raised");
#endif
}

void flush() { g_flush = true; }

void stats(uint64_t& underrun, uint64_t& dropped) {
    underrun = g_underrun;
    dropped = g_dropped;
}

}  // namespace audio
