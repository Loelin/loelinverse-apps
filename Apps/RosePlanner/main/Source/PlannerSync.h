#pragma once

#include "PlannerData.h"

#include <cstdint>
#include <string>
#include <vector>

// Transport-independent multi-calendar sync scaffolding.
//
// A CalDAV client fetches the remote resources of ONE calendar collection,
// decodes them into PlannerRemoteItems (the transport expands recurrence and
// splits items per day) and calls planCalendarSync(). The returned plan says
// what to upload/delete with ETag preconditions and is the new local state for
// that calendar. applySyncPlan() writes it back into the database.
//
// Nothing here performs network I/O, so the merge rules are covered by host
// tests. CardDAV contacts are a separate service and do not pass through this
// planner; only calendars (events, tasks, notes) do.

struct PlannerDatedItem {
    int dateKey = 0;
    PlannerItem item {};
};

struct PlannerRemoteItem {
    int dateKey = 0;
    std::string uid;      // iCalendar UID of the remote resource
    std::string etag;     // ETag of the remote resource
    uint32_t modified = 0; // LAST-MODIFIED/DTSTAMP in seconds since 1970 (0 when unknown)
    /** Parsed remote fields. uid, etag, calendarId and sync metadata come from the fields above. */
    PlannerItem item {};
};

struct PlannerSyncPlan {
    /** Local items of this calendar after applying remote changes and local uploads. */
    std::vector<PlannerDatedItem> local;
    /**
     * Items to PUT. item.etag is the base ETag the upload was based on:
     * empty means "If-None-Match: *" (new resource or resurrected item),
     * otherwise send "If-Match: <etag>".
     */
    std::vector<PlannerDatedItem> uploads;
    /** Tombstones to DELETE on the server (uid and last known etag). */
    std::vector<PlannerTombstone> deletes;
    /** Tombstones that stay pending: read-only calendars and other calendars' tombstones. */
    std::vector<PlannerTombstone> pendingDeletes;
    /** A local and a remote edit collided; the newer modification (local only when strictly newer) won. */
    int conflicts = 0;
    int downloaded = 0;
    int uploaded = 0;
};

/**
 * Plans one sync pass for one calendar collection.
 *
 * Rules:
 * - Local items without a uid are uploaded as new resources (unless read-only).
 * - Clean local items take the remote version when its ETag changed (ETag equals
 *   the stored one and both exist; otherwise remote modified > syncedModified).
 * - Dirty local items with no remote change are uploaded on top of the remote ETag.
 * - Dirty local items with a remote change conflict: the item with the newer
 *   `modified` wins; a tie goes to the remote. A remote win clears dirty.
 * - A remote deletion removes a clean/unmodified local item; a dirty local item
 *   modified after its last sync is uploaded again (resurrected).
 * - Tombstones for this calendar become remote deletes (kept pending when read-only).
 * - Remote items not known locally and not tombstoned are inserted with fresh ids.
 * - Read-only calendars never upload or delete; local state only follows remote.
 *
 * @param nextId[in,out] allocator for new local ids (needed when a remote item is inserted)
 */
PlannerSyncPlan planCalendarSync(uint32_t calendarId, const std::vector<PlannerDatedItem>& local,
                                 const std::vector<PlannerTombstone>& tombstones,
                                 const std::vector<PlannerRemoteItem>& remote, uint32_t now, bool readOnly,
                                 uint32_t& nextId);

/** Flattens all stored items that belong to one calendar (ascending dates, in-day order). */
std::vector<PlannerDatedItem> collectCalendarItems(const PlannerDb& db, uint32_t calendarId);

/**
 * Replaces one calendar's items and matching tombstones with the plan's local
 * state and pending deletes. Other calendars are untouched. The caller updates
 * db.nextId with the nextId reference passed to planCalendarSync().
 */
void applySyncPlan(PlannerDb& db, uint32_t calendarId, const PlannerSyncPlan& plan);
