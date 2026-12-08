#include "terminal.hpp"

#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <sys/ioctl.h>
#include <thread>
#include <unistd.h>

double nowSeconds() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

static void writeAll(const std::string& s) {
    const char* p = s.data();
    size_t left = s.size();
    while (left > 0) {
        ssize_t n = ::write(STDOUT_FILENO, p, left);
        if (n <= 0) {
            if (errno == EINTR || errno == EAGAIN) continue;
            return;
        }
        p += n;
        left -= size_t(n);
    }
}

Terminal::Terminal() {
    if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) return;
    if (tcgetattr(STDIN_FILENO, &saved_) != 0) return;
    termios raw = saved_;
    raw.c_iflag &= ~tcflag_t(BRKINT | ICRNL | INPCK | ISTRIP | IXON);
    raw.c_lflag &= ~tcflag_t(ECHO | ICANON | IEXTEN | ISIG);
    raw.c_cflag |= CS8;
    raw.c_cc[VMIN] = 0;
    raw.c_cc[VTIME] = 0;
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw);
    ok_ = true;

    // Alternate screen, hidden cursor.
    writeAll("\x1b[?1049h\x1b[?25l\x1b[2J");

    // Does the terminal speak the kitty keyboard protocol (real key releases)?
    // Ask for its flags, followed by a device-attributes query every terminal answers.
    writeAll("\x1b[?u\x1b[c");
    std::string resp;
    double end = nowSeconds() + 0.4;
    while (nowSeconds() < end) {
        char buf[256];
        ssize_t n = ::read(STDIN_FILENO, buf, sizeof buf);
        if (n > 0) resp.append(buf, size_t(n));
        // The device-attributes answer ends in 'c'; once it is in, we are done.
        size_t da = resp.find("\x1b[?");
        bool gotDA = false;
        while (da != std::string::npos) {
            size_t j = da + 3;
            while (j < resp.size() && (std::isdigit((unsigned char)resp[j]) || resp[j] == ';')) ++j;
            if (j < resp.size() && resp[j] == 'u') kitty_ = true;
            if (j < resp.size() && resp[j] == 'c') gotDA = true;
            da = resp.find("\x1b[?", da + 1);
        }
        if (gotDA) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
}

Terminal::~Terminal() {
    if (!ok_) return;
    if (kitty_ && gameKeys_) writeAll("\x1b[<u");
    writeAll("\x1b[0m\x1b[2J\x1b[H\x1b[?25h\x1b[?1049l");
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &saved_);
}

void Terminal::getSize(int& cols, int& rows) const {
    winsize ws{};
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0) {
        cols = ws.ws_col;
        rows = ws.ws_row;
    } else {
        cols = 80;
        rows = 24;
    }
}

void Terminal::setGameKeys(bool on) {
    if (on == gameKeys_) return;
    gameKeys_ = on;
    keys_.clear();
    // 1 = disambiguate, 2 = report press/repeat/release, 8 = all keys as escape codes
    if (kitty_) writeAll(on ? "\x1b[>11u" : "\x1b[<u");
}

std::vector<int> Terminal::poll() {
    std::vector<int> events;
    if (!ok_) return events;
    char buf[1024];
    for (;;) {
        ssize_t n = ::read(STDIN_FILENO, buf, sizeof buf);
        if (n <= 0) break;
        in_.append(buf, size_t(n));
    }
    parse(events, true);
    return events;
}

bool Terminal::held(int key) const {
    if (key < 0x110000) key = std::tolower(key);
    auto it = keys_.find(key);
    if (it == keys_.end() || !it->second.down) return false;
    if (preciseKeys()) return true;
    // Without release events, a key counts as held until its auto-repeat stops.
    // The first repeat comes after the keyboard's repeat delay (~0.5 s).
    double limit = it->second.repeated ? 0.12 : 0.55;
    return nowSeconds() - it->second.t < limit;
}

void Terminal::keyEvent(int key, int type, std::vector<int>& events) {
    // type: 0 legacy byte, 1 press, 2 repeat, 3 release
    int k = key < 0x110000 ? std::tolower(key) : key;
    KeyState& s = keys_[k];
    double t = nowSeconds();
    if (type == 3) { s.down = false; return; }
    if (type == 0) {
        s.repeated = s.down && (t - s.t) < 0.6;
        s.down = true;
        s.t = t;
    } else {
        s.down = true;
        s.t = t;
    }
    events.push_back(key);
}

static int csiKey(int code) {
    switch (code) {
        case 13: return KEY_ENTER;
        case 9: return KEY_TAB;
        case 27: return KEY_ESC;
        case 127: case 8: return KEY_BACKSPACE;
        default: return code;
    }
}

