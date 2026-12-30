#pragma once
// Animation clips, made in the Animator (the game's Blender-style editor).
//
// A clip is a set of channels (a joint's angle, the gun's position...), each
// with keyframes on a timeline. Between two keys the value follows the easing
// of the first one, as in Blender. A channel with no keys is left to the
// game's own animation.
//
// Clips are used three ways:
//  - an emote's body (the Emote maker's "Animate" button),
//  - a walk cycle (the Body maker's Walk page): the clip's length is one full
//    stride, two steps, played at the speed you move,
//  - a custom gun's Fire, Equip, Reload and Inspect animations.
//
// A clip is text (clipText). It is saved on your account and in the models
// folder as <hash>.clip, and recipes point at it with "@<hash>". In a game it
// travels like an imported model: the host asks for any clip it lacks.
#include <array>
#include <string>
#include <vector>

enum ClipChannel {
    // the body
    CH_LEAN, CH_SWAY, CH_TWIST, CH_HOP, CH_SPIN,
    // the head
    CH_NOD, CH_TURN, CH_TILT,
    // arms ([L] then [R]): swung forward/up, out to the side, elbow, hand open
    CH_RAISE_L, CH_OUT_L, CH_BEND_L, CH_HAND_L,
    CH_RAISE_R, CH_OUT_R, CH_BEND_R, CH_HAND_R,
    // legs: thigh swung forward, out to the side, knee, ankle
    CH_THIGH_L, CH_SPLAY_L, CH_KNEE_L, CH_ANKLE_L,
    CH_THIGH_R, CH_SPLAY_R, CH_KNEE_R, CH_ANKLE_R,
    // the gun, in the hands' aim frame (metres and radians), and its magazine
    CH_GUN_X, CH_GUN_Y, CH_GUN_Z, CH_GUN_PITCH, CH_GUN_YAW, CH_GUN_ROLL, CH_MAG,
    CH_COUNT
};

struct ChannelInfo {
    const char* name;
    float lo, hi, rest;  // the range, and the value standing still
    bool step;           // on/off (a hand open or closed): no blending
};
const ChannelInfo& channelInfo(int ch);

// The joints the Animator shows, with the channels each one turns.
enum ClipJoint { J_ROOT, J_BODY, J_HEAD, J_ARM_L, J_FORE_L, J_HAND_L, J_ARM_R, J_FORE_R, J_HAND_R,
                 J_THIGH_L, J_SHIN_L, J_FOOT_L, J_THIGH_R, J_SHIN_R, J_FOOT_R, J_GUN, J_MAG, J_COUNT };
struct JointInfo {
    const char* name;
    int ch[6];  // its channels (-1: none)
};
// Channels that move (metres) rather than turn (radians).
bool channelMoves(int ch);
const JointInfo& jointInfo(int j);

enum Ease { EASE_CONSTANT, EASE_LINEAR, EASE_SMOOTH, EASE_IN, EASE_OUT, EASE_BACK, EASE_BOUNCE, EASE_ELASTIC, EASE_COUNT };
inline const char* kEaseNames[EASE_COUNT] = {"Constant", "Linear", "Smooth", "Ease in", "Ease out", "Overshoot", "Bounce", "Elastic"};
float easeCurve(int ease, float u);  // 0..1 -> 0..1 (back and elastic go past)

struct Key {
    float t = 0;     // seconds
    float v = 0;
    int ease = EASE_SMOOTH;  // how it goes on to the next key
};

enum ClipKind { CLIP_EMOTE, CLIP_WALK, CLIP_GUN, CLIP_KINDS };

struct AnimClip {
    int kind = CLIP_EMOTE;
    float length = 2;   // seconds, 0.2 .. 10
    bool loop = true;
    std::array<std::vector<Key>, CH_COUNT> keys;  // sorted by time

    bool has(int ch) const { return !keys[size_t(ch)].empty(); }
    int keyCount() const;
    // The channel's value at time t (seconds; looped clips wrap around).
    float value(int ch, float t) const;
    // Adds a key, or replaces one at the same frame.
    void setKey(int ch, float t, float v, int ease = -1);
    bool removeKey(int ch, float t);
    int keyAt(int ch, float t) const;  // index of the key on this frame, or -1
    void sort();
};

constexpr float kClipFps = 30;      // keys snap to frames
constexpr int kMaxClipKeys = 600;
constexpr size_t kMaxClipText = 5000;
constexpr int kMaxAccountClips = 24;  // clips an account keeps

std::string clipText(const AnimClip& c);
bool parseClip(const std::string& text, AnimClip& c);  // false: not a clip, or broken
std::string clipHash(const std::string& text);         // 32 hex, like a model's

// Saved in the models folder as <hash>.clip (true if it is there now).
bool storeClip(const std::string& text, std::string& hash);
// The clip for a hash, loaded from the models folder and kept. nullptr until
// it is there; a missing one is remembered for missingClips().
const AnimClip* clipFor(const std::string& hash);
std::vector<std::string> missingClips();  // since the last call
void forgetClip(const std::string& hash);  // after it arrives, to load it again

// "@hash" references in a recipe, and an imported model's hash in a body.
std::vector<std::string> recipeAssets(const std::string& recipe);
