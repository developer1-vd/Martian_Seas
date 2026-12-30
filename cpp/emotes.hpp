#pragma once
// Emotes are made by the players themselves, in the Emote maker (Shop >
// Emotes). An emote is up to four poses the body moves through in a loop, a
// spin, dancing feet, what it says over your head, and a face you draw dot by
// dot on the helmet visor (two pictures that take turns, for blinking or
// talking).
//
// Like a Workshop item, an emote is a short recipe on one line (no spaces). An
// account keeps eight of them; a game gets them when you join, so the host and
// everyone else see your emotes exactly as you made them.
#include <array>
#include <bitset>
#include <cstdint>
#include <string>
#include <vector>

constexpr int kMaxEmotes = 8;  // emote slots per account (1 to 8 in Input::emote)
constexpr int kMaxPoses = 4;
constexpr int kFaceW = 15, kFaceH = 9;  // the visor's dots, across and up
using FaceDots = std::bitset<kFaceW * kFaceH>;  // bit y * kFaceW + x, x from the left as you look at it, y from the top

// One pose. Arms: [0] the left arm, [1] the right.
struct EmotePose {
    float raise[2] = {0.05f, 0.05f};  // the arm swung forward and up: 0 down at the side .. 3.1 straight up
    float out[2] = {0.12f, 0.12f};    // the arm out to the side: 0 against the body .. 1.6 straight out
    float bend[2] = {0.2f, 0.2f};     // the elbow: 0 straight .. 2.4 folded
    bool open[2] = {false, false};    // open hand
    float turn = 0;    // head left (-) or right (+), -1 .. 1
    float nod = 0;     // head down (-) or up (+), -0.6 .. 0.6
    float tilt = 0;    // head on one side, -0.4 .. 0.4
    float lean = 0;    // body forward (+) or back (-), -0.5 .. 0.6
    float sway = 0;    // body to the side, -0.35 .. 0.35
    float twist = 0;   // shoulders turned, -0.6 .. 0.6
    float crouch = 0;  // knees bent, 0 .. 1
    float hop = 0;     // off the ground, 0 .. 0.5 m
};

struct CustomEmote {
    std::string text = "My emote";  // shown over your head while it plays
    std::vector<EmotePose> poses = std::vector<EmotePose>(1);
    float beat = 0.5f;    // seconds from one pose to the next, 0.1 .. 2
    float length = 3;     // seconds it plays, 1 .. 10
    float spin = 0;       // turns a second, -2 .. 2
    bool dance = false;   // feet stepping in time
    unsigned char color[3] = {140, 235, 255};  // the face's light
    FaceDots face[2];     // the second is used when twoFaces
    bool twoFaces = false;
    std::string clip;     // made in the Animator: the clip's hash (clip.hpp) plays instead of the poses
};

std::string encodeEmote(const CustomEmote& e);
bool decodeEmote(const std::string& recipe, CustomEmote& e);  // false: not an emote, or broken
// A decoded emote for a recipe, kept for reuse (nullptr: none or broken).
const CustomEmote* emoteFor(const std::string& recipe);

// The pose at this moment, blended smoothly from one pose to the next.
EmotePose emotePoseAt(const CustomEmote& e, float age);
// Which face shows at this moment (0 or 1).
int emoteFaceAt(const CustomEmote& e, float age);

// The old emotes' shop ids and prices: bought before players made their own,
// and paid back once (see Profile::refundOldEmotes and the server's check).
struct OldEmote { const char* id; int price; };
inline const OldEmote kOldEmotes[] = {
    {"emote_serious", 200}, {"emote_happy", 150}, {"emote_mad", 150}, {"emote_sus", 250}, {"emote_gg", 200},
    {"emote_cool", 300}, {"emote_goofy", 250}, {"emote_point", 150}, {"emote_goodgame", 200}, {"emote_victory", 400},
    {"emote_loss", 300}, {"emote_sleep", 250}, {"emote_wave", 150}, {"emote_handup", 200}, {"emote_omg", 350},
    {"emote_tspin", 500}, {"emote_giggle", 250}, {"emote_shock", 200},
};
constexpr const char* kEmoteRefundMark = "refund:emotes";  // in "owned" once paid back
