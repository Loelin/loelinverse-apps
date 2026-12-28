#pragma once

#include "Date.h"
#include "DemoData.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

// Versioned, line-based database for RosePlanner's local store. No LVGL or
// platform dependencies, so serialization, parsing, migration and first-run
// seeding are covered by the host tests.
//
// Version 2 adds multiple calendars: local calendars and (scaffolding for
// CalDAV) remote calendars grouped under accounts, items tagged with a
// calendar and sync metadata, and tombstones for local deletions of synced
// items. Version 3 appends the per-event reminder lead time (minutes before
// start, -1 for none) to each item record. Older files are upgraded in memory
// when read.

constexpr uint32_t PLANNER_DB_VERSION = 3;
constexpr uint32_t PLANNER_OLDEST_DB_VERSION = 1;
constexpr uint32_t PLANNER_LOCAL_ACCOUNT_ID = 0;
constexpr uint32_t PLANNER_DEFAULT_CALENDAR_ID = 1;

/** A CalDAV/CardDAV server login. Passwords are never written to planner.db. */
struct PlannerAccount {
    uint32_t id = 0;
    std::string name;
    std::string serverUrl;
    std::string username;
};

/** A calendar collection: local (accountId 0) or remote (scaffolding for CalDAV). */
struct PlannerCalendar {
    uint32_t id = 0;
    uint32_t accountId = 0;
    std::string name;
    /** Palette index for this calendar's tag; item colours stay independent. */
    uint8_t color = 0;
    bool visible = true;
    bool readOnly = false;
    /** CalDAV collection URL, sync token and CTag; empty/0 for local calendars. */
    std::string remoteUrl;
    std::string syncToken;
    std::string ctag;
    uint32_t lastSync = 0;
};

/** A local deletion of a synced item, waiting for the remote DELETE. */
struct PlannerTombstone {
    int dateKey = 0;
    uint32_t calendarId = 0;
    std::string uid;
    std::string etag;
};

struct PlannerDb {
    /** Version of the file that was read (serialize always writes PLANNER_DB_VERSION). */
    uint32_t version = PLANNER_DB_VERSION;
    /** True once the first-run sample content has been created (or the user started fresh). */
    bool seeded = false;
    /** Next item id to hand out; always greater than every stored id. */
    uint32_t nextId = 1;
    uint32_t nextAccountId = 1;
    uint32_t nextCalendarId = PLANNER_DEFAULT_CALENDAR_ID + 1;
    std::vector<PlannerAccount> accounts;
    std::vector<PlannerCalendar> calendars;
    /** Items per day, keyed by plannerDateKey(): year * 10000 + month * 100 + day. */
    std::map<int, std::vector<PlannerItem>> items;
    std::vector<PlannerTombstone> tombstones;
    /** Unknown top-level lines, kept verbatim so newer fields survive a rewrite. */
    std::vector<std::string> extraLines;
};

/** Calendar date to map key: 26 December 2026 -> 20261226. */
int plannerDateKey(const PlannerDate& date);

/** The persisted spelling of PlannerItemKind: "event", "task" or "note". */
const char* plannerKindName(PlannerItemKind kind);

/** Finds a calendar by id, or nullptr. */
const PlannerCalendar* findCalendar(const PlannerDb& db, uint32_t id);
PlannerCalendar* findCalendar(PlannerDb& db, uint32_t id);
/** Finds an account by id, or nullptr. */
const PlannerAccount* findAccount(const PlannerDb& db, uint32_t id);
PlannerAccount* findAccount(PlannerDb& db, uint32_t id);

/**
 * Returns the default local "Personal" calendar, creating it (and keeping it
 * first) when missing. Every database has this calendar.
 */
PlannerCalendar& ensureDefaultCalendar(PlannerDb& db);

/**
 * Adds a visible local calendar named with the smallest unused "Calendar N"
 * (N >= 2) and a cycling palette colour, and returns it.
 */
PlannerCalendar& addLocalCalendar(PlannerDb& db);

/** Number of stored items across all dates that belong to a calendar. */
size_t countCalendarItems(const PlannerDb& db, uint32_t calendarId);

/**
 * Repairs cross references after loading or before saving: ensures the default
 * calendar exists, points items and tombstones with unknown calendar ids at it,
 * and raises the next-id counters above every stored id.
 */
void upgradePlannerDb(PlannerDb& db);

/**
 * Serializes the database as UTF-8 text, one record per line:
 *
 *   version: 3
 *   seeded: 1
 *   next_id: 12
 *   next_account_id: 1
 *   next_calendar_id: 3
 *   account: id|name|serverUrl|username
 *   calendar: id|accountId|name|color|visible|readOnly|remoteUrl|syncToken|ctag|lastSync
 *   item: YYYY-MM-DD|id|kind|color|done|start|created|modified|calendarId|uid|etag|syncedModified|remoteModified|dirty|title|notes|reminder
 *   deleted: YYYY-MM-DD|calendarId|uid|etag
 *
 * Text fields escape backslash, pipe, newline and carriage return as \\, \p,
 * \n and \r so every record stays on one line.
 */
std::string serializePlannerDb(const PlannerDb& db);

/**
 * Parses a version 1, 2 or 3 database into the current in-memory layout.
 * Returns false when the text has no supported version header. Version 1 items
 * are upgraded to the default calendar with empty sync metadata; version 2
 * items get no reminder. db.version keeps the version that was read so a
 * caller can save the upgraded file. Malformed record lines are skipped;
 * missing, zero or duplicate ids get fresh ids.
 */
bool parsePlannerDb(const std::string& text, PlannerDb& out);

/**
 * First-run sample content: fills the 42 days of the month board containing
 * `anyDayInMonth` with DemoData items in the default calendar. Dates that
 * already have an entry are left alone, so seeding is safe to retry. New items
 * get ids from db.nextId and `now` as both created and modified timestamps.
 * @return the number of items added
 */
size_t seedPlannerDemo(PlannerDb& db, const PlannerDate& anyDayInMonth, uint32_t now);
