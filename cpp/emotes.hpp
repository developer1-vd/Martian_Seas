#pragma once
// Emotes: a short body animation with a face that lights up on the helmet visor.
// The number of an emote is also the number of its face.

enum Emote { EMOTE_NONE, EMOTE_WAVE, EMOTE_CHEER, EMOTE_LAUGH, EMOTE_DANCE, EMOTE_SALUTE, EMOTE_CRY, EMOTE_RAGE, EMOTE_LOVE, EMOTE_COUNT };

// Faces on the visor: one per emote, then two the game shows by itself.
enum Face { FACE_NONE, FACE_HAPPY, FACE_EXCITED, FACE_LAUGH, FACE_COOL, FACE_DETERMINED, FACE_SAD, FACE_ANGRY, FACE_LOVE,
            FACE_OUCH,  // just hit
            FACE_KO,    // knocked out
            FACE_COUNT };

struct EmoteInfo {
    const char* name;
    float time;  // seconds it plays
};

inline const EmoteInfo kEmotes[EMOTE_COUNT] = {
    {"", 0}, {"Wave", 2.6f}, {"Cheer", 3.0f}, {"Laugh", 3.0f}, {"Dance", 5.0f}, {"Salute", 2.6f}, {"Cry", 3.4f}, {"Rage", 3.0f}, {"Love", 3.2f},
};
