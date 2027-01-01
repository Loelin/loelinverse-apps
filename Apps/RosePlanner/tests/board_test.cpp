// Host-side tests for the LVGL-free RosePlanner logic.
//
// Run with: tests/run.sh

#include "../roseplanner/main/Source/BoardMath.h"
#include "../roseplanner/main/Source/ColorMath.h"
#include "../roseplanner/main/Source/Date.h"
#include "../roseplanner/main/Source/DemoData.h"
#include "../roseplanner/main/Source/PlannerData.h"
#include "../roseplanner/main/Source/PlannerSync.h"
#include "../roseplanner/main/Source/QuickAdd.h"
#include "../roseplanner/main/Source/PlannerIcs.h"
#include "../roseplanner/main/Source/PlannerCaldavParsing.h"
#include "../roseplanner/main/Source/Reminder.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace {

int failures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expression);
        ++failures;
    }
}
#define CHECK(expression) check((expression), #expression, __LINE__)

#define CHECK_EQ(actual, expected) check((actual) == (expected), #actual " == " #expected, __LINE__)
#define CHECK_STR(actual, expected) check(std::string(actual) == std::string(expected), #actual " == " #expected, __LINE__)

bool near(double first, double second, double epsilon = 0.0001) {
    return std::fabs(first - second) <= epsilon;
}

bool nearHue(double first, double second, double epsilon = 0.75) {
    const double delta = std::fabs(first - second);
    return delta <= epsilon || std::fabs(delta - 360.0) <= epsilon;
}

bool sameDate(const PlannerDate& left, const PlannerDate& right) {
    return left == right;
}

void testDate() {
    CHECK(weekdayMondayFirst({2026, 12, 26}) == 5); // Saturday
    CHECK(weekdayMondayFirst({2026, 12, 28}) == 0); // Monday
    CHECK(weekdayMondayFirst({2027, 1, 1}) == 4);   // Friday
    CHECK(weekdayMondayFirst({1969, 12, 31}) == 2); // Wednesday

    CHECK(daysInMonth(2026, 2) == 28);
    CHECK(daysInMonth(2028, 2) == 29);
    CHECK(daysInMonth(2100, 2) == 28);
    CHECK(daysInMonth(2000, 2) == 29);
    CHECK(daysInMonth(2026, 12) == 31);
    CHECK(daysInMonth(2026, 13) == 0);

    CHECK((addDays({2026, 12, 31}, 1) == PlannerDate{2027, 1, 1}));
    CHECK((addDays({2026, 1, 1}, -1) == PlannerDate{2025, 12, 31}));
    CHECK((addDays({2028, 2, 28}, 1) == PlannerDate{2028, 2, 29}));

    CHECK((addMonths({2026, 1, 31}, 1) == PlannerDate{2026, 2, 28}));
    CHECK((addMonths({2028, 1, 31}, 1) == PlannerDate{2028, 2, 29}));
    CHECK((addMonths({2026, 12, 15}, 1) == PlannerDate{2027, 1, 15}));
    CHECK((addMonths({2026, 1, 15}, -1) == PlannerDate{2025, 12, 15}));
    CHECK((addMonths({2026, 3, 31}, -1) == PlannerDate{2026, 2, 28}));

    CHECK(monthTitle(2026, 12) == "December 2026");
    CHECK(monthTitle(2027, 1) == "January 2027");
    CHECK_STR(weekdayShortName(0), "Mon");
    CHECK_STR(weekdayShortName(6), "Sun");
    CHECK_STR(weekdayFullName(0), "Monday");
    CHECK_STR(weekdayFullName(5), "Saturday");
    CHECK_STR(weekdayFullName(6), "Sunday");
    CHECK_STR(weekdayFullName(7), "");
    CHECK_STR(dayTitle({2026, 12, 26}), "Saturday, 26 December 2026");
    CHECK_STR(dayTitle({2027, 1, 1}), "Friday, 1 January 2027");

    // December 2026 starts on a Tuesday, so the board opens on Monday 30 November.
    const PlannerDate december = monthGridStart({2026, 12, 1});
    CHECK((december == PlannerDate{2026, 11, 30}));
    CHECK(weekdayMondayFirst(december) == 0);
    CHECK((addDays(december, 0) == PlannerDate{2026, 11, 30}));
    CHECK((addDays(december, 41) == PlannerDate{2027, 1, 10}));

    // A month that begins on a Monday fills row one with its own first week.
    const PlannerDate february = monthGridStart({2027, 2, 1});
    CHECK((february == PlannerDate{2027, 2, 1}));
    CHECK((addDays(february, 41) == PlannerDate{2027, 3, 14}));

    // Week view always starts on the Monday of the selected day's week.
    CHECK((weekStartFor({2026, 12, 26}) == PlannerDate{2026, 12, 21}));
    CHECK((weekStartFor({2026, 12, 21}) == PlannerDate{2026, 12, 21}));
    CHECK((weekStartFor({2026, 12, 27}) == PlannerDate{2026, 12, 21}));
    CHECK((weekStartFor({2027, 1, 1}) == PlannerDate{2026, 12, 28}));
    CHECK(weekTitle({2026, 12, 26}) == "21-27 December 2026");
    CHECK(weekTitle({2026, 12, 21}) == "21-27 December 2026");
    CHECK(weekTitle({2026, 12, 28}) == "28 December 2026 - 3 January 2027");
    CHECK(weekTitle({2027, 1, 1}) == "28 December 2026 - 3 January 2027");
    CHECK(weekTitle({2027, 2, 3}) == "1-7 February 2027");
    CHECK_EQ(isoWeekNumber({2026, 12, 21}), 52);
    CHECK_EQ(isoWeekNumber({2026, 12, 27}), 52);
    CHECK_EQ(isoWeekNumber({2026, 12, 28}), 53);
    CHECK_EQ(isoWeekNumber({2027, 1, 3}), 53);
    CHECK_EQ(isoWeekNumber({2027, 1, 4}), 1);
    CHECK_EQ(isoWeekNumber({2027, 2, 3}), 5);
    CHECK_STR(weekTitleNumbered({2026, 12, 26}), "Week 52: 21-27 Dec 2026");
    CHECK_STR(weekTitleNumbered({2026, 12, 21}), "Week 52: 21-27 Dec 2026");
    CHECK_STR(weekTitleNumbered({2026, 12, 28}), "Week 53: 28 Dec 2026 - 3 Jan 2027");
    CHECK_STR(weekTitleNumbered({2027, 1, 1}), "Week 53: 28 Dec 2026 - 3 Jan 2027");
    CHECK_STR(weekTitleNumbered({2027, 2, 3}), "Week 5: 1-7 Feb 2027");

    // Every month's 42 cells contain the whole month and start on a Monday.
    for (int year = 2025; year <= 2028; ++year) {
        for (int month = 1; month <= 12; ++month) {
            const PlannerDate start = monthGridStart({year, month, 1});
            CHECK(weekdayMondayFirst(start) == 0);
            bool foundFirst = false;
            bool foundLast = false;
            const PlannerDate last = {year, month, daysInMonth(year, month)};
            for (int index = 0; index < board::CELL_COUNT; ++index) {
                const PlannerDate date = addDays(start, index);
                if (date == PlannerDate{year, month, 1}) foundFirst = true;
                if (date == last) foundLast = true;
            }
            CHECK(foundFirst);
            CHECK(foundLast);
        }
    }

    // The local clock helpers return values inside the current day.
    const PlannerDate localToday = todayLocal();
    CHECK(localToday.month >= 1 && localToday.month <= 12);
    CHECK(localToday.day >= 1 && localToday.day <= daysInMonth(localToday.year, localToday.month));
    const int minutes = minutesSinceMidnightLocal();
    CHECK(minutes >= 0 && minutes < 24 * 60);
}

void testBoardMath() {
    CHECK(board::dayRowHeight(22) == 24);
    CHECK(board::barHeight(22) == 25);
    CHECK(board::firstBarY(22) == 30);

    CHECK(board::maxVisibleBars(120, 22) == 3);
    CHECK(board::maxVisibleBars(97, 22) == 2);
    CHECK(board::maxVisibleBars(70, 22) == 1);
    CHECK(board::maxVisibleBars(55, 22) == 0);
    CHECK(board::maxVisibleBars(250, 22) == board::MAX_BARS);

    // Tab5 landscape app area: 1280x720 minus the 74 px side strip and 79 px toolbar.
    const board::Metrics tab5 = board::computeMetrics(1206, 641, 22);
    CHECK(tab5.headerHeight == 30);
    CHECK((tab5.cellWidth == 168 && tab5.cellHeight == 97));
    CHECK(tab5.maxBars == 2);
    CHECK(tab5.startX == 6);
    CHECK(tab5.startY == 38);

    // All cells have identical geometry and never overlap.
    for (int row = 0; row < board::ROWS; ++row) {
        for (int column = 0; column < board::COLUMNS; ++column) {
            const int index = row * board::COLUMNS + column;
            CHECK(board::cellX(tab5, column) == tab5.startX + column * (tab5.cellWidth + tab5.cellGap));
            CHECK(board::cellY(tab5, row) == tab5.startY + row * (tab5.cellHeight + tab5.cellGap));
            CHECK(index >= 0 && index < board::CELL_COUNT);
        }
    }
    const int rightEdge = board::cellX(tab5, board::COLUMNS - 1) + tab5.cellWidth;
    const int bottomEdge = board::cellY(tab5, board::ROWS - 1) + tab5.cellHeight;
    CHECK(rightEdge <= tab5.boardWidth);
    CHECK(bottomEdge <= tab5.boardHeight);
    CHECK(tab5.boardWidth - rightEdge <= board::OUTER_PAD + board::COLUMNS);
    CHECK(tab5.boardHeight - bottomEdge <= board::OUTER_PAD + board::ROWS);

    const board::Metrics tiny = board::computeMetrics(10, 10, 22);
    CHECK(tiny.cellWidth >= 1 && tiny.cellHeight >= 1);
    CHECK(tiny.maxBars == 0);

    // A Month day or Week block keeps titled bars while it fits; once it
    // overflows, every item in that cell becomes a square instead of a bar.
    CHECK(!board::cellUsesSquares(0, 2));
    CHECK(!board::cellUsesSquares(1, 2));
    CHECK(!board::cellUsesSquares(2, 2));
    CHECK(board::cellUsesSquares(3, 2));
    CHECK(board::cellUsesSquares(5, 2));
    CHECK(!board::cellUsesSquares(0, 0));
    CHECK(board::cellUsesSquares(1, 0));

    // Week view reuses the same 7 x 6 geometry. Six four-hour slots cover a day.
    CHECK(board::WEEK_SLOT_COUNT == board::ROWS);
    CHECK(board::WEEK_SLOT_MINUTES == 240);
    CHECK(board::weekSlotForMinutes(-1) == 0); // untimed falls into the first box
    CHECK(board::weekSlotForMinutes(0) == 0);
    CHECK(board::weekSlotForMinutes(239) == 0);
    CHECK(board::weekSlotForMinutes(240) == 1);
    CHECK(board::weekSlotForMinutes(479) == 1);
    CHECK(board::weekSlotForMinutes(480) == 2);
    CHECK(board::weekSlotForMinutes(719) == 2);
    CHECK(board::weekSlotForMinutes(720) == 3);
    CHECK(board::weekSlotForMinutes(959) == 3);
    CHECK(board::weekSlotForMinutes(960) == 4);
    CHECK(board::weekSlotForMinutes(1199) == 4);
    CHECK(board::weekSlotForMinutes(1200) == 5);
    CHECK(board::weekSlotForMinutes(1439) == 5);
    CHECK(board::weekSlotForMinutes(5000) == 5);
    CHECK(board::weekHourForMinutes(-1) == 0);
    CHECK(board::weekHourForMinutes(0) == 0);
    CHECK(board::weekHourForMinutes(59) == 0);
    CHECK(board::weekHourForMinutes(60) == 1);
    CHECK(board::weekHourForMinutes(14 * 60 + 59) == 14);
    CHECK(board::weekHourForMinutes(23 * 60 + 59) == 23);
    CHECK(board::weekHourForMinutes(5000) == 23);
    CHECK_STR(board::weekSlotLabel(0), "00-04");
    CHECK_STR(board::weekSlotLabel(2), "08-12");
    CHECK_STR(board::weekSlotLabel(5), "20-24");
    CHECK_STR(board::weekSlotLabel(6), "");
}

void testDayPanels() {
    // Day view: twelve panels, each covering two hours.
    CHECK_EQ(board::DAY_PANEL_COUNT, 12);
    CHECK_EQ(board::DAY_PANEL_MINUTES, 120);
    CHECK_EQ(board::DAY_FIRST_PANEL, 3);
    CHECK_EQ(board::DAY_END_PANEL, 9);

    CHECK_EQ(board::dayPanelForMinutes(-1), -1); // untimed items have no panel
    CHECK_EQ(board::dayPanelForMinutes(0), 0);
    CHECK_EQ(board::dayPanelForMinutes(119), 0);
    CHECK_EQ(board::dayPanelForMinutes(120), 1);
    CHECK_EQ(board::dayPanelForMinutes(239), 1);
    CHECK_EQ(board::dayPanelForMinutes(359), 2);
    CHECK_EQ(board::dayPanelForMinutes(360), 3); // 06:00
    CHECK_EQ(board::dayPanelForMinutes(719), 5);
    CHECK_EQ(board::dayPanelForMinutes(720), 6); // 12:00
    CHECK_EQ(board::dayPanelForMinutes(1079), 8);
    CHECK_EQ(board::dayPanelForMinutes(1080), 9); // 18:00
    CHECK_EQ(board::dayPanelForMinutes(1439), 11);
    CHECK_EQ(board::dayPanelForMinutes(5000), 11);

    // Night is 00:00-06:00 (panels 0-2) and 18:00-24:00 (panels 9-11);
    // day is 06:00-18:00 (panels 3-8).
    for (int panel = 0; panel < board::DAY_PANEL_COUNT; ++panel) {
        const bool expectedDay = panel >= 3 && panel <= 8;
        CHECK_EQ(board::isDayPanel(panel), expectedDay);
    }
    CHECK(!board::isDayPanel(-1));
    CHECK(!board::isDayPanel(12));

    // Configurable day windows mark each panel by its midpoint; end is exclusive.
    CHECK(board::isDayPanel(3, 7 * 60, 21 * 60));   // 06-08, midpoint 07:00
    CHECK(!board::isDayPanel(2, 7 * 60, 21 * 60));  // 04-06, midpoint 05:00
    CHECK(board::isDayPanel(9, 7 * 60, 21 * 60));   // 18-20, midpoint 19:00
    CHECK(!board::isDayPanel(10, 7 * 60, 21 * 60)); // 20-22, midpoint 21:00 (end)
    for (int panel = 0; panel < board::DAY_PANEL_COUNT; ++panel) {
        CHECK(board::isDayPanel(panel, 0, 24 * 60));
        CHECK(!board::isDayPanel(panel, 0, 0));
    }
    CHECK(!board::isDayPanel(-1, 0, 24 * 60));
    CHECK(!board::isDayPanel(12, 0, 24 * 60));
    CHECK(board::isDayMinutes(23 * 60, 22 * 60, 24 * 60));
    CHECK(!board::isDayMinutes(24 * 60, 22 * 60, 24 * 60));
    CHECK(board::isDayMinutes(0, 0, 60));
    for (int minutes = 0; minutes < 24 * 60; minutes += 15) {
        const int panel = board::dayPanelForMinutes(minutes);
        CHECK_EQ(panel, minutes / 120);
        const int hour = minutes / 60;
        CHECK_EQ(board::isDayPanel(panel), hour >= 6 && hour < 18);
    }

    static constexpr const char* LABELS[board::DAY_PANEL_COUNT] = {
        "00-02", "02-04", "04-06", "06-08", "08-10", "10-12",
        "12-14", "14-16", "16-18", "18-20", "20-22", "22-24",
    };
    for (int panel = 0; panel < board::DAY_PANEL_COUNT; ++panel) {
        CHECK_STR(board::dayPanelLabel(panel), LABELS[panel]);
    }
    CHECK_STR(board::dayPanelLabel(-1), "");
    CHECK_STR(board::dayPanelLabel(12), "");

    // Saturday 26 December seed: Market run (08:30) in 08-10, Game night
    // (19:30) and Laundry (18:00) in 18-20, Read 20 pp (20:00) in 20-22.
    // The note is untimed and never lands in a panel.
    const auto saturday = demoItemsForDate({2026, 12, 26});
    for (const auto& item : saturday) {
        if (item.kind == PlannerItemKind::Note) CHECK_EQ(board::dayPanelForMinutes(item.startMinutes), -1);
    }
    CHECK_EQ(board::dayPanelForMinutes(8 * 60 + 30), 4);
    CHECK_EQ(board::dayPanelForMinutes(18 * 60), 9);
    CHECK_EQ(board::dayPanelForMinutes(19 * 60 + 30), 9);
    CHECK_EQ(board::dayPanelForMinutes(20 * 60), 10);
}

