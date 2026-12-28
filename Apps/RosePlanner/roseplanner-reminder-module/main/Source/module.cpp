// Background reminder service for RosePlanner.
//
// Runs from boot as a package module, independently of the RosePlanner app.
// Every few seconds it reads the app's planner.db, checks today's and
// tomorrow's visible events with the same Reminder rules as the UI, and posts
// a Tactility notification when a reminder is due. Fired occurrence keys are
// stored in reminders.state so an occurrence notifies once even across
// restarts and while the app is closed.

#include "Date.h"
#include "DemoData.h"
#include "PlannerData.h"
#include "Reminder.h"

#include <app/paths.h>
#include <notification/notification.h>
#include <tactility/delay.h>
#include <tactility/error.h>
#include <tactility/freertos/freertos.h>
#include <tactility/freertos/task.h>
#include <tactility/log.h>
#include <tactility/module.h>

#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>
#include <utility>
#include <vector>

namespace {

constexpr auto* TAG = "RosePlannerNotify";
constexpr auto* APP_ID = "com.loelin.roseplanner";
constexpr auto* DB_FILE_NAME = "planner.db";
constexpr auto* STATE_FILE_NAME = "reminders.state";
constexpr size_t PATH_LIMIT = 256;
constexpr size_t MAX_DB_SIZE = 512 * 1024;
constexpr size_t MAX_STATE_SIZE = 32 * 1024;
constexpr size_t MAX_FIRED_ENTRIES = 128;
constexpr int64_t FIRED_RETENTION_SECONDS = 48LL * 60LL * 60LL;
constexpr uint32_t POLL_INTERVAL_MS = 5000;
constexpr uint32_t SLEEP_STEP_MS = 200;

struct FiredEntry {
    std::string key;
    int64_t when = 0;
};

std::atomic<bool> running { false };
TaskHandle_t task = nullptr;
// Plain char buffers: package modules cannot register global destructors
// (no __dso_handle), so no std::string or std::vector lives at namespace scope.
char dataDirectory[PATH_LIMIT + 32] = {};
char statePath[PATH_LIMIT + 64] = {};

bool readWholeFile(const std::string& path, size_t maxSize, std::string& content) {
    FILE* file = std::fopen(path.c_str(), "rb");
    if (file == nullptr) return false;
    content.clear();
    char buffer[512];
    size_t length = 0;
    while ((length = std::fread(buffer, 1, sizeof(buffer), file)) > 0) {
        if (content.size() + length > maxSize) {
            content.clear();
            std::fclose(file);
            return false;
        }
        content.append(buffer, length);
    }
    const bool ok = std::ferror(file) == 0;
    std::fclose(file);
    return ok;
}

void loadState(std::vector<FiredEntry>& entries) {
    entries.clear();
    if (statePath[0] == '\0') return;
    std::string content;
    if (!readWholeFile(statePath, MAX_STATE_SIZE, content)) return;

    size_t position = 0;
    while (position < content.size()) {
        size_t end = content.find('\n', position);
        if (end == std::string::npos) end = content.size();
        std::string line = content.substr(position, end - position);
        position = end + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const size_t separator = line.find('|');
        if (separator == std::string::npos || separator == 0 || separator + 1 >= line.size()) continue;
        // Parse the timestamp by hand: strtoll is not among the firmware's exported symbols.
        int64_t when = 0;
        bool digits = true;
        for (size_t i = 0; i < separator; ++i) {
            const char c = line[i];
            if (c < '0' || c > '9' || when > 100000000000000LL) {
                digits = false;
                break;
            }
            when = when * 10 + (c - '0');
        }
        std::string key = line.substr(separator + 1);
        if (!digits || when <= 0 || key.empty()) continue;
        entries.push_back({std::move(key), when});
    }
}

void saveState(const std::vector<FiredEntry>& entries) {
    if (statePath[0] == '\0') return;
    std::string content;
    for (const FiredEntry& entry : entries) {
        content += std::to_string(entry.when) + "|" + entry.key + "\n";
    }
    const std::string temporary = std::string(statePath) + ".tmp";
    FILE* file = std::fopen(temporary.c_str(), "wb");
    if (file == nullptr) return;
    bool ok = std::fwrite(content.data(), 1, content.size(), file) == content.size();
    ok = std::fflush(file) == 0 && ok;
    ok = std::fclose(file) == 0 && ok;
    if (!ok) {
        unlink(temporary.c_str());
        return;
    }
    unlink(statePath);
    if (rename(temporary.c_str(), statePath) != 0) {
        unlink(temporary.c_str());
    }
}

bool pruneFired(std::vector<FiredEntry>& entries, int64_t nowEpoch) {
    const int64_t cutoff = nowEpoch - FIRED_RETENTION_SECONDS;
    const size_t before = entries.size();
    entries.erase(
        std::remove_if(entries.begin(), entries.end(), [&](const FiredEntry& entry) {
            return entry.when < cutoff;
        }),
        entries.end());
    return entries.size() != before;
}

bool isFired(const std::vector<FiredEntry>& entries, const std::string& key) {
    return std::any_of(entries.begin(), entries.end(), [&](const FiredEntry& entry) {
        return entry.key == key;
    });
}

void markFired(std::vector<FiredEntry>& entries, const std::string& key, int64_t nowEpoch) {
    while (entries.size() >= MAX_FIRED_ENTRIES) {
        auto oldest = std::min_element(entries.begin(), entries.end(), [](const FiredEntry& left, const FiredEntry& right) {
            return left.when < right.when;
        });
        if (oldest == entries.end()) break;
        entries.erase(oldest);
    }
    entries.push_back({key, nowEpoch});
}

bool calendarVisible(const PlannerDb& db, uint32_t calendarId) {
    const PlannerCalendar* calendar = findCalendar(db, calendarId);
    return calendar == nullptr || calendar->visible;
}

bool parseBoolText(const std::string& text, bool& out) {
    if (text == "1" || text == "true" || text == "True") {
        out = true;
        return true;
    }
    if (text == "0" || text == "false" || text == "False") {
        out = false;
        return true;
    }
    return false;
}

bool parseSmallInt(const std::string& text, int& out) {
    if (text.empty() || text.size() > 5) return false;
    int value = 0;
    for (char c : text) {
        if (c < '0' || c > '9') return false;
        value = value * 10 + (c - '0');
    }
    out = value;
    return true;
}

std::string stripPreferenceTag(const std::string& value) {
    if (value.rfind("s:", 0) == 0 || value.rfind("b:", 0) == 0) return value.substr(2);
    if (value.rfind("i32:", 0) == 0 || value.rfind("i64:", 0) == 0) return value.substr(4);
    return value;
}

/** Reads the daily summary and vibration options from settings.properties. */
void loadNotificationSettings(DailySummarySettings& summary, bool& vibrate) {
    summary = DailySummarySettings {};
    vibrate = false;
    if (dataDirectory[0] == '\0') return;
    std::string content;
    if (!readWholeFile(std::string(dataDirectory) + "/settings.properties", 8192, content)) return;

    size_t position = 0;
    while (position < content.size()) {
        size_t end = content.find('\n', position);
        if (end == std::string::npos) end = content.size();
        std::string line = content.substr(position, end - position);
        position = end + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const size_t separator = line.find('=');
        if (separator == std::string::npos || separator == 0) continue;
        const std::string key = line.substr(0, separator);
        const std::string value = stripPreferenceTag(line.substr(separator + 1));
        bool flag = false;
        int number = 0;
        if (key == "daily_summary_enabled") {
            if (parseBoolText(value, flag)) summary.enabled = flag;
        } else if (key == "daily_summary_time") {
            if (parseSmallInt(value, number)) summary.minutes = number;
        } else if (key == "daily_summary_pending") {
            if (parseBoolText(value, flag)) summary.pendingTasks = flag;
        } else if (key == "daily_summary_events") {
            if (parseBoolText(value, flag)) summary.events = flag;
        } else if (key == "daily_summary_due") {
            if (parseBoolText(value, flag)) summary.tasksDue = flag;
        } else if (key == "notify_vibrate") {
            if (parseBoolText(value, flag)) vibrate = flag;
        }
    }
    if (!dailySummaryTimeValid(summary.minutes)) summary.minutes = DAILY_SUMMARY_DEFAULT_MINUTES;
}

/** Returns true when this notification should be treated as handled (sent or permanently refused). */
bool sendNotification(const std::string& message, bool vibrate, const char* label) {
    NotificationContext notification = notification_context_for_app(APP_ID, message.c_str());
    notification_context_set_title(&notification, "RosePlanner");
    notification_context_set_severity(&notification, NOTIFICATION_SEVERITY_INFO);
    notification_context_set_app_action(&notification, APP_ID, nullptr);
    Bundle* data = notification_context_get_data(&notification);
    if (data != nullptr) bundle_put_bool(data, "notification.vibrate", vibrate);
    const error_t result = notification_send(&notification, nullptr);
    if (result == ERROR_NONE) {
        LOG_I(TAG, "%s notification sent", label);
        return true;
    }
    notification_context_destroy(&notification);
    LOG_W(TAG, "Couldn't send %s notification: %s", label, error_to_string(result));
    // If the notification service itself is not ready yet, retry on the next poll.
    return result != ERROR_INVALID_STATE;
}

bool sendReminderNotification(const PlannerItem& item, int minutesUntilStart, bool vibrate) {
    return sendNotification(reminderMessage(item.title, minutesUntilStart, item.startMinutes), vibrate, "Reminder");
}

void checkReminders(const PlannerDate& today, int nowMinutes, int64_t nowEpoch) {
    if (dataDirectory[0] == '\0') return;
    std::string content;
    if (!readWholeFile(std::string(dataDirectory) + "/" + DB_FILE_NAME, MAX_DB_SIZE, content)) return;

    PlannerDb db;
    if (!parsePlannerDb(content, db)) return;

    DailySummarySettings summary;
    bool vibrate = false;
    loadNotificationSettings(summary, vibrate);

    std::vector<FiredEntry> entries;
    loadState(entries);
    bool stateChanged = pruneFired(entries, nowEpoch);

    for (int offset = 0; offset <= 1; ++offset) {
        const PlannerDate date = addDays(today, offset);
        const int key = plannerDateKey(date);
        const auto found = db.items.find(key);
        if (found == db.items.end()) continue;
        for (const PlannerItem& item : found->second) {
            if (!calendarVisible(db, item.calendarId)) continue;
            int minutesUntilStart = 0;
            if (!reminderTriggered(item, key, today, nowMinutes, &minutesUntilStart)) continue;
            const std::string reminderId = reminderKey(key, item.id, item.startMinutes, item.reminderMinutes);
            if (isFired(entries, reminderId)) continue;
            if (sendReminderNotification(item, minutesUntilStart, vibrate)) {
                markFired(entries, reminderId, nowEpoch);
                stateChanged = true;
            }
        }
    }

    if (dailySummaryTriggered(summary, nowMinutes)) {
        const std::string summaryId = dailySummaryKey(plannerDateKey(today));
        if (!isFired(entries, summaryId)) {
            const DailySummaryCounts counts = dailySummaryCounts(db, today);
            const std::string message = dailySummaryMessage(summary, counts);
            if (!message.empty() && sendNotification(message, vibrate, "Daily summary")) {
                markFired(entries, summaryId, nowEpoch);
                stateChanged = true;
            }
        }
    }

    if (stateChanged) saveState(entries);
}

void reminderTask(void*) {
    while (running.load()) {
        const time_t now = std::time(nullptr);
        struct tm local {};
        localtime_r(&now, &local);
        if (local.tm_year + 1900 >= 2024) {
            const PlannerDate today {local.tm_year + 1900, local.tm_mon + 1, local.tm_mday};
            checkReminders(today, local.tm_hour * 60 + local.tm_min, static_cast<int64_t>(now));
        }
        const uint32_t steps = POLL_INTERVAL_MS / SLEEP_STEP_MS;
        for (uint32_t i = 0; i < steps && running.load(); ++i) {
            delay_millis(SLEEP_STEP_MS);
        }
    }
    task = nullptr;
    vTaskDelete(nullptr);
}

error_t start() {
    if (running.load()) return ERROR_NONE;

    char directory[PATH_LIMIT] = {};
    if (app_paths_get_user_data_directory(APP_ID, directory, sizeof(directory)) == ERROR_NONE) {
        std::snprintf(dataDirectory, sizeof(dataDirectory), "%s", directory);
        std::snprintf(statePath, sizeof(statePath), "%s/%s", dataDirectory, STATE_FILE_NAME);
    } else {
        dataDirectory[0] = '\0';
        statePath[0] = '\0';
        LOG_W(TAG, "Can't resolve the RosePlanner data directory");
    }

    running.store(true);
    if (xTaskCreate(reminderTask, "roseplanner-notify", 8192, nullptr, 2, &task) != pdPASS) {
        task = nullptr;
        running.store(false);
        LOG_E(TAG, "Failed to start the reminder service task");
        return ERROR_OUT_OF_MEMORY;
    }
    LOG_I(TAG, "Reminder service started");
    return ERROR_NONE;
}

error_t stop() {
    running.store(false);
    for (int i = 0; i < 700 && task != nullptr; ++i) {
        delay_millis(10);
    }
    return ERROR_NONE;
}

} // namespace

extern "C" {

Module roseplanner_reminder_module = {
    .name = "roseplanner-reminder",
    .start = start,
    .stop = stop,
    .drivers = nullptr,
    .symbols = nullptr,
    .internal = nullptr,
};

#define ENTRY_NAME_INNER(name) #name
#define ENTRY_NAME(name) ENTRY_NAME_INNER(name)
Module* module_main(int argc, char* argv[]) __asm__(ENTRY_NAME(main));

Module* module_main(int argc, char* argv[]) {
    (void)argc;
    (void)argv;
    return &roseplanner_reminder_module;
}

}
