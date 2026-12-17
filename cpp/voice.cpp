#include "voice.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>

#if !defined(__EMSCRIPTEN__)
#include "miniaudio.h"
#endif

namespace voice {

// ---------------------------------------------------------------------------
// IMA ADPCM. Each packet starts with the encoder's state, so packets stand on
// their own: a lost or late one costs 40 ms, nothing more.
// ---------------------------------------------------------------------------
namespace {

const int kSteps[89] = {7,     8,     9,     10,    11,    12,    13,    14,    16,    17,    19,    21,    23,    25,    28,
                        31,    34,    37,    41,    45,    50,    55,    60,    66,    73,    80,    88,    97,    107,   118,
                        130,   143,   157,   173,   190,   209,   230,   253,   279,   307,   337,   371,   408,   449,   494,
                        544,   598,   658,   724,   796,   876,   963,   1060,  1166,  1282,  1411,  1552,  1707,  1878,  2066,
                        2272,  2499,  2749,  3024,  3327,  3660,  4026,  4428,  4871,  5358,  5894,  6484,  7132,  7845,  8630,
                        9493,  10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};
const int kIndexStep[16] = {-1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8};

struct Adpcm {
    int pred = 0, index = 0;
    int decode(int nibble) {
        int step = kSteps[index];
        int diff = step >> 3;
        if (nibble & 4) diff += step;
        if (nibble & 2) diff += step >> 1;
        if (nibble & 1) diff += step >> 2;
        pred += (nibble & 8) ? -diff : diff;
        pred = std::clamp(pred, -32768, 32767);
        index = std::clamp(index + kIndexStep[nibble], 0, 88);
        return pred;
    }
    int encode(int sample) {
        int step = kSteps[index];
        int diff = sample - pred;
        int nibble = 0;
        if (diff < 0) { nibble = 8; diff = -diff; }
        if (diff >= step) { nibble |= 4; diff -= step; }
        if (diff >= step >> 1) { nibble |= 2; diff -= step >> 1; }
        if (diff >= step >> 2) nibble |= 1;
        decode(nibble);  // keep the same state the decoder will have
        return nibble;
    }
};

const char* kB64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

std::string toBase64(const std::vector<unsigned char>& in) {
    std::string out;
    size_t i = 0;
    for (; i + 2 < in.size(); i += 3) {
        unsigned v = in[i] << 16 | in[i + 1] << 8 | in[i + 2];
        out += kB64[v >> 18];
        out += kB64[(v >> 12) & 63];
        out += kB64[(v >> 6) & 63];
        out += kB64[v & 63];
    }
    if (i + 1 == in.size()) {
        unsigned v = in[i] << 16;
        out += kB64[v >> 18];
        out += kB64[(v >> 12) & 63];
        out += "==";
    } else if (i + 2 == in.size()) {
        unsigned v = in[i] << 16 | in[i + 1] << 8;
        out += kB64[v >> 18];
        out += kB64[(v >> 12) & 63];
        out += kB64[(v >> 6) & 63];
        out += '=';
    }
    return out;
}

bool fromBase64(const std::string& in, std::vector<unsigned char>& out) {
    out.clear();
    unsigned v = 0;
    int bits = 0;
    for (char c : in) {
        if (c == '=') break;
        const char* p = std::strchr(kB64, c);
        if (!p || !c) return false;
        v = (v << 6) | unsigned(p - kB64);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back((unsigned char)((v >> bits) & 0xFF));
        }
    }
    return true;
}

}  // namespace

