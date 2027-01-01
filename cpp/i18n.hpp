#pragma once
// Languages. Every piece of text the player reads goes through tr() or trf(),
// keyed by its English wording; a missing translation shows the English.
#include <initializer_list>
#include <string>

enum Lang { LANG_EN, LANG_ES, LANG_FR, LANG_DE, LANG_PT, LANG_RU, LANG_COUNT };

extern int gLang;                 // the language in use
const char* langName(int lang);   // each language's own name for itself ("Deutsch")
int systemLanguage();             // the computer's language, if we have it, else English

// The saved choice (in the same folder as the accounts). Falls back to systemLanguage().
void loadLanguage();
void saveLanguage();

const char* tr(const char* english);
// Whether the game has this English text in its tables (so tr() can translate it).
bool knownText(const std::string& english);
// tr() with {0}, {1}, ... filled in from args (the translation may reorder them).
std::string trf(const char* english, std::initializer_list<std::string> args);
