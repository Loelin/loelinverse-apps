#include "PlannerData.h"

#include "BoardMath.h"
#include "ColorMath.h"
#include "Reminder.h"

#include <algorithm>
#include <utility>
#include <vector>

namespace {

constexpr int MINUTES_PER_DAY = 24 * 60;

std::string paddedNumber(int value, int width) {
    std::string text = std::to_string(value);
    while (static_cast<int>(text.size()) < width) text.insert(text.begin(), '0');
    return text;
}

std::string formatDateKey(int key) {
    const int year = key / 10000;
    const int month = (key / 100) % 100;
    const int day = key % 100;
    return paddedNumber(year, 4) + "-" + paddedNumber(month, 2) + "-" + paddedNumber(day, 2);
}

bool parseDateKey(const std::string& text, int& key) {
    if (text.size() != 10 || text[4] != '-' || text[7] != '-') return false;
    const auto digits = [&](size_t start, size_t count, int& value) {
        value = 0;
        for (size_t index = start; index < start + count; ++index) {
            const char c = text[index];
            if (c < '0' || c > '9') return false;
            value = value * 10 + (c - '0');
        }
        return true;
    };
    int year = 0;
    int month = 0;
    int day = 0;
    if (!digits(0, 4, year) || !digits(5, 2, month) || !digits(8, 2, day)) return false;
    if (year < 1900 || year > 2999 || month < 1 || month > 12) return false;
    if (day < 1 || day > daysInMonth(year, month)) return false;
    key = year * 10000 + month * 100 + day;
    return true;
}

bool parseUint32(const std::string& text, uint32_t& out) {
    if (text.empty() || text.size() > 10) return false;
    uint64_t value = 0;
    for (char c : text) {
        if (c < '0' || c > '9') return false;
        value = value * 10 + static_cast<uint64_t>(c - '0');
        if (value > 0xFFFFFFFFull) return false;
    }
    out = static_cast<uint32_t>(value);
    return true;
}

bool parseIntField(const std::string& text, int& out) {
    if (text.empty() || text.size() > 6) return false;
    size_t index = 0;
    bool negative = false;
    if (text[0] == '-') {
        negative = true;
        index = 1;
    }
    if (index >= text.size()) return false;
    int value = 0;
    for (; index < text.size(); ++index) {
        const char c = text[index];
        if (c < '0' || c > '9') return false;
        value = value * 10 + (c - '0');
    }
    out = negative ? -value : value;
    return true;
}

std::string escapeField(const std::string& text) {
    std::string out;
    out.reserve(text.size() + 8);
    for (char c : text) {
        switch (c) {
            case '\\': out += "\\\\"; break;
            case '|': out += "\\p"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            default: out.push_back(c); break;
        }
    }
    return out;
}

/** Splits an escaped "a|b|c" record and unescapes every field. */
void splitFields(const std::string& text, std::vector<std::string>& fields) {
    fields.clear();
    std::string current;
    for (size_t index = 0; index < text.size(); ++index) {
        const char c = text[index];
        if (c == '\\' && index + 1 < text.size()) {
            const char next = text[++index];
            switch (next) {
                case 'n': current.push_back('\n'); break;
                case 'r': current.push_back('\r'); break;
                case 'p': current.push_back('|'); break;
                case '\\': current.push_back('\\'); break;
                default: current.push_back(next); break; // tolerate unknown escapes
            }
        } else if (c == '|') {
            fields.push_back(std::move(current));
            current.clear();
        } else {
            current.push_back(c);
        }
    }
    fields.push_back(std::move(current));
}

bool parseItemLine(const std::string& value, uint32_t version, int& key, PlannerItem& item) {
    std::vector<std::string> fields;
    splitFields(value, fields);
    const bool legacy = version <= 1;
    const size_t expected = legacy ? 10 : (version == 2 ? 16 : 17);
    if (fields.size() != expected) return false;

    PlannerItem parsed {};
    if (fields[2] == "event") parsed.kind = PlannerItemKind::Event;
    else if (fields[2] == "task") parsed.kind = PlannerItemKind::Task;
    else if (fields[2] == "note") parsed.kind = PlannerItemKind::Note;
    else return false;

    uint32_t id = 0;
    uint32_t created = 0;
    uint32_t modified = 0;
    int color = 0;
    int done = 0;
    int start = -1;
    if (!parseDateKey(fields[0], key)) return false;
    if (!parseUint32(fields[1], id)) return false;
    if (!parseIntField(fields[3], color)) return false;
    if (!parseIntField(fields[4], done)) return false;
    if (!parseIntField(fields[5], start)) return false;
    if (!parseUint32(fields[6], created)) return false;
    if (!parseUint32(fields[7], modified)) return false;

    parsed.id = id;
    parsed.created = created;
    parsed.modified = modified;
    parsed.color = static_cast<uint8_t>((color >= 0 && color < ROSE_SWATCH_COUNT) ? color : 0);
    parsed.done = done != 0;
    parsed.startMinutes = (start >= -1 && start < MINUTES_PER_DAY) ? start : -1;

    size_t titleIndex = 8;
    if (!legacy) {
        uint32_t calendarId = 0;
        uint32_t syncedModified = 0;
        uint32_t remoteModified = 0;
        int dirty = 0;
        if (!parseUint32(fields[8], calendarId)) return false;
        if (!parseUint32(fields[11], syncedModified)) return false;
        if (!parseUint32(fields[12], remoteModified)) return false;
        if (!parseIntField(fields[13], dirty)) return false;
        parsed.calendarId = calendarId == 0 ? PLANNER_DEFAULT_CALENDAR_ID : calendarId;
        parsed.uid = fields[9];
        parsed.etag = fields[10];
        parsed.syncedModified = syncedModified;
        parsed.remoteModified = remoteModified;
        parsed.dirty = dirty != 0;
        titleIndex = 14;
    } else {
        parsed.calendarId = PLANNER_DEFAULT_CALENDAR_ID;
    }
    parsed.title = fields[titleIndex];
    parsed.notes = fields[titleIndex + 1];
    if (version >= 3) {
        int reminder = REMINDER_NONE;
        if (parseIntField(fields[titleIndex + 2], reminder) && reminderValid(reminder)) {
            parsed.reminderMinutes = reminder;
        }
        if (parsed.kind != PlannerItemKind::Event || parsed.startMinutes < 0) parsed.reminderMinutes = REMINDER_NONE;
    }
    item = std::move(parsed);
    return true;
}

bool parseAccountLine(const std::string& value, PlannerAccount& account) {
    std::vector<std::string> fields;
    splitFields(value, fields);
    if (fields.size() != 4) return false;
    PlannerAccount parsed;
    if (!parseUint32(fields[0], parsed.id) || parsed.id == 0) return false;
    parsed.name = fields[1];
    parsed.serverUrl = fields[2];
    parsed.username = fields[3];
    account = std::move(parsed);
    return true;
}

bool parseCalendarLine(const std::string& value, PlannerCalendar& calendar) {
    std::vector<std::string> fields;
    splitFields(value, fields);
    if (fields.size() != 10) return false;
    PlannerCalendar parsed;
    uint32_t color = 0;
    int visible = 0;
    int readOnly = 0;
    if (!parseUint32(fields[0], parsed.id) || parsed.id == 0) return false;
    if (!parseUint32(fields[1], parsed.accountId)) return false;
    parsed.name = fields[2];
    if (!parseUint32(fields[3], color)) return false;
    if (!parseIntField(fields[4], visible)) return false;
    if (!parseIntField(fields[5], readOnly)) return false;
    parsed.remoteUrl = fields[6];
    parsed.syncToken = fields[7];
    parsed.ctag = fields[8];
    if (!parseUint32(fields[9], parsed.lastSync)) return false;
    parsed.color = static_cast<uint8_t>(color < ROSE_SWATCH_COUNT ? color : 0);
    parsed.visible = visible != 0;
    parsed.readOnly = readOnly != 0;
    calendar = std::move(parsed);
    return true;
}

bool parseTombstoneLine(const std::string& value, PlannerTombstone& tombstone) {
    std::vector<std::string> fields;
    splitFields(value, fields);
    if (fields.size() != 4) return false;
    PlannerTombstone parsed;
    uint32_t calendarId = 0;
    if (!parseDateKey(fields[0], parsed.dateKey)) return false;
    if (!parseUint32(fields[1], calendarId) || calendarId == 0) return false;
    if (fields[2].empty()) return false;
    parsed.calendarId = calendarId;
    parsed.uid = fields[2];
    parsed.etag = fields[3];
    tombstone = std::move(parsed);
    return true;
}

bool hasAccount(const PlannerDb& db, uint32_t id) {
    for (const PlannerAccount& account : db.accounts) {
        if (account.id == id) return true;
    }
    return false;
}

void seedItem(PlannerDb& db, std::vector<PlannerItem>& items, uint32_t now) {
    for (PlannerItem& item : items) {
        if (db.nextId == 0) db.nextId = 1;
        item.id = db.nextId++;
        item.created = now;
        item.modified = now;
        item.calendarId = PLANNER_DEFAULT_CALENDAR_ID;
    }
}

} // namespace

