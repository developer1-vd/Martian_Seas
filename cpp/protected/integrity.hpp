// PROTECTED - the game's tamper check. See cpp/protected/README.md before changing anything here.
#pragma once

#include <string>

namespace integrity {

// True when this build's code is exactly a version the owner signed.
bool genuine();

// The fingerprint of this build's code, short, for the "hacked copy" screen.
std::string shortFingerprint();

// The role that lets an online account turn on dev mode in a modified copy:
// "owner", "developer", "tester", "admin", or "" for none.
std::string devRole(const std::string& onlineUsername, const std::string& ownerAccount);

}  // namespace integrity
