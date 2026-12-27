// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace wordprocessor {

struct SpellRange {
    uint32_t start = 0;
    uint32_t end = 0;
};

struct AutoCorrection {
    bool found = false;
    SpellRange range;
    std::string word;
};

struct CheckResult {
    std::vector<SpellRange> ranges;
    AutoCorrection autocorrect;
};

/**
 * Dictionary-backed spell checking, using the same word lists as the built-in Notes app:
 * /sdcard/tactility/spellcheck/en_US.txt and user.txt. Runs on the calling task; no LVGL
 * objects are touched here so the UI can decide how to show the results.
 */
class SpellCheck {
public:
    bool ensureLoaded();
    bool available() const { return loaded_; }
    CheckResult checkText(const std::string& text, uint32_t cursor, bool autocorrect);
    std::vector<std::string> suggestions(const std::string& word);
    void addWord(const std::string& word);
    void ignore(const std::string& word);

private:
    bool loadWords(const char* path, std::vector<char>& data, std::vector<uint32_t>& offsets);
    bool known(const char* word) const;
    bool ignored(const char* word) const;

    std::vector<char> data_;
    std::vector<uint32_t> offsets_;
    std::vector<char> userData_;
    std::vector<uint32_t> userOffsets_;
    std::vector<uint32_t> ignored_;
    bool loaded_ = false;
};

} // namespace wordprocessor
