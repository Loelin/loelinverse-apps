// SPDX-License-Identifier: Apache-2.0
#include "SpellCheck.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

namespace wordprocessor {

namespace {

constexpr const char* DICT_PATH = "/sdcard/tactility/spellcheck/en_US.txt";
constexpr const char* USER_PATH = "/sdcard/tactility/spellcheck/user.txt";

constexpr std::size_t MAX_TEXT = 4096;
constexpr std::size_t MAX_WORD = 48;
constexpr std::size_t MAX_RANGES = 64;
constexpr std::size_t MAX_SUGGESTIONS = 5;
constexpr std::size_t MAX_IGNORED = 64;

int utf8Length(unsigned char c) {
    if (c < 0x80) return 1;
    if ((c & 0xE0) == 0xC0) return 2;
    if ((c & 0xF0) == 0xE0) return 3;
    if ((c & 0xF8) == 0xF0) return 4;
    return 1;
}

bool isWordStart(unsigned char c) {
    return std::isalpha(c) != 0;
}

bool isWordBody(unsigned char c) {
    return std::isalpha(c) != 0 || c == '\'' || c == '-';
}

uint32_t hashText(const char* text) {
    uint32_t hash = 2166136261u;
    while (*text != '\0') {
        hash ^= static_cast<uint8_t>(*text++);
        hash *= 16777619u;
    }
    return hash;
}

std::string lowercase(const std::string& text) {
    std::string result;
    result.reserve(text.size());
    for (unsigned char c : text) {
        result.push_back(static_cast<char>(std::tolower(c)));
    }
    return result;
}

bool allUpper(const char* word, std::size_t length) {
    bool hasLetter = false;
    for (std::size_t i = 0; i < length; i++) {
        const unsigned char c = static_cast<unsigned char>(word[i]);
        if (std::isalpha(c) != 0) {
            hasLetter = true;
            if (std::islower(c) != 0) {
                return false;
            }
        }
    }
    return hasLetter;
}

int editDistanceBounded(const std::string& a, const char* b, int maxDistance) {
    const int aLength = static_cast<int>(a.size());
    const int bLength = static_cast<int>(std::strlen(b));
    if (aLength > static_cast<int>(MAX_WORD) || bLength > static_cast<int>(MAX_WORD)) {
        return maxDistance + 1;
    }
    if (std::abs(aLength - bLength) > maxDistance) {
        return maxDistance + 1;
    }
    if (aLength == 0) return bLength;
    if (bLength == 0) return aLength;

    int previous[MAX_WORD + 1] {};
    int current[MAX_WORD + 1] {};
    int beforePrevious[MAX_WORD + 1] {};
    for (int j = 0; j <= bLength; j++) {
        previous[j] = j;
    }
    for (int i = 1; i <= aLength; i++) {
        current[0] = i;
        int rowMinimum = current[0];
        for (int j = 1; j <= bLength; j++) {
            const int cost = a[static_cast<std::size_t>(i - 1)] == b[j - 1] ? 0 : 1;
            int value = previous[j - 1] + cost;
            if (previous[j] + 1 < value) value = previous[j] + 1;
            if (current[j - 1] + 1 < value) value = current[j - 1] + 1;
            if (i > 1 && j > 1 &&
                a[static_cast<std::size_t>(i - 1)] == b[j - 2] &&
                a[static_cast<std::size_t>(i - 2)] == b[j - 1]) {
                if (beforePrevious[j - 2] + 1 < value) value = beforePrevious[j - 2] + 1;
            }
            current[j] = value;
            if (value < rowMinimum) rowMinimum = value;
        }
        if (rowMinimum > maxDistance) {
            return maxDistance + 1;
        }
        for (int j = 0; j <= bLength; j++) {
            beforePrevious[j] = previous[j];
            previous[j] = current[j];
        }
    }
    return previous[bLength];
}

bool isAdjacentTransposition(const std::string& a, const char* b) {
    const std::size_t length = a.size();
    if (length != std::strlen(b)) return false;
    int differences = 0;
    for (std::size_t i = 0; i < length; i++) {
        if (a[i] != b[i]) differences++;
    }
    if (differences != 2) return false;
    for (std::size_t i = 0; i + 1 < length; i++) {
        if (a[i] == b[i + 1] && a[i + 1] == b[i]) {
            for (std::size_t j = 0; j < length; j++) {
                if (j != i && j != i + 1 && a[j] != b[j]) return false;
            }
            return true;
        }
    }
    return false;
}

int commonPrefixLength(const std::string& a, const char* b) {
    int i = 0;
    while (i < static_cast<int>(a.size()) && b[i] != '\0' && a[static_cast<std::size_t>(i)] == b[i]) {
        i++;
    }
    return i;
}

struct Suggestion {
    int distance = 0;
    int prefix = 0;
    int lengthDifference = 0;
    uint32_t index = 0;
    std::string word;
};

bool betterSuggestion(const Suggestion& left, const Suggestion& right) {
    if (left.prefix != right.prefix) return left.prefix > right.prefix;
    if (left.distance != right.distance) return left.distance < right.distance;
    if (left.lengthDifference != right.lengthDifference) return left.lengthDifference < right.lengthDifference;
    return left.index < right.index;
}

} // namespace

bool SpellCheck::loadWords(const char* path, std::vector<char>& data, std::vector<uint32_t>& offsets) {
    FILE* file = fopen(path, "rb");
    if (file == nullptr) {
        return false;
    }
    if (fseek(file, 0, SEEK_END) != 0) {
        fclose(file);
        return false;
    }
    const long size = ftell(file);
    if (size <= 0 || size > 2 * 1024 * 1024) {
        fclose(file);
        return false;
    }
    rewind(file);
    data.assign(static_cast<std::size_t>(size) + 1, '\0');
    const std::size_t read = fread(data.data(), 1, static_cast<std::size_t>(size), file);
    fclose(file);
    if (read != static_cast<std::size_t>(size)) {
        data.clear();
        return false;
    }
    data[static_cast<std::size_t>(size)] = '\0';

    offsets.clear();
    std::size_t cursor = 0;
    while (cursor < data.size() && data[cursor] != '\0') {
        while (cursor < data.size() && (data[cursor] == '\n' || data[cursor] == '\r' ||
                                        data[cursor] == ' ' || data[cursor] == '\t')) {
            cursor++;
        }
        if (cursor >= data.size() || data[cursor] == '\0') break;
        offsets.push_back(static_cast<uint32_t>(cursor));
        while (cursor < data.size() && data[cursor] != '\0' && data[cursor] != '\n' && data[cursor] != '\r') {
            cursor++;
        }
        if (cursor < data.size() && data[cursor] != '\0') {
            data[cursor++] = '\0';
        }
    }
    return !offsets.empty();
}

bool SpellCheck::ensureLoaded() {
    if (loaded_) {
        return true;
    }
    if (!loadWords(DICT_PATH, data_, offsets_)) {
        return false;
    }
    std::sort(offsets_.begin(), offsets_.end(), [this](uint32_t a, uint32_t b) {
        return std::strcmp(data_.data() + a, data_.data() + b) < 0;
    });
    std::vector<char> userData;
    std::vector<uint32_t> userOffsets;
    if (loadWords(USER_PATH, userData, userOffsets)) {
        userData_ = std::move(userData);
        userOffsets_ = std::move(userOffsets);
        std::sort(userOffsets_.begin(), userOffsets_.end(), [this](uint32_t a, uint32_t b) {
            return std::strcmp(userData_.data() + a, userData_.data() + b) < 0;
        });
    }
    loaded_ = true;
    return true;
}

bool SpellCheck::known(const char* word) const {
    auto find = [](const std::vector<char>& data, const std::vector<uint32_t>& offsets, const char* word) {
        if (data.empty() || offsets.empty()) return false;
        const auto it = std::lower_bound(offsets.begin(), offsets.end(), word,
            [&data](uint32_t offset, const char* value) {
                return std::strcmp(data.data() + offset, value) < 0;
            });
        return it != offsets.end() && std::strcmp(data.data() + *it, word) == 0;
    };
    return find(data_, offsets_, word) || find(userData_, userOffsets_, word);
}

bool SpellCheck::ignored(const char* word) const {
    const uint32_t hash = hashText(word);
    return std::find(ignored_.begin(), ignored_.end(), hash) != ignored_.end();
}

CheckResult SpellCheck::checkText(const std::string& text, uint32_t cursor, bool autocorrect) {
    CheckResult result;
    if (!loaded_ || text.size() > MAX_TEXT) {
        return result;
    }

    uint32_t charIndex = 0;
    std::size_t byteIndex = 0;
    while (byteIndex < text.size() && result.ranges.size() < MAX_RANGES) {
        const unsigned char c = static_cast<unsigned char>(text[byteIndex]);
        if (c < 0x80 && isWordStart(c)) {
            const uint32_t startChar = charIndex;
            const std::size_t startByte = byteIndex;
            while (byteIndex < text.size() && isWordBody(static_cast<unsigned char>(text[byteIndex]))) {
                byteIndex++;
                charIndex++;
            }
            uint32_t endChar = charIndex;
            std::size_t endByte = byteIndex;
            while (endChar > startChar && (text[endByte - 1] == '\'' || text[endByte - 1] == '-')) {
                endChar--;
                endByte--;
            }
            const std::size_t length = endByte - startByte;
            if (length >= 2 && length <= MAX_WORD) {
                const std::string lower = lowercase(text.substr(startByte, length));
                const bool acronym = length <= 5 && allUpper(text.data() + startByte, length);
                if (!acronym && !known(lower.c_str()) && !ignored(lower.c_str())) {
                    result.ranges.push_back(SpellRange { startChar, endChar });
                    if (autocorrect && !result.autocorrect.found && endChar + 1 == cursor) {
                        int bestScore = 1000;
                        std::string best;
                        for (uint32_t i = 0; i < offsets_.size(); i++) {
                            const char* candidate = data_.data() + offsets_[i];
                            if (candidate[0] != lower[0]) continue;
                            if (editDistanceBounded(lower, candidate, 1) != 1) continue;
                            const int lengthDifference = std::abs(static_cast<int>(std::strlen(candidate)) -
                                                                  static_cast<int>(lower.size()));
                            const int score = isAdjacentTransposition(lower, candidate) ? 0 : 10 + lengthDifference;
                            if (score < bestScore) {
                                bestScore = score;
                                best = candidate;
                            }
                        }
                        if (bestScore < 1000) {
                            result.autocorrect.found = true;
                            result.autocorrect.range = SpellRange { startChar, endChar };
                            result.autocorrect.word = best;
                        }
                    }
                }
            }
        } else if (c < 0x80) {
            byteIndex++;
            charIndex++;
        } else {
            byteIndex += static_cast<std::size_t>(utf8Length(c));
            charIndex++;
        }
    }
    return result;
}

std::vector<std::string> SpellCheck::suggestions(const std::string& word) {
    std::vector<std::string> result;
    if (!loaded_ || word.empty() || word.size() > MAX_WORD) {
        return result;
    }
    const std::string lower = lowercase(word);
    std::vector<Suggestion> best;
    for (uint32_t i = 0; i < offsets_.size(); i++) {
        const char* candidate = data_.data() + offsets_[i];
        if (candidate[0] != lower[0]) continue;
        const int distance = editDistanceBounded(lower, candidate, 2);
        if (distance > 2) continue;
        Suggestion item;
        item.distance = distance;
        item.prefix = commonPrefixLength(lower, candidate);
        item.lengthDifference = std::abs(static_cast<int>(std::strlen(candidate)) - static_cast<int>(lower.size()));
        item.index = i;
        item.word = candidate;
        std::size_t position = 0;
        while (position < best.size() && !betterSuggestion(item, best[position])) {
            position++;
        }
        if (position >= MAX_SUGGESTIONS) continue;
        if (best.size() < MAX_SUGGESTIONS) best.resize(best.size() + 1);
        for (std::size_t j = best.size() - 1; j > position; j--) {
            best[j] = best[j - 1];
        }
        best[position] = std::move(item);
    }
    result.reserve(best.size());
    for (const Suggestion& item : best) {
        result.push_back(item.word);
    }
    return result;
}

void SpellCheck::addWord(const std::string& word) {
    if (!loaded_ || word.empty() || word.size() > MAX_WORD) {
        return;
    }
    FILE* file = fopen(USER_PATH, "a");
    if (file != nullptr) {
        fprintf(file, "%s\n", lowercase(word).c_str());
        fclose(file);
    }
    std::vector<char> userData;
    std::vector<uint32_t> userOffsets;
    if (loadWords(USER_PATH, userData, userOffsets)) {
        userData_ = std::move(userData);
        userOffsets_ = std::move(userOffsets);
        std::sort(userOffsets_.begin(), userOffsets_.end(), [this](uint32_t a, uint32_t b) {
            return std::strcmp(userData_.data() + a, userData_.data() + b) < 0;
        });
    }
}

void SpellCheck::ignore(const std::string& word) {
    if (word.empty()) return;
    const uint32_t hash = hashText(lowercase(word).c_str());
    if (ignored_.size() >= MAX_IGNORED ||
        std::find(ignored_.begin(), ignored_.end(), hash) != ignored_.end()) {
        return;
    }
    ignored_.push_back(hash);
}

} // namespace wordprocessor