void testColor() {
    for (int index = 0; index < ROSE_SWATCH_COUNT; ++index) {
        const Rgb background = swatchRgb(index);
        const Rgb ink = inkForSwatch(index);
        CHECK(contrastRatio(background, ink) >= 4.5);
        // The background colours themselves are never near-white or near-black.
        CHECK(relativeLuminance(background) > 0.15);
    }

    const Rgb darkBase = rgbFromHex(0x1C1F26);
    const Rgb darkWeekday = toneShift(darkBase, 1.15, 0.02, 0.055);
    const Rgb darkWeekend = toneShift(darkBase, 0.35, 0.0, 0.115);
    CHECK(rgbToHsl(darkWeekend).l > rgbToHsl(darkWeekday).l);
    CHECK(rgbToHsl(darkWeekend).s < rgbToHsl(darkWeekday).s);
    CHECK(nearHue(rgbToHsl(darkWeekend).h, rgbToHsl(darkWeekday).h));

    // Day view night tone: deeper and quieter than the day (weekday) tone, same hue.
    const Rgb darkNight = toneShift(darkWeekday, 0.55, 0.0, -0.045);
    CHECK(rgbToHsl(darkNight).l < rgbToHsl(darkWeekday).l);
    CHECK(rgbToHsl(darkNight).s <= rgbToHsl(darkWeekday).s + 0.0001);
    CHECK(nearHue(rgbToHsl(darkNight).h, rgbToHsl(darkWeekday).h, 1.0));

    // The board starts from the theme's window surface. With a rose-tinted dark
    // surface the same rules still hold: weekends are lighter and quieter.
    const Rgb roseBase = rgbFromHex(0x2F171B);
    const Rgb roseWeekday = toneShift(roseBase, 1.15, 0.02, 0.055);
    const Rgb roseWeekend = toneShift(roseBase, 0.35, 0.0, 0.115);
    CHECK(rgbToHsl(roseWeekend).l > rgbToHsl(roseWeekday).l);
    CHECK(rgbToHsl(roseWeekend).s < rgbToHsl(roseWeekday).s);
    CHECK(nearHue(rgbToHsl(roseWeekend).h, rgbToHsl(roseWeekday).h, 2.0));

    const Rgb lightBase = rgbFromHex(0xEEF1F5);
    const Rgb lightWeekday = toneShift(lightBase, 0.80, 0.0, 0.03);
    const Rgb lightWeekend = toneShift(lightBase, 0.45, 0.0, -0.035);
    CHECK(rgbToHsl(lightWeekend).l < rgbToHsl(lightWeekday).l);
    CHECK(rgbToHsl(lightWeekend).s < rgbToHsl(lightWeekday).s);
    CHECK(nearHue(rgbToHsl(lightWeekend).h, rgbToHsl(lightWeekday).h));

    const Rgb lightNight = toneShift(lightWeekday, 0.55, 0.0, -0.06);
    CHECK(rgbToHsl(lightNight).l < rgbToHsl(lightWeekday).l);

    CHECK(hexFromRgb(rgbFromHex(0x9E3F58)) == 0x9E3F58);
    CHECK(near(relativeLuminance(rgbFromHex(0x000000)), 0.0));
    CHECK(near(relativeLuminance(rgbFromHex(0xFFFFFF)), 1.0));
    CHECK(near(contrastRatio(rgbFromHex(0x000000), rgbFromHex(0xFFFFFF)), 21.0, 0.001));

    // Dark mode weekends must stay visibly lighter than the window behind them.
    CHECK(relativeLuminance(darkWeekend) > relativeLuminance(darkWeekday));
    // Light mode weekends are deeper than the near-white weekdays.
    CHECK(relativeLuminance(lightWeekend) < relativeLuminance(lightWeekday));
}

int itemStage(const PlannerItem& item) {
    if (item.kind == PlannerItemKind::Event) return 0;
    if (item.kind == PlannerItemKind::Note) return 2;
    return item.done ? 3 : 1;
}

void testDemoData() {
    const auto today = demoItemsForDate({2026, 12, 26}); // Saturday
    CHECK(today.size() == 5);
    CHECK(today[0].kind == PlannerItemKind::Event && today[0].title == "Market run");
    CHECK(today[1].kind == PlannerItemKind::Event && today[1].title == "Game night");
    CHECK(today[2].kind == PlannerItemKind::Task && today[2].title == "Read 20 pp");
    CHECK(today[3].kind == PlannerItemKind::Task && today[3].title == "Laundry");
    CHECK(today[4].kind == PlannerItemKind::Note && today[4].title == "Party checklist");
    CHECK(!today[2].done && !today[3].done);
    CHECK(today[4].startMinutes == -1);
    CHECK(today[4].notes.find("Ice") != std::string::npos);
    CHECK(!today[0].notes.empty());
    CHECK(!today[1].notes.empty());

    // With the Tab5 fit of two bars, three items are shown as overflow squares.
    const int fit = 2;
    CHECK(static_cast<int>(today.size()) - fit == 3);
    for (int index = fit; index < static_cast<int>(today.size()); ++index) {
        CHECK(!today[static_cast<size_t>(index)].title.empty());
    }

    const auto monday = demoItemsForDate({2026, 12, 28});
    CHECK(monday.size() == 3); // weekly rhythm plus "Library run"
    CHECK(monday[0].kind == PlannerItemKind::Event);
    CHECK(monday[1].kind == PlannerItemKind::Task && monday[1].title == "Plan week");
    CHECK(monday[2].kind == PlannerItemKind::Task && monday[2].title == "Library run");

    // 21 December carries a Note after the scheduled Event/Task items.
    const auto withNote = demoItemsForDate({2026, 12, 21});
    CHECK(withNote.size() == 4);
    CHECK(withNote[1].kind == PlannerItemKind::Event && withNote[1].title == "Roadmap");
    CHECK(withNote[2].kind == PlannerItemKind::Task && withNote[2].title == "Plan week");
    CHECK(withNote[3].kind == PlannerItemKind::Note && withNote[3].title == "Week focus");
    CHECK(withNote[3].notes.find("train tickets") != std::string::npos);
    CHECK_EQ(board::dayPanelForMinutes(withNote[3].startMinutes), -1);

    // A completed task sits alone on 22 December so the dimmed style is visible
    // in the default view rather than hidden behind "+N".
    const auto completed = demoItemsForDate({2026, 12, 22});
    CHECK(completed.size() == 1);
    CHECK(completed.back().kind == PlannerItemKind::Task);
    CHECK(completed.back().done);
    CHECK(completed.back().title == "Expenses");

    const auto slateTask = demoItemsForDate({2026, 12, 17});
    CHECK(slateTask.size() == 1);
    CHECK(slateTask[0].kind == PlannerItemKind::Task);
    CHECK(slateTask[0].color == 7);
    CHECK(slateTask[0].title == "Book repair");

    // Ordering contract: events, then open tasks, then notes, then done tasks.
    int noteCount = 0;
    for (int day = 1; day <= 31; ++day) {
        const auto items = demoItemsForDate({2026, 12, day});
        int stage = 0;
        for (const auto& item : items) {
            const int order = itemStage(item);
            CHECK(order >= stage);
            stage = order;
            CHECK(item.color < ROSE_SWATCH_COUNT);
            CHECK(!item.title.empty());
            if (item.kind == PlannerItemKind::Note) {
                ++noteCount;
                CHECK(item.startMinutes == -1);
                CHECK(!item.notes.empty());
            }
        }
    }
    CHECK(noteCount == 3);

    // The scaffold is deterministic: the same date always yields the same items.
    const auto first = demoItemsForDate({2026, 12, 26});
    const auto second = demoItemsForDate({2026, 12, 26});
    CHECK(first.size() == second.size());
    for (size_t index = 0; index < first.size(); ++index) {
        CHECK(first[index].title == second[index].title);
        CHECK(first[index].kind == second[index].kind);
        CHECK(first[index].color == second[index].color);
        CHECK(first[index].startMinutes == second[index].startMinutes);
        CHECK(first[index].notes == second[index].notes);
    }

    // Every scaffold item has a valid local start time; notes stay untimed.
    for (int year : {2026, 2027}) {
        for (int month = 1; month <= 12; ++month) {
            for (int day = 1; day <= daysInMonth(year, month); ++day) {
                for (const auto& item : demoItemsForDate({year, month, day})) {
                    if (item.kind == PlannerItemKind::Note) {
                        CHECK(item.startMinutes == -1);
                        continue;
                    }
                    CHECK(item.startMinutes >= 0);
                    CHECK(item.startMinutes < 24 * 60);
                }
            }
        }
    }
}

void testWeekBuckets() {
    // The default week (21-27 December 2026) is the design showcase: every
    // four-hour box holds at most two items, so all items in the week are
    // visible without scrolling on the Tab5.
    const PlannerDate weekStart = weekStartFor({2026, 12, 26});
    CHECK((weekStart == PlannerDate{2026, 12, 21}));
    for (int offset = 0; offset < 7; ++offset) {
        const PlannerDate date = addDays(weekStart, offset);
        int bucketed = 0;
        for (int slot = 0; slot < board::WEEK_SLOT_COUNT; ++slot) {
            const auto bucket = demoItemsForWeekSlot(date, slot);
            CHECK(static_cast<int>(bucket.size()) <= 2);
            bucketed += static_cast<int>(bucket.size());
            for (const auto& item : bucket) {
                CHECK(board::weekSlotForMinutes(item.startMinutes) == slot);
            }
        }
        CHECK(bucketed == static_cast<int>(demoItemsForDate(date).size()));
    }

    // Monday 21st: 08-12 holds the task then the event, in chronological order;
    // Roadmap sits alone in 12-16. The untimed note falls into slot 0.
    const auto mondayMorning = demoItemsForWeekSlot({2026, 12, 21}, 2);
    CHECK(mondayMorning.size() == 2);
    CHECK(mondayMorning[0].kind == PlannerItemKind::Task && mondayMorning[0].title == "Plan week");
    CHECK(mondayMorning[1].kind == PlannerItemKind::Event && mondayMorning[1].title == "Team sync");
    CHECK(mondayMorning[0].startMinutes < mondayMorning[1].startMinutes);
    const auto mondayAfternoon = demoItemsForWeekSlot({2026, 12, 21}, 3);
    CHECK(mondayAfternoon.size() == 1);
    CHECK(mondayAfternoon[0].title == "Roadmap");
    const auto mondayEarly = demoItemsForWeekSlot({2026, 12, 21}, 0);
    CHECK(mondayEarly.size() == 1);
    CHECK(mondayEarly[0].kind == PlannerItemKind::Note && mondayEarly[0].title == "Week focus");

    // Saturday 26th: Market run in the morning, Laundry then Game night in the
    // late afternoon, and Read 20 pp late evening. The note is in slot 0. No
    // item is left out.
    const auto saturdayEarly = demoItemsForWeekSlot({2026, 12, 26}, 0);
    CHECK(saturdayEarly.size() == 1);
    CHECK(saturdayEarly[0].kind == PlannerItemKind::Note && saturdayEarly[0].title == "Party checklist");
    const auto saturdayMorning = demoItemsForWeekSlot({2026, 12, 26}, 2);
    CHECK(saturdayMorning.size() == 1 && saturdayMorning[0].title == "Market run");
    const auto saturdayEvening = demoItemsForWeekSlot({2026, 12, 26}, 4);
    CHECK(saturdayEvening.size() == 2);
    CHECK(saturdayEvening[0].title == "Laundry" && saturdayEvening[0].startMinutes == 18 * 60);
    CHECK(saturdayEvening[1].title == "Game night" && saturdayEvening[1].startMinutes == 19 * 60 + 30);
    const auto saturdayNight = demoItemsForWeekSlot({2026, 12, 26}, 5);
    CHECK(saturdayNight.size() == 1 && saturdayNight[0].title == "Read 20 pp");

    // A completed task lands in 04-08 and stays a task.
    const auto tuesdayEarly = demoItemsForWeekSlot({2026, 12, 22}, 1);
    CHECK(tuesdayEarly.size() == 1);
    CHECK(tuesdayEarly[0].kind == PlannerItemKind::Task && tuesdayEarly[0].done);
    CHECK(tuesdayEarly[0].title == "Expenses");

    // Untimed items fall into the first box (00-04).
    PlannerItem untimed {PlannerItemKind::Task, "Anytime errand", 0, false, -1, ""};
    CHECK(board::weekSlotForMinutes(untimed.startMinutes) == 0);

    // Busy example: Monday 12 January 2026 puts three items in 08-12
    // (Plan week, Payroll, Team sync). The week cell must keep all three in its
    // scrollable viewport rather than replace one with "+1".
    CHECK(weekdayMondayFirst({2026, 1, 12}) == 0);
    const auto busy = demoItemsForWeekSlot({2026, 1, 12}, 2);
    CHECK(busy.size() == 3);
    CHECK(busy[0].title == "Plan week");
    CHECK(busy[1].title == "Team sync");
    CHECK(busy[2].title == "Payroll");
    CHECK(busy[0].startMinutes <= busy[1].startMinutes);
    CHECK(busy[1].startMinutes <= busy[2].startMinutes);
}

