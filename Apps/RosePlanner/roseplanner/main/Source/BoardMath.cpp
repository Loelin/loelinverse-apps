#include "BoardMath.h"

#include <algorithm>

namespace board {

int dayRowHeight(int smallFontHeight) {
    return smallFontHeight + 2 * DAY_LABEL_PAD_Y;
}

int barHeight(int smallFontHeight) {
    return smallFontHeight + BAR_EXTRA_HEIGHT;
}

int firstBarY(int smallFontHeight) {
    return DAY_LABEL_Y + dayRowHeight(smallFontHeight) + BARS_TOP_GAP;
}

int maxVisibleBars(int cellHeight, int smallFontHeight) {
    const int bar = barHeight(smallFontHeight);
    const int available = cellHeight - firstBarY(smallFontHeight) - BARS_BOTTOM_PAD;
    if (available < bar) return 0;
    const int count = (available + BAR_GAP) / (bar + BAR_GAP);
    return std::max(0, std::min(count, MAX_BARS));
}

Metrics computeMetrics(int width, int height, int smallFontHeight) {
    Metrics metrics;
    metrics.boardWidth = std::max(0, width);
    metrics.boardHeight = std::max(0, height);
    metrics.smallFontHeight = std::max(1, smallFontHeight);
    metrics.headerHeight = metrics.smallFontHeight + HEADER_EXTRA_HEIGHT;

    if (width <= 0 || height <= 0) return metrics;

    const int usableWidth = width - 2 * OUTER_PAD - (COLUMNS - 1) * CELL_GAP;
    metrics.cellWidth = std::max(1, usableWidth / COLUMNS);
    const int usedWidth = COLUMNS * metrics.cellWidth + (COLUMNS - 1) * CELL_GAP;
    metrics.startX = std::max(0, (width - usedWidth) / 2);

    metrics.headerY = OUTER_PAD;
    const int gridTop = OUTER_PAD + metrics.headerHeight + CELL_GAP;
    const int availableHeight = height - gridTop - OUTER_PAD;
    metrics.cellHeight = std::max(1, (availableHeight - (ROWS - 1) * CELL_GAP) / ROWS);
    const int usedHeight = ROWS * metrics.cellHeight + (ROWS - 1) * CELL_GAP;
    metrics.startY = gridTop + std::max(0, (availableHeight - usedHeight) / 2);

    metrics.maxBars = maxVisibleBars(metrics.cellHeight, metrics.smallFontHeight);
    return metrics;
}

bool cellUsesSquares(int itemCount, int maxBars) {
    return itemCount > std::max(0, maxBars);
}

int cellX(const Metrics& metrics, int column) {
    return metrics.startX + column * (metrics.cellWidth + metrics.cellGap);
}

int cellY(const Metrics& metrics, int row) {
    return metrics.startY + row * (metrics.cellHeight + metrics.cellGap);
}

int weekSlotForMinutes(int startMinutes) {
    if (startMinutes < 0) return 0;
    return std::max(0, std::min(WEEK_SLOT_COUNT - 1, startMinutes / WEEK_SLOT_MINUTES));
}

const char* weekSlotLabel(int slot) {
    static constexpr const char* LABELS[WEEK_SLOT_COUNT] = {
        "00-04", "04-08", "08-12", "12-16", "16-20", "20-24",
    };
    if (slot < 0 || slot >= WEEK_SLOT_COUNT) return "";
    return LABELS[slot];
}

int weekHourForMinutes(int minutes) {
    if (minutes < 0) return 0;
    return std::max(0, std::min(23, minutes / 60));
}

int dayPanelForMinutes(int startMinutes) {
    if (startMinutes < 0) return -1;
    return std::max(0, std::min(DAY_PANEL_COUNT - 1, startMinutes / DAY_PANEL_MINUTES));
}

bool isDayPanel(int panel) {
    return panel >= DAY_FIRST_PANEL && panel < DAY_END_PANEL;
}

bool isDayMinutes(int minutes, int dayStartMinutes, int dayEndMinutes) {
    if (dayStartMinutes >= dayEndMinutes) return false;
    const int day = 24 * 60;
    int normalized = minutes % day;
    if (normalized < 0) normalized += day;
    return normalized >= dayStartMinutes && normalized < dayEndMinutes;
}

bool isDayPanel(int panel, int dayStartMinutes, int dayEndMinutes) {
    if (panel < 0 || panel >= DAY_PANEL_COUNT) return false;
    return isDayMinutes(panel * DAY_PANEL_MINUTES + DAY_PANEL_MINUTES / 2, dayStartMinutes, dayEndMinutes);
}

const char* dayPanelLabel(int panel) {
    static constexpr const char* LABELS[DAY_PANEL_COUNT] = {
        "00-02", "02-04", "04-06",
        "06-08", "08-10", "10-12", "12-14", "14-16", "16-18",
        "18-20", "20-22", "22-24",
    };
    if (panel < 0 || panel >= DAY_PANEL_COUNT) return "";
    return LABELS[panel];
}

} // namespace board
