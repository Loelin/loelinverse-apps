#include "PlannerIcs.h"

#include "ColorMath.h"
#include "Date.h"
#include "Reminder.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <vector>

namespace {

/** Days from 1970-01-01 (Howard Hinnant's civil calendar algorithm). */
long long daysFromCivil(int year, unsigned month, unsigned day) {
    year -= month <= 2;
    const long long era = (year >= 0 ? year : year - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(year - era * 400);
    const unsigned doy = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + static_cast<long long>(doe) - 719468;
}

std::string trim(const std::string& text) {
    size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    size_t last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

/** RFC 5545 TEXT escaping. */
std::string escapeText(const std::string& value) {
    std::string out;
    out.reserve(value.size() + 8);
    for (char c : value) {
        switch (c) {
            case '\\': out += "\\\\"; break;
            case ';': out += "\\;"; break;
            case ',': out += "\\,"; break;
            case '\n': out += "\\n"; break;
            case '\r': break;
            default: out += c; break;
        }
    }
    return out;
}

std::string unescapeText(const std::string& value) {
    std::string out;
    out.reserve(value.size());
    for (size_t i = 0; i < value.size(); ++i) {
        if (value[i] == '\\' && i + 1 < value.size()) {
            const char next = value[++i];
            if (next == 'n' || next == 'N') out += '\n';
            else out += next;
        } else {
            out += value[i];
        }
    }
    return out;
}

/** Splits iCalendar content lines, undoing RFC 5545 folding. */
std::vector<std::string> unfold(const std::string& ics) {
    std::vector<std::string> lines;
    size_t position = 0;
    while (position < ics.size()) {
        size_t end = ics.find('\n', position);
        if (end == std::string::npos) end = ics.size();
        std::string line = ics.substr(position, end - position);
        position = end + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!lines.empty() && !line.empty() && (line[0] == ' ' || line[0] == '\t')) {
            lines.back() += line.substr(1);
        } else {
            lines.push_back(std::move(line));
        }
    }
    return lines;
}

struct ContentLine {
    std::string name;
    std::string params;
    std::string value;
};

/** Splits a content line into its upper-case name, parameters and value. */
bool parseContentLine(const std::string& line, ContentLine& out) {
    // Find the first colon that is not inside quotes.
    bool quoted = false;
    size_t colon = std::string::npos;
    for (size_t i = 0; i < line.size(); ++i) {
        if (line[i] == '"') quoted = !quoted;
        else if (line[i] == ':' && !quoted) {
            colon = i;
            break;
        }
    }
    if (colon == std::string::npos) return false;
    std::string head = line.substr(0, colon);
    const size_t semicolon = head.find(';');
    if (semicolon == std::string::npos) {
        out.name = head;
        out.params.clear();
    } else {
        out.name = head.substr(0, semicolon);
        out.params = head.substr(semicolon + 1);
    }
    for (char& c : out.name) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    out.value = line.substr(colon + 1);
    return !out.name.empty();
}

bool parseNumber(const std::string& text, size_t position, size_t length, int& out) {
    if (position + length > text.size()) return false;
    int value = 0;
    for (size_t i = 0; i < length; ++i) {
        const char c = text[position + i];
        if (c < '0' || c > '9') return false;
        value = value * 10 + (c - '0');
    }
    out = value;
    return true;
}

struct DateValue {
    bool valid = false;
    bool dateOnly = false;
    PlannerDate date {};
    int minutes = -1;
    /** Seconds since 1970 UTC when the value carries a time; 0 for date-only. */
    long long epoch = 0;
};

/**
 * Parses an iCalendar DATE or DATE-TIME. UTC ("Z") and numeric offsets are
 * converted to the device's local date/time; floating and TZID times are used
 * as local wall-clock values (the firmware has no IANA time-zone database).
 */
DateValue parseDateValue(const std::string& raw, const std::string& params) {
    DateValue result;
    std::string value = trim(raw);
    const bool hasT = value.size() >= 15 && value[8] == 'T';
    if (value.size() < 8) return result;
    int year = 0, month = 0, day = 0, hour = 0, minute = 0, second = 0;
    if (!parseNumber(value, 0, 4, year) || !parseNumber(value, 4, 2, month) || !parseNumber(value, 6, 2, day)) {
        return result;
    }
    if (month < 1 || month > 12 || day < 1 || day > daysInMonth(year, month)) return result;
    const bool isDateParam = params.find("VALUE=DATE") != std::string::npos;
    if (hasT) {
        if (!parseNumber(value, 9, 2, hour) || !parseNumber(value, 11, 2, minute)) return result;
        if (value.size() >= 17 && std::isdigit(static_cast<unsigned char>(value[13]))) {
            parseNumber(value, 13, 2, second);
        }
        if (hour > 23 || minute > 59 || second > 60) return result;
    } else if (!isDateParam) {
        // A plain 8-digit DATE is valid even without VALUE=DATE.
    }

    long long localAsUtc = daysFromCivil(year, static_cast<unsigned>(month), static_cast<unsigned>(day)) * 86400 +
        hour * 3600 + minute * 60 + second;

    if (!hasT) {
        result.valid = true;
        result.dateOnly = true;
        result.date = {year, month, day};
        result.minutes = -1;
        result.epoch = 0;
        return result;
    }

    long long utcEpoch = localAsUtc;
    bool convertFromUtc = false;
    if (!value.empty() && value.back() == 'Z') {
        convertFromUtc = true;
    } else if (value.size() >= 20 && (value[value.size() - 5] == '+' || value[value.size() - 5] == '-')) {
        const size_t tail = value.size() - 5;
        int offsetHour = 0, offsetMinute = 0;
        if (parseNumber(value, tail + 1, 2, offsetHour) && parseNumber(value, tail + 3, 2, offsetMinute)) {
            const long long offset = (offsetHour * 60 + offsetMinute) * 60;
            utcEpoch = value[tail] == '+' ? localAsUtc - offset : localAsUtc + offset;
            convertFromUtc = true;
        }
    }

    result.valid = true;
    result.dateOnly = false;
    result.epoch = utcEpoch;
    if (convertFromUtc) {
        const time_t stamp = static_cast<time_t>(utcEpoch);
        struct tm local {};
        if (localtime_r(&stamp, &local) != nullptr) {
            result.date = {local.tm_year + 1900, local.tm_mon + 1, local.tm_mday};
            result.minutes = local.tm_hour * 60 + local.tm_min;
            return result;
        }
    }
    result.date = {year, month, day};
    result.minutes = hour * 60 + minute;
    return result;
}

/** Converts an iCalendar timestamp property to seconds since 1970 (0 if none). */
long long parseTimestamp(const std::string& value, const std::string& params) {
    const DateValue parsed = parseDateValue(value, params);
    if (!parsed.valid || parsed.dateOnly) return 0;
    if (parsed.epoch != 0) return parsed.epoch;
    // Floating/tzid values were used as local wall-clock; convert with mktime.
    struct tm local {};
    local.tm_year = parsed.date.year - 1900;
    local.tm_mon = parsed.date.month - 1;
    local.tm_mday = parsed.date.day;
    local.tm_hour = parsed.minutes / 60;
    local.tm_min = parsed.minutes % 60;
    local.tm_sec = 0;
    local.tm_isdst = -1;
    const time_t stamp = mktime(&local);
    return stamp == static_cast<time_t>(-1) ? 0 : static_cast<long long>(stamp);
}

long long localDateTimeToEpochUtc(const PlannerDate& date, int minutes) {
    struct tm local {};
    local.tm_year = date.year - 1900;
    local.tm_mon = date.month - 1;
    local.tm_mday = date.day;
    local.tm_hour = minutes / 60;
    local.tm_min = minutes % 60;
    local.tm_sec = 0;
    local.tm_isdst = -1;
    const time_t stamp = mktime(&local);
    if (stamp != static_cast<time_t>(-1)) return static_cast<long long>(stamp);
    // Fallback (e.g. dates outside the platform's mktime range): treat as UTC.
    return daysFromCivil(date.year, static_cast<unsigned>(date.month), static_cast<unsigned>(date.day)) * 86400 +
        minutes * 60;
}

std::string formatUtcTime(long long epoch) {
    if (epoch <= 0) epoch = 1;
    const time_t stamp = static_cast<time_t>(epoch);
    struct tm utc {};
    gmtime_r(&stamp, &utc);
    char buffer[96];
    snprintf(buffer, sizeof(buffer), "%04d%02d%02dT%02d%02d%02dZ",
             utc.tm_year + 1900, utc.tm_mon + 1, utc.tm_mday, utc.tm_hour, utc.tm_min, utc.tm_sec);
    return buffer;
}

std::string formatDateOnly(const PlannerDate& date) {
    char buffer[40];
    snprintf(buffer, sizeof(buffer), "%04d%02d%02d", date.year, date.month, date.day);
    return buffer;
}

/** Adds a folded content line (75 octets per RFC 5545). */
void addLine(std::string& out, const std::string& line) {
    size_t position = 0;
    size_t budget = 73; // 75 octets minus the leading space of a continuation line
    while (line.size() - position > budget) {
        out.append(line, position, budget);
        out += "\r\n ";
        position += budget;
        budget = 74;
    }
    out.append(line, position, std::string::npos);
    out += "\r\n";
}

std::string propertyLine(const char* name, const std::string& value) {
    return std::string(name) + ":" + value;
}

uint8_t sanitizeColor(int value, uint8_t fallback) {
    if (value < 0 || value >= ROSE_SWATCH_COUNT) return fallback;
    return static_cast<uint8_t>(value);
}

/** Parses a negative iCalendar duration TRIGGER such as "-PT15M" or "-P1DT2H" into minutes. */
int parseTriggerMinutes(std::string value) {
    value = trim(value);
    for (char& c : value) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    if (value.empty()) return -1;
    bool negative = false;
    if (value[0] == '-') {
        negative = true;
        value.erase(0, 1);
    } else if (value[0] == '+') {
        return -1; // reminder after the event starts is not supported
    }
    if (value.empty() || value[0] != 'P') return -1;
    value.erase(0, 1);

    bool inTime = false;
    bool sawUnit = false;
    long long seconds = 0;
    size_t index = 0;
    while (index < value.size()) {
        if (value[index] == 'T') {
            if (inTime) return -1;
            inTime = true;
            ++index;
            continue;
        }
        if (!std::isdigit(static_cast<unsigned char>(value[index]))) return -1;
        long long amount = 0;
        while (index < value.size() && std::isdigit(static_cast<unsigned char>(value[index]))) {
            amount = amount * 10 + (value[index] - '0');
            if (amount > 100000) return -1;
            ++index;
        }
        if (index >= value.size()) return -1;
        const char unit = value[index++];
        if (unit == 'D' && !inTime) seconds += amount * 24 * 60 * 60;
        else if (unit == 'H' && inTime) seconds += amount * 60 * 60;
        else if (unit == 'M' && inTime) seconds += amount * 60;
        else if (unit == 'S' && inTime) seconds += amount;
        else return -1;
        sawUnit = true;
    }
    if (!sawUnit) return -1;
    const long long minutes = (seconds + 59) / 60;
    if (minutes > REMINDER_MAX_MINUTES) return -1;
    // A zero duration means "at start"; a missing sign is treated as at/after start.
    if (minutes == 0) return REMINDER_AT_START;
    return negative ? static_cast<int>(minutes) : -1;
}

/** Encodes a reminder lead time as a VALARM TRIGGER duration. */
std::string formatTriggerDuration(int minutes) {
    if (minutes <= 0) return "PT0S";
    if (minutes % (24 * 60) == 0) return "-P" + std::to_string(minutes / (24 * 60)) + "D";
    if (minutes % 60 == 0) return "-PT" + std::to_string(minutes / 60) + "H";
    const int hours = minutes / 60;
    const int mins = minutes % 60;
    if (hours > 0) {
        return "-PT" + std::to_string(hours) + "H" + std::to_string(mins) + "M";
    }
    return "-PT" + std::to_string(minutes) + "M";
}

} // namespace

std::string plannerIcsUidFromHref(const std::string& href) {
    std::string value = href;
    while (!value.empty() && value.back() == '/') value.pop_back();
    const size_t slash = value.find_last_of('/');
    std::string name = slash == std::string::npos ? value : value.substr(slash + 1);
    if (name.size() > 4 && name.compare(name.size() - 4, 4, ".ics") == 0) name.resize(name.size() - 4);
    return name;
}

bool normalizeIcsSubscriptionUrl(const std::string& input, std::string& out) {
    std::string url = trim(input);
    const std::string lowerUrl = [&]() {
        std::string copy = url;
        for (char& c : copy) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return copy;
    }();
    if (lowerUrl.rfind("webcal://", 0) == 0) {
        url = "https://" + url.substr(9);
    }
    if (url.rfind("https://", 0) != 0 || url.size() <= 8) return false;
    if (url.find_first_of(" \t\r\n") != std::string::npos) return false;
    out = url;
    return true;
}

bool decodePlannerIcs(const std::string& ics, const std::string& etag, const std::string& fallbackUid,
                      uint8_t fallbackColor, PlannerRemoteItem& out, bool* recurring) {
    const std::vector<std::string> lines = unfold(ics);
    std::vector<std::string> stack;

    std::string kind;
    std::string uid;
    std::string title;
    std::string notes;
    std::string status;
    std::string dtstartValue, dtstartParams, dueValue, dueParams, dtstampValue, dtstampParams;
    std::string lastModifiedValue, lastModifiedParams, createdValue, createdParams;
    std::string completedValue, completedParams;
    int percentComplete = -1;
    int colorOverride = -1;
    bool hasDtstart = false;
    bool hasDue = false;
    bool hasDtstamp = false;
    bool hasLastModified = false;
    bool hasCreated = false;
    bool hasCompleted = false;
    bool hasRrule = false;
    bool hasRdate = false;
    int reminderMinutes = REMINDER_NONE;
    bool hasReminder = false;

    for (const std::string& line : lines) {
        const std::string upper = [&]() {
            std::string copy = line;
            for (char& c : copy) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            return copy;
        }();
        if (upper.rfind("BEGIN:", 0) == 0) {
            const std::string name = upper.substr(6);
            stack.push_back(name);
            if (kind.empty() && (name == "VEVENT" || name == "VTODO" || name == "VJOURNAL")) kind = name;
            continue;
        }
        if (upper.rfind("END:", 0) == 0) {
            const std::string name = upper.substr(4);
            if (!stack.empty() && stack.back() == name) stack.pop_back();
            if (!kind.empty() && name == kind) break; // first supported component only
            continue;
        }
        if (!kind.empty() && stack.size() >= 2 && stack[stack.size() - 2] == kind && stack.back() == "VALARM") {
            ContentLine alarmLine;
            if (parseContentLine(line, alarmLine) && alarmLine.name == "TRIGGER" && !hasReminder) {
                const int minutes = parseTriggerMinutes(alarmLine.value);
                if (minutes >= 0) {
                    reminderMinutes = minutes;
                    hasReminder = true;
                }
            }
            continue;
        }
        if (kind.empty() || stack.empty() || stack.back() != kind) continue;

        ContentLine content;
        if (!parseContentLine(line, content)) continue;
        const std::string& name = content.name;
        if (name == "UID") uid = unescapeText(trim(content.value));
        else if (name == "SUMMARY") title = unescapeText(content.value);
        else if (name == "DESCRIPTION") notes = unescapeText(content.value);
        else if (name == "DTSTART") {
            dtstartValue = content.value;
            dtstartParams = content.params;
            hasDtstart = true;
        } else if (name == "DUE") {
            dueValue = content.value;
            dueParams = content.params;
            hasDue = true;
        } else if (name == "DTSTAMP") {
            dtstampValue = content.value;
            dtstampParams = content.params;
            hasDtstamp = true;
        } else if (name == "LAST-MODIFIED") {
            lastModifiedValue = content.value;
            lastModifiedParams = content.params;
            hasLastModified = true;
        } else if (name == "CREATED") {
            createdValue = content.value;
            createdParams = content.params;
            hasCreated = true;
        } else if (name == "COMPLETED") {
            completedValue = content.value;
            completedParams = content.params;
            hasCompleted = true;
        } else if (name == "STATUS") {
            status = trim(content.value);
            for (char& c : status) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        } else if (name == "PERCENT-COMPLETE") {
            percentComplete = std::atoi(content.value.c_str());
        } else if (name == "X-ROSEPLANNER-COLOR") {
            colorOverride = std::atoi(content.value.c_str());
        } else if (name == "RRULE") {
            hasRrule = true;
        } else if (name == "RDATE") {
            hasRdate = true;
        }
    }

    if (kind.empty()) return false;
    if (kind == "VEVENT" && status == "CANCELLED") return false;
    if (uid.empty()) uid = fallbackUid;
    if (uid.empty()) return false;

    const DateValue start = hasDtstart ? parseDateValue(dtstartValue, dtstartParams) : DateValue {};
    const DateValue due = hasDue ? parseDateValue(dueValue, dueParams) : DateValue {};
    const long long modified = hasLastModified ? parseTimestamp(lastModifiedValue, lastModifiedParams)
        : (hasDtstamp ? parseTimestamp(dtstampValue, dtstampParams) : 0);
    long long created = hasCreated ? parseTimestamp(createdValue, createdParams) : 0;
    if (created == 0) created = modified;

    PlannerRemoteItem remote;
    remote.uid = uid;
    remote.etag = etag;
    remote.modified = static_cast<uint32_t>(std::max(0LL, modified));
    PlannerItem& item = remote.item;
    item.title = title.empty() ? "Untitled" : title;
    item.notes = notes;
    item.uid = uid;
    item.etag = etag;
    item.created = static_cast<uint32_t>(std::max(0LL, created));
    item.modified = remote.modified;
    item.remoteModified = remote.modified;
    item.color = sanitizeColor(colorOverride, fallbackColor);

    PlannerDate date {};
    int minutes = -1;
    bool haveDate = false;
    if (kind == "VEVENT") {
        item.kind = PlannerItemKind::Event;
        if (!start.valid) return false;
        date = start.date;
        minutes = start.dateOnly ? -1 : start.minutes;
        haveDate = true;
    } else if (kind == "VTODO") {
        item.kind = PlannerItemKind::Task;
        item.done = status == "COMPLETED" || percentComplete >= 100 || hasCompleted;
        if (start.valid) {
            date = start.date;
            minutes = start.dateOnly ? -1 : start.minutes;
            haveDate = true;
        } else if (due.valid) {
            date = due.date;
            minutes = due.dateOnly ? -1 : due.minutes;
            haveDate = true;
        } else if (hasDtstamp) {
            const DateValue stamp = parseDateValue(dtstampValue, dtstampParams);
            if (stamp.valid) {
                date = stamp.date;
                minutes = -1;
                haveDate = true;
            }
        }
    } else { // VJOURNAL
        item.kind = PlannerItemKind::Note;
        if (start.valid) {
            date = start.date;
            haveDate = true;
        } else if (hasDtstamp) {
            const DateValue stamp = parseDateValue(dtstampValue, dtstampParams);
            if (stamp.valid) {
                date = stamp.date;
                haveDate = true;
            }
        }
        minutes = -1;
    }
    if (!haveDate) return false;

    item.startMinutes = minutes;
    item.done = item.kind == PlannerItemKind::Task ? item.done : false;
    if (item.kind == PlannerItemKind::Note) item.done = false;
    if (item.kind == PlannerItemKind::Event && item.startMinutes >= 0 && hasReminder && reminderValid(reminderMinutes)) {
        item.reminderMinutes = reminderMinutes;
    } else {
        item.reminderMinutes = REMINDER_NONE;
    }

    remote.dateKey = plannerDateKey(date);
    out = std::move(remote);
    if (recurring != nullptr) *recurring = hasRrule || hasRdate;
    return true;
}

std::string encodePlannerIcs(const PlannerDatedItem& entry, uint32_t now) {
    const PlannerItem& item = entry.item;
    const int dateKey = entry.dateKey;
    const PlannerDate date {dateKey / 10000, (dateKey / 100) % 100, dateKey % 100};
    const uint32_t stampSeconds = item.modified != 0 ? item.modified : (now != 0 ? now : 1);
    const uint32_t createdSeconds = item.created != 0 ? item.created : stampSeconds;

    const char* component = "VEVENT";
    if (item.kind == PlannerItemKind::Task) component = "VTODO";
    else if (item.kind == PlannerItemKind::Note) component = "VJOURNAL";

    std::string out = "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//RosePlanner//CalDAV//EN\r\n";
    out += "BEGIN:";
    out += component;
    out += "\r\n";

    const std::string uid = item.uid.empty() ? ("rp-" + std::to_string(item.id)) : item.uid;
    addLine(out, propertyLine("UID", escapeText(uid)));
    addLine(out, propertyLine("DTSTAMP", formatUtcTime(stampSeconds)));
    addLine(out, propertyLine("LAST-MODIFIED", formatUtcTime(stampSeconds)));
    addLine(out, propertyLine("CREATED", formatUtcTime(createdSeconds)));
    addLine(out, propertyLine("SUMMARY", escapeText(item.title)));
    if (!item.notes.empty()) addLine(out, propertyLine("DESCRIPTION", escapeText(item.notes)));
    addLine(out, propertyLine("X-ROSEPLANNER-COLOR", std::to_string(static_cast<int>(item.color))));

    const std::string dateOnly = formatDateOnly(date);
    const bool timed = item.startMinutes >= 0 && item.kind != PlannerItemKind::Note;
    if (item.kind == PlannerItemKind::Event) {
        if (timed) {
            const long long startEpoch = localDateTimeToEpochUtc(date, item.startMinutes);
            addLine(out, propertyLine("DTSTART", formatUtcTime(startEpoch)));
            addLine(out, propertyLine("DTEND", formatUtcTime(startEpoch + 3600)));
        } else {
            addLine(out, "DTSTART;VALUE=DATE:" + dateOnly);
            const PlannerDate next = addDays(date, 1);
            addLine(out, "DTEND;VALUE=DATE:" + formatDateOnly(next));
        }
        if (timed && reminderValid(item.reminderMinutes) && item.reminderMinutes >= 0) {
            out += "BEGIN:VALARM\r\nACTION:DISPLAY\r\n";
            addLine(out, propertyLine("DESCRIPTION", escapeText(item.title)));
            addLine(out, propertyLine("TRIGGER", formatTriggerDuration(item.reminderMinutes)));
            out += "END:VALARM\r\n";
        }
    } else if (item.kind == PlannerItemKind::Task) {
        if (timed) {
            const long long dueEpoch = localDateTimeToEpochUtc(date, item.startMinutes);
            addLine(out, propertyLine("DTSTART", formatUtcTime(dueEpoch)));
            addLine(out, propertyLine("DUE", formatUtcTime(dueEpoch)));
        } else {
            addLine(out, "DTSTART;VALUE=DATE:" + dateOnly);
            addLine(out, "DUE;VALUE=DATE:" + dateOnly);
        }
        addLine(out, propertyLine("STATUS", item.done ? "COMPLETED" : "NEEDS-ACTION"));
        addLine(out, propertyLine("PERCENT-COMPLETE", item.done ? "100" : "0"));
        if (item.done) addLine(out, propertyLine("COMPLETED", formatUtcTime(stampSeconds)));
    } else { // VJOURNAL / Note
        addLine(out, "DTSTART;VALUE=DATE:" + dateOnly);
    }

    out += "END:";
    out += component;
    out += "\r\nEND:VCALENDAR\r\n";
    return out;
}

bool decodePlannerIcsFeed(const std::string& ics, const std::string& fallbackUidPrefix, uint8_t fallbackColor,
                          std::vector<PlannerRemoteItem>& out, int* recurringCount, std::string* calendarName) {
    out.clear();
    if (recurringCount != nullptr) *recurringCount = 0;
    if (calendarName != nullptr) calendarName->clear();

    std::string text = ics;
    if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF &&
        static_cast<unsigned char>(text[1]) == 0xBB && static_cast<unsigned char>(text[2]) == 0xBF) {
        text.erase(0, 3);
    }
    const std::vector<std::string> lines = unfold(text);

