#pragma once

#include <app/instance.h>
#include <lvgl.h>
#include <lvgl_window_manager/window_manager.h>

#include <map>
#include <string>
#include <vector>

#include "BoardMath.h"
#include "Date.h"
#include "DemoData.h"
#include "Palette.h"
#include "PlannerData.h"
#include "PlannerStore.h"

class PlannerCaldavWorker;

enum class PlannerView {
    Month,
    Week,
    Day,
    Calendars,
    Options,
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
    lv_obj_t* quickAddButton = nullptr;
    lv_obj_t* menuButton = nullptr;
    /** Month-view quick-add dialog overlay (created on lv_layer_top). */
    lv_obj_t* quickAddScrim = nullptr;
    lv_obj_t* quickAddDialogInput = nullptr;
    uint32_t quickAddOpenedAt = 0;
    lv_obj_t* menuScrim = nullptr;
    lv_obj_t* menuCard = nullptr;
    uint32_t menuOpenedAt = 0;
    /** Modal sync-status overlay (created on lv_layer_top), shared by Tab5 and watch. */
    lv_obj_t* syncDialogScrim = nullptr;
    lv_obj_t* syncDialogStatusLabel = nullptr;
    lv_obj_t* syncDialogSyncButton = nullptr;
    uint32_t syncDialogOpenedAt = 0;
    lv_obj_t* board = nullptr;
    lv_obj_t* headerCells[board::COLUMNS] {};
    lv_obj_t* cells[board::CELL_COUNT] {};
    lv_obj_t* dayPanel = nullptr;
    lv_obj_t* calendarsPanel = nullptr;
    lv_obj_t* optionsPanel = nullptr;
    /** Editor inputs, valid only while dayEdit.active. */
    lv_obj_t* titleInput = nullptr;
    lv_obj_t* notesInput = nullptr;
    /** Quick-add input, valid only in Day view list mode. */
    lv_obj_t* quickAddInput = nullptr;
    lv_timer_t* minuteTimer = nullptr;

    /** Two-hour panel that contained the local time at the last Day refresh. */
    int nowPanel = -1;
    /** Local hour shown by the Week view current-hour marker at the last board refresh. */
    int weekNowHour = -1;
    bool refreshing = false;
    /** True while the Calendars panel is being rebuilt (guards size-change events). */
    bool rebuildingCalendars = false;

    /** Background CalDAV worker and the planner.db generation it snapshotted. */
    PlannerCaldavWorker* caldav = nullptr;
    uint32_t dataGeneration = 0;
    bool caldavBusy = false;
    uint32_t caldavPendingGeneration = 0;
    std::string syncStatus;

    /** Calendars panel: account setup form state (draft survives panel rebuilds). */
    bool caldavFormOpen = false;
    std::string caldavDraftUrl;
    std::string caldavDraftUser;
    std::string caldavDraftPassword;
    std::string caldavDraftCalendars;
    /** 0 = Custom CalDAV, 1 = PARDEN cloudflared preset (all fields stay editable). */
    int caldavDraftProvider = 0;
    std::string caldavMessage;
    lv_obj_t* caldavUrlInput = nullptr;
    lv_obj_t* caldavUserInput = nullptr;
    lv_obj_t* caldavPasswordInput = nullptr;
    lv_obj_t* caldavCalendarsInput = nullptr;

    /** Options panel: configurable Day/Night window (minutes since midnight). */
    int dayStartMinutes = 6 * 60;
    int dayEndMinutes = 18 * 60;
    /** Options: launch on Week view when true, otherwise Month view. */
    bool defaultWeekView = false;
    /** Options: shade alternate weekday columns on the Month and Week boards. */
    bool bandedColumns = false;
    /** Options: show ISO week number and abbreviated months in the Week title. */
    bool weekNumberTitle = false;
    /** Calendars: calendar id that receives new items; 0 = first visible calendar. */
    uint32_t defaultCalendarId = 0;
    /** Options: once-a-day summary notification and its selected counts. */
    bool dailySummaryEnabled = false;
    int dailySummaryMinutes = 8 * 60;
    bool dailySummaryPending = true;
    bool dailySummaryEvents = true;
    bool dailySummaryDue = true;
    /** Options: ask notifications to vibrate when a vibration motor is present. */
    bool notifyVibrate = false;
    bool vibrationAvailable = false;
    bool rebuildingOptions = false;

    /** Calendars panel: rename/colour editor state (draft survives rebuilds). */
    bool calendarEditOpen = false;
    uint32_t calendarEditId = 0;
    std::string calendarEditName;
    int calendarEditColor = 0;
    lv_obj_t* calendarNameInput = nullptr;

    /**
     * Compact watch layout (T-Watch Ultra, 410x410 app area). The regular Tab5
     * layout is kept untouched; only this mode uses the compact widgets, paged
     * Day/Options/Calendars/editor screens and the bottom pager bar.
     */
    bool watchMode = false;
    lv_obj_t* watchToolbar = nullptr;
    lv_obj_t* watchTitleButton = nullptr;
    lv_obj_t* watchTitleLabel = nullptr;
    lv_obj_t* watchNavButton = nullptr;
    lv_obj_t* watchQuickAddButton = nullptr;
    lv_obj_t* watchMenuButton = nullptr;
    lv_obj_t* watchPagerBar = nullptr;
    int watchDayPage = 0;
    int watchEditorPage = 0;
    int watchCalendarsPage = 0;
    int watchAccountPage = 0;
    int watchOptionsPage = 0;
    lv_area_t watchArea {};
};

void rosePlannerCreateWidgets(lv_obj_t* parent, void* userData);
void rosePlannerDestroyWidgets(void* userData);
/** Called on the main task with the LVGL lock held after a CalDAV job finishes. */
void rosePlannerHandleCaldavDone(RosePlannerContext* context);