void testQuickAdd() {
    const PlannerDate saturday {2026, 12, 26}; // today: a Saturday
    const PlannerDate otherDay {2026, 12, 28};

    // Fantastical-style phrase: title, time and next weekday are split off.
    {
        const auto r = parseQuickAdd("Lunch with Sam Friday 1pm", saturday, saturday);
        CHECK(r.valid);
        CHECK(r.item.kind == PlannerItemKind::Event);
        CHECK_STR(r.item.title, "Lunch with Sam");
        CHECK(sameDate(r.date, {2027, 1, 1})); // Friday 1 January 2027
        CHECK(r.hasDate && r.hasTime);
        CHECK_EQ(r.item.startMinutes, 13 * 60);
        CHECK_EQ(r.item.color, 0);
        CHECK(r.item.notes.empty());
    }

    // A leading action verb makes an untimed Task.
    {
        const auto r = parseQuickAdd("pay rent tomorrow", saturday, saturday);
        CHECK(r.valid);
        CHECK(r.item.kind == PlannerItemKind::Task);
        CHECK_STR(r.item.title, "Pay rent");
        CHECK(sameDate(r.date, {2026, 12, 27}));
        CHECK(r.hasDate && !r.hasTime);
        CHECK_EQ(r.item.startMinutes, -1);
    }

    // "note:" creates a Note on the default date, untimed and neutral.
    {
        const auto r = parseQuickAdd("note: party checklist", saturday, otherDay);
        CHECK(r.valid);
        CHECK(r.item.kind == PlannerItemKind::Note);
        CHECK_STR(r.item.title, "Party checklist");
        CHECK(sameDate(r.date, otherDay));
        CHECK(!r.hasDate && !r.hasTime);
        CHECK_EQ(r.item.startMinutes, -1);
        CHECK_EQ(r.item.color, 0);
    }
    {
        const auto r = parseQuickAdd("  NOTE: Groceries !rose ", saturday, saturday);
        CHECK(r.valid);
        CHECK(r.item.kind == PlannerItemKind::Note);
        CHECK_STR(r.item.title, "Groceries");
        CHECK_EQ(r.item.color, 0); // notes ignore colour tokens
    }

    // Colour token and short weekday.
    {
        const auto r = parseQuickAdd("Dentist Thu 8am !teal", saturday, saturday);
        CHECK(r.valid);
        CHECK(r.item.kind == PlannerItemKind::Event);
        CHECK_STR(r.item.title, "Dentist");
        CHECK(sameDate(r.date, {2026, 12, 31})); // next Thursday
        CHECK(r.hasDate && r.hasTime);
        CHECK_EQ(r.item.startMinutes, 8 * 60);
        CHECK_EQ(r.item.color, 1);
    }

    // Time forms.
    {
        const auto r = parseQuickAdd("Team sync 9:30am", saturday, saturday);
        CHECK_STR(r.item.title, "Team sync");
        CHECK_EQ(r.item.startMinutes, 9 * 60 + 30);
        CHECK(!r.hasDate);
        CHECK(sameDate(r.date, saturday));
    }
    CHECK_EQ(parseQuickAdd("Standup 9:30am", saturday, saturday).item.startMinutes, 9 * 60 + 30);
    CHECK_EQ(parseQuickAdd("Standup 14:05", saturday, saturday).item.startMinutes, 14 * 60 + 5);
    CHECK_EQ(parseQuickAdd("Standup at 14", saturday, saturday).item.startMinutes, 14 * 60);
    CHECK_EQ(parseQuickAdd("Standup at 9", saturday, saturday).item.startMinutes, 9 * 60);
    CHECK_EQ(parseQuickAdd("Roast 6 pm", saturday, saturday).item.startMinutes, 18 * 60);
    CHECK_EQ(parseQuickAdd("Roast 6pm", saturday, saturday).item.startMinutes, 18 * 60);
    CHECK_STR(parseQuickAdd("Roast 6 pm", saturday, saturday).item.title, "Roast");
    CHECK_EQ(parseQuickAdd("Breakfast 12am", saturday, saturday).item.startMinutes, 0);
    CHECK_EQ(parseQuickAdd("Lunch 12pm", saturday, saturday).item.startMinutes, 12 * 60);
    CHECK_EQ(parseQuickAdd("Lunch at noon", saturday, saturday).item.startMinutes, 12 * 60);
    CHECK_STR(parseQuickAdd("Lunch at noon", saturday, saturday).item.title, "Lunch");
    CHECK_EQ(parseQuickAdd("Shift midnight", saturday, saturday).item.startMinutes, 0);
    CHECK_STR(parseQuickAdd("Shift midnight", saturday, saturday).item.title, "Shift");
    CHECK_EQ(parseQuickAdd("Dentist tomorrow morning", saturday, saturday).item.startMinutes, 9 * 60);
    CHECK_STR(parseQuickAdd("Dentist tomorrow morning", saturday, saturday).item.title, "Dentist");
    CHECK_EQ(parseQuickAdd("Dentist in the afternoon", saturday, saturday).item.startMinutes, 14 * 60);
    CHECK_STR(parseQuickAdd("Dentist in the afternoon", saturday, saturday).item.title, "Dentist");
    CHECK_EQ(parseQuickAdd("Dinner this evening", saturday, saturday).item.startMinutes, 19 * 60);
    CHECK_STR(parseQuickAdd("Dinner this evening", saturday, saturday).item.title, "Dinner");
    // A concrete time beats a vague word, which then stays in the title.
    {
        const auto r = parseQuickAdd("Morning run 7am", saturday, saturday);
        CHECK_STR(r.item.title, "Morning run");
        CHECK_EQ(r.item.startMinutes, 7 * 60);
    }
    CHECK_EQ(parseQuickAdd("Dinner tonight", saturday, otherDay).item.startMinutes, 20 * 60);
    CHECK_STR(parseQuickAdd("Dinner tonight", saturday, otherDay).item.title, "Dinner");
    CHECK(sameDate(parseQuickAdd("Dinner tonight", saturday, otherDay).date, saturday));
    CHECK(parseQuickAdd("Dinner tonight", saturday, otherDay).hasDate);
    CHECK_EQ(parseQuickAdd("Dinner 9pm tonight", saturday, otherDay).item.startMinutes, 21 * 60);
    CHECK_STR(parseQuickAdd("Dinner 9pm tonight", saturday, otherDay).item.title, "Dinner");

    // Date forms.
    {
        const auto r = parseQuickAdd("Call mom next friday", saturday, saturday);
        CHECK(r.item.kind == PlannerItemKind::Task);
        CHECK_STR(r.item.title, "Call mom");
        CHECK(sameDate(r.date, {2027, 1, 8})); // one week after the next Friday
        CHECK(r.hasDate && !r.hasTime);
        CHECK_EQ(r.item.startMinutes, -1);
    }
    CHECK(sameDate(parseQuickAdd("Yoga this Friday at 07:30", saturday, saturday).date, {2027, 1, 1}));
    CHECK_EQ(parseQuickAdd("Yoga this Friday at 07:30", saturday, saturday).item.startMinutes, 7 * 60 + 30);
    CHECK_STR(parseQuickAdd("Yoga this Friday at 07:30", saturday, saturday).item.title, "Yoga");
    CHECK(sameDate(parseQuickAdd("Lunch on 26 Dec", saturday, otherDay).date, {2026, 12, 26}));
    CHECK_STR(parseQuickAdd("Lunch on 26 Dec", saturday, otherDay).item.title, "Lunch");
    CHECK(sameDate(parseQuickAdd("Trip Dec 31 2026", saturday, saturday).date, {2026, 12, 31}));
    CHECK_STR(parseQuickAdd("Trip Dec 31 2026", saturday, saturday).item.title, "Trip");
    CHECK(sameDate(parseQuickAdd("Trip 31/12/2027", saturday, saturday).date, {2027, 12, 31}));
    CHECK(sameDate(parseQuickAdd("Trip 2027-01-05", saturday, saturday).date, {2027, 1, 5}));
    CHECK(sameDate(parseQuickAdd("Lunch 26 December", saturday, saturday).date, {2026, 12, 26}));
    {
        const auto r = parseQuickAdd("Pay bills on 3/1", saturday, saturday);
        CHECK(r.item.kind == PlannerItemKind::Task);
        CHECK_STR(r.item.title, "Pay bills");
        CHECK(sameDate(r.date, {2026, 1, 3}));
    }
    CHECK(sameDate(parseQuickAdd("Ping tomorrow", saturday, otherDay).date, {2026, 12, 27}));
    CHECK(!parseQuickAdd("Ping tomorrow", saturday, otherDay).hasDate == false);
    CHECK(sameDate(parseQuickAdd("Ping today", saturday, otherDay).date, {2026, 12, 26}));
    // Today is the anchor for relative dates, not the default (selected) date.
    CHECK(sameDate(parseQuickAdd("Lunch tomorrow", saturday, otherDay).date, {2026, 12, 27}));
    // A weekday equal to today resolves to today; "next" moves a week ahead.
    CHECK(sameDate(parseQuickAdd("Market Sat 8am", saturday, otherDay).date, {2026, 12, 26}));
    CHECK(sameDate(parseQuickAdd("Market next Sat 8am", saturday, otherDay).date, {2027, 1, 2}));

    // Unknown or invalid tokens stay in the title.
    {
        const auto r = parseQuickAdd("Party 31 Feb", saturday, saturday);
        CHECK(!r.hasDate);
        CHECK_STR(r.item.title, "Party 31 Feb");
        CHECK(r.item.kind == PlannerItemKind::Event);
    }
    CHECK_STR(parseQuickAdd("Party 26/13", saturday, saturday).item.title, "Party 26/13");
    CHECK(!parseQuickAdd("Party 26/13", saturday, saturday).hasDate);
    CHECK_STR(parseQuickAdd("Lunch with Sam Friday, 1pm", saturday, saturday).item.title, "Lunch with Sam");
    CHECK_EQ(parseQuickAdd("Lunch with Sam Friday, 1pm", saturday, saturday).item.startMinutes, 13 * 60);
    CHECK_STR(parseQuickAdd("Coffee !notacolor", saturday, saturday).item.title, "Coffee !notacolor");

    // Explicit kind prefixes.
    CHECK(parseQuickAdd("task: renew passport", saturday, saturday).item.kind == PlannerItemKind::Task);
    CHECK_STR(parseQuickAdd("task: renew passport", saturday, saturday).item.title, "Renew passport");
    CHECK(parseQuickAdd("todo: water plants", saturday, saturday).item.kind == PlannerItemKind::Task);
    CHECK(parseQuickAdd("event: Call family", saturday, saturday).item.kind == PlannerItemKind::Event);
    CHECK(parseQuickAdd("event: Call family", saturday, saturday).item.color == 0);
    CHECK_STR(parseQuickAdd("note:", saturday, saturday).item.title, "Untitled note");
    CHECK(parseQuickAdd("note:", saturday, saturday).valid);
    CHECK_STR(parseQuickAdd("tomorrow 8am", saturday, saturday).item.title, "New event");
    CHECK_EQ(parseQuickAdd("tomorrow 8am", saturday, saturday).item.startMinutes, 8 * 60);
    CHECK(sameDate(parseQuickAdd("tomorrow 8am", saturday, saturday).date, {2026, 12, 27}));

    // Slash quick actions force the kind just like prefixes do.
    CHECK(parseQuickAdd("/todo pay rent tomorrow", saturday, saturday).item.kind == PlannerItemKind::Task);
    CHECK_STR(parseQuickAdd("/todo pay rent tomorrow", saturday, saturday).item.title, "Pay rent");
    CHECK(parseQuickAdd("/todo pay rent tomorrow", saturday, saturday).hasDate);
    CHECK_EQ(parseQuickAdd("/todo pay rent tomorrow", saturday, saturday).item.startMinutes, -1);
    CHECK(parseQuickAdd("/task: call bank", saturday, saturday).item.kind == PlannerItemKind::Task);
    CHECK_STR(parseQuickAdd("/task: call bank", saturday, saturday).item.title, "Call bank");
    CHECK(parseQuickAdd("/t water plants", saturday, saturday).item.kind == PlannerItemKind::Task);
    CHECK_STR(parseQuickAdd("/t water plants", saturday, saturday).item.title, "Water plants");
    CHECK(parseQuickAdd("/note: Party list", saturday, saturday).item.kind == PlannerItemKind::Note);
    CHECK_STR(parseQuickAdd("/note: Party list", saturday, saturday).item.title, "Party list");
    CHECK(parseQuickAdd("/n idea", saturday, saturday).item.kind == PlannerItemKind::Note);
    CHECK(parseQuickAdd("/event Lunch Friday 1pm", saturday, saturday).item.kind == PlannerItemKind::Event);
    CHECK_EQ(parseQuickAdd("/event Lunch Friday 1pm", saturday, saturday).item.startMinutes, 13 * 60);
    CHECK_STR(parseQuickAdd("/event Lunch Friday 1pm", saturday, saturday).item.title, "Lunch");
    CHECK(parseQuickAdd("/e Coffee", saturday, saturday).item.kind == PlannerItemKind::Event);
    // A bare leading letter is not a prefix.
    CHECK(parseQuickAdd("t shirt", saturday, saturday).item.kind == PlannerItemKind::Event);
    CHECK_STR(parseQuickAdd("t shirt", saturday, saturday).item.title, "T shirt");

    // App-level slash quick actions.
    {
        auto c = parseQuickCommand("/todo pay rent");
        CHECK(c.isCommand && c.valid && c.command == QuickCommand::Todo);
        CHECK_STR(c.argument, "pay rent");
        c = parseQuickCommand("  /TASK: call bank  ");
        CHECK(c.isCommand && c.valid && c.command == QuickCommand::Todo);
        CHECK_STR(c.argument, "call bank");
        c = parseQuickCommand("/note: idea");
        CHECK(c.valid && c.command == QuickCommand::Note);
        CHECK_STR(c.argument, "idea");
        c = parseQuickCommand("/event Lunch 1pm");
        CHECK(c.valid && c.command == QuickCommand::Event);
        CHECK_STR(c.argument, "Lunch 1pm");
        c = parseQuickCommand("/today");
        CHECK(c.valid && c.command == QuickCommand::Today && c.argument.empty());
        c = parseQuickCommand("/month");
        CHECK(c.valid && c.command == QuickCommand::Month);
        c = parseQuickCommand("/week");
        CHECK(c.valid && c.command == QuickCommand::Week);
        c = parseQuickCommand("/day");
        CHECK(c.valid && c.command == QuickCommand::Day);
        c = parseQuickCommand("/calendars");
        CHECK(c.valid && c.command == QuickCommand::Calendars);
        c = parseQuickCommand("/cal");
        CHECK(c.valid && c.command == QuickCommand::Calendars);
        c = parseQuickCommand("/options");
        CHECK(c.valid && c.command == QuickCommand::Options);
        c = parseQuickCommand("/settings");
        CHECK(c.valid && c.command == QuickCommand::Options);
        c = parseQuickCommand("/sync");
        CHECK(c.valid && c.command == QuickCommand::Sync);
        c = parseQuickCommand("/bogus");
        CHECK(c.isCommand && !c.valid && c.command == QuickCommand::None);
        c = parseQuickCommand("/");
        CHECK(c.isCommand && !c.valid);
        c = parseQuickCommand("todo: pay rent");
        CHECK(!c.isCommand && !c.valid);
    }

    // Task verb with a time keeps the time and stays a Task.
    {
        const auto r = parseQuickAdd("Buy milk tomorrow at 6pm", saturday, saturday);
        CHECK(r.item.kind == PlannerItemKind::Task);
        CHECK_STR(r.item.title, "Buy milk");
        CHECK_EQ(r.item.startMinutes, 18 * 60);
        CHECK(sameDate(r.date, {2026, 12, 27}));
    }
    // "Gym" without an explicit kind but with a time is an Event.
    {
        const auto r = parseQuickAdd("Gym 6pm !green", saturday, saturday);
        CHECK(r.item.kind == PlannerItemKind::Event);
        CHECK_STR(r.item.title, "Gym");
        CHECK_EQ(r.item.startMinutes, 18 * 60);
        CHECK_EQ(r.item.color, 2);
    }
    // Events without a time are untimed; a default (selected) date is used when
    // no date was written.
    {
        const auto r = parseQuickAdd("Dentist", saturday, otherDay);
        CHECK(r.item.kind == PlannerItemKind::Event);
        CHECK_STR(r.item.title, "Dentist");
        CHECK(!r.hasDate && !r.hasTime);
        CHECK_EQ(r.item.startMinutes, -1);
        CHECK(sameDate(r.date, otherDay));
    }

    // Empty input is the only invalid case.
    CHECK(!parseQuickAdd("", saturday, saturday).valid);
    CHECK(!parseQuickAdd("   \t ", saturday, saturday).valid);
}


PlannerItem makeStoredItem(PlannerItemKind kind, const char* title, int start, uint8_t color, bool done, uint32_t id, uint32_t calendarId) {
    PlannerItem item;
    item.kind = kind;
    item.title = title;
    item.startMinutes = start;
    item.color = color;
    item.done = done;
    item.id = id;
    item.calendarId = calendarId;
    item.created = 100 + id;
    item.modified = 200 + id;
    return item;
}