int plannerDateKey(const PlannerDate& date) {
    return date.year * 10000 + date.month * 100 + date.day;
}

const char* plannerKindName(PlannerItemKind kind) {
    switch (kind) {
        case PlannerItemKind::Event: return "event";
        case PlannerItemKind::Task: return "task";
        case PlannerItemKind::Note: return "note";
    }
    return "event";
}

const PlannerCalendar* findCalendar(const PlannerDb& db, uint32_t id) {
    for (const PlannerCalendar& calendar : db.calendars) {
        if (calendar.id == id) return &calendar;
    }
    return nullptr;
}

PlannerCalendar* findCalendar(PlannerDb& db, uint32_t id) {
    for (PlannerCalendar& calendar : db.calendars) {
        if (calendar.id == id) return &calendar;
    }
    return nullptr;
}

const PlannerAccount* findAccount(const PlannerDb& db, uint32_t id) {
    for (const PlannerAccount& account : db.accounts) {
        if (account.id == id) return &account;
    }
    return nullptr;
}

PlannerAccount* findAccount(PlannerDb& db, uint32_t id) {
    for (PlannerAccount& account : db.accounts) {
        if (account.id == id) return &account;
    }
    return nullptr;
}

PlannerCalendar& ensureDefaultCalendar(PlannerDb& db) {
    if (PlannerCalendar* existing = findCalendar(db, PLANNER_DEFAULT_CALENDAR_ID)) return *existing;

    PlannerCalendar personal;
    personal.id = PLANNER_DEFAULT_CALENDAR_ID;
    personal.accountId = PLANNER_LOCAL_ACCOUNT_ID;
    personal.name = "Personal";
    personal.color = 0;
    personal.visible = true;
    personal.readOnly = false;
    db.calendars.insert(db.calendars.begin(), personal);
    if (db.nextCalendarId <= PLANNER_DEFAULT_CALENDAR_ID) {
        db.nextCalendarId = PLANNER_DEFAULT_CALENDAR_ID + 1;
    }
    return db.calendars.front();
}

