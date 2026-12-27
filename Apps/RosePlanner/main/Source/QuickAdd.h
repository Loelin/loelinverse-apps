#pragma once

#include "Date.h"
#include "DemoData.h"

#include <string>

// Rule-based natural-language quick add. No LVGL or platform dependencies, so
// the parser runs on the host in the logic tests and on-device in Day view.

struct QuickAddResult {
    /** False only when the input has no usable text at all. */
    bool valid = false;
    PlannerItem item {};
    /** Resolved date: an explicit date from the text, or the default date. */
    PlannerDate date {};
    /** True when the text itself named a day (today/tomorrow/weekday/date). */
    bool hasDate = false;
    /** True when the text itself named a time. */
    bool hasTime = false;
};

/**
 * Parses one phrase, for example:
 *   "Lunch with Sam Friday 1pm"  -> Event on the next Friday at 13:00
 *   "pay rent tomorrow"          -> Task on the following day, untimed
 *   "note: party checklist"      -> Note titled "Party checklist"
 *   "Dentist Thu 8am !teal"      -> Event at 08:00 in the Teal swatch
 *
 * - Prefixes: note:, task:, todo:, event: (case-insensitive)
 * - Times: 8am, 8:30 pm, 20:30, at 8, noon, midnight, morning, afternoon,
 *   evening, tonight (today at 20:00)
 * - Dates: today, tomorrow, weekday names (next on or after `today`),
 *   "next friday", "this friday", 26 Dec, Dec 26, 26 December 2027,
 *   2026-12-26, 26/12, 26/12/2026
 * - Colours: !blue, !teal, !green, !amber, !orange, !rose, !violet, !slate
 *
 * Relative dates resolve against `today`. Without a date in the text the item
 * is placed on `defaultDate`. Events without a time and all tasks without a
 * time are untimed (startMinutes = -1); notes are always untimed.
 */
QuickAddResult parseQuickAdd(const std::string& text, const PlannerDate& today, const PlannerDate& defaultDate);