void testStorage() {
    CHECK_EQ(plannerDateKey({2026, 12, 26}), 20261226);
    CHECK_EQ(plannerDateKey({2027, 1, 5}), 20270105);
    CHECK_STR(plannerKindName(PlannerItemKind::Event), "event");
    CHECK_STR(plannerKindName(PlannerItemKind::Task), "task");
    CHECK_STR(plannerKindName(PlannerItemKind::Note), "note");

    // Version 3 round trip: accounts, calendars, sync metadata, reminders,
    // tombstones, awkward text and an unknown header line.
    PlannerDb db;
    db.seeded = true;
    db.nextId = 42;
    db.nextAccountId = 2;
    db.nextCalendarId = 5;
    db.extraLines.push_back("future_key: keep me");
    db.accounts.push_back({1, "Home", "https://dav.example.com/", "sam"});
    db.calendars.push_back({1, 0, "Personal", 0, true, false, "", "", "", 0});
    db.calendars.push_back({2, 1, "Family", 3, true, true, "https://dav.example.com/cal/family/", "tok|en", "\"ctag-1\"", 1700000000});
    db.calendars.push_back({4, 1, "Work", 6, false, false, "https://dav.example.com/cal/work/", "", "", 0});

    PlannerItem event;
    event.kind = PlannerItemKind::Event;
    event.title = "Lunch | with \\ Sam\nsecond line";
    event.color = 5;
    event.startMinutes = 13 * 60;
    event.notes = "Line one\r\nLine two with | pipe and \\ backslash\n\nLast line";
    event.id = 7;
    event.created = 100;
    event.modified = 200;
    event.calendarId = 2;
    event.uid = "uid|with\\odd\nchars";
    event.etag = "\"etag-7\"";
    event.syncedModified = 150;
    event.remoteModified = 190;
    event.dirty = true;
    event.reminderMinutes = 15;

    PlannerItem task = makeStoredItem(PlannerItemKind::Task, "Pay rent", -1, 2, true, 8, 1);
    PlannerItem note = makeStoredItem(PlannerItemKind::Note, "Party checklist", -1, 0, false, 9, 4);
    note.notes = "Ice, candles\nPlaylist";
    note.uid = "note-9";
    note.etag = "e9";

    db.items[20261226] = {event, task};
    db.items[20261227] = {note};
    db.tombstones.push_back({20261228, 2, "gone-uid", "\"etag-gone\""});

    const std::string text = serializePlannerDb(db);
    CHECK(text.rfind("version: 3\nseeded: 1\nnext_id: 42\nnext_account_id: 2\nnext_calendar_id: 5\nfuture_key: keep me\n", 0) == 0);
    CHECK(text.find("account: 1|Home|https://dav.example.com/|sam\n") != std::string::npos);
    CHECK(text.find("calendar: 2|1|Family|3|1|1|https://dav.example.com/cal/family/|tok\\pen|\"ctag-1\"|1700000000\n") != std::string::npos);
    CHECK(text.find("calendar: 4|1|Work|6|0|0|https://dav.example.com/cal/work/|||0\n") != std::string::npos);
    CHECK(text.find("item: 2026-12-26|7|event|5|0|780|100|200|2|") != std::string::npos);
    CHECK(text.find("|Lunch \\p with \\\\ Sam\\nsecond line|Line one\\r\\nLine two with \\p pipe and \\\\ backslash\\n\\nLast line|15\n") != std::string::npos);
    CHECK(text.find("item: 2026-12-27|9|note|0|0|-1|109|209|4|note-9|e9|0|0|0|") != std::string::npos);
    CHECK(text.find("|Party checklist|Ice, candles\\nPlaylist|-1\n") != std::string::npos);
    CHECK(text.find("deleted: 2026-12-28|2|gone-uid|\"etag-gone\"\n") != std::string::npos);
    // Every record stays on one line: 5 header + 1 extra + 1 account + 3 calendars + 3 items + 1 tombstone.
    CHECK_EQ(static_cast<int>(std::count(text.begin(), text.end(), '\n')), 14);

    PlannerDb parsed;
    CHECK(parsePlannerDb(text, parsed));
    CHECK_EQ(parsed.version, 3u);
    CHECK(parsed.seeded);
    CHECK_EQ(parsed.nextId, 42u);
    CHECK_EQ(parsed.nextAccountId, 2u);
    CHECK_EQ(parsed.nextCalendarId, 5u);
    CHECK_EQ(parsed.accounts.size(), 1u);
    CHECK_STR(parsed.accounts[0].name, "Home");
    CHECK_STR(parsed.accounts[0].serverUrl, "https://dav.example.com/");
    CHECK_STR(parsed.accounts[0].username, "sam");
    CHECK_EQ(parsed.calendars.size(), 3u);
    const PlannerCalendar* family = findCalendar(parsed, 2);
    CHECK(family != nullptr);
    if (family != nullptr) {
        CHECK_EQ(family->accountId, 1u);
        CHECK_STR(family->name, "Family");
        CHECK_EQ(family->color, 3);
        CHECK(family->visible);
        CHECK(family->readOnly);
        CHECK_STR(family->remoteUrl, "https://dav.example.com/cal/family/");
        CHECK_STR(family->syncToken, "tok|en");
        CHECK_STR(family->ctag, "\"ctag-1\"");
        CHECK_EQ(family->lastSync, 1700000000u);
    }
    const PlannerCalendar* work = findCalendar(parsed, 4);
    CHECK(work != nullptr);
    if (work != nullptr) {
        CHECK(!work->visible);
        CHECK(!work->readOnly);
    }

    CHECK_EQ(parsed.items.size(), 2u);
    const auto& day = parsed.items[20261226];
    CHECK_EQ(day.size(), 2u);
    CHECK(day[0].kind == PlannerItemKind::Event);
    CHECK_STR(day[0].title, event.title);
    CHECK_STR(day[0].notes, event.notes);
    CHECK_EQ(day[0].color, 5);
    CHECK(!day[0].done);
    CHECK_EQ(day[0].startMinutes, 780);
    CHECK_EQ(day[0].id, 7u);
    CHECK_EQ(day[0].created, 100u);
    CHECK_EQ(day[0].modified, 200u);
    CHECK_EQ(day[0].calendarId, 2u);
    CHECK_STR(day[0].uid, event.uid);
    CHECK_STR(day[0].etag, "\"etag-7\"");
    CHECK_EQ(day[0].syncedModified, 150u);
    CHECK_EQ(day[0].remoteModified, 190u);
    CHECK(day[0].dirty);
    CHECK_EQ(day[0].reminderMinutes, 15);
    CHECK(day[1].kind == PlannerItemKind::Task);
    CHECK_STR(day[1].title, "Pay rent");
    CHECK(day[1].done);
    CHECK_EQ(day[1].calendarId, 1u);
    CHECK(day[1].notes.empty());
    CHECK(!day[1].dirty);
    CHECK_EQ(day[1].reminderMinutes, -1);

    const auto& nextDay = parsed.items[20261227];
    CHECK_EQ(nextDay.size(), 1u);
    CHECK(nextDay[0].kind == PlannerItemKind::Note);
    CHECK_STR(nextDay[0].notes, "Ice, candles\nPlaylist");
    CHECK_EQ(nextDay[0].calendarId, 4u);
    CHECK_STR(nextDay[0].uid, "note-9");
    CHECK_STR(nextDay[0].etag, "e9");
    CHECK_EQ(nextDay[0].reminderMinutes, -1);

    CHECK_EQ(parsed.tombstones.size(), 1u);
    CHECK_EQ(parsed.tombstones[0].dateKey, 20261228);
    CHECK_EQ(parsed.tombstones[0].calendarId, 2u);
    CHECK_STR(parsed.tombstones[0].uid, "gone-uid");
    CHECK_STR(parsed.tombstones[0].etag, "\"etag-gone\"");
    CHECK_EQ(parsed.extraLines.size(), 1u);
    CHECK_STR(parsed.extraLines[0], "future_key: keep me");

    // Serializing the parsed database yields the same text (stable round trip).
    CHECK_STR(serializePlannerDb(parsed), text);

    // An empty database gains the default calendar when parsed.
    PlannerDb empty;
    empty.seeded = false;
    PlannerDb emptyParsed;
    CHECK(parsePlannerDb(serializePlannerDb(empty), emptyParsed));
    CHECK(!emptyParsed.seeded);
    CHECK_EQ(emptyParsed.version, 3u);
    CHECK_EQ(emptyParsed.calendars.size(), 1u);
    CHECK_STR(emptyParsed.calendars[0].name, "Personal");
    CHECK(emptyParsed.calendars[0].visible);
    CHECK(!emptyParsed.calendars[0].readOnly);
    CHECK_EQ(emptyParsed.calendars[0].accountId, 0u);
    CHECK_EQ(emptyParsed.nextCalendarId, 2u);
    CHECK(emptyParsed.items.empty());
    CHECK_STR(serializePlannerDb(emptyParsed), serializePlannerDb(emptyParsed));

    // Version 1 migration: items land in Personal with empty sync metadata and
    // no reminder; the next save writes version 3.
    {
        const std::string v1 =
            "version: 1\n"
            "seeded: 1\n"
            "next_id: 3\n"
            "item: 2026-12-26|1|event|5|0|510|100|200|Market run|Berries, bread\n"
            "item: 2026-12-26|2|note|0|0|-1|100|200|Party checklist|Ice\\nCandles\n";
        PlannerDb migrated;
        CHECK(parsePlannerDb(v1, migrated));
        CHECK_EQ(migrated.version, 1u); // the caller sees that the file needs a rewrite
        CHECK_EQ(migrated.calendars.size(), 1u);
        CHECK_EQ(migrated.calendars[0].id, PLANNER_DEFAULT_CALENDAR_ID);
        CHECK_STR(migrated.calendars[0].name, "Personal");
        CHECK_EQ(migrated.nextCalendarId, 2u);
        CHECK_EQ(migrated.nextAccountId, 1u);
        CHECK_EQ(migrated.nextId, 3u);
        CHECK_EQ(migrated.items[20261226].size(), 2u);
        const PlannerItem& migratedEvent = migrated.items[20261226][0];
        CHECK_STR(migratedEvent.title, "Market run");
        CHECK_STR(migratedEvent.notes, "Berries, bread");
        CHECK_EQ(migratedEvent.calendarId, PLANNER_DEFAULT_CALENDAR_ID);
        CHECK(migratedEvent.uid.empty());
        CHECK(migratedEvent.etag.empty());
        CHECK(!migratedEvent.dirty);
        CHECK_EQ(migratedEvent.syncedModified, 0u);
        CHECK_EQ(migratedEvent.id, 1u);
        CHECK(migrated.items[20261226][1].kind == PlannerItemKind::Note);
        CHECK_STR(migrated.items[20261226][1].title, "Party checklist");
        CHECK_STR(migrated.items[20261226][1].notes, "Ice\nCandles");

        const std::string upgraded = serializePlannerDb(migrated);
        CHECK(upgraded.rfind("version: 3\n", 0) == 0);
        CHECK(upgraded.find("calendar: 1|0|Personal|0|1|0||||0\n") != std::string::npos);
        CHECK(upgraded.find("item: 2026-12-26|1|event|5|0|510|100|200|1|||0|0|0|Market run|Berries, bread|-1\n") != std::string::npos);
        PlannerDb reloaded;
        CHECK(parsePlannerDb(upgraded, reloaded));
        CHECK_EQ(reloaded.version, 3u);
        CHECK_EQ(reloaded.items[20261226][0].reminderMinutes, -1);
        CHECK_EQ(reloaded.items[20261226].size(), 2u);
        CHECK_EQ(reloaded.items[20261226][0].calendarId, 1u);
        CHECK_STR(serializePlannerDb(reloaded), upgraded);
    }

    // Version 2 migration: items keep their fields and start without reminders;
    // the next save writes version 3 with the appended reminder field.
    {
        const std::string v2 =
            "version: 2\n"
            "seeded: 1\n"
            "next_id: 2\n"
            "item: 2026-12-26|1|event|5|0|510|100|200|1|||0|0|0|Legacy event|Old notes\n";
        PlannerDb migrated;
        CHECK(parsePlannerDb(v2, migrated));
        CHECK_EQ(migrated.version, 2u);
        CHECK_EQ(migrated.items[20261226].size(), 1u);
        CHECK_EQ(migrated.items[20261226][0].reminderMinutes, -1);
        const std::string upgraded = serializePlannerDb(migrated);
        CHECK(upgraded.rfind("version: 3\n", 0) == 0);
        CHECK(upgraded.find("item: 2026-12-26|1|event|5|0|510|100|200|1|||0|0|0|Legacy event|Old notes|-1\n") != std::string::npos);
    }

    // Version 3 reminder validation: out-of-range and non-event/untimed values
    // fall back to no reminder.
    {
        const std::string v3 =
            "version: 3\n"
            "seeded: 1\n"
            "next_id: 4\n"
            "item: 2026-12-26|1|event|0|0|540|0|0|1|x||0|0|0|Bad reminder|n|99999\n"
            "item: 2026-12-26|2|event|0|0|-1|0|0|1|x||0|0|0|Untimed reminder|n|15\n"
            "item: 2026-12-26|3|task|0|0|540|0|0|1|x||0|0|0|Todo reminder|n|15\n";
        PlannerDb loaded;
        CHECK(parsePlannerDb(v3, loaded));
        CHECK_EQ(loaded.version, 3u);
        CHECK_EQ(loaded.items[20261226].size(), 3u);
        CHECK_EQ(loaded.items[20261226][0].reminderMinutes, -1);
        CHECK_EQ(loaded.items[20261226][1].reminderMinutes, -1);
        CHECK_EQ(loaded.items[20261226][2].reminderMinutes, -1);
    }

    // Files without a supported version header are rejected.
    PlannerDb junk;
    CHECK(!parsePlannerDb("", junk));
    CHECK(!parsePlannerDb("hello world\n", junk));
    CHECK(!parsePlannerDb("seeded: 1\nnext_id: 3\n", junk));
    CHECK(!parsePlannerDb("version: 4\nseeded: 1\n", junk));
    {
        PlannerDb missingReminder;
        CHECK(parsePlannerDb("version: 3\nseeded: 1\nitem: 2026-12-26|1|event|0|0|0|0|0|1|x||0|0|0|Missing reminder field|x\n", missingReminder));
        CHECK(missingReminder.items.empty()); // v3 records need the reminder field; malformed lines are skipped
    }
    CHECK(!parsePlannerDb("version: 0\nseeded: 1\n", junk));
    CHECK(!parsePlannerDb("version: x\n", junk));
    CHECK(!parsePlannerDb("seeded: 1\nversion: 2\n", junk));
    CHECK(!parsePlannerDb("item: 2026-12-26|1|event|0|0|0|0|0|x|y\nversion: 2\n", junk));
    CHECK(!parsePlannerDb("calendar: 1|0|Personal|0|1|0||||0\nversion: 2\n", junk));

    // Malformed records are skipped; CRLF, comments, out-of-range values,
    // zero/duplicate ids and unknown keys are handled.
    {
        const std::string data =
            "# comment\r\n"
            "version: 2\r\n"
            "seeded: 1\r\n"
            "next_id: 1\r\n"
            "item: 2026-12-26|5|event|9|0|4000|10|20|1|x||0|0|0|Kept title|Kept notes\r\n"
            "item: 2026-12-26|1|bogus|0|0|0|0|0|1|x||0|0|0|Skipped kind|x\r\n"
            "item: 2026-13-40|2|event|0|0|0|0|0|1|x||0|0|0|Skipped date|x\r\n"
            "item: 2026-12-26|notanid|event|0|0|0|0|0|1|x||0|0|0|Skipped id|x\r\n"
            "item: too|few|fields\r\n"
            "item: 2026-12-26|0|task|99|1|-5|30|40|1|x||0|0|0|Fixed values|body\r\n"
            "item: 2026-12-26|5|note|0|0|-1|50|60|1|x||0|0|0|Duplicate id gets new|third\r\n"
            "item: 2026-12-27|6|note|0|0|-1|0|0|1|x||0|0|0|Next day|\r\n"
            "mystery: 123\r\n"
            "calendar: bad line\r\n"
            "deleted: 2026-12-26|1||no uid ignored\r\n";
        PlannerDb loaded;
        CHECK(parsePlannerDb(data, loaded));
        CHECK_EQ(loaded.version, 2u);
        CHECK(loaded.seeded);
        CHECK_EQ(loaded.items.size(), 2u);
        CHECK_EQ(loaded.calendars.size(), 1u); // default Personal added, bad calendar line skipped
        CHECK(loaded.tombstones.empty());
        CHECK_EQ(loaded.extraLines.size(), 1u);
        CHECK_STR(loaded.extraLines[0], "mystery: 123");

        const auto& firstDay = loaded.items[20261226];
        CHECK_EQ(firstDay.size(), 3u);
        CHECK_STR(firstDay[0].title, "Kept title");
        CHECK_EQ(firstDay[0].reminderMinutes, -1);
        CHECK_EQ(firstDay[0].color, 0); // 9 is out of the palette range -> 0
        CHECK_EQ(firstDay[0].startMinutes, -1); // 4000 is not a valid minute of day
        CHECK_EQ(firstDay[0].id, 5u);
        CHECK_EQ(firstDay[0].calendarId, 1u);
        CHECK_STR(firstDay[1].title, "Fixed values");
        CHECK_EQ(firstDay[1].color, 0); // 99 -> 0
        CHECK_EQ(firstDay[1].startMinutes, -1); // -5 -> untimed
        CHECK(firstDay[1].done);
        CHECK_EQ(firstDay[1].id, 7u); // next_id was bumped past the largest stored id (6), so the fresh id is 7
        CHECK_STR(firstDay[2].title, "Duplicate id gets new");
        CHECK_EQ(firstDay[2].id, 8u);
        CHECK_EQ(firstDay[2].created, 50u);
        CHECK_EQ(firstDay[2].modified, 60u);

        const auto& secondDay = loaded.items[20261227];
        CHECK_EQ(secondDay.size(), 1u);
        CHECK_STR(secondDay[0].title, "Next day");
        CHECK(secondDay[0].notes.empty());
        CHECK_EQ(secondDay[0].id, 6u); // a valid unique id is kept as it is

        const uint32_t nextId = loaded.nextId;
        CHECK_EQ(nextId, 9u);

        std::string dumped = serializePlannerDb(loaded);
        CHECK(dumped.find("Skipped kind") == std::string::npos);
        CHECK(dumped.find("Skipped date") == std::string::npos);
        CHECK(dumped.find("Skipped id") == std::string::npos);
        PlannerDb reloaded;
        CHECK(parsePlannerDb(dumped, reloaded));
        CHECK_EQ(reloaded.nextId, 9u);

        // Repaired ids are stable across reloads.
        CHECK_EQ(reloaded.items[20261226][0].id, 5u);
        CHECK_EQ(reloaded.items[20261226][1].id, 7u);
        CHECK_EQ(reloaded.items[20261226][2].id, 8u);
        CHECK_EQ(reloaded.items[20261227][0].id, 6u);
    }

    // Calendar helpers: default, addLocalCalendar naming/colours/ids, counts, repair.
    {
        PlannerDb local;
        PlannerCalendar& personal = ensureDefaultCalendar(local);
        CHECK_EQ(personal.id, 1u);
        CHECK_STR(personal.name, "Personal");
        CHECK_EQ(local.calendars.size(), 1u);
        CHECK_EQ(ensureDefaultCalendar(local).id, 1u);
        CHECK_EQ(local.calendars.size(), 1u);

        PlannerCalendar& second = addLocalCalendar(local);
        CHECK_EQ(second.id, 2u);
        CHECK_STR(second.name, "Calendar 2");
        CHECK_EQ(second.color, 1);
        CHECK(second.visible);
        CHECK(!second.readOnly);
        CHECK_EQ(second.accountId, 0u);
        PlannerCalendar& third = addLocalCalendar(local);
        CHECK_EQ(third.id, 3u);
        CHECK_STR(third.name, "Calendar 3");
        CHECK_EQ(third.color, 2);

        // Removing Calendar 2 lets the next local calendar reuse the name.
        local.calendars.erase(local.calendars.begin() + 1);
        PlannerCalendar& reused = addLocalCalendar(local);
        CHECK_STR(reused.name, "Calendar 2");
        CHECK_EQ(reused.id, 4u);
        CHECK_EQ(reused.color, 1);
        CHECK_EQ(local.nextCalendarId, 5u);

        local.items[20261226] = {
            makeStoredItem(PlannerItemKind::Event, "A", 540, 0, false, 1, 1),
            makeStoredItem(PlannerItemKind::Task, "B", -1, 1, false, 2, 3),
            makeStoredItem(PlannerItemKind::Note, "C", -1, 0, false, 3, 3),
        };
        CHECK_EQ(countCalendarItems(local, 1), 1u);
        CHECK_EQ(countCalendarItems(local, 3), 2u);
        CHECK_EQ(countCalendarItems(local, 4), 0u);

        // upgradePlannerDb points orphaned items/tombstones at Personal and raises counters.
        local.items[20261226][0].calendarId = 99;
        local.items[20261227].push_back(makeStoredItem(PlannerItemKind::Event, "Orphan", 600, 0, false, 70, 0));
        local.tombstones.push_back({20261226, 77, "uid-1", "e1"});
        local.nextId = 2;
        local.nextCalendarId = 1;
        upgradePlannerDb(local);
        CHECK_EQ(local.items[20261226][0].calendarId, 1u);
        CHECK_EQ(local.items[20261227][0].calendarId, 1u);
        CHECK_EQ(local.tombstones[0].calendarId, 1u);
        CHECK_EQ(local.nextId, 71u);
        CHECK_EQ(local.nextCalendarId, 5u);
    }

    // First-run seeding fills the 42-day month board with sample content in Personal.
    {
        const PlannerDate today {2026, 12, 26};
        const PlannerDate gridStart = monthGridStart({2026, 12, 1});
        PlannerDb seeded;
        const uint32_t stamp = 1700000000u;
        const size_t added = seedPlannerDemo(seeded, today, stamp);
        CHECK(seeded.seeded);
        CHECK(added > 50);
        CHECK_EQ(seeded.calendars.size(), 1u);
        CHECK_EQ(seeded.calendars[0].id, PLANNER_DEFAULT_CALENDAR_ID);
        CHECK_STR(seeded.calendars[0].name, "Personal");

        size_t expectedItems = 0;
        for (int offset = 0; offset < board::CELL_COUNT; ++offset) {
            const PlannerDate date = addDays(gridStart, offset);
            const auto demo = demoItemsForDate(date);
            const int key = plannerDateKey(date);
            expectedItems += demo.size();
            const auto found = seeded.items.find(key);
            if (demo.empty()) {
                CHECK(found == seeded.items.end());
                continue;
            }
            CHECK(found != seeded.items.end());
            if (found == seeded.items.end()) continue;
            CHECK_EQ(found->second.size(), demo.size());
            for (size_t index = 0; index < demo.size() && index < found->second.size(); ++index) {
                const PlannerItem& item = found->second[index];
                CHECK_EQ(item.title, demo[index].title);
                CHECK_EQ(item.notes, demo[index].notes);
                CHECK(item.kind == demo[index].kind);
                CHECK_EQ(item.startMinutes, demo[index].startMinutes);
                CHECK_EQ(item.color, demo[index].color);
                CHECK_EQ(item.created, stamp);
                CHECK_EQ(item.modified, stamp);
                CHECK_EQ(item.calendarId, PLANNER_DEFAULT_CALENDAR_ID);
                CHECK(item.uid.empty());
                CHECK(!item.dirty);
                CHECK(item.id != 0);
            }
        }
        CHECK_EQ(added, expectedItems);

        uint32_t maxId = 0;
        std::vector<uint32_t> ids;
        for (const auto& entry : seeded.items) {
            for (const PlannerItem& item : entry.second) {
                ids.push_back(item.id);
                if (item.id > maxId) maxId = item.id;
            }
        }
        std::sort(ids.begin(), ids.end());
        CHECK(std::adjacent_find(ids.begin(), ids.end()) == ids.end());
        CHECK_EQ(seeded.nextId, maxId + 1);

        const auto& saturday = seeded.items[20261226];
        CHECK_EQ(saturday.size(), 5u);
        CHECK(saturday.back().kind == PlannerItemKind::Note && saturday.back().title == "Party checklist");
        CHECK_EQ(saturday.back().startMinutes, -1);

        // Seeding again does not duplicate or renumber anything.
        const uint32_t nextAfterFirst = seeded.nextId;
        CHECK_EQ(seedPlannerDemo(seeded, today, stamp + 500), 0u);
        CHECK_EQ(seeded.nextId, nextAfterFirst);
        CHECK_EQ(seeded.items[20261226].size(), 5u);
        CHECK_EQ(seeded.items[20261226][0].created, stamp);

        // The seeded database survives a round trip unchanged.
        PlannerDb reloaded;
        CHECK(parsePlannerDb(serializePlannerDb(seeded), reloaded));
        CHECK_EQ(reloaded.nextId, seeded.nextId);
        CHECK_EQ(reloaded.items.size(), seeded.items.size());
        CHECK_EQ(reloaded.calendars.size(), 1u);
        for (const auto& entry : seeded.items) {
            const auto found = reloaded.items.find(entry.first);
            CHECK(found != reloaded.items.end());
            if (found == reloaded.items.end()) continue;
            CHECK_EQ(found->second.size(), entry.second.size());
            for (size_t index = 0; index < entry.second.size() && index < found->second.size(); ++index) {
                CHECK_EQ(found->second[index].id, entry.second[index].id);
                CHECK_EQ(found->second[index].title, entry.second[index].title);
                CHECK_EQ(found->second[index].notes, entry.second[index].notes);
                CHECK_EQ(found->second[index].modified, entry.second[index].modified);
                CHECK_EQ(found->second[index].calendarId, entry.second[index].calendarId);
            }
        }
    }
}

