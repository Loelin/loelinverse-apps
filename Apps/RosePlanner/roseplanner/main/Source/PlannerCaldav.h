#pragma once

#include "PlannerCaldavParsing.h"
#include "PlannerData.h"
#include "PlannerSync.h"

#include <tactility/concurrent/task_event_group.h>
#include <tactility/concurrent/thread.h>

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

// Background CalDAV transport over Tactility's http-module: collection fetch
// (REPORT calendar-query), uploads (PUT with ETag preconditions) and deletes
// (DELETE). Network work runs on its own task; PlannerSync stays pure and the
// application task applies the returned plans to planner.db.

struct CaldavSyncJob {
    uint32_t calendarId = 0;
    std::string url;
    std::string username;
    std::string password;
    bool readOnly = false;
    uint8_t fallbackColor = 0;
    std::vector<PlannerDatedItem> local;
    std::vector<PlannerTombstone> tombstones;
    uint32_t now = 0;
    uint32_t nextId = 1;
    /** True for an HTTPS .ics subscription: fetch the feed read-only instead of CalDAV REPORT/PUT/DELETE. */
    bool icsFeed = false;
};

struct CaldavSyncOutcome {
    uint32_t calendarId = 0;
    bool ok = false;
    std::string error;
    PlannerSyncPlan plan;
    uint32_t nextId = 0;
    int downloaded = 0;
    int uploaded = 0;
    int conflicts = 0;
    int recurrenceSkipped = 0;
};


struct CaldavJobResult {
    enum class Type { None, Verify, Sync };
    Type type = Type::None;
    bool ok = false;
    std::string error;
    std::string accountUrl;
    std::string accountUser;
    std::string accountPassword;
    int provider = 0; // 0 custom, 1 PARDEN, 2 ICS subscription
    std::vector<CaldavDiscoveredCollection> collections;
    std::vector<CaldavSyncOutcome> calendars;
};

class PlannerCaldavWorker {
public:
    ~PlannerCaldavWorker();

    void init(TaskEventGroup* group, uint32_t bit);

    bool busy() const { return thread != nullptr; }
    bool isDone() const { return done.load(); }

    /**
     * Verifies candidate collection URLs for an account by running a REPORT on
     * each (credentials + reachability check). Returns them as collections.
     */
    bool startConnect(const std::string& serverUrl, const std::string& username, const std::string& password,
                      std::vector<CaldavDiscoveredCollection> candidates, int provider = 0);

    /** Starts a sync pass over one or more remote calendar collections. */
    bool startSync(std::vector<CaldavSyncJob> jobs);


    /** Signals cancellation and joins the task. Call without the LVGL lock held. */
    void cancel();

    /** Joins the task (if finished) and returns its result. */
    CaldavJobResult finish();

private:
    TaskEventGroup* eventGroup = nullptr;
    uint32_t eventBit = 0;
    Thread* thread = nullptr;
    std::atomic<bool> cancelled { false };
    std::atomic<bool> done { false };

    CaldavJobResult pendingResult;
    bool pendingVerify = false;
    std::vector<CaldavSyncJob> pendingJobs;

    static int32_t threadMain(void* context);
    void run();
    void join();
};
