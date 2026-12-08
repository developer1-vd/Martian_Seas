// Black hole behind a flag, with a calculator fallback.
//
//   BLACKHOLE = true  -> renders an animated black hole, plays it in the
//                        terminal and writes it to blackhole.gif
//   BLACKHOLE = false -> runs an interactive calculator
//
// Flip the flag below and rebuild.
//
// Build:  g++ -std=c++17 -O2 -o blackhole blackhole.cpp

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <random>
#include <stdexcept>
#include <string>
#include <thread>
#include <unistd.h>
#include <vector>

// ---- The flag -------------------------------------------------------------
static constexpr bool BLACKHOLE = true;

// ---------------------------------------------------------------------------
// Black hole renderer
// ---------------------------------------------------------------------------
// Each pixel is a disk/glow intensity plus a star brightness. Keeping these
// two numbers (rather than RGB) makes both terminal output and GIF palette
// mapping simple.
struct Pixel { float glow; float star; };

class BlackHole {
public:
    BlackHole(int w, int h) : w_(w), h_(h), stars_(w * h, 0.0f) {
        std::mt19937 rng(7);
        std::uniform_int_distribution<int> px(0, w * h - 1);
        std::uniform_real_distribution<float> b(0.3f, 1.0f);
        int count = w * h / 470 + 1;
        for (int i = 0; i < count; ++i) stars_[px(rng)] = b(rng);
    }

    std::vector<Pixel> frame(int f, int frames) const {
        std::vector<Pixel> out(w_ * h_);
        const float scale = std::min(w_, h_) / 320.0f;
        const float cx = w_ / 2.0f, cy = h_ / 2.0f;
        const float horizon = 46 * scale, diskIn = 58 * scale, diskOut = 150 * scale;
        const float phase = 2.0f * static_cast<float>(M_PI) * f / frames;

        for (int y = 0; y < h_; ++y) {
            for (int x = 0; x < w_; ++x) {
                float dx = x - cx, ry = y - cy;
                float dy = ry * 2.6f;                      // tilted disk
                float r = std::hypot(dx, dy);
                float th = std::atan2(dy, dx);
                float rr = std::hypot(dx, ry);
                Pixel& p = out[y * w_ + x];

                if (rr < horizon) { p = {0, 0}; continue; }  // event horizon

                float swirl = 0.5f + 0.5f * std::sin(6 * th - 0.08f / scale * r + 3 * phase);
                swirl = swirl * swirl * swirl;
                float radial = std::clamp((r - diskIn) / (12 * scale), 0.0f, 1.0f) *
                               std::clamp((diskOut - r) / (60 * scale), 0.0f, 1.0f);
                float disk = radial * (0.35f + 0.65f * swirl) * (1.4f - r / diskOut);
                disk *= 0.6f + 0.4f * std::cos(th + static_cast<float>(M_PI));  // Doppler

                float d = rr - horizon - 4 * scale;
                float ring = std::exp(-(d * d) / (10 * scale * scale)) *
                             (0.8f + 0.2f * std::sin(phase * 2));
                float e = rr - horizon;
                float halo = std::exp(-(e * e) / (900 * scale * scale)) * 0.35f;

                p.glow = std::clamp(disk + ring + halo, 0.0f, 1.6f);
                p.star = stars_[y * w_ + x];
            }
        }
        return out;
    }

    static void toRGB(const Pixel& p, uint8_t& r, uint8_t& g, uint8_t& b) {
        auto c = [](float v) { return static_cast<uint8_t>(std::clamp(v, 0.0f, 255.0f)); };
        float s = p.star;
        r = c(std::max(p.glow * 255.0f, s * 220));
        g = c(std::max(p.glow * 255.0f * 0.62f, s * 220));
        b = c(p.glow * 255.0f * 0.25f + s * 200);
    }

    int width() const { return w_; }
    int height() const { return h_; }

private:
    int w_, h_;
    std::vector<float> stars_;
};

// ---------------------------------------------------------------------------
// Minimal animated GIF writer (global 256-colour palette, LZW compression)
// ---------------------------------------------------------------------------
class GifWriter {
public:
    // Palette: 0..191 = glow ramp, 192..255 = star greys.
    static constexpr int kRamp = 192, kGrey = 64;