PlannerDatedItem datedItem(int dateKey, const PlannerItem& item) {
    PlannerDatedItem entry;
    entry.dateKey = dateKey;
    entry.item = item;
    return entry;
}

PlannerRemoteItem makeRemote(int dateKey, const char* uid, const char* etag, uint32_t modified, const char* title,
                             int startMinutes, const char* notes = "") {
    PlannerRemoteItem remote;
    remote.dateKey = dateKey;
    remote.uid = uid;
    remote.etag = etag;
    remote.modified = modified;
    remote.item.kind = PlannerItemKind::Event;
    remote.item.title = title;
    remote.item.startMinutes = startMinutes;
    remote.item.notes = notes;
    remote.item.modified = modified;
    remote.item.syncedModified = modified;
    remote.item.remoteModified = modified;
    return remote;
}

void testSyncPlanner() {
    constexpr uint32_t WORK_CALENDAR = 2;
    const std::vector<PlannerTombstone> noTombstones;
    const std::vector<PlannerDatedItem> noLocal;
    const std::vector<PlannerRemoteItem> noRemote;

    // 1. New remote resource becomes a clean local item with a fresh id.
    {
        uint32_t nextId = 10;
        const auto plan = planCalendarSync(WORK_CALENDAR, noLocal, noTombstones,
            {makeRemote(20261226, "r1", "e1", 500, "Remote event", 600, "from server")}, 1000, false, nextId);
        CHECK_EQ(plan.local.size(), 1u);
        CHECK_EQ(plan.downloaded, 1);
        CHECK_EQ(plan.uploaded, 0);
        CHECK_EQ(plan.conflicts, 0);
        CHECK(plan.uploads.empty());
        CHECK(plan.deletes.empty());
        CHECK_EQ(nextId, 11u);
        if (!plan.local.empty()) {
            const PlannerDatedItem& entry = plan.local[0];
            CHECK_EQ(entry.dateKey, 20261226);
            const PlannerItem& item = entry.item;
            CHECK_EQ(item.id, 10u);
            CHECK_EQ(item.calendarId, WORK_CALENDAR);
            CHECK_STR(item.uid, "r1");
            CHECK_STR(item.etag, "e1");
            CHECK_STR(item.title, "Remote event");
            CHECK_STR(item.notes, "from server");
            CHECK_EQ(item.startMinutes, 600);
            CHECK_EQ(item.modified, 500u);
            CHECK_EQ(item.created, 500u);
            CHECK_EQ(item.syncedModified, 500u);
            CHECK_EQ(item.remoteModified, 500u);
            CHECK(!item.dirty);
        }
    }

    // 2. A local item without a uid is uploaded as a new resource (or kept
    //    untouched when the calendar is read-only).
    {
        uint32_t nextId = 10;
        const auto local = std::vector<PlannerDatedItem>{
            datedItem(20261226, makeStoredItem(PlannerItemKind::Event, "Local only", 600, 2, false, 5, WORK_CALENDAR)),
        };
        const auto plan = planCalendarSync(WORK_CALENDAR, local, noTombstones, noRemote, 1000, false, nextId);
        CHECK_EQ(plan.local.size(), 1u);
        CHECK_EQ(plan.uploads.size(), 1u);
        CHECK_EQ(plan.uploaded, 1);
        CHECK_EQ(plan.downloaded, 0);
        CHECK_EQ(plan.conflicts, 0);
        if (!plan.uploads.empty()) {
            CHECK_EQ(plan.uploads[0].dateKey, 20261226);
            CHECK_STR(plan.uploads[0].item.uid, "rp-2-5");
            CHECK(plan.uploads[0].item.etag.empty());
            CHECK(plan.uploads[0].item.dirty);
            CHECK_EQ(plan.uploads[0].item.id, 5u);
            CHECK_EQ(plan.uploads[0].item.title, "Local only");
        }
        if (!plan.local.empty()) {
            CHECK_STR(plan.local[0].item.uid, "rp-2-5");
            CHECK(plan.local[0].item.dirty);
        }

        // Read-only: no upload, no uid assignment.
        const auto readOnlyPlan = planCalendarSync(WORK_CALENDAR, local, noTombstones, noRemote, 1000, true, nextId);
        CHECK(readOnlyPlan.uploads.empty());
        CHECK_EQ(readOnlyPlan.uploaded, 0);
        CHECK_EQ(readOnlyPlan.local.size(), 1u);
        if (!readOnlyPlan.local.empty()) CHECK(readOnlyPlan.local[0].item.uid.empty());
    }

    // 3. Nothing changed: the local item is passed through untouched.
    {
        uint32_t nextId = 10;
        PlannerItem localItem = makeStoredItem(PlannerItemKind::Event, "Synced", 540, 0, false, 7, WORK_CALENDAR);
        localItem.uid = "r1";
        localItem.etag = "e1";
        localItem.syncedModified = 500;
        localItem.remoteModified = 500;
        localItem.modified = 500;
        const auto plan = planCalendarSync(WORK_CALENDAR, {datedItem(20261226, localItem)}, noTombstones,
            {makeRemote(20261226, "r1", "e1", 500, "Synced", 540)}, 1000, false, nextId);
        CHECK_EQ(plan.local.size(), 1u);
        CHECK(plan.uploads.empty());
        CHECK(plan.deletes.empty());
        CHECK_EQ(plan.uploaded, 0);
        CHECK_EQ(plan.downloaded, 0);
        CHECK_EQ(plan.conflicts, 0);
        CHECK_EQ(nextId, 10u);
    }

    // 4. Remote edit replaces a clean local item but keeps its local id/created,
    //    and follows the remote date when the event moved.
    {
        uint32_t nextId = 10;
        PlannerItem localItem = makeStoredItem(PlannerItemKind::Event, "Old title", 540, 0, false, 7, WORK_CALENDAR);
        localItem.uid = "r1";
        localItem.etag = "e1";
        localItem.syncedModified = 500;
        localItem.remoteModified = 500;
        localItem.modified = 500;
        const auto plan = planCalendarSync(WORK_CALENDAR, {datedItem(20261226, localItem)}, noTombstones,
            {makeRemote(20261227, "r1", "e2", 700, "New title", 660, "from remote")}, 1000, false, nextId);
        CHECK_EQ(plan.local.size(), 1u);
        CHECK_EQ(plan.downloaded, 1);
        CHECK_EQ(plan.uploaded, 0);
        CHECK_EQ(plan.conflicts, 0);
        CHECK(plan.uploads.empty());
        if (!plan.local.empty()) {
            const PlannerDatedItem& entry = plan.local[0];
            CHECK_EQ(entry.dateKey, 20261227);
            CHECK_EQ(entry.item.id, 7u);
            CHECK_EQ(entry.item.created, 107u); // 100 + id from makeStoredItem
            CHECK_EQ(entry.item.modified, 700u);
            CHECK_EQ(entry.item.syncedModified, 700u);
            CHECK_EQ(entry.item.remoteModified, 700u);
            CHECK_STR(entry.item.etag, "e2");
            CHECK_STR(entry.item.uid, "r1");
            CHECK_STR(entry.item.title, "New title");
            CHECK_STR(entry.item.notes, "from remote");
            CHECK_EQ(entry.item.startMinutes, 660);
            CHECK(!entry.item.dirty);
            CHECK_EQ(entry.item.calendarId, WORK_CALENDAR);
        }
    }

    // 5. Dirty local item with unchanged remote: upload on top of the remote ETag.
    {
        uint32_t nextId = 10;
        PlannerItem localItem = makeStoredItem(PlannerItemKind::Event, "Local edit", 600, 1, false, 7, WORK_CALENDAR);
        localItem.uid = "r1";
        localItem.etag = "e1";
        localItem.syncedModified = 500;
        localItem.remoteModified = 500;
        localItem.dirty = true;
        localItem.modified = 800;
        const auto plan = planCalendarSync(WORK_CALENDAR, {datedItem(20261226, localItem)}, noTombstones,
            {makeRemote(20261226, "r1", "e1", 500, "Server title", 540)}, 1000, false, nextId);
        CHECK_EQ(plan.uploads.size(), 1u);
        CHECK_EQ(plan.uploaded, 1);
        CHECK_EQ(plan.downloaded, 0);
        CHECK_EQ(plan.conflicts, 0);
        CHECK_EQ(plan.local.size(), 1u);
        if (!plan.uploads.empty()) {
            CHECK_STR(plan.uploads[0].item.etag, "e1"); // If-Match base
            CHECK_STR(plan.uploads[0].item.title, "Local edit");
            CHECK_EQ(plan.uploads[0].item.id, 7u);
            CHECK(plan.uploads[0].item.dirty);
        }
    }

    // 6. Conflict, local newer: local wins and is uploaded on top of the new remote ETag.
    {
        uint32_t nextId = 10;
        PlannerItem localItem = makeStoredItem(PlannerItemKind::Event, "Local newer", 600, 1, false, 7, WORK_CALENDAR);
        localItem.uid = "r1";
        localItem.etag = "e1";
        localItem.syncedModified = 500;
        localItem.remoteModified = 500;
        localItem.dirty = true;
        localItem.modified = 900;
        const auto plan = planCalendarSync(WORK_CALENDAR, {datedItem(20261226, localItem)}, noTombstones,
            {makeRemote(20261226, "r1", "e2", 700, "Remote edit", 540)}, 1000, false, nextId);
        CHECK_EQ(plan.conflicts, 1);
        CHECK_EQ(plan.uploads.size(), 1u);
        CHECK_EQ(plan.uploaded, 1);
        CHECK_EQ(plan.downloaded, 0);
        CHECK_EQ(plan.local.size(), 1u);
        if (!plan.uploads.empty()) {
            CHECK_STR(plan.uploads[0].item.etag, "e2");
            CHECK_STR(plan.uploads[0].item.title, "Local newer");
            CHECK(plan.uploads[0].item.dirty);
        }
        if (!plan.local.empty()) {
            CHECK_STR(plan.local[0].item.etag, "e2");
            CHECK(plan.local[0].item.dirty);
        }
    }

    // 7. Conflict, remote newer or a tie: remote wins and dirty is cleared.
    for (uint32_t remoteModified : {900u, 800u}) {
        uint32_t nextId = 10;
        PlannerItem localItem = makeStoredItem(PlannerItemKind::Event, "Local edit", 600, 1, false, 7, WORK_CALENDAR);
        localItem.uid = "r1";
        localItem.etag = "e1";
        localItem.syncedModified = 500;
        localItem.remoteModified = 500;
        localItem.dirty = true;
        localItem.modified = 800;
        const auto plan = planCalendarSync(WORK_CALENDAR, {datedItem(20261226, localItem)}, noTombstones,
            {makeRemote(20261226, "r1", "e2", remoteModified, "Remote wins", 540)}, 1000, false, nextId);
        CHECK_EQ(plan.conflicts, 1);
        CHECK(plan.uploads.empty());
        CHECK_EQ(plan.uploaded, 0);
        CHECK_EQ(plan.downloaded, 1);
        CHECK_EQ(plan.local.size(), 1u);
        if (!plan.local.empty()) {
            CHECK_STR(plan.local[0].item.title, "Remote wins");
            CHECK_EQ(plan.local[0].item.id, 7u);
            CHECK_STR(plan.local[0].item.etag, "e2");
            CHECK_EQ(plan.local[0].item.syncedModified, remoteModified);
            CHECK_EQ(plan.local[0].item.remoteModified, remoteModified);
            CHECK_EQ(plan.local[0].item.modified, remoteModified);
            CHECK(!plan.local[0].item.dirty);
        }
        // A read-only calendar always takes the remote side, even when local is newer.
        uint32_t nextIdReadOnly = 10;
        const auto readOnlyPlan = planCalendarSync(WORK_CALENDAR, {datedItem(20261226, localItem)}, noTombstones,
            {makeRemote(20261226, "r1", "e2", 600, "Remote read-only", 540)}, 1000, true, nextIdReadOnly);
        CHECK_EQ(readOnlyPlan.conflicts, 1);
        CHECK(readOnlyPlan.uploads.empty());
        CHECK_EQ(readOnlyPlan.downloaded, 1);
        if (!readOnlyPlan.local.empty()) CHECK_STR(readOnlyPlan.local[0].item.title, "Remote read-only");
    }

    // 8. Remote deletion removes a clean local item.
    {
        uint32_t nextId = 10;
        PlannerItem localItem = makeStoredItem(PlannerItemKind::Event, "Gone remotely", 540, 0, false, 7, WORK_CALENDAR);
        localItem.uid = "r1";
        localItem.etag = "e1";
        localItem.syncedModified = 500;
        localItem.remoteModified = 500;
        localItem.modified = 500;
        const auto plan = planCalendarSync(WORK_CALENDAR, {datedItem(20261226, localItem)}, noTombstones,
            noRemote, 1000, false, nextId);
        CHECK(plan.local.empty());
        CHECK(plan.uploads.empty());
        CHECK(plan.deletes.empty());
        CHECK_EQ(plan.downloaded, 0);
        CHECK_EQ(plan.uploaded, 0);

        // A dirty item modified after its last sync is uploaded again (resurrected).
        localItem.dirty = true;
        localItem.modified = 800;
        const auto resurrect = planCalendarSync(WORK_CALENDAR, {datedItem(20261226, localItem)}, noTombstones,
            noRemote, 1000, false, nextId);
        CHECK_EQ(resurrect.local.size(), 1u);
        CHECK_EQ(resurrect.uploads.size(), 1u);
        CHECK_EQ(resurrect.uploaded, 1);
        CHECK_EQ(resurrect.conflicts, 0);
        if (!resurrect.uploads.empty()) {
            CHECK(resurrect.uploads[0].item.etag.empty()); // If-None-Match
            CHECK_EQ(resurrect.uploads[0].item.id, 7u);
            CHECK(resurrect.uploads[0].item.dirty);
        }
        // Read-only: remote deletion still wins; no upload.
        const auto readOnlyPlan = planCalendarSync(WORK_CALENDAR, {datedItem(20261226, localItem)}, noTombstones,
            noRemote, 1000, true, nextId);
        CHECK(readOnlyPlan.local.empty());
        CHECK(readOnlyPlan.uploads.empty());
        CHECK_EQ(readOnlyPlan.uploaded, 0);
    }

    // 9. Tombstones: remote deletes, pending deletes for read-only calendars and
    //    other calendars, and tombstoned uids suppress remote inserts.
    {
        uint32_t nextId = 10;
        PlannerItem localItem = makeStoredItem(PlannerItemKind::Event, "Doomed", 540, 0, false, 7, WORK_CALENDAR);
        localItem.uid = "r1";
        localItem.etag = "e1";
        localItem.syncedModified = 500;
        localItem.remoteModified = 500;
        localItem.modified = 500;
        const std::vector<PlannerTombstone> tombstones = {
            {20261226, WORK_CALENDAR, "r1", "e1"},
            {20261226, 3, "other-calendar-uid", "oe"},
            {20261226, WORK_CALENDAR, "remote-only-deleted", "e4"},
        };
        const std::vector<PlannerRemoteItem> remote = {
            makeRemote(20261226, "r1", "e1", 500, "Doomed", 540),
            makeRemote(20261226, "remote-only-deleted", "e4", 500, "Should not appear", 540),
            makeRemote(20261226, "fresh", "e5", 600, "Fresh", 600),
        };
        const auto plan = planCalendarSync(WORK_CALENDAR, {datedItem(20261226, localItem)}, tombstones, remote, 1000,
            false, nextId);
        CHECK(plan.local.size() == 1u);
        if (!plan.local.empty()) CHECK_STR(plan.local[0].item.title, "Fresh");
        CHECK_EQ(plan.deletes.size(), 2u);
        CHECK_EQ(plan.deletes[0].uid, "r1");
        CHECK_STR(plan.deletes[0].etag, "e1");
        CHECK_EQ(plan.deletes[1].uid, "remote-only-deleted");
        CHECK_EQ(plan.pendingDeletes.size(), 1u);
        CHECK_STR(plan.pendingDeletes[0].uid, "other-calendar-uid");
        CHECK(plan.uploads.empty());
        CHECK_EQ(plan.downloaded, 1);

        // Read-only calendar: tombstones stay pending, local items remain, nothing is deleted remotely.
        const std::vector<PlannerTombstone> ownTombstones = {{20261226, WORK_CALENDAR, "r1", "e1"}};
        const auto readOnlyPlan = planCalendarSync(WORK_CALENDAR, {datedItem(20261226, localItem)}, ownTombstones,
            {makeRemote(20261226, "r1", "e1", 500, "Doomed", 540)}, 1000, true, nextId);
        CHECK(readOnlyPlan.deletes.empty());
        CHECK_EQ(readOnlyPlan.pendingDeletes.size(), 1u);
        CHECK_EQ(readOnlyPlan.local.size(), 1u);
        if (!readOnlyPlan.local.empty()) CHECK_STR(readOnlyPlan.local[0].item.title, "Doomed");
    }

    // 10. Remote entries without a uid or with duplicate uids are ignored.
    {
        uint32_t nextId = 10;
        auto emptyUid = makeRemote(20261226, "", "e0", 500, "No uid", 540);
        auto duplicate = makeRemote(20261226, "dup", "e2", 700, "Second wins?", 600);
        const auto plan = planCalendarSync(WORK_CALENDAR, noLocal, noTombstones,
            {makeRemote(20261226, "dup", "e1", 500, "First", 540), emptyUid, duplicate}, 1000, false, nextId);
        CHECK_EQ(plan.local.size(), 1u);
        CHECK_EQ(nextId, 11u);
        if (!plan.local.empty()) {
            CHECK_STR(plan.local[0].item.title, "First");
            CHECK_STR(plan.local[0].item.etag, "e1");
        }
    }

    // 11. collectCalendarItems / applySyncPlan on a database with two calendars.
    {
        PlannerDb db;
        ensureDefaultCalendar(db);
        PlannerCalendar& work = addLocalCalendar(db);
        work.accountId = 1;
        work.color = 2;
        work.remoteUrl = "https://dav.example.com/work/";
        db.nextAccountId = 2;
        CHECK_EQ(work.id, 2u);

        PlannerItem personal = makeStoredItem(PlannerItemKind::Event, "Personal item", 540, 0, false, 1, 1);
        PlannerItem workSynced = makeStoredItem(PlannerItemKind::Event, "Work item", 600, 2, false, 2, 2);
        workSynced.uid = "w-item";
        workSynced.etag = "et-2";
        workSynced.syncedModified = 50;
        workSynced.remoteModified = 50;
        PlannerItem workDone = makeStoredItem(PlannerItemKind::Task, "Work task", 660, 3, false, 3, 2);
        workDone.uid = "w-task";
        workDone.etag = "et-3";
        workDone.syncedModified = 50;
        workDone.remoteModified = 50;
        PlannerItem workLocalOnly = makeStoredItem(PlannerItemKind::Event, "Local work", 720, 4, false, 4, 2);
        db.items[20261226] = {personal, workSynced, workLocalOnly};
        db.items[20261227] = {workDone};
        db.items[20261228] = {makeStoredItem(PlannerItemKind::Note, "Personal note", -1, 0, false, 5, 1)};
        db.tombstones.push_back({20261227, 2, "w-task", "et-3"});
        db.tombstones.push_back({20261227, 3, "other", "eo"});
        db.nextId = 10;

        const std::vector<PlannerDatedItem> workLocal = collectCalendarItems(db, 2);
        CHECK_EQ(workLocal.size(), 3u);
        for (const PlannerDatedItem& entry : workLocal) {
            CHECK_EQ(entry.item.calendarId, 2u);
        }

        uint32_t nextId = db.nextId;
        const std::vector<PlannerRemoteItem> remote = {
            makeRemote(20261226, "w-item", "et-2b", 700, "Work item remote", 630),
            makeRemote(20261229, "w-new", "et-9", 800, "New remote", 540),
        };
        const auto plan = planCalendarSync(2, workLocal, db.tombstones, remote, 1000, false, nextId);
        CHECK_EQ(plan.deletes.size(), 1u); // w-task tombstone consumed; calendar 3 tombstone stays pending
        CHECK_EQ(plan.pendingDeletes.size(), 1u);
        CHECK_EQ(plan.uploads.size(), 1u); // Local work gets a uid and is uploaded
        CHECK_EQ(plan.uploaded, 1);
        CHECK_EQ(plan.downloaded, 2); // w-item merged + w-new inserted
        CHECK_EQ(plan.local.size(), 3u); // merged w-item, Local work, New remote (Work task deleted)
        CHECK_EQ(nextId, 11u);

        applySyncPlan(db, 2, plan);
        db.nextId = nextId;

        // Personal items are untouched on both their dates.
        const auto& dec26 = db.items[20261226];
        CHECK_EQ(dec26.size(), 3u);
        CHECK_STR(dec26[0].title, "Personal item");
        CHECK_EQ(dec26[0].calendarId, 1u);
        CHECK_STR(dec26[1].title, "Work item remote");
        CHECK_EQ(dec26[1].calendarId, 2u);
        CHECK_EQ(dec26[1].id, 2u);
        CHECK_EQ(dec26[1].startMinutes, 630);
        CHECK_STR(dec26[1].etag, "et-2b");
        CHECK_EQ(dec26[1].syncedModified, 700u);
        CHECK(!dec26[1].dirty);
        CHECK_STR(dec26[2].title, "Local work");
        CHECK_STR(dec26[2].uid, "rp-2-4");
        CHECK(dec26[2].dirty);
        CHECK_EQ(db.items.count(20261227), 0u); // Work task deleted and the empty date dropped
        CHECK_EQ(db.items[20261228].size(), 1u);
        CHECK_STR(db.items[20261228][0].title, "Personal note");
        CHECK_EQ(db.items[20261229].size(), 1u);
        CHECK_STR(db.items[20261229][0].title, "New remote");
        CHECK_EQ(db.items[20261229][0].id, 10u);
        CHECK_EQ(db.items[20261229][0].calendarId, 2u);
        CHECK_STR(db.items[20261229][0].uid, "w-new");
        CHECK_STR(db.items[20261229][0].etag, "et-9");
        CHECK_EQ(db.items[20261229][0].syncedModified, 800u);
        CHECK(!db.items[20261229][0].dirty);

        // w-task was consumed; the other calendar's tombstone is still there.
        CHECK_EQ(db.tombstones.size(), 1u);
        CHECK_EQ(db.tombstones[0].calendarId, 3u);
        CHECK_STR(db.tombstones[0].uid, "other");

        // Reloading the database from text keeps everything.
        PlannerDb reloaded;
        CHECK(parsePlannerDb(serializePlannerDb(db), reloaded));
        CHECK_EQ(reloaded.items[20261226].size(), 3u);
        CHECK_EQ(reloaded.items[20261229].size(), 1u);
        CHECK_EQ(reloaded.tombstones.size(), 1u);
        CHECK_EQ(reloaded.nextId, 11u);
    }
}

