#include "PlannerSync.h"

#include "ColorMath.h"
#include "Reminder.h"

#include <algorithm>
#include <utility>

namespace {

constexpr int MINUTES_PER_DAY = 24 * 60;

void sanitizeItem(PlannerItem& item) {
    if (item.color >= ROSE_SWATCH_COUNT) item.color = 0;
    if (item.startMinutes < -1 || item.startMinutes >= MINUTES_PER_DAY) item.startMinutes = -1;
    if (item.kind != PlannerItemKind::Event || item.startMinutes < 0 || !reminderValid(item.reminderMinutes)) {
        item.reminderMinutes = REMINDER_NONE;
    }
}

PlannerItem mergeRemote(const PlannerItem& local, const PlannerRemoteItem& remote, uint32_t calendarId) {
    PlannerItem merged = remote.item;
    merged.id = local.id;
    merged.created = local.created != 0 ? local.created
        : (remote.item.created != 0 ? remote.item.created : remote.modified);
    merged.modified = remote.modified != 0 ? remote.modified : remote.item.modified;
    merged.calendarId = calendarId;
    merged.uid = remote.uid;
    merged.etag = remote.etag;
    merged.syncedModified = remote.modified;
    merged.remoteModified = remote.modified;
    merged.dirty = false;
    sanitizeItem(merged);
    return merged;
}

} // namespace

std::vector<PlannerDatedItem> collectCalendarItems(const PlannerDb& db, uint32_t calendarId) {
    std::vector<PlannerDatedItem> out;
    for (const auto& entry : db.items) {
        for (const PlannerItem& item : entry.second) {
            if (item.calendarId == calendarId) out.push_back({entry.first, item});
        }
    }
    return out;
}

