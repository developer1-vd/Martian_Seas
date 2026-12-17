#include "censor.hpp"

#include <fstream>
#include <mutex>
#include <vector>

#include "accounts.hpp"

namespace {

// The built-in list. Kept to words that are offensive in any context, so normal
// chat ("assist", "Scunthorpe", "class") is not caught.
const char* const kBuiltIn[] = {
    // English
    "*fuck*", "shit*", "bullshit*", "dipshit*", "horseshit*", "cunt*", "*bitch*", "*nigger*", "*nigga*", "*faggot*", "*whore*", "*motherf*",
    "ass", "asshole*", "arsehole*", "dickhead*", "cock", "cocksucker*", "pussy", "slut*", "fag", "bastard*",
    "retard*", "twat*", "wank*", "prick", "piss", "pissed", "douche*", "dildo*", "porn*", "rape", "rapist*", "kys",
    "chink*", "spic", "kike*", "tranny*", "jizz*", "cum", "boob*", "tits", "titties", "hentai*", "nazi*",
    "kill yourself", "kill urself", "go die", "heil hitler",
    // Spanish
    "puta*", "puto*", "mierda*", "cabron*", "joder", "pendejo*", "maricon*", "gilipollas", "chinga*", "verga*",
    // French
    "putain*", "merde*", "connard*", "connasse*", "salope*", "encule*", "pute", "nique", "batard*", "pd",
    // German
    "*scheiss*", "fotze*", "arschloch*", "hurensohn*", "wichser*", "schlampe*", "missgeburt*", "spast*",
    // Portuguese
    "caralho*", "porra", "foda*", "fodase", "viado*", "buceta*", "merda*", "cuzao*", "arrombado*",
    // Russian
    "*хуй*", "*хуе*", "*хуя*", "*пизд*", "бля", "бляд*", "блять*", "*ебан*", "*ебат*", "*ебал*", "*уеб*", "сука",
    "суки", "мудак*", "*пидор*", "*пидар*", "гандон*", "шлюх*",
};

struct Entry {
    enum Kind { Word, Prefix, Contains, Phrase } kind;
    std::string text;      // normalized
    std::string squeezed;  // with repeated letters made single
};

// ---- text helpers ----------------------------------------------------------
std::vector<unsigned> decode(const std::string& s) {
    std::vector<unsigned> out;
    for (size_t i = 0; i < s.size();) {
        unsigned char c = (unsigned char)s[i];
        unsigned cp = c;
        int extra = 0;
        if (c >= 0xF0) { cp = c & 0x07; extra = 3; }
        else if (c >= 0xE0) { cp = c & 0x0F; extra = 2; }
        else if (c >= 0xC0) { cp = c & 0x1F; extra = 1; }
        ++i;
        for (int k = 0; k < extra && i < s.size(); ++k, ++i) cp = (cp << 6) | ((unsigned char)s[i] & 0x3F);
        out.push_back(cp);
    }
    return out;
}

void encode(std::string& out, unsigned cp) {
    if (cp < 0x80) {
        out += char(cp);
    } else if (cp < 0x800) {
        out += char(0xC0 | (cp >> 6));
        out += char(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += char(0xE0 | (cp >> 12));
        out += char(0x80 | ((cp >> 6) & 0x3F));
        out += char(0x80 | (cp & 0x3F));
    } else {
        out += char(0xF0 | (cp >> 18));
        out += char(0x80 | ((cp >> 12) & 0x3F));
        out += char(0x80 | ((cp >> 6) & 0x3F));
        out += char(0x80 | (cp & 0x3F));
    }
}

bool isLetter(unsigned cp) {
    return (cp >= 'a' && cp <= 'z') || (cp >= 'A' && cp <= 'Z') || (cp >= 0xC0 && cp <= 0x24F && cp != 0xD7 && cp != 0xF7) ||
           (cp >= 0x400 && cp <= 0x4FF);
}
bool isLeet(unsigned cp) { return (cp >= '0' && cp <= '9') || cp == '@' || cp == '$' || cp == '!' || cp == '|' || cp == '+'; }

// One letter, evened out: lower case, no accent, ß -> ss, ё -> е. Empty: not a letter.
std::string fold(unsigned cp, bool leet) {
    if (cp >= 'A' && cp <= 'Z') cp += 32;
    if (cp >= 0x410 && cp <= 0x42F) cp += 32;      // Cyrillic capitals
    if (cp == 0x401 || cp == 0x451) cp = 0x435;    // Ё ё -> е
    if (cp == 0xDF) return "ss";
    if (cp >= 0xC0 && cp <= 0xFF) {
        static const char* latin1 = "aaaaaaaceeeeiiiidnooooo*ouuuuyts" "aaaaaaaceeeeiiiidnooooo/ouuuuyty";
        if (cp >= 0xE0) cp -= 0x20;
        char c = latin1[cp - 0xC0];
        if (c == '*' || c == '/') return "";
        return std::string(1, c);
    }
    if (cp >= 0x100 && cp <= 0x17F) {  // Latin Extended-A: mostly a letter with a mark
        static const char* extA = "aaaaaaccccccccddddeeeeeeeeeegggggggghhhhiiiiiiiiiijjjjkkklllllllllllnnnnnnnnnooooooooorrrrrrssssssssttttttuuuuuuuuuuuuwwyyyzzzzzzs";
        return std::string(1, extA[cp - 0x100]);
    }
    if (leet) {
        switch (cp) {
            case '0': return "o";
            case '1': case '!': case '|': return "i";
            case '2': return "z";
            case '3': return "e";
            case '4': case '@': return "a";
            case '5': case '$': return "s";
            case '6': return "g";
            case '7': case '+': return "t";
            case '8': return "b";
            case '9': return "g";
        }
    }
    if ((cp >= 'a' && cp <= 'z') || (cp >= 0x430 && cp <= 0x44F)) {
        std::string s;
        encode(s, cp);
        return s;
    }
    return "";
}

std::string squeeze(const std::string& s) {
    std::vector<unsigned> cps = decode(s);
    std::string out;
    unsigned last = 0;
    for (unsigned cp : cps) {
        if (cp == last) continue;
        encode(out, cp);
        last = cp;
    }
    return out;
}

size_t letters(const std::string& s) { return decode(s).size(); }

bool stretched(const std::string& s) {
    std::vector<unsigned> cps = decode(s);
    for (size_t i = 2; i < cps.size(); ++i)
        if (cps[i] == cps[i - 1] && cps[i] == cps[i - 2]) return true;
    return false;
}

// A word's range without "!", "|" or "+" at its end: "nice!" is "nice" and a "!".
size_t trimEnd(const std::vector<unsigned>& cps, size_t from, size_t to) {
    while (to > from + 1 && (cps[to - 1] == '!' || cps[to - 1] == '|' || cps[to - 1] == '+')) --to;
    return to;
}

std::string normalizeWord(const std::vector<unsigned>& cps, size_t from, size_t to) {
    bool anyLetter = false;
    for (size_t i = from; i < to; ++i) if (isLetter(cps[i])) anyLetter = true;
    std::string out;
    for (size_t i = from; i < to; ++i) out += fold(cps[i], anyLetter);  // "1337" alone stays a number
    return out;
}

Entry makeEntry(std::string line) {
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
    while (!line.empty() && line[0] == ' ') line.erase(0, 1);
    Entry e{Entry::Word, "", ""};
    bool front = !line.empty() && line[0] == '*', back = !line.empty() && line.back() == '*';
    if (front) line.erase(0, 1);
    if (back && !line.empty()) line.pop_back();
    if (line.find(' ') != std::string::npos) e.kind = Entry::Phrase;
    else if (front && back) e.kind = Entry::Contains;
    else if (back) e.kind = Entry::Prefix;
    std::vector<unsigned> cps = decode(line);
    if (e.kind == Entry::Phrase) {
        std::string norm;
        size_t i = 0;
        while (i < cps.size()) {
            while (i < cps.size() && cps[i] == ' ') ++i;
            size_t j = i;
            while (j < cps.size() && cps[j] != ' ') ++j;
            if (j > i) norm += (norm.empty() ? "" : " ") + normalizeWord(cps, i, j);
            i = j;
        }
        e.text = norm;
    } else {
        e.text = normalizeWord(cps, 0, cps.size());
    }
    e.squeezed = squeeze(e.text);
    return e;
}

std::mutex gM;
std::vector<Entry> gEntries;
bool gLoaded = false;

void load() {
    gEntries.clear();
    for (const char* w : kBuiltIn) gEntries.push_back(makeEntry(w));
    std::ifstream in(dataDir() + "/blocked_words.txt");
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        Entry e = makeEntry(line);
        if (!e.text.empty()) gEntries.push_back(e);
    }
    gLoaded = true;
}

const std::vector<Entry>& entries() {
    if (!gLoaded) load();
    return gEntries;
}

bool endsWithForm(const std::string& word, const std::string& root) {
    if (word == root) return true;
    if (word.compare(0, root.size(), root) != 0) return false;
    std::string rest = word.substr(root.size());
    return rest == "s" || rest == "es" || rest == "ing" || rest == "in" || rest == "ed" || rest == "er" || rest == "ers" || rest == "y";
}

bool wordMatches(const std::string& word, const Entry& e, bool forName) {
    if (word.empty() || e.text.empty()) return false;
    auto test = [&](const std::string& w, const std::string& t) {
        switch (e.kind) {
            case Entry::Word: return endsWithForm(w, t);
            case Entry::Prefix: return w.compare(0, t.size(), t) == 0;
            case Entry::Contains: return w.find(t) != std::string::npos;
            case Entry::Phrase: return false;
        }
        return false;
    };
    if (test(word, e.text)) return true;
    // Stretched letters ("fuuuck"): compare with repeats made single. Only for a
    // letter written three or more times, and long words, so ordinary words with a
    // double letter ("shiitake", "ass" -> "as") are left alone.
    if (letters(e.squeezed) >= 4 && stretched(word) && test(squeeze(word), e.squeezed)) return true;
    // In names words run together ("xXbadwordXx"), so look inside for longer words.
    if (forName && letters(e.text) >= 4 && word.find(e.text) != std::string::npos) return true;
    return false;
}

bool blocked(const std::string& word, bool forName) {
    for (auto& e : entries())
        if (e.kind != Entry::Phrase && wordMatches(word, e, forName)) return true;
    return false;
}

struct Token {
    size_t from, to;  // code point range in the text
    std::string norm;
};

}  // namespace