void testReminders() {
    // Presets, labels, summaries and message wording.
    CHECK_EQ(REMINDER_PRESET_COUNT, 7);
    CHECK_EQ(REMINDER_PRESETS[0], REMINDER_NONE);
    CHECK_EQ(REMINDER_PRESETS[1], 0);
    CHECK_EQ(REMINDER_PRESETS[2], 5);
    CHECK_EQ(REMINDER_PRESETS[3], 15);
    CHECK_EQ(REMINDER_PRESETS[4], 30);
    CHECK_EQ(REMINDER_PRESETS[5], 60);
    CHECK_EQ(REMINDER_PRESETS[6], 1440);
    CHECK(reminderValid(REMINDER_NONE));
    CHECK(reminderValid(0));
    CHECK(reminderValid(REMINDER_MAX_MINUTES));
    CHECK(!reminderValid(-2));
    CHECK(!reminderValid(REMINDER_MAX_MINUTES + 1));
    CHECK_STR(reminderPresetLabel(REMINDER_NONE), "Off");
    CHECK_STR(reminderPresetLabel(0), "At start");
    CHECK_STR(reminderPresetLabel(15), "15 min");
    CHECK_STR(reminderPresetLabel(60), "1 hr");
    CHECK_STR(reminderPresetLabel(1440), "1 day");
    CHECK_STR(reminderSummary(REMINDER_NONE), "");
    CHECK_STR(reminderSummary(0), "At start");
    CHECK_STR(reminderSummary(15), "15 min before");
    CHECK_STR(reminderSummary(60), "1 hr before");
    CHECK_STR(reminderSummary(120), "2 hrs before");
    CHECK_STR(reminderSummary(1440), "1 day before");
    CHECK_STR(reminderMessage("Dentist", 15, 9 * 60), "Dentist starts in 15 min (09:00)");
    CHECK_STR(reminderMessage("Dentist", 0, 9 * 60), "Dentist starts now (09:00)");
    CHECK_STR(reminderMessage("Dentist", -2, 9 * 60), "Dentist starts now (09:00)");
    CHECK_STR(reminderMessage("Standup", 60, 10 * 60), "Standup starts in 1 hour (10:00)");
    CHECK_STR(reminderMessage("Standup", 75, 10 * 60), "Standup starts in 1 hour 15 mins (10:00)");
    CHECK_STR(reminderMessage("Trip", 1440, 9 * 60), "Trip starts in 1 day (09:00)");
    CHECK_STR(reminderMessage("Trip", 2880, 9 * 60), "Trip starts in 2 days (09:00)");
    CHECK_STR(reminderKey(20261226, 7, 540, 15), "20261226|7|540|15");

    CHECK_EQ(daysBetween({2026, 12, 26}, {2026, 12, 26}), 0);
    CHECK_EQ(daysBetween({2026, 12, 26}, {2026, 12, 27}), 1);
    CHECK_EQ(daysBetween({2026, 12, 31}, {2027, 1, 1}), 1);
    CHECK_EQ(daysBetween({2026, 12, 27}, {2026, 12, 26}), -1);
    CHECK_EQ(daysBetween({2028, 2, 28}, {2028, 3, 1}), 2);

    // Lead time before the event, with a five-minute catch-up window.
    PlannerItem event;
    event.kind = PlannerItemKind::Event;
    event.title = "Dentist";
    event.startMinutes = 10 * 60;
    event.reminderMinutes = 15;
    int until = -1;
    CHECK(!reminderTriggered(event, 20261226, {2026, 12, 26}, 9 * 60 + 44, &until));
    CHECK(reminderTriggered(event, 20261226, {2026, 12, 26}, 9 * 60 + 45, &until));
    CHECK_EQ(until, 15);
    CHECK(reminderTriggered(event, 20261226, {2026, 12, 26}, 9 * 60 + 49, &until));
    CHECK_EQ(until, 11);
    CHECK(!reminderTriggered(event, 20261226, {2026, 12, 26}, 9 * 60 + 50, &until));

    // At event start.
    event.reminderMinutes = REMINDER_AT_START;
    CHECK(!reminderTriggered(event, 20261226, {2026, 12, 26}, 9 * 60 + 59));
    CHECK(reminderTriggered(event, 20261226, {2026, 12, 26}, 10 * 60, &until));
    CHECK_EQ(until, 0);
    CHECK(reminderTriggered(event, 20261226, {2026, 12, 26}, 10 * 60 + 4));
    CHECK(!reminderTriggered(event, 20261226, {2026, 12, 26}, 10 * 60 + 5));
    CHECK(!reminderTriggered(event, 20261226, {2026, 12, 26}, 12 * 60));

    // One day before a tomorrow-morning event.
    PlannerItem tomorrow;
    tomorrow.kind = PlannerItemKind::Event;
    tomorrow.startMinutes = 9 * 60;
    tomorrow.reminderMinutes = 24 * 60;
    CHECK(!reminderTriggered(tomorrow, 20261227, {2026, 12, 26}, 8 * 60 + 59));
    CHECK(reminderTriggered(tomorrow, 20261227, {2026, 12, 26}, 9 * 60, &until));
    CHECK_EQ(until, 24 * 60);
    CHECK(reminderTriggered(tomorrow, 20261227, {2026, 12, 26}, 9 * 60 + 4));
    CHECK(!reminderTriggered(tomorrow, 20261227, {2026, 12, 26}, 9 * 60 + 5));

    // A just-after-midnight event the next day triggers late tonight.
    PlannerItem early;
    early.kind = PlannerItemKind::Event;
    early.startMinutes = 5;
    early.reminderMinutes = 15;
    CHECK(!reminderTriggered(early, 20261227, {2026, 12, 26}, 23 * 60 + 49));
    CHECK(reminderTriggered(early, 20261227, {2026, 12, 26}, 23 * 60 + 50, &until));
    CHECK_EQ(until, 15);

    // Only timed events with a valid reminder can trigger.
    event.reminderMinutes = REMINDER_NONE;
    CHECK(!reminderTriggered(event, 20261226, {2026, 12, 26}, 10 * 60));
    event.reminderMinutes = 0;
    event.startMinutes = -1;
    CHECK(!reminderTriggered(event, 20261226, {2026, 12, 26}, 9 * 60));
    event.startMinutes = 10 * 60;
    event.kind = PlannerItemKind::Task;
    CHECK(!reminderTriggered(event, 20261226, {2026, 12, 26}, 10 * 60));
    event.kind = PlannerItemKind::Note;
    CHECK(!reminderTriggered(event, 20261226, {2026, 12, 26}, 10 * 60));
    event.kind = PlannerItemKind::Event;
    event.reminderMinutes = REMINDER_MAX_MINUTES + 1;
    CHECK(!reminderTriggered(event, 20261226, {2026, 12, 26}, 10 * 60));
}