PlannerCalendar& addLocalCalendar(PlannerDb& db) {
    ensureDefaultCalendar(db);
    int number = 2;
    while (true) {
        const std::string candidate = "Calendar " + std::to_string(number);
        const bool used = std::any_of(db.calendars.begin(), db.calendars.end(), [&](const PlannerCalendar& calendar) {
            return calendar.name == candidate;
        });
        if (!used) break;
        ++number;
    }

    if (db.nextCalendarId < PLANNER_DEFAULT_CALENDAR_ID + 1) {
        db.nextCalendarId = PLANNER_DEFAULT_CALENDAR_ID + 1;
    }
    while (findCalendar(db, db.nextCalendarId) != nullptr) ++db.nextCalendarId;

    PlannerCalendar calendar;
    calendar.id = db.nextCalendarId++;
    calendar.accountId = PLANNER_LOCAL_ACCOUNT_ID;
    calendar.name = "Calendar " + std::to_string(number);
    calendar.color = static_cast<uint8_t>((number - 1) % ROSE_SWATCH_COUNT);
    calendar.visible = true;
    calendar.readOnly = false;
    db.calendars.push_back(calendar);
    return db.calendars.back();
}

size_t countCalendarItems(const PlannerDb& db, uint32_t calendarId) {
    size_t count = 0;
    for (const auto& entry : db.items) {
        for (const PlannerItem& item : entry.second) {
            if (item.calendarId == calendarId) ++count;
        }
    }
    return count;
}

