#include "DemoData.h"

#include "BoardMath.h"

#include <algorithm>
#include <climits>

namespace {

constexpr uint8_t BLUE = 0;
constexpr uint8_t TEAL = 1;
constexpr uint8_t GREEN = 2;
constexpr uint8_t AMBER = 3;
constexpr uint8_t ORANGE = 4;
constexpr uint8_t ROSE = 5;
constexpr uint8_t VIOLET = 6;
constexpr uint8_t SLATE = 7;

constexpr int at(int hour, int minute = 0) {
    return hour * 60 + minute;
}

void addEvent(std::vector<PlannerItem>& items, const char* title, uint8_t color, int startMinutes,
              const char* notes = "") {
    items.push_back({PlannerItemKind::Event, title, color, false, startMinutes, notes});
}

void addTask(std::vector<PlannerItem>& items, const char* title, uint8_t color, int startMinutes,
             bool done = false, const char* notes = "") {
    items.push_back({PlannerItemKind::Task, title, color, done, startMinutes, notes});
}

void addNote(std::vector<PlannerItem>& items, const char* title, const char* body) {
    items.push_back({PlannerItemKind::Note, title, 0, false, -1, body});
}

int itemOrder(const PlannerItem& item) {
    if (item.kind == PlannerItemKind::Event) return 0;
    if (item.kind == PlannerItemKind::Note) return 2;
    return item.done ? 3 : 1;
}

int startOrLate(const PlannerItem& item) {
    return item.startMinutes < 0 ? INT_MAX : item.startMinutes;
}

} // namespace

std::vector<PlannerItem> demoItemsForDate(const PlannerDate& date) {
    std::vector<PlannerItem> items;
    const int weekday = weekdayMondayFirst(date); // 0 = Monday

    // A light weekly rhythm so most weeks show every item style.
    switch (weekday) {
        case 0: // Monday
            addEvent(items, "Team sync", BLUE, at(9), "Agenda: board review, blockers, demo dates.");
            addTask(items, "Plan week", TEAL, at(8), false, "Pick three priorities and protect two focus blocks.");
            break;
        case 2: // Wednesday
            addEvent(items, "Design crit", VIOLET, at(10), "Bring the latest Tab5 captures.");
            break;
        case 4: // Friday
            addEvent(items, "Demo prep", AMBER, at(15), "Export the capture and pack the charger.");
            addTask(items, "Send notes", ROSE, at(17), false, "Summarise decisions and owners.");
            break;
        case 5: // Saturday
            addEvent(items, "Market run", GREEN, at(8, 30), "Berries, bread, coffee, and something green.");
            addTask(items, "Read 20 pp", AMBER, at(20));
            break;
        case 6: // Sunday
            addEvent(items, "Call family", TEAL, at(11));
            addTask(items, "Meal prep", ORANGE, at(16), false, "Lentil soup and roasted vegetables for three days.");
            break;
        default:
            break;
    }

    // One-off items spread through the month. Times are chosen so the default
    // week (21-27 December 2026) fills each four-hour box with at most two
    // items, letting every item be seen without scrolling.
    switch (date.day) {
        case 1: addTask(items, "Rent due", ROSE, at(6), false, "Transfer before 18:00."); break;
        case 3: addEvent(items, "Dentist", TEAL, at(8), "Bring the insurance card."); break;
        case 6: addTask(items, "Gym", GREEN, at(18)); break;
        case 9: addEvent(items, "Dinner out", ORANGE, at(19), "Table for four at 19:00."); break;
        case 12: addEvent(items, "Payroll", BLUE, at(9)); break;
        case 15: addEvent(items, "Book club", VIOLET, at(19), "Chapters 7-9."); break;
        case 17: addTask(items, "Book repair", SLATE, at(13), false, "Quote from the bindery on Oak Street."); break;
        case 18: addTask(items, "Groceries", GREEN, at(17, 30)); break;
        case 21:
            addEvent(items, "Roadmap", VIOLET, at(14), "Q1 themes and the two bets we are not taking.");
            addNote(items, "Week focus", "Finish the board scaffold and book the train tickets.");
            break;
        case 22: addTask(items, "Expenses", AMBER, at(7), true, "Receipts are in the travel folder."); break;
        case 24:
            addTask(items, "Water it", TEAL, at(20, 30));
            addNote(items, "Holiday errands", "Post the cards before noon; pick up the parcel.");
            break;
        case 26:
            addEvent(items, "Game night", ROSE, at(19, 30), "Snacks and the new co-op game.");
            addTask(items, "Laundry", SLATE, at(18));
            addNote(items, "Party checklist", "Ice, candles, playlist, and the good glasses.");
            break;
        case 28: addTask(items, "Library run", ORANGE, at(15, 30), false, "Return the two art books."); break;
        default: break;
    }

    std::stable_sort(items.begin(), items.end(), [](const PlannerItem& left, const PlannerItem& right) {
        return itemOrder(left) < itemOrder(right);
    });
    return items;
}

std::vector<PlannerItem> demoItemsForWeekSlot(const PlannerDate& date, int slot) {
    std::vector<PlannerItem> bucket;
    for (PlannerItem item : demoItemsForDate(date)) {
        if (board::weekSlotForMinutes(item.startMinutes) == slot) {
            bucket.push_back(std::move(item));
        }
    }
    std::stable_sort(bucket.begin(), bucket.end(), [](const PlannerItem& left, const PlannerItem& right) {
        return startOrLate(left) < startOrLate(right);
    });
    return bucket;
}
