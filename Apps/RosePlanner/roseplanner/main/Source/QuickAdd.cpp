#include "QuickAdd.h"

#include "ColorMath.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <vector>

namespace {

std::string lower(const std::string& text) {
    std::string out = text;
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

/** Lower-case token without trailing sentence punctuation (commas, full stops, semicolons). */
std::string normalize(const std::string& token) {
    std::string out = lower(token);
    while (!out.empty() && (out.back() == ',' || out.back() == '.' || out.back() == ';')) {
        out.pop_back();
    }
    return out;
}

bool allDigits(const std::string& text) {
    if (text.empty()) return false;
    for (char c : text) {
        if (!std::isdigit(static_cast<unsigned char>(c))) return false;
    }
    return true;
}

int toInt(const std::string& text) {
    return static_cast<int>(std::strtol(text.c_str(), nullptr, 10));
}

bool validDate(const PlannerDate& date) {
    if (date.year < 1900 || date.year > 2999) return false;
    if (date.month < 1 || date.month > 12) return false;
    return date.day >= 1 && date.day <= daysInMonth(date.year, date.month);
}

/** 1-2 digit day, 1-2 digit month, optional 4 digit year. */
bool parseNumericDate(const std::string& token, int defaultYear, PlannerDate& out) {
    const size_t firstSlash = token.find('/');
    if (firstSlash == std::string::npos) return false;
    const size_t secondSlash = token.find('/', firstSlash + 1);
    const std::string dayPart = token.substr(0, firstSlash);
    const std::string monthPart = token.substr(
        firstSlash + 1, secondSlash == std::string::npos ? std::string::npos : secondSlash - firstSlash - 1);
    if (dayPart.empty() || dayPart.size() > 2 || monthPart.empty() || monthPart.size() > 2) return false;
    if (!allDigits(dayPart) || !allDigits(monthPart)) return false;

    int year = defaultYear;
    if (secondSlash != std::string::npos) {
        const std::string yearPart = token.substr(secondSlash + 1);
        if (yearPart.size() != 4 || !allDigits(yearPart)) return false;
        year = toInt(yearPart);
    }
    const PlannerDate date {year, toInt(monthPart), toInt(dayPart)};
    if (!validDate(date)) return false;
    out = date;
    return true;
}

/** YYYY-MM-DD */
bool parseIsoDate(const std::string& token, PlannerDate& out) {
    if (token.size() != 10 || token[4] != '-' || token[7] != '-') return false;
    const std::string yearPart = token.substr(0, 4);
    const std::string monthPart = token.substr(5, 2);
    const std::string dayPart = token.substr(8, 2);
    if (!allDigits(yearPart) || !allDigits(monthPart) || !allDigits(dayPart)) return false;
    const PlannerDate date {toInt(yearPart), toInt(monthPart), toInt(dayPart)};
    if (!validDate(date)) return false;
    out = date;
    return true;
}

int weekdayFromName(const std::string& name) {
    static constexpr const char* NAMES[][2] = {
        {"mon", "monday"}, {"tue", "tuesday"}, {"wed", "wednesday"}, {"thu", "thursday"},
        {"fri", "friday"}, {"sat", "saturday"}, {"sun", "sunday"},
    };
    for (int index = 0; index < 7; ++index) {
        if (name == NAMES[index][0] || name == NAMES[index][1]) return index;
    }
    if (name == "tues") return 1;
    if (name == "weds") return 2;
    if (name == "thur" || name == "thurs") return 3;
    return -1;
}

int monthFromName(const std::string& name) {
    static constexpr const char* NAMES[][2] = {
        {"jan", "january"}, {"feb", "february"}, {"mar", "march"}, {"apr", "april"},
        {"may", "may"}, {"jun", "june"}, {"jul", "july"}, {"aug", "august"},
        {"sep", "september"}, {"oct", "october"}, {"nov", "november"}, {"dec", "december"},
    };
    for (int index = 0; index < 12; ++index) {
        if (name == NAMES[index][0] || name == NAMES[index][1]) return index + 1;
    }
    if (name == "sept") return 9;
    return 0;
}

int colorFromName(const std::string& name) {
    // Same order as ROSE_SWATCHES in ColorMath.cpp.
    static constexpr const char* NAMES[ROSE_SWATCH_COUNT] = {
        "blue", "teal", "green", "amber", "orange", "rose", "violet", "slate",
    };
    for (int index = 0; index < ROSE_SWATCH_COUNT; ++index) {
        if (name == NAMES[index]) return index;
    }
    if (name == "red" || name == "pink") return 5;
    if (name == "yellow") return 3;
    if (name == "purple") return 6;
    if (name == "gray" || name == "grey") return 7;
    if (name == "cyan" || name == "turquoise") return 1;
    return -1;
}

/** "8am", "8:30pm", "20:30" -> minutes since midnight. */
bool parseTimeToken(const std::string& token, int& minutes) {
    bool hasMeridiem = false;
    bool pm = false;
    std::string core = token;
    if (core.size() > 2 && core.compare(core.size() - 2, 2, "am") == 0) {
        hasMeridiem = true;
        core.resize(core.size() - 2);
    } else if (core.size() > 2 && core.compare(core.size() - 2, 2, "pm") == 0) {
        hasMeridiem = true;
        pm = true;
        core.resize(core.size() - 2);
    }
    if (core.empty() || core.size() > 5) return false;

    int hour = 0;
    int minute = 0;
    const size_t colon = core.find(':');
    if (colon == std::string::npos) {
        if (!hasMeridiem || !allDigits(core) || core.size() > 2) return false;
        hour = toInt(core);
    } else {
        const std::string hourPart = core.substr(0, colon);
        const std::string minutePart = core.substr(colon + 1);
        if (hourPart.empty() || hourPart.size() > 2 || !allDigits(hourPart)) return false;
        if (minutePart.size() != 2 || !allDigits(minutePart)) return false;
        hour = toInt(hourPart);
        minute = toInt(minutePart);
        if (minute > 59) return false;
    }

    if (hasMeridiem) {
        if (hour < 1 || hour > 12) return false;
        if (hour == 12) hour = 0;
        if (pm) hour += 12;
    } else if (hour > 23) {
        return false;
    }

    minutes = hour * 60 + minute;
    return true;
}

/** "8" + "am"/"pm" as separate tokens. */
bool parseHourWithMeridiem(const std::string& hourToken, bool pm, int& minutes) {
    if (!allDigits(hourToken) || hourToken.size() > 2) return false;
    int hour = toInt(hourToken);
    if (hour < 1 || hour > 12) return false;
    if (hour == 12) hour = 0;
    if (pm) hour += 12;
    minutes = hour * 60;
    return true;
}

/** "at 8" -> 08:00 in 24-hour form. */
bool parseHour24(const std::string& hourToken, int& minutes) {
    if (!allDigits(hourToken) || hourToken.size() > 2) return false;
    const int hour = toInt(hourToken);
    if (hour > 23) return false;
    minutes = hour * 60;
    return true;
}

bool isYearToken(const std::string& token) {
    return token.size() == 4 && allDigits(token);
}

bool isTaskVerb(const std::string& word) {
    static constexpr const char* VERBS[] = {
        "pay", "buy", "call", "send", "email", "fix", "clean", "order", "renew", "submit",
        "return", "water", "remind", "finish", "print", "reply", "cancel", "reserve", "prepare",
        "tidy", "wash", "charge", "schedule", "organise", "organize",
    };
    for (const char* verb : VERBS) {
        if (word == verb) return true;
    }
    return false;
}

std::string defaultTitle(PlannerItemKind kind) {
    switch (kind) {
        case PlannerItemKind::Note: return "Untitled note";
        case PlannerItemKind::Task: return "New todo";
        case PlannerItemKind::Event: break;
    }
    return "New event";
}

std::string trimWhitespace(const std::string& text) {
    size_t start = 0;
    size_t end = text.size();
    while (start < end && std::isspace(static_cast<unsigned char>(text[start]))) ++start;
    while (end > start && std::isspace(static_cast<unsigned char>(text[end - 1]))) --end;
    return text.substr(start, end - start);
}

std::string capitalizeFirst(std::string text) {
    for (char& c : text) {
        if (std::isalpha(static_cast<unsigned char>(c))) {
            c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            break;
        }
    }
    return text;
}

} // namespace

QuickCommandResult parseQuickCommand(const std::string& text) {
    QuickCommandResult result;
    const std::string trimmed = trimWhitespace(text);
    if (trimmed.empty() || trimmed[0] != '/') return result;
    result.isCommand = true;

    size_t end = 1;
    while (end < trimmed.size() && !std::isspace(static_cast<unsigned char>(trimmed[end]))) ++end;
    std::string word = lower(trimmed.substr(1, end - 1));
    while (!word.empty() && word.back() == ':') word.pop_back();
    result.argument = trimWhitespace(trimmed.substr(end));

    if (word == "event" || word == "e") result.command = QuickCommand::Event;
    else if (word == "todo" || word == "task" || word == "t") result.command = QuickCommand::Todo;
    else if (word == "note" || word == "n") result.command = QuickCommand::Note;
    else if (word == "today") result.command = QuickCommand::Today;
    else if (word == "month" || word == "m") result.command = QuickCommand::Month;
    else if (word == "week" || word == "w") result.command = QuickCommand::Week;
    else if (word == "day" || word == "d") result.command = QuickCommand::Day;
    else if (word == "calendars" || word == "calendar" || word == "cal" || word == "c") result.command = QuickCommand::Calendars;
    else if (word == "options" || word == "option" || word == "opt" || word == "settings" || word == "s") {
        result.command = QuickCommand::Options;
    } else if (word == "sync") result.command = QuickCommand::Sync;
    else return result;

    result.valid = true;
    return result;
}

QuickAddResult parseQuickAdd(const std::string& text, const PlannerDate& today, const PlannerDate& defaultDate) {
    QuickAddResult result;
    result.date = defaultDate;
    result.item.startMinutes = -1;

    std::vector<std::string> tokens;
    {
        std::string current;
        for (char c : text) {
            if (std::isspace(static_cast<unsigned char>(c))) {
                if (!current.empty()) {
                    tokens.push_back(current);
                    current.clear();
                }
            } else {
                current.push_back(c);
            }
        }
        if (!current.empty()) tokens.push_back(current);
    }
    if (tokens.empty()) return result;

    const size_t count = tokens.size();
    std::vector<std::string> normalized;
    normalized.reserve(count);
    for (const std::string& token : tokens) normalized.push_back(normalize(token));
    std::vector<bool> used(count, false);

    auto markFillerBefore = [&](size_t index, std::initializer_list<const char*> fillers) {
        if (index == 0) return;
        for (const char* filler : fillers) {
            if (!used[index - 1] && normalized[index - 1] == filler) {
                used[index - 1] = true;
                return;
            }
        }
    };

    // Optional explicit kind prefix, e.g. "note: party checklist", or a slash
    // quick action such as "/todo pay rent". Bare words are left as titles.
    PlannerItemKind kind = PlannerItemKind::Event;
    bool explicitKind = false;
    const std::string& rawPrefix = normalized[0];
    const bool slashPrefixed = rawPrefix.size() > 1 && rawPrefix[0] == '/';
    const bool colonSuffixed = rawPrefix.size() > 1 && rawPrefix.back() == ':';
    std::string prefix = slashPrefixed ? rawPrefix.substr(1) : rawPrefix;
    while (!prefix.empty() && prefix.back() == ':') prefix.pop_back();
    if ((slashPrefixed || colonSuffixed) &&
        (prefix == "note" || prefix == "n" || prefix == "task" || prefix == "todo" || prefix == "t" ||
            prefix == "event" || prefix == "e")) {
        explicitKind = true;
        used[0] = true;
        if (prefix == "note" || prefix == "n") kind = PlannerItemKind::Note;
        else if (prefix == "event" || prefix == "e") kind = PlannerItemKind::Event;
        else kind = PlannerItemKind::Task;
    }

    // A concrete time in the phrase wins over vague words like "morning", so
    // "Morning run 7am" keeps "Morning run" as its title and uses 07:00.
    bool explicitTime = false;
    for (size_t i = 0; i < count; ++i) {
        int parsed = 0;
        if (parseTimeToken(normalized[i], parsed) || normalized[i] == "noon" || normalized[i] == "midnight") {
            explicitTime = true;
            break;
        }
        if (i + 1 < count && (normalized[i + 1] == "am" || normalized[i + 1] == "pm") &&
            parseHourWithMeridiem(normalized[i], normalized[i + 1] == "pm", parsed)) {
            explicitTime = true;
            break;
        }
        if (normalized[i] == "at" && i + 1 < count && parseHour24(normalized[i + 1], parsed)) {
            explicitTime = true;
            break;
        }
    }

    bool hasDate = false;
    bool hasTime = false;
    PlannerDate date = defaultDate;
    int minutes = -1;
    int color = 0;
    bool hasColor = false;

    for (size_t i = 0; i < count; ++i) {
        if (used[i]) continue;
        const std::string& token = normalized[i];

        if (!hasColor && token.size() > 1 && token[0] == '!') {
            const int index = colorFromName(token.substr(1));
            if (index >= 0) {
                color = index;
                hasColor = true;
                used[i] = true;
                continue;
            }
        }

        if (token == "tonight") {
            used[i] = true;
            if (!hasDate) {
                date = today;
                hasDate = true;
            }
            if (!hasTime && !explicitTime) {
                minutes = 20 * 60;
                hasTime = true;
            }
            markFillerBefore(i, {"this"});
            continue;
        }

        if (!hasTime) {
            int parsed = 0;
            if (token == "noon" || token == "midnight") {
                minutes = token == "noon" ? 12 * 60 : 0;
                hasTime = true;
                used[i] = true;
                markFillerBefore(i, {"at", "by", "around"});
                continue;
            }
            if (!explicitTime && (token == "morning" || token == "afternoon" || token == "evening")) {
                if (token == "morning") minutes = 9 * 60;
                else if (token == "afternoon") minutes = 14 * 60;
                else minutes = 19 * 60;
                hasTime = true;
                used[i] = true;
                // "in the morning" / "this evening" lose the whole phrase.
                if (i >= 2 && normalized[i - 1] == "the" &&
                    (normalized[i - 2] == "in" || normalized[i - 2] == "this")) {
                    used[i - 1] = true;
                    used[i - 2] = true;
                } else {
                    markFillerBefore(i, {"at", "in", "this", "by", "around"});
                }
                continue;
            }
            if (i + 1 < count && !used[i + 1] && (normalized[i + 1] == "am" || normalized[i + 1] == "pm")) {
                if (parseHourWithMeridiem(token, normalized[i + 1] == "pm", parsed)) {
                    minutes = parsed;
                    hasTime = true;
                    used[i] = true;
                    used[i + 1] = true;
                    markFillerBefore(i, {"at", "by", "around"});
                    continue;
                }
            }
            if (parseTimeToken(token, parsed)) {
                minutes = parsed;
                hasTime = true;
                used[i] = true;
                markFillerBefore(i, {"at", "by", "around"});
                continue;
            }
            if (token == "at" && i + 1 < count && !used[i + 1]) {
                if (parseHour24(normalized[i + 1], parsed)) {
                    minutes = parsed;
                    hasTime = true;
                    used[i] = true;
                    used[i + 1] = true;
                    continue;
                }
            }
        }

        if (!hasDate) {
            if ((token == "next" || token == "this") && i + 1 < count && !used[i + 1]) {
                const int weekday = weekdayFromName(normalized[i + 1]);
                if (weekday >= 0) {
                    int delta = (weekday - weekdayMondayFirst(today) + 7) % 7;
                    if (token == "next") delta += 7;
                    date = addDays(today, delta);
                    hasDate = true;
                    used[i] = true;
                    used[i + 1] = true;
                    markFillerBefore(i, {"on"});
                    continue;
                }
            }
            if (token == "today" || token == "tomorrow" || token == "tmr") {
                date = token == "today" ? today : addDays(today, 1);
                hasDate = true;
                used[i] = true;
                markFillerBefore(i, {"on", "by"});
                continue;
            }
            const int weekday = weekdayFromName(token);
            if (weekday >= 0) {
                const int delta = (weekday - weekdayMondayFirst(today) + 7) % 7;
                date = addDays(today, delta);
                hasDate = true;
                used[i] = true;
                markFillerBefore(i, {"on", "this", "by"});
                continue;
            }
            PlannerDate parsedDate;
            if (parseIsoDate(token, parsedDate) || parseNumericDate(token, today.year, parsedDate)) {
                date = parsedDate;
                hasDate = true;
                used[i] = true;
                markFillerBefore(i, {"on", "by"});
                continue;
            }
            if (i + 1 < count && !used[i + 1]) {
                // "26 Dec" / "26 December 2027"
                if (allDigits(token) && token.size() <= 2) {
                    const int month = monthFromName(normalized[i + 1]);
                    if (month > 0) {
                        int year = today.year;
                        size_t consumed = 2;
                        if (i + 2 < count && !used[i + 2] && isYearToken(normalized[i + 2])) {
                            year = toInt(normalized[i + 2]);
                            consumed = 3;
                        }
                        const PlannerDate candidate {year, month, toInt(token)};
                        if (validDate(candidate)) {
                            date = candidate;
                            hasDate = true;
                            for (size_t offset = 0; offset < consumed; ++offset) used[i + offset] = true;
                            markFillerBefore(i, {"on", "by"});
                            continue;
                        }
                    }
                }
                // "Dec 26" / "December 26 2027"
                const int month = monthFromName(token);
                if (month > 0 && allDigits(normalized[i + 1]) && normalized[i + 1].size() <= 2) {
                    int year = today.year;
                    size_t consumed = 2;
                    if (i + 2 < count && !used[i + 2] && isYearToken(normalized[i + 2])) {
                        year = toInt(normalized[i + 2]);
                        consumed = 3;
                    }
                    const PlannerDate candidate {year, month, toInt(normalized[i + 1])};
                    if (validDate(candidate)) {
                        date = candidate;
                        hasDate = true;
                        for (size_t offset = 0; offset < consumed; ++offset) used[i + offset] = true;
                        markFillerBefore(i, {"on", "by"});
                        continue;
                    }
                }
            }
        }
    }

    std::string title;
    for (size_t i = 0; i < count; ++i) {
        if (used[i]) continue;
        if (!title.empty()) title.push_back(' ');
        title += tokens[i];
    }

    if (!explicitKind) {
        const std::string firstWord = title.empty() ? std::string() : normalize(title.substr(0, title.find(' ')));
        kind = isTaskVerb(firstWord) ? PlannerItemKind::Task : PlannerItemKind::Event;
    }

    if (title.empty()) title = defaultTitle(kind);
    title = capitalizeFirst(title);

    result.valid = true;
    result.date = date;
    result.hasDate = hasDate;
    result.hasTime = hasTime;
    result.item.kind = kind;
    result.item.title = title;
    result.item.color = kind == PlannerItemKind::Note ? 0 : (hasColor ? color : 0);
    result.item.done = false;
    result.item.startMinutes = (kind == PlannerItemKind::Note || !hasTime) ? -1 : minutes;
    result.item.notes.clear();
    return result;
}
