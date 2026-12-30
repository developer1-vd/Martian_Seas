#pragma once
// Sound effects: gun shots, made by a small synthesizer (no sound files).
// Every gun has a sound of its own kind; a gun look (gunlook.hpp) can pick
// another, and its pitch. Silent in the browser demo for now.
namespace sfx {

bool start();  // false: no speakers (the game plays on silently)
void stop();
void setVolume(float v);  // 0..2
// kind: ShotSound (gunlook.hpp). volume 0..1, before the master volume.
void play(int kind, float pitch, float volume);
int gunSound(int gun);  // the sound a built-in gun makes

// The samples of a sound (22050 a second), for testing.
int render(int kind, float pitch, short* out, int max);

}  // namespace sfx
