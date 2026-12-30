#include "sfx.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <map>
#include <mutex>
#include <vector>

#include "gunlook.hpp"
#include "guns.hpp"

#if !defined(__EMSCRIPTEN__)
#include "miniaudio.h"
#endif

namespace sfx {
namespace {
constexpr int kRate = 22050;
constexpr float kPi = 3.14159265f;

// A little noise generator that gives the same sound every time.
struct Noise {
    uint32_t s = 12345;
    float next() {
        s ^= s << 13, s ^= s >> 17, s ^= s << 5;
        return (s & 0xffff) / 32768.0f - 1;
    }
};
}  // namespace

int gunSound(int gun) {
    switch (gunShape(gun)) {
        case GUN_BOB: return SND_POP;
        case GUN_SPITTER: case GUN_SOL: case GUN_CUTTER: case GUN_PULSAR: case GUN_SPARK: return SND_PEW;
        case GUN_CRYO: return SND_CHIRP;
        case GUN_ION: case GUN_RAIL: case GUN_ARC: case GUN_PLASMA: return SND_ZAP;
        case GUN_BLACKHOLE: case GUN_ROCKET: case GUN_GRAVITON: case GUN_FLARE: case GUN_OWNER: return SND_BOOM;
        case GUN_SNIPER: case GUN_REVOLVER: case GUN_HANDCANNON: case GUN_SCATTER: return SND_CRACK;
        default: return SND_BANG;
    }
}

int render(int kind, float pitch, short* out, int max) {
    pitch = std::clamp(pitch, 0.25f, 4.0f);
    float len = 0.2f;
    switch (kind) {
        case SND_BOOM: len = 0.8f; break;
        case SND_POP: len = 0.08f; break;
        case SND_THUMP: len = 0.3f; break;
        case SND_CHIRP: len = 0.14f; break;
        case SND_CRACK: len = 0.25f; break;
        case SND_PEW: len = 0.2f; break;
        case SND_ZAP: len = 0.25f; break;
        case SND_SILENT: return 0;
        default: break;
    }
    int n = std::min(max, int(len / std::sqrt(pitch) * kRate));
    Noise nz;
    float ph = 0, lp = 0, prev = 0;
    for (int i = 0; i < n; ++i) {
        float t = float(i) / kRate, u = float(i) / std::max(1, n);
        float v = 0;
        switch (kind) {
            case SND_PEW: {
                float f = (1500 - 1200 * u) * pitch;
                ph += 2 * kPi * f / kRate;
                v = std::sin(ph) * (1 - u) * (1 - u);
                break;
            }
            case SND_ZAP: {
                float f = 180 * pitch * (1 + 0.3f * std::sin(t * 2 * kPi * 45));
                ph += 2 * kPi * f / kRate;
                v = (std::sin(ph) > 0 ? 0.6f : -0.6f) * std::exp(-u * 4) + 0.25f * nz.next() * std::exp(-u * 8);
                break;
            }
            case SND_BOOM: {
                lp += (nz.next() - lp) * 0.05f * pitch;
                ph += 2 * kPi * 48 * pitch / kRate;
                v = (lp * 3 + 0.8f * std::sin(ph)) * std::exp(-u * 4.5f);
                break;
            }
            case SND_POP: {
                ph += 2 * kPi * 650 * pitch * (1 - 0.5f * u) / kRate;
                v = std::sin(ph) * std::exp(-u * 6) + 0.3f * nz.next() * std::exp(-u * 30);
                break;
            }
            case SND_THUMP: {
                ph += 2 * kPi * (100 - 60 * u) * pitch / kRate;
                v = std::sin(ph) * std::exp(-u * 5);
                break;
            }
            case SND_CHIRP: {
                ph += 2 * kPi * (600 + 1900 * u) * pitch / kRate;
                v = std::sin(ph) * std::sin(kPi * u) * 0.8f;
                break;
            }
            case SND_CRACK: {
                float w = nz.next();
                v = (w - prev) * 0.9f * std::exp(-u * 14) + 0.5f * w * std::exp(-u * 4) * 0.4f;
                prev = w;
                break;
            }
            default: {  // BANG
                lp += (nz.next() - lp) * 0.35f * pitch;
                ph += 2 * kPi * 85 * pitch / kRate;
                v = (lp * 1.6f) * std::exp(-u * 7) + 0.6f * std::sin(ph) * std::exp(-u * 9);
                break;
            }
        }
        float attack = std::min(1.0f, t * 2000);  // no click at the start
        out[i] = short(std::clamp(v * attack * 0.8f, -1.0f, 1.0f) * 20000);
    }
    return n;
}

#if defined(__EMSCRIPTEN__)
bool start() { return false; }
void stop() {}
void setVolume(float) {}
void play(int, float, float) {}
#else
namespace {
struct Voice {
    const std::vector<short>* buf = nullptr;
    size_t at = 0;
    float vol = 1;
};
std::mutex gM;
std::vector<Voice> gVoices;
std::map<int, std::vector<short>> gBank;  // kind * 1000 + pitch in hundredths
std::atomic<float> gVolume{1.0f};
ma_context gContext;
ma_device gDevice;
bool gRunning = false;

void onOut(ma_device*, void* output, const void*, ma_uint32 frames) {
    short* out = (short*)output;
    std::vector<float> mix(frames, 0.0f);
    {
        std::lock_guard<std::mutex> g(gM);
        for (Voice& v : gVoices) {
            ma_uint32 n = ma_uint32(std::min<size_t>(frames, v.buf->size() - v.at));
            for (ma_uint32 i = 0; i < n; ++i) mix[i] += (*v.buf)[v.at + i] * v.vol;
            v.at += n;
        }
        gVoices.erase(std::remove_if(gVoices.begin(), gVoices.end(), [](const Voice& v) { return v.at >= v.buf->size(); }), gVoices.end());
    }
    float vol = gVolume;
    for (ma_uint32 i = 0; i < frames; ++i) {
        float x = mix[i] * vol / 32768.0f;
        x = x / (1 + std::fabs(x) * 0.6f);  // soft limit when many guns go off at once
        out[i] = short(std::clamp(x, -1.0f, 1.0f) * 32000);
    }
}
}  // namespace

bool start() {
    if (gRunning) return true;
    ma_backend nullBackend[] = {ma_backend_null};
    bool useNull = std::getenv("MARTIAN_SEAS_AUDIO_NULL") != nullptr;
    if (ma_context_init(useNull ? nullBackend : nullptr, useNull ? 1 : 0, nullptr, &gContext) != MA_SUCCESS) return false;
    ma_device_config cfg = ma_device_config_init(ma_device_type_playback);
    cfg.playback.format = ma_format_s16;
    cfg.playback.channels = 1;
    cfg.sampleRate = kRate;
    cfg.dataCallback = onOut;
    if (ma_device_init(&gContext, &cfg, &gDevice) != MA_SUCCESS) { ma_context_uninit(&gContext); return false; }
    if (ma_device_start(&gDevice) != MA_SUCCESS) { ma_device_uninit(&gDevice); ma_context_uninit(&gContext); return false; }
    gRunning = true;
    return true;
}

void stop() {
    if (!gRunning) return;
    ma_device_uninit(&gDevice);
    ma_context_uninit(&gContext);
    gRunning = false;
    std::lock_guard<std::mutex> g(gM);
    gVoices.clear();
}

void setVolume(float v) { gVolume = std::clamp(v, 0.0f, 2.0f); }

void play(int kind, float pitch, float volume) {
    if (!gRunning || kind == SND_SILENT || volume <= 0.01f || gVolume <= 0) return;
    int p = std::clamp(int(std::lround(pitch * 20)), 5, 80);  // pitch in 5% steps keeps the bank small
    std::lock_guard<std::mutex> g(gM);
    auto& buf = gBank[kind * 1000 + p];
    if (buf.empty()) {
        buf.resize(kRate);
        buf.resize(size_t(render(kind, p / 20.0f, buf.data(), kRate)));
        if (buf.empty()) return;
    }
    if (gVoices.size() >= 24) gVoices.erase(gVoices.begin());
    gVoices.push_back({&buf, 0, std::clamp(volume, 0.0f, 1.0f)});
}
#endif

}  // namespace sfx
