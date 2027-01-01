// PROTECTED - the game's tamper check. See cpp/protected/README.md before changing anything here.
//
// At build time cmake/fingerprint.cmake hashes all of the game's code into a
// fingerprint and looks it up in signatures.txt. Here the owner's signature of
// that fingerprint is checked with the owner's public key (Ed25519). Change any
// code and the fingerprint changes, the signature no longer fits, and the game
// shows the "hacked copy" screen.

#include "protected/integrity.hpp"

#include <cctype>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "ms_fingerprint.hpp"  // made at build time

extern "C" {
#include "protected/tweetnacl.h"
// TweetNaCl wants random bytes only to make keys, which the game never does.
void randombytes(unsigned char*, unsigned long long) { std::abort(); }
}

namespace integrity {
namespace {

// The owner's public key. The private key that goes with it signs genuine
// builds, and is kept only as the GitHub Actions secret MARTIAN_SEAS_SIGNING_KEY.
const unsigned char kOwnerKey[32] = {
    0x61, 0x92, 0x1a, 0x45, 0x90, 0x0b, 0x95, 0xe5, 0x08, 0xe2, 0x10, 0xc1, 0x88, 0x78, 0x15, 0x3d,
    0xbd, 0xd4, 0xdc, 0x19, 0x62, 0x29, 0x66, 0x3b, 0x54, 0xa0, 0xd3, 0xa1, 0x36, 0x3d, 0xb3, 0x59};

// Online accounts (server usernames, lower case) that may turn on dev mode,
// besides the owner. Add names here; it changes the code, so it needs signing.
const std::vector<std::string> kDevelopers = {"developer"};
const std::vector<std::string> kTesters = {"tester"};
const std::vector<std::string> kAdmins = {"admin"};

int hexDigit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

bool check() {
    const std::string fp = MS_FINGERPRINT, sigHex = MS_SIGNATURE;
    if (sigHex.size() != 128 || fp.empty()) return false;
    std::vector<unsigned char> sm(64 + fp.size()), m(sm.size());
    for (size_t i = 0; i < 64; ++i) {
        int hi = hexDigit(sigHex[2 * i]), lo = hexDigit(sigHex[2 * i + 1]);
        if (hi < 0 || lo < 0) return false;
        sm[i] = (unsigned char)(hi * 16 + lo);
    }
    std::memcpy(sm.data() + 64, fp.data(), fp.size());
    unsigned long long mlen = 0;
    return crypto_sign_open(m.data(), &mlen, sm.data(), sm.size(), kOwnerKey) == 0;
}

std::string lower(std::string s) {
    for (auto& c : s) c = char(std::tolower((unsigned char)c));
    return s;
}

}  // namespace

bool genuine() {
    static const bool ok = check() && !std::getenv("MARTIAN_SEAS_PRETEND_MODIFIED");  // the variable: to see the screen
    return ok;
}

std::string shortFingerprint() { return std::string(MS_FINGERPRINT).substr(0, 16); }

std::string devRole(const std::string& onlineUsername, const std::string& ownerAccount) {
    std::string u = lower(onlineUsername);
    if (u.empty()) return "";
    if (!ownerAccount.empty() && u == lower(ownerAccount)) return "owner";
    for (auto* list : {&kDevelopers, &kTesters, &kAdmins})
        for (const auto& n : *list)
            if (u == lower(n)) return list == &kDevelopers ? "developer" : list == &kTesters ? "tester" : "admin";
    return "";
}

}  // namespace integrity