void testDailySummary() {
    DailySummarySettings settings;
    CHECK(!settings.enabled);
    CHECK_EQ(settings.minutes, DAILY_SUMMARY_DEFAULT_MINUTES);
    CHECK(settings.pendingTasks);
    CHECK(settings.events);
    CHECK(settings.tasksDue);
    CHECK(dailySummaryTimeValid(0));
    CHECK(dailySummaryTimeValid(23 * 60 + 59));
    CHECK(!dailySummaryTimeValid(-1));
    CHECK(!dailySummaryTimeValid(24 * 60));

    settings.minutes = 8 * 60 + 17;
    normalizeDailySummarySettings(settings);
    CHECK_EQ(settings.minutes, 8 * 60);
    settings.minutes = 23 * 60 + 59;
    normalizeDailySummarySettings(settings);
    CHECK_EQ(settings.minutes, 23 * 60 + 30);
    settings.minutes = -10;
    normalizeDailySummarySettings(settings);
    CHECK_EQ(settings.minutes, 23 * 60 + 30);

    settings.minutes = 8 * 60;
    CHECK(!dailySummaryTriggered(settings, 8 * 60));
    settings.enabled = true;
    CHECK(!dailySummaryTriggered(settings, 7 * 60 + 59));
    CHECK(dailySummaryTriggered(settings, 8 * 60));
    CHECK(dailySummaryTriggered(settings, 8 * 60 + 4));
    CHECK(!dailySummaryTriggered(settings, 8 * 60 + 5));
    CHECK(!dailySummaryTriggered(settings, 12 * 60));

    PlannerDb db;
    ensureDefaultCalendar(db);
    PlannerCalendar hidden;
    hidden.id = 2;
    hidden.name = "Hidden";
    hidden.visible = false;
    db.calendars.push_back(hidden);
    const PlannerDate day {2026, 12, 27};
    const int key = plannerDateKey(day);
    auto addItem = [&](PlannerItemKind kind, uint32_t calendarId, bool done) {
        PlannerItem item;
        item.kind = kind;
        item.calendarId = calendarId;
        item.done = done;
        item.title = "Item";
        db.items[key].push_back(item);
    };
    addItem(PlannerItemKind::Event, 1, false);
    addItem(PlannerItemKind::Event, 2, false);
    addItem(PlannerItemKind::Task, 1, false);
    addItem(PlannerItemKind::Task, 1, true);
    addItem(PlannerItemKind::Task, 2, false);
    addItem(PlannerItemKind::Note, 1, false);
    PlannerItem otherDay;
    otherDay.kind = PlannerItemKind::Event;
    otherDay.calendarId = 1;
    db.items[plannerDateKey({2026, 12, 28})].push_back(otherDay);

    const DailySummaryCounts counts = dailySummaryCounts(db, day);
    CHECK_EQ(counts.events, 1);
    CHECK_EQ(counts.pendingTasks, 1);
    CHECK_EQ(counts.tasksDue, 2);
    CHECK_STR(dailySummaryMessage(settings, counts), "Today: 1 pending task, 1 event, 2 tasks due");

    settings.pendingTasks = false;
    settings.tasksDue = false;
    CHECK_STR(dailySummaryMessage(settings, counts), "Today: 1 event");
    settings.pendingTasks = true;
    settings.events = false;
    CHECK_STR(dailySummaryMessage(settings, counts), "Today: 1 pending task");
    settings.pendingTasks = false;
    settings.tasksDue = true;
    CHECK_STR(dailySummaryMessage(settings, counts), "Today: 2 tasks due");
    settings.pendingTasks = true;
    settings.events = true;
    const DailySummaryCounts zero;
    CHECK_STR(dailySummaryMessage(settings, zero), "Today: 0 pending tasks, 0 events, 0 tasks due");
    settings.pendingTasks = false;
    settings.events = false;
    settings.tasksDue = false;
    CHECK_STR(dailySummaryMessage(settings, counts), "Today: no summary categories selected");
    CHECK_STR(dailySummaryKey(20261227), "daily|20261227");
}