PlannerSyncPlan planCalendarSync(uint32_t calendarId, const std::vector<PlannerDatedItem>& local,
                                 const std::vector<PlannerTombstone>& tombstones,
                                 const std::vector<PlannerRemoteItem>& remote, uint32_t now, bool readOnly,
                                 uint32_t& nextId) {
    PlannerSyncPlan plan;
    if (nextId == 0) nextId = 1;

    // Index valid remote resources by uid; the first resource with a uid wins.
    std::vector<const PlannerRemoteItem*> remoteList;
    for (const PlannerRemoteItem& item : remote) {
        if (item.uid.empty()) continue;
        const bool duplicate = std::any_of(remoteList.begin(), remoteList.end(), [&](const PlannerRemoteItem* other) {
            return other->uid == item.uid;
        });
        if (!duplicate) remoteList.push_back(&item);
    }
    const auto findRemote = [&](const std::string& uid) -> const PlannerRemoteItem* {
        for (const PlannerRemoteItem* item : remoteList) {
            if (item->uid == uid) return item;
        }
        return nullptr;
    };

    // Tombstones for this calendar become deletes, unless the calendar is read-only.
    std::vector<std::string> deletingUids;
    for (const PlannerTombstone& tombstone : tombstones) {
        if (tombstone.calendarId != calendarId) {
            plan.pendingDeletes.push_back(tombstone);
            continue;
        }
        if (tombstone.uid.empty()) continue;
        if (readOnly) {
            plan.pendingDeletes.push_back(tombstone);
            continue;
        }
        plan.deletes.push_back(tombstone);
        deletingUids.push_back(tombstone.uid);
    }
    const auto isDeleting = [&](const std::string& uid) {
        return std::find(deletingUids.begin(), deletingUids.end(), uid) != deletingUids.end();
    };

    std::vector<std::string> matchedRemoteUids;

    for (const PlannerDatedItem& entry : local) {
        PlannerItem item = entry.item;
        item.calendarId = calendarId;

        // Locally deleted synced item: drop it here; its tombstone removes the resource.
        if (!item.uid.empty() && isDeleting(item.uid)) continue;

        if (item.uid.empty()) {
            if (readOnly) {
                // A read-only calendar has no uploads; keep local-only data untouched.
                plan.local.push_back({entry.dateKey, item});
                continue;
            }
            if (item.id == 0) item.id = nextId++;
            item.uid = "rp-" + std::to_string(calendarId) + "-" + std::to_string(item.id);
            while (findRemote(item.uid) != nullptr) item.uid += "x";
            item.dirty = true;
            item.etag.clear();
            plan.local.push_back({entry.dateKey, item});
            plan.uploads.push_back({entry.dateKey, item});
            plan.uploaded++;
            continue;
        }

        const PlannerRemoteItem* match = findRemote(item.uid);
        if (match == nullptr) {
            // The remote resource is gone. A local edit newer than the last sync
            // resurrects it; otherwise the remote deletion wins and it is dropped.
            if (!readOnly && item.dirty && item.modified > item.syncedModified) {
                item.etag.clear();
                item.remoteModified = item.modified;
                plan.local.push_back({entry.dateKey, item});
                plan.uploads.push_back({entry.dateKey, item});
                plan.uploaded++;
            }
            continue;
        }
        matchedRemoteUids.push_back(item.uid);

        const bool compareEtag = !match->etag.empty() && !item.etag.empty();
        const bool remoteChanged = compareEtag ? match->etag != item.etag : match->modified > item.syncedModified;
        const bool localChanged = item.dirty;

        if (localChanged && remoteChanged) {
            plan.conflicts++;
            const bool localWins = !readOnly && item.modified > match->modified;
            if (localWins) {
                item.etag = match->etag;
                plan.local.push_back({entry.dateKey, item});
                plan.uploads.push_back({entry.dateKey, item});
                plan.uploaded++;
            } else {
                const PlannerItem merged = mergeRemote(item, *match, calendarId);
                plan.local.push_back({match->dateKey != 0 ? match->dateKey : entry.dateKey, merged});
                plan.downloaded++;
            }
        } else if (localChanged) {
            if (readOnly) {
                plan.local.push_back({entry.dateKey, item});
            } else {
                item.etag = match->etag;
                plan.local.push_back({entry.dateKey, item});
                plan.uploads.push_back({entry.dateKey, item});
                plan.uploaded++;
            }
        } else if (remoteChanged) {
            const PlannerItem merged = mergeRemote(item, *match, calendarId);
            plan.local.push_back({match->dateKey != 0 ? match->dateKey : entry.dateKey, merged});
            plan.downloaded++;
        } else {
            plan.local.push_back({entry.dateKey, item});
        }
    }

    // Remote resources without a local counterpart become new clean local items.
    for (const PlannerRemoteItem* remoteItem : remoteList) {
        if (isDeleting(remoteItem->uid)) continue;
        if (std::find(matchedRemoteUids.begin(), matchedRemoteUids.end(), remoteItem->uid) != matchedRemoteUids.end()) {
            continue;
        }
        PlannerItem item = remoteItem->item;
        item.id = nextId++;
        item.calendarId = calendarId;
        item.uid = remoteItem->uid;
        item.etag = remoteItem->etag;
        item.created = remoteItem->modified != 0 ? remoteItem->modified : now;
        item.modified = remoteItem->modified != 0 ? remoteItem->modified : now;
        item.syncedModified = remoteItem->modified;
        item.remoteModified = remoteItem->modified;
        item.dirty = false;
        sanitizeItem(item);
        plan.local.push_back({remoteItem->dateKey, item});
        plan.downloaded++;
    }

    return plan;
}

void applySyncPlan(PlannerDb& db, uint32_t calendarId, const PlannerSyncPlan& plan) {
    // Remove this calendar's items, dropping dates that become empty.
    for (auto it = db.items.begin(); it != db.items.end();) {
        std::vector<PlannerItem>& items = it->second;
        items.erase(std::remove_if(items.begin(), items.end(), [&](const PlannerItem& item) {
            return item.calendarId == calendarId;
        }), items.end());
        if (items.empty()) it = db.items.erase(it);
        else ++it;
    }
    for (const PlannerDatedItem& entry : plan.local) {
        if (entry.dateKey == 0) continue;
        db.items[entry.dateKey].push_back(entry.item);
    }

    // Replace this calendar's tombstones with the pending ones.
    db.tombstones.erase(std::remove_if(db.tombstones.begin(), db.tombstones.end(), [&](const PlannerTombstone& tombstone) {
        return tombstone.calendarId == calendarId;
    }), db.tombstones.end());
    for (const PlannerTombstone& tombstone : plan.pendingDeletes) {
        if (tombstone.calendarId == calendarId) db.tombstones.push_back(tombstone);
    }
}
