#pragma once
// Raw-mode terminal: keyboard input, and a pixel canvas drawn with 24-bit
// colour half-block characters (two pixels per character cell).
#include <cstdint>
#include <string>
#include <termios.h>
#include <unordered_map>
#include <vector>

struct RGB { uint8_t r = 0, g = 0, b = 0; };

inline uint8_t clamp8(float v) { return v < 0 ? 0 : v > 255 ? 255 : uint8_t(v); }
inline RGB rgb(float r, float g, float b) { return {clamp8(r), clamp8(g), clamp8(b)}; }
inline RGB mix(RGB a, RGB b, float t) {
    if (t <= 0) return a;
    if (t >= 1) return b;
    return rgb(a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t);
}
inline RGB scale(RGB a, float k) { return rgb(a.r * k, a.g * k, a.b * k); }
inline RGB add(RGB a, RGB b) { return rgb(a.r + b.r, a.g + b.g, a.b + b.b); }

// Special keys live above the Unicode range.
enum Key : int {
    KEY_UP = 0x110000, KEY_DOWN, KEY_LEFT, KEY_RIGHT,
    KEY_ENTER, KEY_ESC, KEY_TAB, KEY_BACKSPACE, KEY_CTRL_C
};

class Canvas {
public:
    int w = 0, h = 0;
    std::vector<RGB> px;
    void resize(int nw, int nh) { w = nw; h = nh; px.assign(size_t(w) * h, RGB{}); }
    RGB get(int x, int y) const { return (x < 0 || y < 0 || x >= w || y >= h) ? RGB{} : px[size_t(y) * w + x]; }
    void set(int x, int y, RGB c) { if (x >= 0 && y >= 0 && x < w && y < h) px[size_t(y) * w + x] = c; }
    void blend(int x, int y, RGB c, float a) { if (x >= 0 && y >= 0 && x < w && y < h) px[size_t(y) * w + x] = mix(px[size_t(y) * w + x], c, a); }
    void rect(int x0, int y0, int x1, int y1, RGB c) {
        for (int y = y0; y <= y1; ++y) for (int x = x0; x <= x1; ++x) set(x, y, c);
    }
};

// Text drawn on top of the picture, in character cells (row = pixel row / 2).
struct TextSpan { int row, col; std::string text; RGB fg; };

double nowSeconds();

class Terminal {
public:
    Terminal();
    ~Terminal();
    bool ok() const { return ok_; }
    void getSize(int& cols, int& rows) const;

    // Reads pending input. Returns key-press events (characters keep their case).
    std::vector<int> poll();
    // Is the key held down right now? Letters are matched case-insensitively.
    bool held(int key) const;
    // During gameplay, ask the terminal for key press/release events if it can
    // send them (kitty keyboard protocol). Otherwise key repeat is used.
    void setGameKeys(bool on);
    bool preciseKeys() const { return kitty_ && gameKeys_; }

    void present(const Canvas& c, const std::vector<TextSpan>& overlay, const std::vector<std::string>& hud);
    void out(const std::string& s);

private:
    struct KeyState { bool down = false; bool repeated = false; double t = 0; };
    std::unordered_map<int, KeyState> keys_;
    bool ok_ = false, kitty_ = false, gameKeys_ = false;
    std::string in_;
    termios saved_{};

    void parse(std::vector<int>& events, bool flush);
    void keyEvent(int key, int type, std::vector<int>& events);
};

// Truncate a string with ANSI colour codes to at most `cols` visible characters.
std::string fitLine(const std::string& s, int cols);
