#pragma once

// Pure geometry for the fixed 7 x 6 month board. No LVGL dependencies, so the
// same constants drive the UI and the host tests.

namespace board {

constexpr int COLUMNS = 7;
constexpr int ROWS = 6;
constexpr int CELL_COUNT = COLUMNS * ROWS;
constexpr int MAX_BARS = 3;

// Week view reuses the same 7 x 6 board: columns are days and rows are
// four-hour blocks (00-04 through 20-24).
constexpr int WEEK_SLOT_COUNT = ROWS;
constexpr int WEEK_SLOT_MINUTES = 4 * 60;

// Day view timeline: twelve two-hour panels covering 24 hours. 06:00-18:00 is
// the day band (panels 3-8); the remaining panels belong to the night band.
constexpr int DAY_PANEL_COUNT = 12;
constexpr int DAY_PANEL_MINUTES = 2 * 60;
constexpr int DAY_FIRST_PANEL = 3; // 06:00
constexpr int DAY_END_PANEL = 9;   // 18:00 (exclusive)

constexpr int OUTER_PAD = 4;
constexpr int CELL_GAP = 3;
constexpr int CELL_RADIUS = 0;
constexpr int HEADER_EXTRA_HEIGHT = 8;
constexpr int HEADER_RADIUS = 0;

constexpr int CELL_PAD_X = 6;
constexpr int DAY_LABEL_X = 1;
constexpr int DAY_LABEL_Y = 3;
constexpr int DAY_LABEL_PAD_X = 6;
constexpr int DAY_LABEL_PAD_Y = 1;

constexpr int BARS_TOP_GAP = 3;
constexpr int BARS_BOTTOM_PAD = 5;
constexpr int BAR_GAP = 3;
constexpr int BAR_EXTRA_HEIGHT = 3;
constexpr int BAR_RADIUS = 0;

struct Metrics {
    int boardWidth = 0;
    int boardHeight = 0;
    int smallFontHeight = 0;

    int cellWidth = 0;
    int cellHeight = 0;
    int cellGap = CELL_GAP;
    int startX = 0;
    int startY = 0;

    int headerHeight = 0;
    int headerY = 0;

    int maxBars = 0;
};

int dayRowHeight(int smallFontHeight);
int barHeight(int smallFontHeight);
int firstBarY(int smallFontHeight);
int maxVisibleBars(int cellHeight, int smallFontHeight);

/** All 42 cells get the same width and height, with leftover pixels split evenly at the edges. */
Metrics computeMetrics(int width, int height, int smallFontHeight);

/**
 * True when a Month or Week cell should show every item as a square instead of
 * titled bars: once a day (Month) or four-hour block (Week) holds more items
 * than fit as bars, none of its items use bars. Cells that fit keep their bars.
 */
bool cellUsesSquares(int itemCount, int maxBars);

/** Top-left position of the cell at index (row * 7 + column). */
int cellX(const Metrics& metrics, int column);
int cellY(const Metrics& metrics, int row);

/**
 * Maps a start time (minutes since midnight) to one of the six four-hour rows.
 * Untimed / all-day items (-1) use the first row so every item still has a box.
 */
int weekSlotForMinutes(int startMinutes);
/** "00-04", "04-08", "08-12", "12-16", "16-20", "20-24" */
const char* weekSlotLabel(int slot);
/** Current local hour (0-23) for the Week view "now" marker; clamps clock minutes. */
int weekHourForMinutes(int minutes);

/** The two-hour panel for a start time, or -1 for untimed items. */
int dayPanelForMinutes(int startMinutes);
/** True for panels 3-8 (06:00-17:59); the rest belong to the night band. */
bool isDayPanel(int panel);
/** True when minutes since midnight falls in the day window [start, end). */
bool isDayMinutes(int minutes, int dayStartMinutes, int dayEndMinutes);
/**
 * True when a panel's midpoint falls in the day window [start, end):
 * boundaries are configurable in the Options view, defaulting to 06:00-18:00.
 */
bool isDayPanel(int panel, int dayStartMinutes, int dayEndMinutes);
/** "00-02", "02-04", ... "22-24". */
const char* dayPanelLabel(int panel);

} // namespace board