void testIcsAndCaldav() {
    // Encoding an event, task and note round-trips through the decoder.
    {
        PlannerDatedItem entry;
        entry.dateKey = 20261226;
        entry.item.kind = PlannerItemKind::Event;
        entry.item.title = "Lunch; with Sam, maybe";
        entry.item.notes = "Line one\nLine two";
        entry.item.color = 5;
        entry.item.startMinutes = 13 * 60;
        entry.item.uid = "evt-1";
        entry.item.id = 7;
        entry.item.created = 1798329600;
        entry.item.modified = 1798333200;
        PlannerRemoteItem remote;
        CHECK(decodePlannerIcs(encodePlannerIcs(entry, 1798400000), "\"etag-1\"", "", 0, remote));
        CHECK_EQ(remote.dateKey, 20261226);
        CHECK_STR(remote.uid, "evt-1");
        CHECK_STR(remote.etag, "\"etag-1\"");
        CHECK_EQ(remote.modified, 1798333200u);
        CHECK(remote.item.kind == PlannerItemKind::Event);
        CHECK_STR(remote.item.title, "Lunch; with Sam, maybe");
        CHECK_STR(remote.item.notes, "Line one\nLine two");
        CHECK_EQ(remote.item.color, 5);
        CHECK_EQ(remote.item.startMinutes, 13 * 60);
        CHECK(!remote.item.done);
    }
    {
        // A reminder round-trips as a DISPLAY VALARM with a relative TRIGGER.
        PlannerDatedItem entry;
        entry.dateKey = 20261226;
        entry.item.kind = PlannerItemKind::Event;
        entry.item.title = "Dentist";
        entry.item.startMinutes = 9 * 60;
        entry.item.uid = "evt-rem";
        entry.item.reminderMinutes = 15;
        const std::string ics = encodePlannerIcs(entry, 100);
        CHECK(ics.find("BEGIN:VALARM\r\nACTION:DISPLAY\r\nDESCRIPTION:Dentist\r\nTRIGGER:-PT15M\r\nEND:VALARM\r\n") != std::string::npos);
        PlannerRemoteItem remote;
        CHECK(decodePlannerIcs(ics, "et-rem", "", 0, remote));
        CHECK_EQ(remote.item.reminderMinutes, 15);

        entry.item.reminderMinutes = 0;
        CHECK(decodePlannerIcs(encodePlannerIcs(entry, 100), "et-rem", "", 0, remote));
        CHECK_EQ(remote.item.reminderMinutes, 0);
        CHECK(encodePlannerIcs(entry, 100).find("TRIGGER:PT0S\r\n") != std::string::npos);

        entry.item.reminderMinutes = 24 * 60;
        CHECK(decodePlannerIcs(encodePlannerIcs(entry, 100), "et-rem", "", 0, remote));
        CHECK_EQ(remote.item.reminderMinutes, 1440);

        entry.item.reminderMinutes = 90;
        CHECK(encodePlannerIcs(entry, 100).find("TRIGGER:-PT1H30M\r\n") != std::string::npos);
        CHECK(decodePlannerIcs(encodePlannerIcs(entry, 100), "et-rem", "", 0, remote));
        CHECK_EQ(remote.item.reminderMinutes, 90);

        entry.item.reminderMinutes = REMINDER_NONE;
        CHECK(encodePlannerIcs(entry, 100).find("BEGIN:VALARM") == std::string::npos);
        CHECK(decodePlannerIcs(encodePlannerIcs(entry, 100), "et-rem", "", 0, remote));
        CHECK_EQ(remote.item.reminderMinutes, -1);

        // Untimed events and todos never carry a reminder.
        entry.item.reminderMinutes = 15;
        entry.item.kind = PlannerItemKind::Task;
        CHECK(encodePlannerIcs(entry, 100).find("BEGIN:VALARM") == std::string::npos);
        CHECK(decodePlannerIcs(encodePlannerIcs(entry, 100), "et-rem", "", 0, remote));
        CHECK_EQ(remote.item.reminderMinutes, -1);
    }
    {
        const std::string rawAlarm =
            "BEGIN:VCALENDAR\r\nBEGIN:VEVENT\r\nUID:alarm-1\r\nSUMMARY:Call\r\n"
            "DTSTART:20261226T090000Z\r\n"
            "BEGIN:VALARM\r\nACTION:DISPLAY\r\nDESCRIPTION:Call\r\nTRIGGER:-PT30M\r\nEND:VALARM\r\n"
            "END:VEVENT\r\nEND:VCALENDAR\r\n";
        PlannerRemoteItem remote;
        CHECK(decodePlannerIcs(rawAlarm, "et", "", 0, remote));
        CHECK_EQ(remote.item.reminderMinutes, 30);
        const std::string afterStart =
            "BEGIN:VCALENDAR\r\nBEGIN:VEVENT\r\nUID:alarm-2\r\nSUMMARY:Later\r\n"
            "DTSTART:20261226T090000Z\r\nBEGIN:VALARM\r\nACTION:DISPLAY\r\nTRIGGER:PT5M\r\nEND:VALARM\r\n"
            "END:VEVENT\r\nEND:VCALENDAR\r\n";
        CHECK(decodePlannerIcs(afterStart, "et", "", 0, remote));
        CHECK_EQ(remote.item.reminderMinutes, -1);
        const std::string allDayAlarm =
            "BEGIN:VCALENDAR\r\nBEGIN:VEVENT\r\nUID:alarm-3\r\nSUMMARY:Day\r\n"
            "DTSTART;VALUE=DATE:20261226\r\nBEGIN:VALARM\r\nACTION:DISPLAY\r\nTRIGGER:-P1D\r\nEND:VALARM\r\n"
            "END:VEVENT\r\nEND:VCALENDAR\r\n";
        CHECK(decodePlannerIcs(allDayAlarm, "et", "", 0, remote));
        CHECK_EQ(remote.item.reminderMinutes, -1);
    }
    {
        PlannerDatedItem entry;
        entry.dateKey = 20261224;
        entry.item.kind = PlannerItemKind::Event;
        entry.item.title = "Holiday";
        entry.item.color = 2;
        entry.item.startMinutes = -1;
        entry.item.uid = "evt-2";
        PlannerRemoteItem remote;
        CHECK(decodePlannerIcs(encodePlannerIcs(entry, 100), "\"e2\"", "", 0, remote));
        CHECK_EQ(remote.dateKey, 20261224);
        CHECK_EQ(remote.item.startMinutes, -1);
        CHECK_EQ(remote.item.color, 2);
    }
    {
        PlannerDatedItem entry;
        entry.dateKey = 20261222;
        entry.item.kind = PlannerItemKind::Task;
        entry.item.title = "Expenses";
        entry.item.color = 3;
        entry.item.done = true;
        entry.item.startMinutes = 7 * 60;
        entry.item.uid = "task-1";
        PlannerRemoteItem remote;
        CHECK(decodePlannerIcs(encodePlannerIcs(entry, 100), "\"e3\"", "", 0, remote));
        CHECK(remote.item.kind == PlannerItemKind::Task);
        CHECK(remote.item.done);
        CHECK_EQ(remote.item.startMinutes, 7 * 60);
        CHECK_EQ(remote.dateKey, 20261222);
        CHECK_EQ(remote.item.color, 3);
    }
    {
        PlannerDatedItem entry;
        entry.dateKey = 20261227;
        entry.item.kind = PlannerItemKind::Note;
        entry.item.title = "Party checklist";
        entry.item.notes = "Ice\nCups";
        entry.item.color = 0;
        entry.item.startMinutes = -1;
        entry.item.uid = "note-1";
        PlannerRemoteItem remote;
        CHECK(decodePlannerIcs(encodePlannerIcs(entry, 100), "\"e4\"", "", 0, remote));
        CHECK(remote.item.kind == PlannerItemKind::Note);
        CHECK_EQ(remote.dateKey, 20261227);
        CHECK_EQ(remote.item.startMinutes, -1);
        CHECK_STR(remote.item.notes, "Ice\nCups");
    }

    // A raw Radicale-style reply: UTC and all-day values, UID fallback,
    // recurrence flag, cancelled skip and a missing component.
    const std::string rawEvent =
        "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nBEGIN:VEVENT\r\nUID:raw-1\r\n"
        "SUMMARY:Team sync\r\nDESCRIPTION:Agenda\\nNotes\r\nDTSTART:20261226T090000Z\r\n"
        "DTEND:20261226T100000Z\r\nLAST-MODIFIED:20261220T120000Z\r\n"
        "X-ROSEPLANNER-COLOR:6\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n";
    {
        PlannerRemoteItem remote;
        bool recurring = true;
        CHECK(decodePlannerIcs(rawEvent, "et", "", 1, remote, &recurring));
        CHECK(!recurring);
        CHECK_STR(remote.uid, "raw-1");
        CHECK_EQ(remote.item.color, 6);
        CHECK_STR(remote.item.title, "Team sync");
        CHECK_STR(remote.item.notes, "Agenda\nNotes");
        CHECK_EQ(remote.modified, 20261220u * 0 + 1797768000u); // 2026-12-20T12:00:00Z
    }
    {
        const std::string allDay =
            "BEGIN:VCALENDAR\r\nBEGIN:VEVENT\r\nSUMMARY:Trip\r\nDTSTART;VALUE=DATE:20261228\r\n"
            "RRULE:FREQ=WEEKLY;COUNT=3\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n";
        PlannerRemoteItem remote;
        bool recurring = false;
        CHECK(decodePlannerIcs(allDay, "et", "from-href", 4, remote, &recurring));
        CHECK(recurring);
        CHECK_STR(remote.uid, "from-href");
        CHECK_EQ(remote.dateKey, 20261228);
        CHECK_EQ(remote.item.startMinutes, -1);
        CHECK_EQ(remote.item.color, 4);
    }
    {
        const std::string cancelled =
            "BEGIN:VCALENDAR\r\nBEGIN:VEVENT\r\nUID:x\r\nSTATUS:CANCELLED\r\nDTSTART:20261226T090000Z\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n";
        PlannerRemoteItem remote;
        CHECK(!decodePlannerIcs(cancelled, "et", "u", 0, remote));
        CHECK(!decodePlannerIcs("BEGIN:VCALENDAR\r\nEND:VCALENDAR\r\n", "et", "u", 0, remote));
    }
    {
        const std::string rawTodo =
            "BEGIN:VCALENDAR\r\nBEGIN:VTODO\r\nUID:t-raw\r\nSUMMARY:Pay rent\r\n"
            "DUE;VALUE=DATE:20261230\r\nSTATUS:COMPLETED\r\nEND:VTODO\r\nEND:VCALENDAR\r\n";
        PlannerRemoteItem remote;
        CHECK(decodePlannerIcs(rawTodo, "et", "", 0, remote));
        CHECK(remote.item.kind == PlannerItemKind::Task);
        CHECK(remote.item.done);
        CHECK_EQ(remote.dateKey, 20261230);
        CHECK_EQ(remote.item.startMinutes, -1);
    }
    {
        const std::string rawJournal =
            "BEGIN:VCALENDAR\r\nBEGIN:VJOURNAL\r\nUID:j-raw\r\nSUMMARY:Idea\r\n"
            "DESCRIPTION:Body\r\nDTSTART;VALUE=DATE:20261229\r\nEND:VJOURNAL\r\nEND:VCALENDAR\r\n";
        PlannerRemoteItem remote;
        CHECK(decodePlannerIcs(rawJournal, "et", "", 0, remote));
        CHECK(remote.item.kind == PlannerItemKind::Note);
        CHECK_EQ(remote.dateKey, 20261229);
        CHECK_EQ(remote.item.startMinutes, -1);
    }
    CHECK_STR(plannerIcsUidFromHref("/alice/cal/abc-123.ics"), "abc-123");
    CHECK_STR(plannerIcsUidFromHref("https://host/cal/x/"), "x");

    // REPORT multistatus extracts href, ETag and calendar-data.
    const std::string reportXml =
        "<?xml version=\"1.0\"?><D:multistatus xmlns:D=\"DAV:\" xmlns:C=\"urn:ietf:params:xml:ns:caldav\">"
        "<D:response><D:href>/alice/cal/a.ics</D:href><D:propstat><D:prop>"
        "<D:getetag>&quot;e-a&quot;</D:getetag><C:calendar-data>BEGIN:VCALENDAR\nEND:VCALENDAR</C:calendar-data>"
        "</D:prop><D:status>HTTP/1.1 200 OK</D:status></D:propstat></D:response>"
        "<D:response><D:href>/alice/cal/</D:href><D:propstat><D:prop><D:getetag/></D:prop>"
        "<D:status>HTTP/1.1 200 OK</D:status></D:propstat></D:response>"
        "</D:multistatus>";
    const auto report = parseCaldavReport(reportXml);
    CHECK_EQ(report.size(), 1u);
    CHECK_STR(report[0].href, "/alice/cal/a.ics");
    CHECK_STR(report[0].etag, "\"e-a\"");
    CHECK(report[0].calendarData.find("BEGIN:VCALENDAR") != std::string::npos);

    // HTTPS .ics subscription feed: multiple VEVENT/VTODO components, folded
    // properties, X-WR-CALNAME, VALARM, cancelled components skipped, stable
    // synthetic ETags/UIDs, and content-hash change detection.
    {
        const std::string feed =
            "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//Test//EN\r\n"
            "X-WR-CALNAME:Festival\r\n"
            "BEGIN:VTIMEZONE\r\nTZID:UTC\r\nEND:VTIMEZONE\r\n"
            "BEGIN:VEVENT\r\nUID:feed-1\r\nSUMMARY:Opening\r\n"
            "DTSTART:20261226T090000\r\nDTEND:20261226T100000\r\n"
            "BEGIN:VALARM\r\nACTION:DISPLAY\r\nTRIGGER:-PT15M\r\nEND:VALARM\r\n"
            "END:VEVENT\r\n"
            "BEGIN:VEVENT\r\nSUMMARY:All day closing\r\n"
            "DTSTART;VALUE=DATE:20261227\r\nRRULE:FREQ=YEARLY\r\n"
            "END:VEVENT\r\n"
            "BEGIN:VTODO\r\nUID:feed-task\r\nSUMMARY:Buy tickets\r\n"
            "DUE:20261225T120000\r\nSTATUS:NEEDS-ACTION\r\nEND:VTODO\r\n"
            "BEGIN:VEVENT\r\nUID:feed-cancelled\r\nSUMMARY:Cancelled\r\n"
            "DTSTART:20261228T090000\r\nSTATUS:CANCELLED\r\nEND:VEVENT\r\n"
            "END:VCALENDAR\r\n";
        std::vector<PlannerRemoteItem> items;
        int recurring = 0;
        std::string feedName;
        CHECK(decodePlannerIcsFeed(feed, "feed-9-", 4, items, &recurring, &feedName));
        CHECK_EQ(items.size(), 3u);
        CHECK_STR(feedName, "Festival");
        CHECK_EQ(recurring, 1);
        CHECK_STR(items[0].uid, "feed-1");
        CHECK_STR(items[0].item.title, "Opening");
        CHECK_EQ(items[0].dateKey, 20261226);
        CHECK_EQ(items[0].item.startMinutes, 9 * 60);
        CHECK_EQ(items[0].item.reminderMinutes, 15);
        CHECK(items[0].etag.rfind("ics-", 0) == 0);
        CHECK_STR(items[0].etag, items[0].item.etag);
        CHECK(items[1].uid.rfind("feed-9-", 0) == 0);
        CHECK_EQ(items[1].dateKey, 20261227);
        CHECK_EQ(items[1].item.startMinutes, -1);
        CHECK(items[2].item.kind == PlannerItemKind::Task);
        CHECK_STR(items[2].item.title, "Buy tickets");
        CHECK_EQ(items[2].dateKey, 20261225);

        // Editing a feed item changes its synthetic ETag even without timestamps.
        std::string edited = feed;
        const size_t pos = edited.find("SUMMARY:Opening");
        CHECK(pos != std::string::npos);
        edited.replace(pos, 15, "SUMMARY:Opened!");
        std::vector<PlannerRemoteItem> editedItems;
        CHECK(decodePlannerIcsFeed(edited, "feed-9-", 4, editedItems));
        CHECK_EQ(editedItems.size(), 3u);
        CHECK(editedItems[0].etag != items[0].etag);
        CHECK_STR(editedItems[1].etag, items[1].etag);
        CHECK_STR(editedItems[1].uid, items[1].uid);

        // UTF-8 BOM, empty valid calendars and non-iCalendar text.
        std::vector<PlannerRemoteItem> bomItems;
        CHECK(decodePlannerIcsFeed("\xEF\xBB\xBF" + feed, "feed-", 0, bomItems));
        CHECK_EQ(bomItems.size(), 3u);
        std::vector<PlannerRemoteItem> emptyItems;
        CHECK(decodePlannerIcsFeed("BEGIN:VCALENDAR\r\nVERSION:2.0\r\nEND:VCALENDAR\r\n", "feed-", 0,
                                   emptyItems));
        CHECK(emptyItems.empty());
        CHECK(!decodePlannerIcsFeed("<html>not a calendar</html>", "feed-", 0, emptyItems));
        CHECK(emptyItems.empty());
    }
    {
        std::string icsUrl;
        CHECK(normalizeIcsSubscriptionUrl("  https://example.com/team.ics  ", icsUrl));
        CHECK_STR(icsUrl, "https://example.com/team.ics");
        CHECK(normalizeIcsSubscriptionUrl("webcal://example.com/team.ics?token=abc", icsUrl));
        CHECK_STR(icsUrl, "https://example.com/team.ics?token=abc");
        CHECK(!normalizeIcsSubscriptionUrl("http://example.com/team.ics", icsUrl));
        CHECK(!normalizeIcsSubscriptionUrl("https://", icsUrl));
        CHECK(!normalizeIcsSubscriptionUrl("https://example.com/a b.ics", icsUrl));
        CHECK(!normalizeIcsSubscriptionUrl("", icsUrl));
    }

    // PROPFIND discovery: principal, home set, calendar collection with colour
    // and read-only privileges, and non-calendar collections ignored.
    const std::string rootXml =
        "<D:multistatus xmlns:D=\"DAV:\"><D:response><D:href>/</D:href><D:propstat><D:prop>"
        "<D:current-user-principal><D:href>/alice/</D:href></D:current-user-principal>"
        "<D:resourcetype><D:collection/></D:resourcetype>"
        "</D:prop><D:status>HTTP/1.1 200 OK</D:status></D:propstat></D:response></D:multistatus>";
    const auto root = parseCaldavPropfind(rootXml);
    CHECK_STR(root.currentUserPrincipalHref, "/alice/");
    CHECK_EQ(root.collections.size(), 0u);
    const std::string homeXml =
        "<D:multistatus xmlns:D=\"DAV:\" xmlns:C=\"urn:ietf:params:xml:ns:caldav\"><D:response><D:href>/alice/</D:href>"
        "<D:propstat><D:prop><C:calendar-home-set><D:href>/alice/</D:href></C:calendar-home-set></D:prop>"
        "<D:status>HTTP/1.1 200 OK</D:status></D:propstat></D:response>"
        "<D:response><D:href>/alice/work/</D:href><D:propstat><D:prop>"
        "<D:resourcetype><D:collection/><C:calendar/></D:resourcetype><D:displayname>Work &amp; Home</D:displayname>"
        "<C:calendar-color>#5B9BF8FF</C:calendar-color>"
        "<D:current-user-privilege-set><D:privilege><D:read/></D:privilege><D:privilege><D:write/></D:privilege></D:current-user-privilege-set>"
        "</D:prop><D:status>HTTP/1.1 200 OK</D:status></D:propstat></D:response>"
        "<D:response><D:href>/alice/ro/</D:href><D:propstat><D:prop>"
        "<D:resourcetype><D:collection/><C:calendar/></D:resourcetype>"
        "<D:current-user-privilege-set><D:privilege><D:read/></D:privilege></D:current-user-privilege-set>"
        "</D:prop><D:status>HTTP/1.1 200 OK</D:status></D:propstat></D:response>"
        "<D:response><D:href>/alice/notes/</D:href><D:propstat><D:prop>"
        "<D:resourcetype><D:collection/></D:resourcetype></D:prop>"
        "<D:status>HTTP/1.1 200 OK</D:status></D:propstat></D:response></D:multistatus>";
    const auto home = parseCaldavPropfind(homeXml);
    CHECK_STR(home.calendarHomeSetHref, "/alice/");
    CHECK_EQ(home.collections.size(), 2u);
    CHECK_STR(home.collections[0].href, "/alice/work/");
    CHECK_STR(home.collections[0].displayName, "Work & Home");
    CHECK(!home.collections[0].readOnly);
    CHECK(home.collections[1].readOnly);

    CHECK_STR(resolveCaldavUrl("https://parden.loelinverse.com/", "/alice/work/"), "https://parden.loelinverse.com/alice/work/");
    CHECK_STR(resolveCaldavUrl("https://parden.loelinverse.com/alice/", "work/"), "https://parden.loelinverse.com/alice/work/");
    CHECK_STR(resolveCaldavUrl("https://host/a/b", "/x/"), "https://host/x/");
    std::string normalized;
    CHECK(normalizeCaldavServerUrl("  https://parden.loelinverse.com/  ", normalized));
    CHECK_STR(normalized, "https://parden.loelinverse.com");
    CHECK(!normalizeCaldavServerUrl("parden.loelinverse.com", normalized));
    CHECK(!normalizeCaldavServerUrl("ftp://host", normalized));
    CHECK_STR(caldavCollectionNameFromHref("https://host/alice/My%20Work/"), "My Work");
    CHECK_EQ(caldavPaletteIndexFromColor("#5B9BF8FF", 7), 0);
    CHECK_EQ(caldavPaletteIndexFromColor("#F17C93", 0), 5);
    CHECK_EQ(caldavPaletteIndexFromColor("", 6), 6);
}

} // namespace

int main() {
    testDate();
    testBoardMath();
    testDayPanels();
    testColor();
    testDemoData();
    testWeekBuckets();
    testQuickAdd();
    testReminders();
    testDailySummary();
    testStorage();
    testSyncPlanner();
    testIcsAndCaldav();

    if (failures > 0) {
        std::fprintf(stderr, "%d check(s) failed\n", failures);
        return EXIT_FAILURE;
    }
    std::printf("RosePlanner logic tests: PASS\n");
    return EXIT_SUCCESS;
}
