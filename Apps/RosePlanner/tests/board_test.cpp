// Host-side tests for the LVGL-free RosePlanner logic.
//
// Run with: tests/run.sh

#include "../main/Source/BoardMath.h"
#include "../main/Source/ColorMath.h"
#include "../main/Source/Date.h"
#include "../main/Source/DemoData.h"
#include "../main/Source/PlannerData.h"
#include "../main/Source/PlannerSync.h"
#include "../main/Source/QuickAdd.h"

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

    // Version 2 round trip: accounts, calendars, sync metadata, tombstones,
    // awkward text and an unknown header line.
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

    PlannerItem task = makeStoredItem(PlannerItemKind::Task, "Pay rent", -1, 2, true, 8, 1);
    PlannerItem note = makeStoredItem(PlannerItemKind::Note, "Party checklist", -1, 0, false, 9, 4);
    note.notes = "Ice, candles\nPlaylist";
    note.uid = "note-9";
    note.etag = "e9";

    db.items[20261226] = {event, task};
    db.items[20261227] = {note};
    db.tombstones.push_back({20261228, 2, "gone-uid", "\"etag-gone\""});

    const std::string text = serializePlannerDb(db);
    CHECK(text.rfind("version: 2\nseeded: 1\nnext_id: 42\nnext_account_id: 2\nnext_calendar_id: 5\nfuture_key: keep me\n", 0) == 0);
    CHECK(text.find("account: 1|Home|https://dav.example.com/|sam\n") != std::string::npos);
    CHECK(text.find("calendar: 2|1|Family|3|1|1|https://dav.example.com/cal/family/|tok\\pen|\"ctag-1\"|1700000000\n") != std::string::npos);
    CHECK(text.find("calendar: 4|1|Work|6|0|0|https://dav.example.com/cal/work/|||0\n") != std::string::npos);
    CHECK(text.find("item: 2026-12-26|7|event|5|0|780|100|200|2|") != std::string::npos);
    CHECK(text.find("item: 2026-12-27|9|note|0|0|-1|109|209|4|note-9|e9|0|0|0|") != std::string::npos);
    CHECK(text.find("deleted: 2026-12-28|2|gone-uid|\"etag-gone\"\n") != std::string::npos);
    // Every record stays on one line: 5 header + 1 extra + 1 account + 3 calendars + 3 items + 1 tombstone.
    CHECK_EQ(static_cast<int>(std::count(text.begin(), text.end(), '\n')), 14);

    PlannerDb parsed;
    CHECK(parsePlannerDb(text, parsed));
    CHECK_EQ(parsed.version, 2u);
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
    CHECK(day[1].kind == PlannerItemKind::Task);
    CHECK_STR(day[1].title, "Pay rent");
    CHECK(day[1].done);
    CHECK_EQ(day[1].calendarId, 1u);
    CHECK(day[1].notes.empty());
    CHECK(!day[1].dirty);

    const auto& nextDay = parsed.items[20261227];
    CHECK_EQ(nextDay.size(), 1u);
    CHECK(nextDay[0].kind == PlannerItemKind::Note);
    CHECK_STR(nextDay[0].notes, "Ice, candles\nPlaylist");
    CHECK_EQ(nextDay[0].calendarId, 4u);
    CHECK_STR(nextDay[0].uid, "note-9");
    CHECK_STR(nextDay[0].etag, "e9");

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
    CHECK_EQ(emptyParsed.version, 2u);
    CHECK_EQ(emptyParsed.calendars.size(), 1u);
    CHECK_STR(emptyParsed.calendars[0].name, "Personal");
    CHECK(emptyParsed.calendars[0].visible);
    CHECK(!emptyParsed.calendars[0].readOnly);
    CHECK_EQ(emptyParsed.calendars[0].accountId, 0u);
    CHECK_EQ(emptyParsed.nextCalendarId, 2u);
    CHECK(emptyParsed.items.empty());
    CHECK_STR(serializePlannerDb(emptyParsed), serializePlannerDb(emptyParsed));

    // Version 1 migration: items land in Personal with empty sync metadata and
    // the next save writes version 2.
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
        CHECK(upgraded.rfind("version: 2\n", 0) == 0);
        CHECK(upgraded.find("calendar: 1|0|Personal|0|1|0||||0\n") != std::string::npos);
        CHECK(upgraded.find("item: 2026-12-26|1|event|5|0|510|100|200|1|||0|0|0|Market run|Berries, bread\n") != std::string::npos);
        PlannerDb reloaded;
        CHECK(parsePlannerDb(upgraded, reloaded));
        CHECK_EQ(reloaded.version, 2u);
        CHECK_EQ(reloaded.items[20261226].size(), 2u);
        CHECK_EQ(reloaded.items[20261226][0].calendarId, 1u);
        CHECK_STR(serializePlannerDb(reloaded), upgraded);
    }

    // Files without a supported version header are rejected.
    PlannerDb junk;
    CHECK(!parsePlannerDb("", junk));
    CHECK(!parsePlannerDb("hello world\n", junk));
    CHECK(!parsePlannerDb("seeded: 1\nnext_id: 3\n", junk));
    CHECK(!parsePlannerDb("version: 3\nseeded: 1\n", junk));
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
        CHECK(loaded.seeded);
        CHECK_EQ(loaded.items.size(), 2u);
        CHECK_EQ(loaded.calendars.size(), 1u); // default Personal added, bad calendar line skipped
        CHECK(loaded.tombstones.empty());
        CHECK_EQ(loaded.extraLines.size(), 1u);
        CHECK_STR(loaded.extraLines[0], "mystery: 123");

        const auto& firstDay = loaded.items[20261226];
        CHECK_EQ(firstDay.size(), 3u);
        CHECK_STR(firstDay[0].title, "Kept title");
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

} // namespace

int main() {
    testDate();
    testBoardMath();
    testDayPanels();
    testColor();
    testDemoData();
    testWeekBuckets();
    testQuickAdd();
    testStorage();
    testSyncPlanner();

    if (failures > 0) {
        std::fprintf(stderr, "%d check(s) failed\n", failures);
        return EXIT_FAILURE;
    }
    std::printf("RosePlanner logic tests: PASS\n");
    return EXIT_SUCCESS;
}
