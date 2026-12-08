#pragma once
// Martian Seas: a 3D shooter on Mars, drawn in the terminal.
// Runs the menus and every mode; returns the process exit code.
#include <string>

// ownerAccount: the account name that may use the Owner Gun ("" = nobody).
int runGame(const std::string& ownerAccount);