void reloadBlockedWords() {
    std::lock_guard<std::mutex> g(gM);
    load();
}

std::string censorText(const std::string& text) {
    std::lock_guard<std::mutex> g(gM);
    std::vector<unsigned> cps = decode(text);
    std::vector<bool> hide(cps.size(), false);
    std::vector<bool> link(cps.size(), false);

    // Words: runs of letters and look-alike symbols.
    std::vector<Token> words;
    for (size_t i = 0; i < cps.size();) {
        if (!isLetter(cps[i]) && !isLeet(cps[i])) { ++i; continue; }
        size_t j = i;
        while (j < cps.size() && (isLetter(cps[j]) || isLeet(cps[j]))) ++j;
        // web links: hide the whole thing, up to the next space
        std::string lower = normalizeWord(cps, i, j);
        bool isLink = false;
        if ((lower == "http" || lower == "https") && j + 2 < cps.size() && cps[j] == ':' && cps[j + 1] == '/') isLink = true;
        if (lower == "www" && j < cps.size() && cps[j] == '.') isLink = true;
        if (isLink) {
            size_t k = i;
            while (k < cps.size() && cps[k] != ' ') link[k++] = true;
            i = k;
            continue;
        }
        size_t end = trimEnd(cps, i, j);
        words.push_back({i, end, normalizeWord(cps, i, end)});
        i = j;
    }
    for (auto& t : words)
        if (blocked(t.norm, false))
            for (size_t k = t.from; k < t.to; ++k) hide[k] = true;

    // Spaced-out letters: "f u c k", "s.h.i.t"
    for (size_t a = 0; a < words.size();) {
        size_t b = a;
        std::string joined;
        while (b < words.size() && letters(words[b].norm) == 1) joined += words[b++].norm;
        if (b - a >= 3) {
            bool bad = false;
            for (auto& e : entries())
                if (e.kind != Entry::Phrase && (wordMatches(joined, e, false) || (letters(e.text) >= 4 && joined.find(e.text) != std::string::npos)))
                    bad = true;
            if (bad)
                for (size_t k = words[a].from; k < words[b - 1].to; ++k)
                    if (isLetter(cps[k]) || isLeet(cps[k])) hide[k] = true;
        }
        a = b > a ? b : a + 1;
    }

    // Phrases ("kill yourself"): whole words in a row.
    for (auto& e : entries()) {
        if (e.kind != Entry::Phrase) continue;
        std::vector<std::string> parts;
        size_t p = 0;
        while (p <= e.text.size()) {
            size_t q = e.text.find(' ', p);
            if (q == std::string::npos) q = e.text.size();
            parts.push_back(e.text.substr(p, q - p));
            p = q + 1;
        }
        for (size_t a = 0; a + parts.size() <= words.size(); ++a) {
            bool all = true;
            for (size_t k = 0; k < parts.size() && all; ++k) {
                const std::string& w = words[a + k].norm;
                all = w == parts[k] || (stretched(w) && squeeze(w) == squeeze(parts[k]));
            }
            if (all)
                for (size_t k = words[a].from; k < words[a + parts.size() - 1].to; ++k)
                    if (isLetter(cps[k]) || isLeet(cps[k])) hide[k] = true;
        }
    }

    std::string out;
    for (size_t i = 0; i < cps.size(); ++i) {
        if (link[i]) {
            if (i == 0 || !link[i - 1]) out += "[link]";
            continue;
        }
        if (hide[i]) out += '*';
        else encode(out, cps[i]);
    }
    return out;
}

bool nameAllowed(const std::string& name) {
    std::lock_guard<std::mutex> g(gM);
    std::vector<unsigned> cps = decode(name);
    // the whole name with separators taken out, then each part on its own
    std::vector<unsigned> joined;
    for (unsigned cp : cps) if (isLetter(cp) || isLeet(cp)) joined.push_back(cp);
    if (blocked(normalizeWord(joined, 0, joined.size()), true)) return false;
    for (size_t i = 0; i < cps.size();) {
        if (!isLetter(cps[i]) && !isLeet(cps[i])) { ++i; continue; }
        size_t j = i;
        while (j < cps.size() && (isLetter(cps[j]) || isLeet(cps[j]))) ++j;
        if (blocked(normalizeWord(cps, i, j), true)) return false;
        i = j;
    }
    return true;
}
