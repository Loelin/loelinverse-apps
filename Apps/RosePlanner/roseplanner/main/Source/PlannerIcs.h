#pragma once

#include "PlannerSync.h"

#include <cstdint>
#include <string>

// Pure iCalendar (RFC 5545) codec for CalDAV resources. No network or LVGL
// dependencies, so event/task/note conversion is covered by the host tests.
//
// Each CalDAV resource becomes one PlannerRemoteItem:
//   VEVENT   -> Event (timed DTSTART, or untimed when DATE-only)
//   VTODO    -> Task  (DTSTART/DUE, completion from STATUS/PERCENT-COMPLETE)
//   VJOURNAL -> Note  (untimed; date from DTSTART or DTSTAMP)
//
// RosePlanner's own swatch index round-trips through the extension property
// X-ROSEPLANNER-COLOR. A timed event's reminder is carried as a DISPLAY
// VALARM with a relative TRIGGER (for example -PT15M). Recurring resources
// (RRULE/RDATE) are imported at their DTSTART occurrence for now; the flag is
// reported so callers can note the limitation.

/** UID derived from a resource href, e.g. ".../abc123.ics" -> "abc123". */
std::string plannerIcsUidFromHref(const std::string& href);

/**
 * Decodes the first VEVENT/VTODO/VJOURNAL in an iCalendar document.
 * @param fallbackUid UID to use when the component has none (usually from href)
 * @param fallbackColor swatch index used when X-ROSEPLANNER-COLOR is absent
 * @param out filled on success
 * @param recurring optional; set to true when the component has RRULE or RDATE
 * @return false when there is no supported component, it is cancelled, or it
 *         has no usable date.
 */
bool decodePlannerIcs(const std::string& ics, const std::string& etag, const std::string& fallbackUid,
                      uint8_t fallbackColor, PlannerRemoteItem& out, bool* recurring = nullptr);

/** Encodes one dated item as a VCALENDAR with a single VEVENT/VTODO/VJOURNAL. */
std::string encodePlannerIcs(const PlannerDatedItem& entry, uint32_t now);
