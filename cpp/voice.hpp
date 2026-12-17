#pragma once
// Push-to-talk voice chat. The microphone is read at 16 kHz mono, squeezed with
// IMA ADPCM (4 bits a sample, about 8 KB a second) into 40 ms packets, and sent
// as text through the game's connection; the host passes each packet on to the
// other players, leaving out anyone who has muted the speaker.
#include <string>
#include <vector>

namespace voice {

// Opens the microphone and the speakers. Returns false (err says why) if there
// is no sound device; the game then plays on without voice.
bool start(std::string& err);
void stop();
bool running();

void setTalking(bool on);  // push-to-talk held
bool talking();
float micLevel();          // 0..1, the loudest recent sample while talking

// Packets recorded since the last call, ready to send (text, no spaces).
void takePackets(std::vector<std::string>& out);
// Plays a packet from another player.
void play(int speaker, const std::string& packet);
bool speaking(int speaker);  // heard from in the last third of a second
void setVolume(float v);     // 0..2

// The codec, exposed for testing.
std::string encodePacket(const short* samples, int count);
bool decodePacket(const std::string& packet, std::vector<short>& out);
constexpr int kRate = 16000;
constexpr int kPacketSamples = 640;  // 40 ms

}  // namespace voice
