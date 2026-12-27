#pragma once

#include <app/instance.h>
#include <lvgl.h>
#include <lvgl_window_manager/window_manager.h>

#include <map>
#include <vector>

#include "BoardMath.h"
#include "Date.h"
#include "DemoData.h"
#include "Palette.h"
#include "PlannerData.h"
#include "PlannerStore.h"

enum class PlannerView {
    Month,
    Week,
    Day,
    Calendars,
};

/** In-place editor state for Day view; the draft is saved to the database on Save. */
struct DayEditState {
    bool active = false;
    bool isNew = false;
    /** Index in the selected day's item vector when editing an existing item. */
    int index = -1;
    PlannerItem draft {};
};

struct RosePlannerContext {
    AppInstanceId appInstanceId = 0;
    WindowId window = 0;

    PlannerView view = PlannerView::Month;
    /** Board view (Month or Week) that Day view's back button returns to. */
    PlannerView returnView = PlannerView::Month;
    int shownYear = 0;
    int shownMonth = 0;
    PlannerDate selected {};
    PlannerDate today {};
    /** In week view all six cells of a column share the same date. */
    PlannerDate cellDates[board::CELL_COUNT] {};

    /**
     * The whole local database: items keyed by date, calendars, accounts,
     * sync metadata and tombstones. Shared by every view, loaded at startup
     * (empty with the Personal calendar on a fresh install), and saved after
     * every change.
     */
    PlannerDb data;
    PlannerStore store;
    /** False when the filesystem is unavailable; the app then stays session-only. */
    bool persistenceReady = false;
    DayEditState dayEdit {};

    PlannerSurfaces surfaces {};

    lv_obj_t* toolbar = nullptr;
    /** True while Day view shows the back arrow on the toolbar instead of close. */
    bool toolbarShowsBack = false;
    lv_obj_t* menuButton = nullptr;
    lv_obj_t* menuScrim = nullptr;
    lv_obj_t* menuCard = nullptr;
    uint32_t menuOpenedAt = 0;
    lv_obj_t* board = nullptr;
    lv_obj_t* headerCells[board::COLUMNS] {};
    lv_obj_t* cells[board::CELL_COUNT] {};
    lv_obj_t* dayPanel = nullptr;
    lv_obj_t* calendarsPanel = nullptr;
    /** Editor inputs, valid only while dayEdit.active. */
    lv_obj_t* titleInput = nullptr;
    lv_obj_t* notesInput = nullptr;
    /** Quick-add input, valid only in Day view list mode. */
    lv_obj_t* quickAddInput = nullptr;
    lv_timer_t* minuteTimer = nullptr;

    /** Two-hour panel that contained the local time at the last Day refresh. */
    int nowPanel = -1;
    bool refreshing = false;
    /** True while the Calendars panel is being rebuilt (guards size-change events). */
    bool rebuildingCalendars = false;
};

void rosePlannerCreateWidgets(lv_obj_t* parent, void* userData);
void rosePlannerDestroyWidgets(void* userData);
