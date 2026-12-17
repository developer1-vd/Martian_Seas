#pragma once
// A small JSON reader and writer: enough for the online server's replies.
#include <map>
#include <memory>
#include <string>
#include <vector>

struct Json {
    enum Type { Null, Bool, Number, String, Array, Object } type = Null;
    bool b = false;
    double num = 0;
    std::string str;
    std::vector<Json> arr;
    std::map<std::string, Json> obj;

    // A missing member reads as null, so lookups can be chained.
    const Json& operator[](const std::string& key) const;
    std::string text(const std::string& fallback = "") const { return type == String ? str : fallback; }
    double number(double fallback = 0) const { return type == Number ? num : fallback; }

    // Returns false (and leaves a null) if the text is not valid JSON.
    static bool parse(const std::string& in, Json& out);
};

std::string jsonQuote(const std::string& s);  // "s" with its quotes and escapes
