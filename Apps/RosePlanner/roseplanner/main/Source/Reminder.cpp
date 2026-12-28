#include "Reminder.h"

#include "PlannerData.h"

#include <cstdio>
#include <vector>

const int REMINDER_PRESETS[REMINDER_PRESET_COUNT] = {
    REMINDER_NONE, 0, 5, 15, 30, 60, 24 * 60,
};

namespace {

std::string clockText(int minutes) {
    const int clamped = ((minutes % (24 * 60)) + (24 * 60)) % (24 * 60);
    char buffer[8] {};
    std::snprintf(buffer, sizeof(buffer), "%02d:%02d", clamped / 60, clamped % 60);
    return buffer;
}

std::string clockUnit(int minutes) {
    std::string out;
    const int hours = minutes / 60;
    const int mins = minutes % 60;
    if (hours > 0) {
        out += std::to_string(hours) + (hours == 1 ? " hour" : " hours");
    }
    if (mins > 0) {
        if (!out.empty()) out += " ";
        out += std::to_string(mins) + (mins == 1 ? " min" : " mins");
    }
    if (out.empty()) out = "0 min";
    return out;
}

} // namespace

bool reminderValid(int minutes) {
    return minutes == REMINDER_NONE || (minutes >= 0 && minutes <= REMINDER_MAX_MINUTES);
}

const char* reminderPresetLabel(int minutes) {
    switch (minutes) {
        case REMINDER_NONE: return "Off";
        case 0: return "At start";
        case 5: return "5 min";
        case 15: return "15 min";
        case 30: return "30 min";
        case 60: return "1 hr";
        case 24 * 60: return "1 day";
        default: return "";
    }
}

std::string reminderSummary(int minutes) {
    if (!reminderValid(minutes) || minutes == REMINDER_NONE) return {};
    if (minutes == REMINDER_AT_START) return "At start";
    if (minutes >= 24 * 60 && minutes % (24 * 60) == 0) {
        const int days = minutes / (24 * 60);
        return std::to_string(days) + (days == 1 ? " day before" : " days before");
    }
    if (minutes >= 60 && minutes % 60 == 0) {
        const int hours = minutes / 60;
        return std::to_string(hours) + (hours == 1 ? " hr before" : " hrs before");
    }
    return std::to_string(minutes) + " min before";
}

std::string reminderMessage(const std::string& title, int minutesUntilStart, int startMinutes) {
    std::string message = title;
    if (minutesUntilStart <= 0) {
        message += " starts now";
    } else if (minutesUntilStart < 60) {
        message += " starts in " + std::to_string(minutesUntilStart) + " min";
    } else if (minutesUntilStart < 24 * 60) {
        message += " starts in " + clockUnit(minutesUntilStart);
    } else if (minutesUntilStart % (24 * 60) == 0) {
        const int days = minutesUntilStart / (24 * 60);
        message += " starts in " + std::to_string(days) + (days == 1 ? " day" : " days");
    } else {
        message += " starts in " + clockUnit(minutesUntilStart);
    }
    if (startMinutes >= 0) message += " (" + clockText(startMinutes) + ")";
    return message;
}

std::string reminderKey(int eventDateKey, uint32_t itemId, int startMinutes, int reminderMinutes) {
    return std::to_string(eventDateKey) + "|" + std::to_string(itemId) + "|" + std::to_string(startMinutes) + "|" +
        std::to_string(reminderMinutes);
}

bool reminderTriggered(const PlannerItem& item, int eventDateKey, const PlannerDate& today, int nowMinutes,
                       int* minutesUntilStart) {
    if (item.kind != PlannerItemKind::Event) return false;
    if (item.startMinutes < 0 || item.startMinutes >= 24 * 60) return false;
    if (!reminderValid(item.reminderMinutes) || item.reminderMinutes == REMINDER_NONE) return false;

    const PlannerDate eventDate {eventDateKey / 10000, (eventDateKey / 100) % 100, eventDateKey % 100};
    const int startOffset = daysBetween(today, eventDate) * 24 * 60 + item.startMinutes;
    const int triggerOffset = startOffset - item.reminderMinutes;
    if (nowMinutes < triggerOffset || nowMinutes >= triggerOffset + REMINDER_GRACE_MINUTES) return false;

    if (minutesUntilStart != nullptr) *minutesUntilStart = startOffset - nowMinutes;
    return true;
}

bool dailySummaryTimeValid(int minutes) {
    return minutes >= 0 && minutes < 24 * 60;
}

void normalizeDailySummarySettings(DailySummarySettings& settings) {
    int minutes = ((settings.minutes % (24 * 60)) + (24 * 60)) % (24 * 60);
    minutes -= minutes % DAILY_SUMMARY_STEP_MINUTES;
    settings.minutes = minutes;
}

bool dailySummaryTriggered(const DailySummarySettings& settings, int nowMinutes) {
    if (!settings.enabled) return false;
    if (!dailySummaryTimeValid(settings.minutes)) return false;
    if (nowMinutes < settings.minutes) return false;
    return nowMinutes < settings.minutes + DAILY_SUMMARY_GRACE_MINUTES;
}

DailySummaryCounts dailySummaryCounts(const PlannerDb& db, const PlannerDate& date) {
    DailySummaryCounts counts;
    const auto found = db.items.find(plannerDateKey(date));
    if (found == db.items.end()) return counts;
    for (const PlannerItem& item : found->second) {
        const PlannerCalendar* calendar = findCalendar(db, item.calendarId);
        if (calendar != nullptr && !calendar->visible) continue;
        if (item.kind == PlannerItemKind::Event) {
            ++counts.events;
        } else if (item.kind == PlannerItemKind::Task) {
            ++counts.tasksDue;
            if (!item.done) ++counts.pendingTasks;
        }
    }
    return counts;
}

std::string dailySummaryMessage(const DailySummarySettings& settings, const DailySummaryCounts& counts) {
    std::vector<std::string> parts;
    if (settings.pendingTasks) {
        parts.push_back(std::to_string(counts.pendingTasks) + (counts.pendingTasks == 1 ? " pending task" : " pending tasks"));
    }
    if (settings.events) {
        parts.push_back(std::to_string(counts.events) + (counts.events == 1 ? " event" : " events"));
    }
    if (settings.tasksDue) {
        parts.push_back(std::to_string(counts.tasksDue) + (counts.tasksDue == 1 ? " task due" : " tasks due"));
    }
    if (parts.empty()) return "Today: no summary categories selected";
    std::string message = "Today: ";
    for (size_t i = 0; i < parts.size(); ++i) {
        if (i > 0) message += ", ";
        message += parts[i];
    }
    return message;
}

std::string dailySummaryKey(int dateKey) {
    return "daily|" + std::to_string(dateKey);
}
