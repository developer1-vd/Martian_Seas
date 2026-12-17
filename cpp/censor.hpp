#pragma once
// The auto-censor: hides offensive words in chat and keeps them out of names.
//
// Words are compared after evening out the tricks people use to slip past a
// filter: capitals, accents, 1337-speak (sh1t, @ss), stretched letters (fuuuck)
// and spaced-out letters (f u c k). The list is built in (several languages);
// a host can add their own words, one per line, in blocked_words.txt next to
// the accounts (lines starting with # are notes):
//   word     the word itself, and its plural and -ing/-ed/-er forms
//   word*    every word that starts with it
//   *word*   anything that contains it, even inside another word
//   two words   a phrase
#include <string>

// Returns text with every blocked word replaced by asterisks, and web links by
// "[link]" (links in chat are a common scam).
std::string censorText(const std::string& text);
// False if a player or account name contains a blocked word.
bool nameAllowed(const std::string& name);
// Re-reads blocked_words.txt (done once automatically).
void reloadBlockedWords();