std::string encodePacket(const short* samples, int count) {
    Adpcm st;
    st.pred = samples[0];
    std::vector<unsigned char> bytes = {(unsigned char)(st.pred & 0xFF), (unsigned char)((st.pred >> 8) & 0xFF), 0};
    // pick a starting step that suits the first samples, so the start is not muffled
    int peak = 0;
    for (int i = 1; i < std::min(count, 8); ++i) peak = std::max(peak, std::abs(samples[i] - samples[i - 1]));
    while (st.index < 88 && kSteps[st.index] < peak) ++st.index;
    bytes[2] = (unsigned char)st.index;
    for (int i = 1; i < count; i += 2) {
        int lo = st.encode(samples[i]);
        int hi = i + 1 < count ? st.encode(samples[i + 1]) : 0;
        bytes.push_back((unsigned char)(lo | hi << 4));
    }
    return toBase64(bytes);
}

bool decodePacket(const std::string& packet, std::vector<short>& out) {
    std::vector<unsigned char> bytes;
    if (packet.size() > 2000 || !fromBase64(packet, bytes) || bytes.size() < 3) return false;
    Adpcm st;
    st.pred = short(bytes[0] | bytes[1] << 8);
    st.index = std::min<int>(bytes[2], 88);
    out.clear();
    out.push_back(short(st.pred));
    for (size_t i = 3; i < bytes.size(); ++i) {
        out.push_back(short(st.decode(bytes[i] & 15)));
        out.push_back(short(st.decode(bytes[i] >> 4)));
    }
    if (int(out.size()) > kPacketSamples) out.resize(kPacketSamples);
    return true;
}

// ---------------------------------------------------------------------------
// Sound devices
// ---------------------------------------------------------------------------
namespace {

using Clock = std::chrono::steady_clock;

struct Speaker {
    std::deque<short> queue;
    bool buffering = true;  // waiting for enough sound to play smoothly
    Clock::time_point heard{};
};

std::mutex gM;
std::deque<short> gRecorded;
std::map<int, Speaker> gSpeakers;
std::atomic<bool> gTalking{false};
std::atomic<float> gLevel{0}, gVolume{1};
bool gRunning = false;

#if !defined(__EMSCRIPTEN__)
ma_context gContext;
ma_device gMic, gOut;
bool gHaveContext = false, gHaveMic = false, gHaveOut = false;

void onMic(ma_device*, void*, const void* input, ma_uint32 frames) {
    if (!gTalking || !input) return;
    const short* s = (const short*)input;
    int peak = 0;
    std::lock_guard<std::mutex> g(gM);
    for (ma_uint32 i = 0; i < frames; ++i) {
        gRecorded.push_back(s[i]);
        peak = std::max(peak, std::abs(int(s[i])));
    }
    while (gRecorded.size() > size_t(kRate)) gRecorded.pop_front();  // never more than a second behind
    gLevel = std::max(gLevel.load() * 0.9f, peak / 32768.0f);
}

void onOut(ma_device*, void* output, const void*, ma_uint32 frames) {
    short* out = (short*)output;
    std::vector<int> mix(frames, 0);
    {
        std::lock_guard<std::mutex> g(gM);
        for (auto& [id, sp] : gSpeakers) {
            (void)id;
            if (sp.buffering) {
                if (sp.queue.size() < size_t(kRate / 1000 * 80)) continue;  // 80 ms in hand before starting
                sp.buffering = false;
            }
            ma_uint32 n = std::min<ma_uint32>(frames, ma_uint32(sp.queue.size()));
            for (ma_uint32 i = 0; i < n; ++i) {
                mix[i] += sp.queue.front();
                sp.queue.pop_front();
            }
            if (sp.queue.empty()) sp.buffering = true;
        }
    }
    float vol = gVolume;
    for (ma_uint32 i = 0; i < frames; ++i) out[i] = short(std::clamp(int(mix[i] * vol), -32768, 32767));
}
#endif

}  // namespace

