#pragma once
// Emotes: a short body animation with an expression that lights up on the
// helmet visor. The number of an emote is also the number of its face.

enum Emote { EMOTE_NONE, EMOTE_LOOK, EMOTE_SERIOUS, EMOTE_HAPPY, EMOTE_MAD, EMOTE_SUS, EMOTE_GG, EMOTE_COOL,
            EMOTE_GOOFY, EMOTE_POINT, EMOTE_GOODGAME, EMOTE_VICTORY, EMOTE_LOSS, EMOTE_SLEEP,
            EMOTE_WAVE, EMOTE_HANDUP, EMOTE_OMG, EMOTE_TSPIN, EMOTE_GIGGLE, EMOTE_SHOCK, EMOTE_COUNT };

// Faces on the visor, one per emote.
enum Face { FACE_NONE, FACE_LOOK, FACE_SERIOUS, FACE_HAPPY, FACE_MAD, FACE_SUS, FACE_GG, FACE_COOL,
            FACE_GOOFY, FACE_POINT, FACE_GOODGAME, FACE_VICTORY, FACE_LOSS, FACE_SLEEP,
            FACE_WAVE, FACE_HANDUP, FACE_OMG, FACE_TSPIN, FACE_GIGGLE, FACE_SHOCK, FACE_COUNT };

struct EmoteInfo {
    const char* name;   // what it says (shown over your head while it plays)
    const char* label;  // short, for the wheel
    float time;         // seconds it plays
};

inline const EmoteInfo kEmotes[EMOTE_COUNT] = {
    {"", "", 0},
    {"Look both ways before crossing the road", "Look both ways", 3.6f},  // the starter emote
    {"Are you serious right now?", "Serious?", 3.0f},
    {"Happy", "Happy", 2.8f},
    {"Mad", "Mad", 3.0f},
    {"YOU ARE SUSSY", "Sus", 3.0f},
    {"GoodGame :)", "GG", 3.2f},
    {"Cool", "Cool", 5.0f},
    {"Goofy", "Goofy", 3.5f},
    {"Pointing", "Point", 3.0f},
    {"Good game", "Good game", 3.0f},
    {"Victory dance", "Victory", 4.5f},
    {"Loss dance", "Loss", 4.5f},
    {"Sleeping", "Sleep", 6.0f},
    {"Wave", "Wave", 2.8f},
    {"...", "Hand up", 4.0f},
    {"NO WAY OH MY GOD OH MY GOD", "OMG", 3.5f},
    {"T-Pose spin", "T-Pose", 6.0f},
    {"Giggle >:)", "Giggle", 3.2f},
    {"Shock", "Shock", 2.8f},
};
