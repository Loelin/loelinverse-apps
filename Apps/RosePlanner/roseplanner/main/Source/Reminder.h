#pragma once

#include "PlannerData.h"

#include <cstdint>
#include <string>

// Event reminder presets and pure due-time calculation. No LVGL or platform
// dependencies, so reminders are covered by the host tests and shared by the
// UI and the background reminder service module.

/** Stored reminder value meaning "no reminder". */
constexpr int REMINDER_NONE = -1;
/** Stored reminder value meaning "notify when the event starts". */
constexpr int REMINDER_AT_START = 0;
/** Largest accepted lead time in minutes (7 days). */
constexpr int REMINDER_MAX_MINUTES = 7 * 24 * 60;
/** How long after its trigger a reminder may still fire (late timer tick or app launch). */
constexpr int REMINDER_GRACE_MINUTES = 5;

constexpr int REMINDER_PRESET_COUNT = 7;
/** Off, At start, 5 min, 15 min, 30 min, 1 hr, 1 day. */
extern const int REMINDER_PRESETS[REMINDER_PRESET_COUNT];

/** True for REMINDER_NONE or a lead time from 0 through REMINDER_MAX_MINUTES. */
bool reminderValid(int minutes);

/** Short chip label for a preset: "Off", "At start", "15 min", "1 hr", "1 day". */
const char* reminderPresetLabel(int minutes);

/** List-row summary: "At start", "15 min before", "1 hr before", "1 day before"; empty for none. */
std::string reminderSummary(int minutes);

/**
 * Notification message for an event that is `minutesUntilStart` away (0 or
 * less means starting now), with its start time formatted as HH:MM.
 */
std::string reminderMessage(const std::string& title, int minutesUntilStart, int startMinutes);

/** Stable key for deduplicating one occurrence/reminder combination. */
std::string reminderKey(int eventDateKey, uint32_t itemId, int startMinutes, int reminderMinutes);

/**
 * True when an event reminder should fire at `nowMinutes` on `today`:
 * the trigger moment (start minus reminder lead) has been reached and is less
 * than REMINDER_GRACE_MINUTES ago. Only timed Event items with a valid
 * reminder can trigger. When due, `minutesUntilStart` (optional) receives the
 * minutes from now until the event start (0 when it has started).
 */
bool reminderTriggered(const PlannerItem& item, int eventDateKey, const PlannerDate& today, int nowMinutes,
                       int* minutesUntilStart = nullptr);

// ---------------------------------------------------------------------------
// Daily summary notification
// ---------------------------------------------------------------------------

/** Default notification time (08:00) and stepper step for the daily summary. */
constexpr int DAILY_SUMMARY_DEFAULT_MINUTES = 8 * 60;
constexpr int DAILY_SUMMARY_STEP_MINUTES = 30;
/** How long after the chosen time the summary may still fire (late poll or boot). */
constexpr int DAILY_SUMMARY_GRACE_MINUTES = 5;

/** Options for the once-a-day summary notification. */
struct DailySummarySettings {
    bool enabled = false;
    /** Minutes since local midnight, 00:00 through 23:30 in 30-minute steps. */
    int minutes = DAILY_SUMMARY_DEFAULT_MINUTES;
    /** Include incomplete tasks on today's date. */
    bool pendingTasks = true;
    /** Include events on today's date. */
    bool events = true;
    /** Include all tasks due on today's date (pending and completed). */
    bool tasksDue = true;
};

/** Counts for one day, limited to visible calendars. */
struct DailySummaryCounts {
    int pendingTasks = 0;
    int events = 0;
    int tasksDue = 0;
};

/** True for a time of day from 00:00 through 23:59. */
bool dailySummaryTimeValid(int minutes);

/** Clamps the time into the day and aligns it to DAILY_SUMMARY_STEP_MINUTES. */
void normalizeDailySummarySettings(DailySummarySettings& settings);

/**
 * True when the summary should fire at `nowMinutes` on the current day:
 * enabled, the chosen time has been reached, and it is less than
 * DAILY_SUMMARY_GRACE_MINUTES ago.
 */
bool dailySummaryTriggered(const DailySummarySettings& settings, int nowMinutes);

/** Counts events, pending tasks and all tasks due on `date` in visible calendars. */
DailySummaryCounts dailySummaryCounts(const PlannerDb& db, const PlannerDate& date);

/** Notification body, e.g. "Today: 2 pending tasks, 1 event, 3 tasks due". */
std::string dailySummaryMessage(const DailySummarySettings& settings, const DailySummaryCounts& counts);

/** Stable key for deduplicating one day's summary notification. */
std::string dailySummaryKey(int dateKey);