bool start(std::string& err) {
#if defined(__EMSCRIPTEN__)
    err = "voice chat is not available in the browser";
    return false;
#else
    if (gRunning) return true;
    // MARTIAN_SEAS_AUDIO_NULL=1: silent stand-in devices, for testing without sound hardware.
    ma_backend nullBackend[] = {ma_backend_null};
    bool useNull = std::getenv("MARTIAN_SEAS_AUDIO_NULL") != nullptr;
    if (ma_context_init(useNull ? nullBackend : nullptr, useNull ? 1 : 0, nullptr, &gContext) != MA_SUCCESS) {
        err = "no sound system";
        return false;
    }
    gHaveContext = true;
    ma_device_config out = ma_device_config_init(ma_device_type_playback);
    out.playback.format = ma_format_s16;
    out.playback.channels = 1;
    out.sampleRate = kRate;
    out.dataCallback = onOut;
    gHaveOut = ma_device_init(&gContext, &out, &gOut) == MA_SUCCESS && ma_device_start(&gOut) == MA_SUCCESS;
    ma_device_config mic = ma_device_config_init(ma_device_type_capture);
    mic.capture.format = ma_format_s16;
    mic.capture.channels = 1;
    mic.sampleRate = kRate;
    mic.dataCallback = onMic;
    gHaveMic = ma_device_init(&gContext, &mic, &gMic) == MA_SUCCESS && ma_device_start(&gMic) == MA_SUCCESS;
    if (!gHaveOut && !gHaveMic) {
        ma_context_uninit(&gContext);
        gHaveContext = false;
        err = "no microphone or speakers found";
        return false;
    }
    if (!gHaveMic) err = "no microphone found: you can hear others but not talk";
    else if (!gHaveOut) err = "no speakers found: you can talk but not hear others";
    gRunning = true;
    return true;
#endif
}

void stop() {
#if !defined(__EMSCRIPTEN__)
    if (gHaveMic) ma_device_uninit(&gMic);
    if (gHaveOut) ma_device_uninit(&gOut);
    if (gHaveContext) ma_context_uninit(&gContext);
    gHaveMic = gHaveOut = gHaveContext = false;
#endif
    gRunning = false;
    gTalking = false;
    std::lock_guard<std::mutex> g(gM);
    gRecorded.clear();
    gSpeakers.clear();
}

bool running() { return gRunning; }

void setTalking(bool on) {
    if (!on && gTalking) gLevel = 0;
    gTalking = on;
}
bool talking() { return gTalking; }
float micLevel() { return gLevel; }
void setVolume(float v) { gVolume = std::clamp(v, 0.0f, 2.0f); }

void takePackets(std::vector<std::string>& out) {
    std::vector<short> chunk(kPacketSamples);
    for (;;) {
        {
            std::lock_guard<std::mutex> g(gM);
            if (gRecorded.size() < size_t(kPacketSamples)) {
                if (!gTalking && !gRecorded.empty()) {  // let go of the key: send the last bit too
                    chunk.assign(gRecorded.begin(), gRecorded.end());
                    gRecorded.clear();
                    out.push_back(encodePacket(chunk.data(), int(chunk.size())));
                    chunk.resize(kPacketSamples);
                }
                return;
            }
            std::copy(gRecorded.begin(), gRecorded.begin() + kPacketSamples, chunk.begin());
            gRecorded.erase(gRecorded.begin(), gRecorded.begin() + kPacketSamples);
        }
        out.push_back(encodePacket(chunk.data(), kPacketSamples));
    }
}

void play(int speaker, const std::string& packet) {
    std::vector<short> pcm;
    if (!decodePacket(packet, pcm)) return;
    std::lock_guard<std::mutex> g(gM);
    Speaker& sp = gSpeakers[speaker];
    sp.queue.insert(sp.queue.end(), pcm.begin(), pcm.end());
    while (sp.queue.size() > size_t(kRate * 2 / 5)) sp.queue.pop_front();  // keep the delay under 0.4 s
    sp.heard = Clock::now();
}

bool speaking(int speaker) {
    std::lock_guard<std::mutex> g(gM);
    auto it = gSpeakers.find(speaker);
    return it != gSpeakers.end() && Clock::now() - it->second.heard < std::chrono::milliseconds(330);
}

}  // namespace voice
