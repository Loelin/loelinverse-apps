#pragma once

#include "Date.h"

#include <cstdint>
#include <string>
#include <vector>

// Deterministic sample content for the design scaffold. Stage B replaces this
// with the real local store and the later CalDAV cache.

enum class PlannerItemKind : uint8_t {
    Event,
    Task,
    Note,
};

struct PlannerItem {
    PlannerItemKind kind = PlannerItemKind::Event;
    std::string title;
    uint8_t color = 0;
    bool done = false;
    /** Minutes since local midnight, or -1 when the item is untimed (all-day). */
    int startMinutes = -1;
    /** Extra details for events/tasks, or the body of a Note item. */
    std::string notes;

    // Persistent identity and metadata (assigned by the store/editor; 0 for a
    // fresh draft). Seconds since 1970, valid until 2106.
    uint32_t id = 0;
    uint32_t created = 0;
    uint32_t modified = 0;

    // Multi-calendar and CalDAV sync metadata. Items in a local calendar (or
    // not yet uploaded) leave uid/etag empty; sync is scaffolding for now.
    uint32_t calendarId = 1;
    std::string uid {};
    std::string etag {};
    uint32_t syncedModified = 0;
    uint32_t remoteModified = 0;
    bool dirty = false;

    /** Minutes before start to notify (-1 = no reminder, 0 = at start); timed events only. */
    int reminderMinutes = -1;
};

/** Events first, then open tasks, then notes, then completed tasks. */
std::vector<PlannerItem> demoItemsForDate(const PlannerDate& date);

/**
 * All items whose start time falls in one of the six four-hour week-view slots,
 * in chronological order. Untimed items (including notes) belong to slot 0.
 */
std::vector<PlannerItem> demoItemsForWeekSlot(const PlannerDate& date, int slot);