    GifWriter(const std::string& path, int w, int h, int delayCs)
        : f_(std::fopen(path.c_str(), "wb")), w_(w), h_(h), delay_(delayCs) {
        if (!f_) throw std::runtime_error("cannot open " + path);
        std::fwrite("GIF89a", 1, 6, f_);
        put16(w); put16(h);
        std::fputc(0xF7, f_);  // global colour table, 8 bits/colour, 256 entries
        std::fputc(0, f_); std::fputc(0, f_);
        for (int i = 0; i < 256; ++i) {
            Pixel p = i < kRamp ? Pixel{1.6f * i / (kRamp - 1), 0}
                                : Pixel{0, float(i - kRamp) / (kGrey - 1)};
            uint8_t r, g, b;
            BlackHole::toRGB(p, r, g, b);
            std::fputc(r, f_); std::fputc(g, f_); std::fputc(b, f_);
        }
        // Netscape extension: loop forever
        const uint8_t loop[] = {0x21, 0xFF, 0x0B, 'N','E','T','S','C','A','P','E','2','.','0',
                                0x03, 0x01, 0x00, 0x00, 0x00};
        std::fwrite(loop, 1, sizeof loop, f_);
    }
    ~GifWriter() { if (f_) { std::fputc(0x3B, f_); std::fclose(f_); } }

    static uint8_t index(const Pixel& p) {
        if (p.star * 220 > p.glow * 255) return uint8_t(kRamp + std::lround(p.star * (kGrey - 1)));
        return uint8_t(std::lround(std::clamp(p.glow / 1.6f, 0.0f, 1.0f) * (kRamp - 1)));
    }

    void addFrame(const std::vector<Pixel>& px) {
        const uint8_t gce[] = {0x21, 0xF9, 0x04, 0x00, uint8_t(delay_ & 0xFF),
                               uint8_t(delay_ >> 8), 0x00, 0x00};
        std::fwrite(gce, 1, sizeof gce, f_);
        std::fputc(0x2C, f_);
        put16(0); put16(0); put16(w_); put16(h_);
        std::fputc(0, f_);  // no local colour table, not interlaced

        std::vector<uint8_t> idx(px.size());
        for (size_t i = 0; i < px.size(); ++i) idx[i] = index(px[i]);
        lzw(idx);
    }

private:
    void put16(int v) { std::fputc(v & 0xFF, f_); std::fputc((v >> 8) & 0xFF, f_); }

    void lzw(const std::vector<uint8_t>& data) {
        const int minCode = 8, clear = 256, eoi = 257;
        std::fputc(minCode, f_);

        std::vector<uint8_t> bytes;
        uint32_t bitBuf = 0; int bitCount = 0;
        int codeSize = minCode + 1;
        auto emit = [&](int code) {
            bitBuf |= uint32_t(code) << bitCount;
            bitCount += codeSize;
            while (bitCount >= 8) { bytes.push_back(bitBuf & 0xFF); bitBuf >>= 8; bitCount -= 8; }
        };

        // Dictionary as a trie: child[code * 256 + byte] -> code (0 = none)
        std::vector<uint16_t> child(4096 * 256, 0);
        int next = eoi + 1;
        emit(clear);
        int cur = data[0];
        for (size_t i = 1; i < data.size(); ++i) {
            uint8_t k = data[i];
            uint16_t c = child[cur * 256 + k];
            if (c) { cur = c; continue; }
            emit(cur);
            if (next < 4096) {
                child[cur * 256 + k] = uint16_t(next++);
                if (next > (1 << codeSize) && codeSize < 12) ++codeSize;
            } else {
                emit(clear);
                std::fill(child.begin(), child.end(), 0);
                next = eoi + 1;
                codeSize = minCode + 1;
            }
            cur = k;
        }
        emit(cur);
        emit(eoi);
        if (bitCount > 0) bytes.push_back(bitBuf & 0xFF);

        for (size_t i = 0; i < bytes.size(); i += 255) {
            size_t n = std::min<size_t>(255, bytes.size() - i);
            std::fputc(int(n), f_);
            std::fwrite(bytes.data() + i, 1, n, f_);
        }
        std::fputc(0, f_);
    }

    std::FILE* f_;
    int w_, h_, delay_;
};