void upgradePlannerDb(PlannerDb& db) {
    ensureDefaultCalendar(db);

    uint32_t maxItemId = 0;
    for (auto& entry : db.items) {
        for (PlannerItem& item : entry.second) {
            if (item.calendarId == 0 || findCalendar(db, item.calendarId) == nullptr) {
                item.calendarId = PLANNER_DEFAULT_CALENDAR_ID;
            }
            if (item.kind != PlannerItemKind::Event || item.startMinutes < 0 || !reminderValid(item.reminderMinutes)) {
                item.reminderMinutes = REMINDER_NONE;
            }
            if (item.id != 0) maxItemId = std::max(maxItemId, item.id);
        }
    }
    if (db.nextId <= maxItemId) db.nextId = maxItemId + 1;
    if (db.nextId == 0) db.nextId = 1;

    for (PlannerTombstone& tombstone : db.tombstones) {
        if (tombstone.calendarId == 0 || findCalendar(db, tombstone.calendarId) == nullptr) {
            tombstone.calendarId = PLANNER_DEFAULT_CALENDAR_ID;
        }
    }

    uint32_t maxCalendarId = 0;
    for (const PlannerCalendar& calendar : db.calendars) maxCalendarId = std::max(maxCalendarId, calendar.id);
    if (db.nextCalendarId <= maxCalendarId) db.nextCalendarId = maxCalendarId + 1;
    if (db.nextCalendarId <= PLANNER_DEFAULT_CALENDAR_ID) db.nextCalendarId = PLANNER_DEFAULT_CALENDAR_ID + 1;

    uint32_t maxAccountId = 0;
    for (const PlannerAccount& account : db.accounts) maxAccountId = std::max(maxAccountId, account.id);
    if (db.nextAccountId <= maxAccountId) db.nextAccountId = maxAccountId + 1;
    if (db.nextAccountId == 0) db.nextAccountId = 1;
}

std::string serializePlannerDb(const PlannerDb& db) {
    std::string out;
    out += "version: " + std::to_string(PLANNER_DB_VERSION) + "\n";
    out += std::string("seeded: ") + (db.seeded ? "1" : "0") + "\n";
    out += "next_id: " + std::to_string(db.nextId == 0 ? 1 : db.nextId) + "\n";
    out += "next_account_id: " + std::to_string(db.nextAccountId == 0 ? 1 : db.nextAccountId) + "\n";
    out += "next_calendar_id: " + std::to_string(db.nextCalendarId == 0 ? PLANNER_DEFAULT_CALENDAR_ID + 1 : db.nextCalendarId) + "\n";
    for (const std::string& line : db.extraLines) {
        if (!line.empty()) out += line + "\n";
    }
    for (const PlannerAccount& account : db.accounts) {
        out += "account: " + std::to_string(account.id) + "|" + escapeField(account.name) + "|" +
            escapeField(account.serverUrl) + "|" + escapeField(account.username) + "\n";
    }
    for (const PlannerCalendar& calendar : db.calendars) {
        out += "calendar: " + std::to_string(calendar.id) + "|" + std::to_string(calendar.accountId) + "|" +
            escapeField(calendar.name) + "|" + std::to_string(calendar.color) + "|" + (calendar.visible ? "1" : "0") +
            "|" + (calendar.readOnly ? "1" : "0") + "|" + escapeField(calendar.remoteUrl) + "|" +
            escapeField(calendar.syncToken) + "|" + escapeField(calendar.ctag) + "|" +
            std::to_string(calendar.lastSync) + "\n";
    }
    for (const auto& entry : db.items) {
        const std::string date = formatDateKey(entry.first);
        for (const PlannerItem& item : entry.second) {
            out += "item: " + date + "|" + std::to_string(item.id) + "|" + plannerKindName(item.kind) + "|" +
                std::to_string(item.color) + "|" + (item.done ? "1" : "0") + "|" +
                std::to_string(item.startMinutes) + "|" + std::to_string(item.created) + "|" +
                std::to_string(item.modified) + "|" + std::to_string(item.calendarId) + "|" +
                escapeField(item.uid) + "|" + escapeField(item.etag) + "|" +
                std::to_string(item.syncedModified) + "|" + std::to_string(item.remoteModified) + "|" +
                (item.dirty ? "1" : "0") + "|" + escapeField(item.title) + "|" + escapeField(item.notes) + "|" +
                std::to_string(item.reminderMinutes) + "\n";
        }
    }
    for (const PlannerTombstone& tombstone : db.tombstones) {
        out += "deleted: " + formatDateKey(tombstone.dateKey) + "|" + std::to_string(tombstone.calendarId) + "|" +
            escapeField(tombstone.uid) + "|" + escapeField(tombstone.etag) + "\n";
    }
    return out;
}