void Terminal::parse(std::vector<int>& events, bool flush) {
    size_t i = 0;
    while (i < in_.size()) {
        unsigned char c = (unsigned char)in_[i];
        if (c == 0x1b) {
            if (i + 1 >= in_.size()) {
                if (!flush) break;
                keyEvent(KEY_ESC, 0, events);
                ++i;
                continue;
            }
            char n = in_[i + 1];
            if (n == '[') {
                size_t j = i + 2;
                while (j < in_.size() && (unsigned char)in_[j] >= 0x30 && (unsigned char)in_[j] <= 0x3f) ++j;
                while (j < in_.size() && (unsigned char)in_[j] >= 0x20 && (unsigned char)in_[j] <= 0x2f) ++j;
                if (j >= in_.size()) break;  // incomplete; wait for more bytes
                char fin = in_[j];
                std::string params = in_.substr(i + 2, j - i - 2);
                i = j + 1;
                if (!params.empty() && (params[0] == '?' || params[0] == '>')) continue;  // replies
                // params: code[:alt];mods[:event]
                int code = 0, mods = 1, type = 1;
                bool hasCode = false;
                {
                    size_t semi = params.find(';');
                    std::string first = params.substr(0, semi);
                    if (!first.empty()) { code = std::atoi(first.c_str()); hasCode = true; }
                    if (semi != std::string::npos) {
                        std::string rest = params.substr(semi + 1);
                        mods = std::atoi(rest.c_str());
                        size_t colon = rest.find(':');
                        if (colon != std::string::npos) type = std::atoi(rest.c_str() + colon + 1);
                    }
                }
                bool kittyEvent = params.find(':') != std::string::npos || fin == 'u';
                int etype = kittyEvent ? type : 0;
                int key = -1;
                switch (fin) {
                    case 'A': key = KEY_UP; break;
                    case 'B': key = KEY_DOWN; break;
                    case 'C': key = KEY_RIGHT; break;
                    case 'D': key = KEY_LEFT; break;
                    case 'u':
                        if (hasCode) {
                            key = csiKey(code);
                            if (((mods - 1) & 4) && (code == 'c' || code == 'C')) key = KEY_CTRL_C;
                            if (code >= 57344 && code <= 57460) key = -1;  // keypad / modifier keys
                        }
                        break;
                    default: break;
                }
                if (key >= 0) keyEvent(key, etype, events);
                continue;
            }
            if (n == 'O') {
                if (i + 2 >= in_.size()) break;
                char f = in_[i + 2];
                i += 3;
                int key = f == 'A' ? KEY_UP : f == 'B' ? KEY_DOWN : f == 'C' ? KEY_RIGHT : f == 'D' ? KEY_LEFT : -1;
                if (key >= 0) keyEvent(key, 0, events);
                continue;
            }
            keyEvent(KEY_ESC, 0, events);
            ++i;
            continue;
        }
        ++i;
        if (c == '\r' || c == '\n') keyEvent(KEY_ENTER, 0, events);
        else if (c == '\t') keyEvent(KEY_TAB, 0, events);
        else if (c == 127 || c == 8) keyEvent(KEY_BACKSPACE, 0, events);
        else if (c == 3) keyEvent(KEY_CTRL_C, 0, events);
        else if (c >= 32 && c < 127) keyEvent(c, 0, events);
    }
    in_.erase(0, i);
}

std::string fitLine(const std::string& s, int cols) {
    std::string out;
    int vis = 0;
    for (size_t i = 0; i < s.size();) {
        unsigned char c = (unsigned char)s[i];
        if (c == 0x1b) {  // copy escape sequences whole
            size_t j = i + 1;
            if (j < s.size() && s[j] == '[') {
                ++j;
                while (j < s.size() && !((unsigned char)s[j] >= 0x40 && (unsigned char)s[j] <= 0x7e)) ++j;
            }
            out.append(s, i, j + 1 - i);
            i = j + 1;
            continue;
        }
        size_t len = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : 4;
        if (vis >= cols) { i += len; continue; }
        out.append(s, i, len);
        ++vis;
        i += len;
    }
    return out;
}

void Terminal::present(const Canvas& c, const std::vector<TextSpan>& overlay, const std::vector<std::string>& hud) {
    int cols, rows;
    getSize(cols, rows);
    int cellRows = (c.h + 1) / 2;

    // Overlay characters per cell
    std::vector<char> ch(size_t(c.w) * cellRows, 0);
    std::vector<RGB> fgc(size_t(c.w) * cellRows);
    for (const auto& s : overlay) {
        if (s.row < 0 || s.row >= cellRows) continue;
        for (size_t k = 0; k < s.text.size(); ++k) {
            int col = s.col + int(k);
            if (col < 0 || col >= c.w) continue;
            ch[size_t(s.row) * c.w + col] = s.text[k];
            fgc[size_t(s.row) * c.w + col] = s.fg;
        }
    }

    std::string o;
    o.reserve(size_t(c.w) * cellRows * 30 + 4096);
    o += "\x1b[H";
    char buf[64];
    for (int cy = 0; cy < cellRows; ++cy) {
        int lf = -1, lb = -1;  // last colours, packed
        for (int x = 0; x < c.w; ++x) {
            RGB top = c.get(x, cy * 2), bot = c.get(x, cy * 2 + 1);
            char t = ch[size_t(cy) * c.w + x];
            RGB fg = top, bg = bot;
            if (t && t != ' ') {
                fg = fgc[size_t(cy) * c.w + x];
                bg = scale(mix(top, bot, 0.5f), 0.35f);
            } else if (t == ' ') {
                bg = scale(mix(top, bot, 0.5f), 0.35f);
                fg = bg;
            }
            int pf = (fg.r << 16) | (fg.g << 8) | fg.b, pb = (bg.r << 16) | (bg.g << 8) | bg.b;
            if (pf != lf) { std::snprintf(buf, sizeof buf, "\x1b[38;2;%d;%d;%dm", fg.r, fg.g, fg.b); o += buf; lf = pf; }
            if (pb != lb) { std::snprintf(buf, sizeof buf, "\x1b[48;2;%d;%d;%dm", bg.r, bg.g, bg.b); o += buf; lb = pb; }
            if (t) o += t;
            else o += "\xE2\x96\x80";  // upper half block
        }
        o += "\x1b[0m\x1b[K\r\n";
    }
    for (const auto& line : hud) {
        o += fitLine(line, cols);
        o += "\x1b[0m\x1b[K\r\n";
    }
    // No newline after the last line, so the screen never scrolls.
    if (o.size() >= 2 && o.compare(o.size() - 2, 2, "\r\n") == 0) o.resize(o.size() - 2);
    o += "\x1b[J";
    writeAll(o);
}

void Terminal::out(const std::string& s) { writeAll(s); }