// ---------------------------------------------------------------------------
// Terminal playback (24-bit colour, two pixels per cell using '▀')
// ---------------------------------------------------------------------------
static void playInTerminal(int frames, int loops, int delayMs) {
    const int cols = 80, rows = 32;                 // 80x64 "pixels"
    BlackHole bh(cols, rows * 2);
    std::vector<std::string> rendered;
    for (int f = 0; f < frames; ++f) {
        auto px = bh.frame(f, frames);
        std::string s = "\x1b[H";
        char buf[64];
        for (int y = 0; y < rows * 2; y += 2) {
            for (int x = 0; x < cols; ++x) {
                uint8_t r1, g1, b1, r2, g2, b2;
                BlackHole::toRGB(px[y * cols + x], r1, g1, b1);
                BlackHole::toRGB(px[(y + 1) * cols + x], r2, g2, b2);
                std::snprintf(buf, sizeof buf, "\x1b[38;2;%d;%d;%dm\x1b[48;2;%d;%d;%dm\xE2\x96\x80",
                              r1, g1, b1, r2, g2, b2);
                s += buf;
            }
            s += "\x1b[0m\n";
        }
        rendered.push_back(std::move(s));
    }
    std::cout << "\x1b[2J\x1b[?25l";
    for (int l = 0; l < loops; ++l)
        for (auto& fr : rendered) {
            std::cout << fr << std::flush;
            std::this_thread::sleep_for(std::chrono::milliseconds(delayMs));
        }
    std::cout << "\x1b[?25h";
}

static int runBlackHole(bool play) {
    const int size = 320, frames = 40, delayCs = 5;
    BlackHole bh(size, size);
    {
        GifWriter gif("blackhole.gif", size, size, delayCs);
        for (int f = 0; f < frames; ++f) gif.addFrame(bh.frame(f, frames));
    }
    if (play) playInTerminal(frames, 3, delayCs * 10);
    std::cout << "Wrote blackhole.gif (" << frames << " frames, " << size << "x" << size << ")\n";
    return 0;
}

// ---------------------------------------------------------------------------
// Calculator: + - * / % (percent), parentheses, unary minus
// ---------------------------------------------------------------------------
class Calc {
public:
    explicit Calc(std::string s) : s_(std::move(s)) {}
    double eval() {
        double v = expr();
        skip();
        if (i_ != s_.size()) throw std::runtime_error("unexpected '" + std::string(1, s_[i_]) + "'");
        return v;
    }

private:
    void skip() { while (i_ < s_.size() && std::isspace(static_cast<unsigned char>(s_[i_]))) ++i_; }
    bool eat(char c) { skip(); if (i_ < s_.size() && s_[i_] == c) { ++i_; return true; } return false; }

    double expr() {
        double v = term();
        for (;;) {
            if (eat('+')) v += term();
            else if (eat('-')) v -= term();
            else return v;
        }
    }
    double term() {
        double v = factor();
        for (;;) {
            if (eat('*')) v *= factor();
            else if (eat('/')) {
                double d = factor();
                if (d == 0) throw std::runtime_error("division by zero");
                v /= d;
            } else return v;
        }
    }
    double factor() {
        if (eat('-')) return -factor();
        if (eat('+')) return factor();
        double v;
        if (eat('(')) {
            v = expr();
            if (!eat(')')) throw std::runtime_error("missing ')'");
        } else {
            skip();
            size_t start = i_;
            while (i_ < s_.size() && (std::isdigit(static_cast<unsigned char>(s_[i_])) || s_[i_] == '.')) ++i_;
            if (start == i_) throw std::runtime_error("expected a number");
            v = std::stod(s_.substr(start, i_ - start));
        }
        while (eat('%')) v /= 100;
        return v;
    }

    std::string s_;
    size_t i_ = 0;
};

static int runCalculator() {
    std::cout << "Calculator (blackhole flag is off). Enter an expression, or 'q' to quit.\n";
    std::string line;
    while (std::cout << "> " << std::flush, std::getline(std::cin, line)) {
        if (line == "q" || line == "quit" || line == "exit") break;
        if (line.find_first_not_of(" \t") == std::string::npos) continue;
        try {
            double v = Calc(line).eval();
            double rounded = std::round(v * 1e10) / 1e10;
            char buf[64];
            std::snprintf(buf, sizeof buf, "%.10g", rounded);
            std::cout << buf << "\n";
        } catch (const std::exception& e) {
            std::cout << "Error: " << e.what() << "\n";
        }
    }
    return 0;
}

int main() {
    if constexpr (BLACKHOLE) return runBlackHole(isatty(STDOUT_FILENO));
    else return runCalculator();
}