    bool sawCalendar = false;
    bool collecting = false;
    std::vector<std::string> stack;
    std::string block;
    std::string feedName;

    for (const std::string& line : lines) {
        std::string upper = line;
        for (char& c : upper) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        const bool isBegin = upper.rfind("BEGIN:", 0) == 0;
        const bool isEnd = upper.rfind("END:", 0) == 0;
        if (!collecting) {
            if (isBegin) {
                const std::string name = upper.substr(6);
                if (stack.empty()) {
                    if (name == "VCALENDAR") {
                        stack.push_back(name);
                        sawCalendar = true;
                    }
                } else if (stack.size() == 1 && stack.back() == "VCALENDAR") {
                    if (name == "VEVENT" || name == "VTODO" || name == "VJOURNAL") {
                        collecting = true;
                        block = line + "\r\n";
                        stack.push_back(name);
                    } else {
                        stack.push_back(name);
                    }
                } else {
                    stack.push_back(name);
                }
            } else if (isEnd) {
                const std::string name = upper.substr(4);
                if (!stack.empty() && stack.back() == name) stack.pop_back();
            } else if (stack.size() == 1 && stack.back() == "VCALENDAR" && calendarName != nullptr) {
                ContentLine content;
                if (parseContentLine(line, content) && content.name == "X-WR-CALNAME") {
                    feedName = unescapeText(content.value);
                }
            }
            continue;
        }

        block += line;
        block += "\r\n";
        if (isBegin) {
            stack.push_back(upper.substr(6));
            continue;
        }
        if (isEnd) {
            const std::string name = upper.substr(4);
            if (!stack.empty() && stack.back() == name) stack.pop_back();
            if (stack.size() == 1 && stack.back() == "VCALENDAR") {
                // FNV-1a hash of the component text: stable synthetic ETag/UID.
                uint64_t hash = 1469598103934665603ull;
                for (unsigned char c : block) {
                    hash ^= c;
                    hash *= 1099511628211ull;
                }
                char hashText[24] {};
                snprintf(hashText, sizeof(hashText), "%016llx", static_cast<unsigned long long>(hash));
                const std::string syntheticId = std::string("ics-") + hashText;
                const std::string wrapped = "BEGIN:VCALENDAR\r\nVERSION:2.0\r\n" + block + "END:VCALENDAR\r\n";
                PlannerRemoteItem remote;
                bool recurring = false;
                const std::string fallbackUid = fallbackUidPrefix + hashText;
                if (decodePlannerIcs(wrapped, syntheticId, fallbackUid, fallbackColor, remote, &recurring)) {
                    out.push_back(std::move(remote));
                    if (recurring && recurringCount != nullptr) (*recurringCount)++;
                }
                collecting = false;
                block.clear();
            }
        }
    }

    if (calendarName != nullptr) *calendarName = feedName;
    return sawCalendar;
}