bool parsePlannerDb(const std::string& text, PlannerDb& out) {
    PlannerDb parsed;
    bool seenVersion = false;
    uint32_t version = 0;
    std::vector<std::pair<int, PlannerItem>> loaded;
    std::vector<PlannerTombstone> loadedTombstones;

    size_t position = 0;
    while (position < text.size()) {
        size_t end = text.find('\n', position);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(position, end - position);
        position = end + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;

        const size_t colon = line.find(':');
        if (colon == std::string::npos) {
            parsed.extraLines.push_back(line);
            continue;
        }
        std::string key = line.substr(0, colon);
        while (!key.empty() && (key.back() == ' ' || key.back() == '\t')) key.pop_back();
        std::string value = line.substr(colon + 1);
        if (!value.empty() && value.front() == ' ') value.erase(value.begin());

        if (key == "version") {
            uint32_t fileVersion = 0;
            if (!parseUint32(value, fileVersion)) return false;
            if (fileVersion < PLANNER_OLDEST_DB_VERSION || fileVersion > PLANNER_DB_VERSION) return false;
            version = fileVersion;
            parsed.version = version;
            seenVersion = true;
            continue;
        }
        if (!seenVersion && (key == "seeded" || key == "next_id" || key == "item" || key == "next_account_id" ||
            key == "next_calendar_id" || key == "account" || key == "calendar" || key == "deleted")) {
            // Header fields before the version line are not a RosePlanner file.
            return false;
        }
        if (key == "seeded") {
            uint32_t flag = 0;
            if (parseUint32(value, flag)) parsed.seeded = flag != 0;
        } else if (key == "next_id") {
            uint32_t next = 0;
            if (parseUint32(value, next) && next > 0) parsed.nextId = next;
        } else if (key == "next_account_id") {
            uint32_t next = 0;
            if (parseUint32(value, next) && next > 0) parsed.nextAccountId = next;
        } else if (key == "next_calendar_id") {
            uint32_t next = 0;
            if (parseUint32(value, next) && next > 0) parsed.nextCalendarId = next;
        } else if (key == "account") {
            PlannerAccount account;
            if (!parseAccountLine(value, account)) continue;
            if (!hasAccount(parsed, account.id)) parsed.accounts.push_back(std::move(account));
        } else if (key == "calendar") {
            PlannerCalendar calendar;
            if (!parseCalendarLine(value, calendar)) continue;
            if (findCalendar(parsed, calendar.id) == nullptr) parsed.calendars.push_back(std::move(calendar));
        } else if (key == "item") {
            int dateKey = 0;
            PlannerItem item;
            if (seenVersion && parseItemLine(value, version, dateKey, item)) {
                loaded.emplace_back(dateKey, std::move(item));
            }
            // A malformed item line is skipped so the rest of the database stays usable.
        } else if (key == "deleted") {
            PlannerTombstone tombstone;
            if (parseTombstoneLine(value, tombstone)) loadedTombstones.push_back(std::move(tombstone));
        } else {
            parsed.extraLines.push_back(line);
        }
    }
    if (!seenVersion) return false;

    // next_id must be beyond every stored id (also repairs hand-edited files).
    std::vector<uint32_t> knownIds;
    uint32_t maxId = 0;
    for (const auto& entry : loaded) {
        if (entry.second.id != 0) {
            knownIds.push_back(entry.second.id);
            maxId = std::max(maxId, entry.second.id);
        }
    }
    if (parsed.nextId <= maxId) parsed.nextId = maxId + 1;
    if (parsed.nextId == 0) parsed.nextId = 1;

    // Give missing, zero or duplicate ids a fresh identity that no other item
    // uses, keeping day order. Every stored id stays stable across reloads.
    std::vector<uint32_t> seenIds;
    for (auto& entry : loaded) {
        PlannerItem& item = entry.second;
        const bool duplicate = std::find(seenIds.begin(), seenIds.end(), item.id) != seenIds.end();
        if (item.id == 0 || duplicate) {
            while (std::find(knownIds.begin(), knownIds.end(), parsed.nextId) != knownIds.end()) {
                ++parsed.nextId;
            }
            item.id = parsed.nextId++;
            knownIds.push_back(item.id);
        }
        seenIds.push_back(item.id);
        parsed.items[entry.first].push_back(std::move(item));
    }
    parsed.tombstones = std::move(loadedTombstones);

    // Upgrade v1 contents (default calendar and cross references). db.version
    // stays at the version that was read so the caller can save the new file.
    upgradePlannerDb(parsed);
    out = std::move(parsed);
    return true;
}

size_t seedPlannerDemo(PlannerDb& db, const PlannerDate& anyDayInMonth, uint32_t now) {
    ensureDefaultCalendar(db);
    size_t added = 0;
    const PlannerDate start = monthGridStart({anyDayInMonth.year, anyDayInMonth.month, 1});
    for (int index = 0; index < board::CELL_COUNT; ++index) {
        const PlannerDate date = addDays(start, index);
        const int key = plannerDateKey(date);
        if (db.items.find(key) != db.items.end()) continue;

        std::vector<PlannerItem> items = demoItemsForDate(date);
        if (items.empty()) continue;
        seedItem(db, items, now);
        added += items.size();
        db.items.emplace(key, std::move(items));
    }
    db.seeded = true;
    return added;
}
