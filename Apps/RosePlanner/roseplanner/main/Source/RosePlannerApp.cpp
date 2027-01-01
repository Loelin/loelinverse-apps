#include "RosePlannerApp.h"

#include "DemoData.h"
#include "PlannerCaldav.h"
#include "PlannerIcs.h"
#include "QuickAdd.h"
#include "Reminder.h"

#include <lvgl/devices/keyboard.h>
#include <lvgl/fonts.h>
#include <lvgl/icons/shared.h>
#include <lvgl/widgets/toolbar.h>
#include <lvgl_window_manager/system_bars.h>
#include <app/event.h>
#include <tactility/device.h>
#include <tactility/drivers/vibration.h>
#include <tactility/log.h>
#include <tactility/preferences.h>

#include <algorithm>
#include <cctype>
#include <climits>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <string>
#include <utility>
#include <vector>

namespace {

/** Must match manifest.properties' app.id; used for the user data directory. */
constexpr const char* APP_ID = "com.loelin.roseplanner";
constexpr auto* TAG = "RosePlanner";
constexpr const char* PARDEN_CALDAV_SERVER = "https://sync.loelinverse.com/loelin";

/**
 * Context with a queued Calendars-panel rebuild. lv_async_call_cancel is not
 * exported by the firmware, so destroy clears this pointer and the deferred
 * callback becomes a no-op when it runs after the window is gone.
 */
RosePlannerContext* pendingCalendarsRefresh = nullptr;
RosePlannerContext* pendingOptionsRefresh = nullptr;
RosePlannerContext* pendingWatchDayRefresh = nullptr;

constexpr lv_opa_t OPA_FULL = 255;
constexpr lv_opa_t OPA_TRANSP = LV_OPA_TRANSP;
constexpr lv_style_selector_t FOCUSED_SELECTOR =
    static_cast<lv_style_selector_t>(LV_PART_MAIN) | static_cast<lv_style_selector_t>(LV_STATE_FOCUSED);
constexpr lv_opa_t OPA_DIM = 145;
constexpr lv_opa_t OPA_OUTSIDE_DAY = 135;
constexpr lv_opa_t OPA_WEEKDAY_HEADER = 190;
constexpr lv_opa_t OPA_WEEK_ROW_LABEL = 170;
constexpr lv_opa_t OPA_TASK_BG = 84;
constexpr lv_opa_t OPA_TASK_DONE_BG = 24;
constexpr lv_opa_t OPA_TASK_DONE_TEXT = 130;

// Day view geometry.
constexpr int DAY_PAD = 8;
constexpr int DAY_GAP = 10;
constexpr int DAY_HEADER_H = 34;
/** Shared icon glyphs are taller than the 34 px Day header; shrink them to fit. */
constexpr int DAY_GLYPH_SCALE = 170; // 256 = 100%
constexpr int DAY_PANEL_GAP = 3;
constexpr int DAY_TL_LABEL_W = 92; // "00-02" label column, wide enough for one line
constexpr int DAY_PANEL_CHIP_GAP = 4;
constexpr int DAY_PANEL_CHIP_H = 32;
constexpr int DAY_ROW_H = 72;
constexpr int DAY_ROW_GAP = 6;
constexpr int DAY_QUICK_TOP = 0;
constexpr int DAY_QUICK_H = 44;
constexpr int DAY_DETAILS_TOP = 52;
constexpr int DAY_BODY_TOP = 86;
constexpr int DAY_ADD_H = 44;
constexpr int DAY_ADD_GAP = 8;
constexpr int DAY_FORM_TOP = 52;

// Options view: the day/night window is adjusted in one-hour steps, keeping
// at least one hour of daylight.
constexpr int DAY_WINDOW_STEP_MINUTES = 60;
constexpr int DAY_WINDOW_MIN_SPAN = 60;
constexpr int DAY_WINDOW_DEFAULT_START = 6 * 60;
constexpr int DAY_WINDOW_DEFAULT_END = 18 * 60;
constexpr const char* DAY_START_SETTING = "options_day_start_minutes";
constexpr const char* DAY_END_SETTING = "options_day_end_minutes";
constexpr const char* DEFAULT_VIEW_SETTING = "options_default_view";
constexpr const char* BANDED_COLUMNS_SETTING = "options_banded_columns";
constexpr const char* WEEK_NUMBER_SETTING = "options_week_numbers";
constexpr const char* DEFAULT_CALENDAR_SETTING = "options_default_calendar_id";
constexpr const char* DAILY_SUMMARY_ENABLED_SETTING = "daily_summary_enabled";
constexpr const char* DAILY_SUMMARY_TIME_SETTING = "daily_summary_time";
constexpr const char* DAILY_SUMMARY_PENDING_SETTING = "daily_summary_pending";
constexpr const char* DAILY_SUMMARY_EVENTS_SETTING = "daily_summary_events";
constexpr const char* DAILY_SUMMARY_DUE_SETTING = "daily_summary_due";
constexpr const char* NOTIFY_VIBRATE_SETTING = "notify_vibrate";

void refreshAll(RosePlannerContext* context);
void populateBoard(RosePlannerContext* context);
void refreshDayPanel(RosePlannerContext* context);
void refreshCalendarsPanel(RosePlannerContext* context);
void refreshOptionsPanel(RosePlannerContext* context);
void closeViewMenu(RosePlannerContext* context);
void closeQuickAddDialog(RosePlannerContext* context);
void openQuickAddDialog(RosePlannerContext* context);
void openSyncDialog(RosePlannerContext* context);
void closeSyncDialog(RosePlannerContext* context);
void updateSyncDialog(RosePlannerContext* context);
void setView(RosePlannerContext* context, PlannerView view);
void captureDraft(RosePlannerContext* context);
void onToolbarNav(lv_event_t* event);
void onQuickAddScrimClicked(lv_event_t* event);
void onQuickAddDialogSubmit(lv_event_t* event);
void onQuickAddDialogCancel(lv_event_t* event);
void onQuickAddShortcut(lv_event_t* event);
void onSyncDialogSyncClicked(lv_event_t* event);
void onSyncDialogCloseClicked(lv_event_t* event);
void onSyncDialogScrimClicked(lv_event_t* event);

// Day view callbacks (defined after the builders that reference them).
void onDayRowClicked(lv_event_t* event);
void onAddItemClicked(lv_event_t* event);
void onQuickAddSubmit(lv_event_t* event);
void onEditorSave(lv_event_t* event);
void onEditorCancel(lv_event_t* event);
void onEditorDelete(lv_event_t* event);
void onEditorTypeClicked(lv_event_t* event);
void onEditorCalendarStep(lv_event_t* event);
void onEditorTimeStep(lv_event_t* event);
void onEditorColorClicked(lv_event_t* event);
void onEditorDoneToggled(lv_event_t* event);
void onEditorReminderClicked(lv_event_t* event);

// Calendars panel callbacks.
void onCalendarToggleClicked(lv_event_t* event);
void onCalendarAddClicked(lv_event_t* event);
void onCalendarDeleteClicked(lv_event_t* event);
void onCalendarEditClicked(lv_event_t* event);
void onCalendarDefaultClicked(lv_event_t* event);
void onCalendarEditColorClicked(lv_event_t* event);
void onCalendarEditSaveClicked(lv_event_t* event);
void onCalendarEditCancelClicked(lv_event_t* event);
void onCaldavAddAccountClicked(lv_event_t* event);
void onCaldavConnectClicked(lv_event_t* event);
void onCaldavCancelClicked(lv_event_t* event);
void onCaldavSyncClicked(lv_event_t* event);
void onSyncMainAction(void* userData);
void onCaldavPardenClicked(lv_event_t* event);
void onCaldavCustomClicked(lv_event_t* event);
void onCaldavIcsClicked(lv_event_t* event);

// Options panel callbacks.
void onOptionsViewClicked(lv_event_t* event);
void onDayStartMinus(lv_event_t* event);
void onDayStartPlus(lv_event_t* event);
void onDayEndMinus(lv_event_t* event);
void onDayEndPlus(lv_event_t* event);
void onDefaultMonthClicked(lv_event_t* event);
void onDefaultWeekClicked(lv_event_t* event);
void onBandedColumnsClicked(lv_event_t* event);
void onWeekNumberTitleClicked(lv_event_t* event);
void onDefaultCalendarPrevClicked(lv_event_t* event);
void onDefaultCalendarNextClicked(lv_event_t* event);
void onDailySummaryToggleClicked(lv_event_t* event);
void onDailySummaryMinus(lv_event_t* event);
void onDailySummaryPlus(lv_event_t* event);
void onDailySummaryPendingClicked(lv_event_t* event);
void onDailySummaryEventsClicked(lv_event_t* event);
void onDailySummaryDueClicked(lv_event_t* event);
void onNotifyVibrateClicked(lv_event_t* event);
void refreshOptionsPanelDeferred(void* userData);

// Compact watch UI (defined after the regular Tab5 builders).
void refreshWatchAll(RosePlannerContext* context);
void buildWatchDayPanel(RosePlannerContext* context, int width, int height);
void buildWatchCalendarsPanel(RosePlannerContext* context, int width, int height);
void buildWatchOptionsPanel(RosePlannerContext* context, int width, int height);
void openWatchQuickAddDialog(RosePlannerContext* context);
void openWatchViewMenu(RosePlannerContext* context);
void openWatchSyncDialog(RosePlannerContext* context);
void clampWatchPages(RosePlannerContext* context);

/** Deferred rebuild used by the Calendars buttons, so the clicked row is not
 *  deleted while its own event is still being handled. */
void refreshCalendarsPanelDeferred(void* userData);

void scheduleCalendarsRefresh(RosePlannerContext* context) {
    pendingCalendarsRefresh = context;
    lv_async_call(refreshCalendarsPanelDeferred, nullptr);
}

void scheduleOptionsRefresh(RosePlannerContext* context) {
    pendingOptionsRefresh = context;
    lv_async_call(refreshOptionsPanelDeferred, nullptr);
}

/** Deferred Day rebuild for the watch, so the clicked row/button is not freed
 * while its own event is still being dispatched. */
void refreshWatchDayDeferred(void* userData) {
    (void)userData;
    RosePlannerContext* context = pendingWatchDayRefresh;
    pendingWatchDayRefresh = nullptr;
    if (context == nullptr || !context->watchMode || context->dayPanel == nullptr) return;
    if (context->view != PlannerView::Day) return;
    refreshDayPanel(context);
}

void scheduleWatchDayRefresh(RosePlannerContext* context) {
    pendingWatchDayRefresh = context;
    lv_async_call(refreshWatchDayDeferred, nullptr);
}

void requestDayRefresh(RosePlannerContext* context) {
    if (context->watchMode) {
        scheduleWatchDayRefresh(context);
        return;
    }
    refreshDayPanel(context);
}

void startCaldavSync(RosePlannerContext* context);

// ---------------------------------------------------------------------------
// Session item store
// ---------------------------------------------------------------------------

int dateKey(const PlannerDate& date) {
    return date.year * 10000 + date.month * 100 + date.day;
}

int itemOrder(const PlannerItem& item) {
    if (item.kind == PlannerItemKind::Event) return 0;
    if (item.kind == PlannerItemKind::Note) return 2;
    return item.done ? 3 : 1;
}

int startOrLate(const PlannerItem& item) {
    return item.startMinutes < 0 ? INT_MAX : item.startMinutes;
}

/** Events, then open tasks, then notes, then done tasks (same as DemoData). */
void normalizeOrder(std::vector<PlannerItem>& items) {
    std::stable_sort(items.begin(), items.end(), [](const PlannerItem& left, const PlannerItem& right) {
        return itemOrder(left) < itemOrder(right);
    });
}

/**
 * Mutable item vector for a date. Empty until the user adds items; the app
 * starts with an empty planner and never injects sample content.
 */
std::vector<PlannerItem>& itemsForDate(RosePlannerContext* context, const PlannerDate& date) {
    return context->data.items[dateKey(date)];
}

/** True when the item's calendar exists and is visible (unknown calendars stay visible). */
bool isCalendarVisible(const RosePlannerContext* context, uint32_t calendarId) {
    const PlannerCalendar* calendar = findCalendar(context->data, calendarId);
    return calendar == nullptr || calendar->visible;
}

bool isRemoteCalendar(const RosePlannerContext* context, uint32_t calendarId) {
    const PlannerCalendar* calendar = findCalendar(context->data, calendarId);
    return calendar != nullptr && calendar->accountId != PLANNER_LOCAL_ACCOUNT_ID;
}

/** New items go to the first visible calendar, or Personal when everything is hidden. */
uint32_t targetCalendarForNewItems(const RosePlannerContext* context) {
    if (context->defaultCalendarId != 0) {
        const PlannerCalendar* preferred = findCalendar(context->data, context->defaultCalendarId);
        if (preferred != nullptr && preferred->visible) return preferred->id;
    }
    for (const PlannerCalendar& calendar : context->data.calendars) {
        if (calendar.visible) return calendar.id;
    }
    return PLANNER_DEFAULT_CALENDAR_ID;
}

// ---------------------------------------------------------------------------
// Persistent storage (planner.db in the app's user data directory)
// ---------------------------------------------------------------------------

uint32_t nowSeconds() {
    return static_cast<uint32_t>(std::time(nullptr));
}

uint32_t allocateItemId(RosePlannerContext* context) {
    if (context->data.nextId == 0) context->data.nextId = 1;
    return context->data.nextId++;
}

/** Writes the whole in-memory database. A failed write is logged; the UI keeps working. */
void persistItems(RosePlannerContext* context) {
    ++context->dataGeneration;
    if (!context->persistenceReady) return;
    context->data.seeded = true;
    upgradePlannerDb(context->data);
    if (!context->store.save(context->data)) {
        LOG_W(TAG, "Couldn't save planner data");
    }
}

/**
 * Loads planner.db. On the very first run (no database yet) an empty planner
 * with just the default "Personal" calendar is created and saved, ready for
 * real use; no sample items are inserted. If the database is unreadable it is
 * moved aside by the store and a fresh empty database is started.
 */
void initPlannerStorage(RosePlannerContext* context) {
    PlannerDb db;

    auto initializeEmpty = [&db]() {
        db = PlannerDb {};
        upgradePlannerDb(db);
        db.seeded = true;
    };

    if (!context->store.init(APP_ID)) {
        LOG_W(TAG, "Persistent storage unavailable; using an in-memory empty planner");
        initializeEmpty();
        context->data = std::move(db);
        context->persistenceReady = false;
        return;
    }

    const PlannerLoadResult result = context->store.load(db);
    if (result == PlannerLoadResult::Missing || result == PlannerLoadResult::Corrupt) {
        if (result == PlannerLoadResult::Corrupt) {
            LOG_W(TAG, "Unreadable database moved to %s; starting with an empty planner", context->store.getPreservedPath().c_str());
        }
        initializeEmpty();
        if (!context->store.save(db)) {
            LOG_W(TAG, "Couldn't save the new empty planner database");
        }
        LOG_I(TAG, "Started with an empty planner database");
    } else if (result == PlannerLoadResult::Error) {
        initializeEmpty();
    } else if (db.version < PLANNER_DB_VERSION) {
        // Version 1 databases are upgraded in memory by the parser; save the
        // new layout (default Personal calendar + empty sync metadata).
        LOG_I(TAG, "Upgrading planner data from version %u to %u", db.version, PLANNER_DB_VERSION);
        upgradePlannerDb(db);
        db.version = PLANNER_DB_VERSION;
        if (!context->store.save(db)) {
            LOG_W(TAG, "Couldn't save the upgraded planner data");
        }
    }

    upgradePlannerDb(db);
    context->data = std::move(db);
    context->persistenceReady = true;
}

std::vector<PlannerItem> weekSlotItems(RosePlannerContext* context, const PlannerDate& date, int slot) {
    std::vector<PlannerItem> bucket;
    for (const PlannerItem& item : itemsForDate(context, date)) {
        if (!isCalendarVisible(context, item.calendarId)) continue;
        if (board::weekSlotForMinutes(item.startMinutes) == slot) bucket.push_back(item);
    }
    std::stable_sort(bucket.begin(), bucket.end(), [](const PlannerItem& left, const PlannerItem& right) {
        return startOrLate(left) < startOrLate(right);
    });
    return bucket;
}

// ---------------------------------------------------------------------------
// Shared helpers
// ---------------------------------------------------------------------------

/**
 * Tactility hides the on-screen keyboard when its text area is deleted, but the
 * keyboard keeps a pointer to it. Detach it before the Day views rebuild.
 */
void releaseKeyboard() {
    LvglSoftwareKeyboard* keyboard = lvgl_software_keyboard_get_last();
    if (keyboard != nullptr && keyboard->object != nullptr) {
        lv_keyboard_set_textarea(keyboard->object, nullptr);
        lvgl_software_keyboard_hide(keyboard);
    }
}

std::string formatTime(int minutes) {
    if (minutes < 0) return "Anytime";
    const int hours = (minutes / 60) % 24;
    const int mins = minutes % 60;
    return (hours < 10 ? "0" : "") + std::to_string(hours) + ":" + (mins < 10 ? "0" : "") + std::to_string(mins);
}

/** "06:00" ... "23:00"; 24*60 is shown as "24:00" for an inclusive day end. */
std::string formatClockBoundary(int minutes) {
    const int clamped = std::max(0, std::min(minutes, 24 * 60));
    char buffer[12] {};
    snprintf(buffer, sizeof(buffer), "%02d:%02d", clamped / 60, clamped % 60);
    return buffer;
}

/** Two-digit hour for the Day/Night legend, e.g. "06-18" or "24-06". */
std::string formatHourBoundary(int minutes) {
    const int clamped = std::max(0, std::min(minutes, 24 * 60));
    char buffer[8] {};
    snprintf(buffer, sizeof(buffer), "%02d", clamped / 60);
    return buffer;
}

/** Keep the day window aligned to one-hour steps with at least one hour of day. */
void normalizeDayWindow(int& start, int& end) {
    start = std::max(0, std::min(start, 24 * 60 - DAY_WINDOW_MIN_SPAN));
    start -= start % DAY_WINDOW_STEP_MINUTES;
    end = std::max(start + DAY_WINDOW_MIN_SPAN, std::min(end, 24 * 60));
    end -= end % DAY_WINDOW_STEP_MINUTES;
    if (end < start + DAY_WINDOW_MIN_SPAN) end = std::min(24 * 60, start + DAY_WINDOW_MIN_SPAN);
}

std::string trim(const std::string& text) {
    size_t start = 0;
    size_t end = text.size();
    while (start < end && std::isspace(static_cast<unsigned char>(text[start]))) ++start;
    while (end > start && std::isspace(static_cast<unsigned char>(text[end - 1]))) --end;
    return text.substr(start, end - start);
}

std::string defaultTitleFor(PlannerItemKind kind) {
    switch (kind) {
        case PlannerItemKind::Note: return "Untitled note";
        case PlannerItemKind::Task: return "New todo";
        case PlannerItemKind::Event: break;
    }
    return "New event";
}

void resetDayEdit(RosePlannerContext* context) {
    context->dayEdit = DayEditState {};
    context->titleInput = nullptr;
    context->notesInput = nullptr;
    context->watchEditorPage = 0;
}

void resetCalendarEdit(RosePlannerContext* context) {
    context->calendarEditOpen = false;
    context->calendarEditId = 0;
    context->calendarEditName.clear();
    context->calendarEditColor = 0;
    context->calendarNameInput = nullptr;
}

void refreshAll(RosePlannerContext* context) {
    if (context->watchMode) {
        refreshWatchAll(context);
        return;
    }
    if (context->toolbar != nullptr) {
        std::string title;
        switch (context->view) {
            case PlannerView::Week:
                title = context->weekNumberTitle ? weekTitleNumbered(context->selected) : weekTitle(context->selected);
                break;
            case PlannerView::Day: title = dayTitle(context->selected); break;
            case PlannerView::Calendars: title = "Calendars"; break;
            case PlannerView::Options: title = "Options"; break;
            case PlannerView::Month: title = monthTitle(context->shownYear, context->shownMonth); break;
        }
        lvgl_toolbar_set_title(context->toolbar, title.c_str());
        if (context->quickAddButton != nullptr) {
            const bool boardView = context->view == PlannerView::Month || context->view == PlannerView::Week;
            lv_obj_set_hidden(context->quickAddButton, !boardView);
        }
        // Only Month and Week keep the close button. Day view and Calendars
        // show a back arrow that returns to the board view we came from.
        const bool showBack = context->view != PlannerView::Month && context->view != PlannerView::Week;
        if (showBack != context->toolbarShowsBack) {
            context->toolbarShowsBack = showBack;
            lvgl_toolbar_set_nav_action(context->toolbar, showBack ? LV_SYMBOL_LEFT : LV_SYMBOL_CLOSE, onToolbarNav,
                                        context);
        }
    }
    if (context->refreshing) return;
    context->refreshing = true;

    const bool boardVisible = context->view == PlannerView::Month || context->view == PlannerView::Week;
    const bool dayVisible = context->view == PlannerView::Day;
    const bool calendarsVisible = context->view == PlannerView::Calendars;
    const bool optionsVisible = context->view == PlannerView::Options;
    if (context->board != nullptr) lv_obj_set_hidden(context->board, !boardVisible);
    if (context->dayPanel != nullptr) lv_obj_set_hidden(context->dayPanel, !dayVisible);
    if (context->calendarsPanel != nullptr) lv_obj_set_hidden(context->calendarsPanel, !calendarsVisible);
    if (context->optionsPanel != nullptr) lv_obj_set_hidden(context->optionsPanel, !optionsVisible);
    if (context->board != nullptr) {
        // Recompute the flex sizes now that the inactive views are hidden, so
        // the newly visible view has a real width and height before it is built.
        lv_obj_update_layout(lv_obj_get_parent(context->board));
    }

    if (dayVisible) {
        refreshDayPanel(context);
    } else if (calendarsVisible) {
        refreshCalendarsPanel(context);
    } else if (optionsVisible) {
        refreshOptionsPanel(context);
    } else {
        populateBoard(context);
    }

    context->refreshing = false;
}

void closeViewMenu(RosePlannerContext* context) {
    if (context->menuScrim != nullptr) {
        lv_obj_delete(context->menuScrim);
    }
    context->menuScrim = nullptr;
    context->menuCard = nullptr;
}

void setView(RosePlannerContext* context, PlannerView view) {
    closeViewMenu(context);
    closeQuickAddDialog(context);
    if (context->view == view) return;
    if (view == PlannerView::Month || view == PlannerView::Week) context->returnView = view;
    context->view = view;
    resetDayEdit(context);
    resetCalendarEdit(context);
    if (view == PlannerView::Calendars || context->caldavFormOpen) {
        context->caldavFormOpen = false;
        context->caldavMessage.clear();
    }
    if (view == PlannerView::Month) {
        context->shownYear = context->selected.year;
        context->shownMonth = context->selected.month;
    }
    if (context->watchMode) {
        context->watchDayPage = 0;
        context->watchEditorPage = 0;
        context->watchCalendarsPage = 0;
        context->watchAccountPage = 0;
        context->watchOptionsPage = 0;
    }
    refreshAll(context);
}

void onToolbarNav(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    if (context->watchMode) {
        // In compact mode the top-left button first backs out of a sub-screen
        // (account wizard, calendar editor, item editor) before leaving the view.
        if (context->caldavFormOpen) {
            if (context->caldavBusy) return;
            context->caldavFormOpen = false;
            context->caldavMessage.clear();
            context->watchAccountPage = 0;
            resetDayEdit(context);
            resetCalendarEdit(context);
            refreshAll(context);
            return;
        }
        if (context->calendarEditOpen) {
            resetCalendarEdit(context);
            refreshAll(context);
            return;
        }
        if (context->view == PlannerView::Day && context->dayEdit.active) {
            resetDayEdit(context);
            refreshAll(context);
            return;
        }
    }
    if (context->view != PlannerView::Month && context->view != PlannerView::Week) {
        setView(context, context->returnView == PlannerView::Week ? PlannerView::Week : PlannerView::Month);
        return;
    }
    app_event_emit_close(context->appInstanceId);
}

void showMonth(RosePlannerContext* context, int year, int month) {
    const int dayCount = daysInMonth(year, month);
    if (dayCount <= 0) return;
    const int day = std::max(1, std::min(context->selected.day, dayCount));
    context->shownYear = year;
    context->shownMonth = month;
    context->selected = {year, month, day};
    resetDayEdit(context);
    refreshAll(context);
}

lv_obj_t* addToolbarAction(lv_obj_t* toolbar, const char* icon, lv_event_cb_t callback, RosePlannerContext* context) {
    lv_obj_t* button = lvgl_toolbar_add_text_button_action(toolbar, icon, callback, context);
    lv_obj_set_style_text_font(button, lvgl_get_shared_icon_default_font(), LV_PART_MAIN);
    lv_obj_set_style_radius(button, 0, LV_PART_MAIN);
    return button;
}

void moveSelectedTo(RosePlannerContext* context, const PlannerDate& target) {
    resetDayEdit(context);
    context->selected = target;
    context->shownYear = target.year;
    context->shownMonth = target.month;
    refreshAll(context);
}

void onToday(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    if (context->view == PlannerView::Calendars || context->view == PlannerView::Options) return;
    context->today = todayLocal();
    moveSelectedTo(context, context->today);
}

void onPrevious(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    if (context->view == PlannerView::Calendars || context->view == PlannerView::Options) return;
    if (context->view == PlannerView::Day) {
        moveSelectedTo(context, addDays(context->selected, -1));
        return;
    }
    if (context->view == PlannerView::Week) {
        moveSelectedTo(context, addDays(context->selected, -7));
        return;
    }
    const PlannerDate target = addMonths({context->shownYear, context->shownMonth, 1}, -1);
    showMonth(context, target.year, target.month);
}

void onNext(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    if (context->view == PlannerView::Calendars || context->view == PlannerView::Options) return;
    if (context->view == PlannerView::Day) {
        moveSelectedTo(context, addDays(context->selected, 1));
        return;
    }
    if (context->view == PlannerView::Week) {
        moveSelectedTo(context, addDays(context->selected, 7));
        return;
    }
    const PlannerDate target = addMonths({context->shownYear, context->shownMonth, 1}, 1);
    showMonth(context, target.year, target.month);
}

/** Horizontal swipes on the Month or Week board move to the next/previous month or week. */
void onBoardGesture(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    if (context == nullptr) return;
    if (context->view != PlannerView::Month && context->view != PlannerView::Week) return;
    lv_indev_t* indev = lv_indev_active();
    if (indev == nullptr) return;
    const lv_dir_t direction = lv_indev_get_gesture_dir(indev);
    if (direction != LV_DIR_LEFT && direction != LV_DIR_RIGHT) return;
    // The swipe has been handled: swallow the upcoming release so the cell
    // under the finger doesn't also get clicked (opening Day view) or
    // long-pressed (opening the quick-add dialog) after the board changes.
    lv_indev_wait_release(indev);
    if (direction == LV_DIR_LEFT) {
        onNext(event);
    } else {
        onPrevious(event);
    }
}

// ---------------------------------------------------------------------------
// Overflow view menu
// ---------------------------------------------------------------------------

void onMonthViewClicked(lv_event_t* event) {
    setView(static_cast<RosePlannerContext*>(lv_event_get_user_data(event)), PlannerView::Month);
}

void onWeekViewClicked(lv_event_t* event) {
    setView(static_cast<RosePlannerContext*>(lv_event_get_user_data(event)), PlannerView::Week);
}

void onDayViewClicked(lv_event_t* event) {
    setView(static_cast<RosePlannerContext*>(lv_event_get_user_data(event)), PlannerView::Day);
}

void onCalendarsViewClicked(lv_event_t* event) {
    setView(static_cast<RosePlannerContext*>(lv_event_get_user_data(event)), PlannerView::Calendars);
}

void onOptionsViewClicked(lv_event_t* event) {
    setView(static_cast<RosePlannerContext*>(lv_event_get_user_data(event)), PlannerView::Options);
}

void onViewMenuScrimClicked(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    // The release that pressed the overflow button can reach the freshly
    // created scrim in the same tick; don't let it close the menu immediately.
    if (lv_tick_elaps(context->menuOpenedAt) < 180) return;
    closeViewMenu(context);
}

void addMenuItem(RosePlannerContext* context, lv_obj_t* card, int y, const char* text, bool active,
                 lv_event_cb_t callback) {
    constexpr int MENU_PAD = 6;
    constexpr int MENU_WIDTH = 240;
    constexpr int ROW_HEIGHT = 52;

    lv_obj_t* row = lv_obj_create(card);
    lv_obj_remove_style_all(row);
    lv_obj_set_clickable(row, true);
    lv_obj_set_scrollable(row, false);
    lv_obj_set_pos(row, MENU_PAD, y);
    lv_obj_set_size(row, MENU_WIDTH - 2 * MENU_PAD, ROW_HEIGHT);
    lv_obj_set_style_radius(row, 0, LV_PART_MAIN);
    lv_obj_add_event_cb(row, callback, LV_EVENT_CLICKED, context);

    lv_obj_t* label = lv_label_create(row);
    lv_label_set_text(label, text);
    lv_obj_set_style_text_font(label, lvgl_get_text_font(FONT_SIZE_DEFAULT), LV_PART_MAIN);
    lv_obj_set_style_text_color(label, context->surfaces.ink, LV_PART_MAIN);
    lv_obj_align(label, LV_ALIGN_LEFT_MID, 12, 0);

    if (active) {
        lv_obj_t* check = lv_label_create(row);
        lv_label_set_text(check, LVGL_ICON_SHARED_CHECK);
        lv_obj_set_style_text_font(check, lvgl_get_shared_icon_default_font(), LV_PART_MAIN);
        lv_obj_set_style_text_color(check, context->surfaces.primary, LV_PART_MAIN);
        lv_obj_align(check, LV_ALIGN_RIGHT_MID, -12, 0);
    }
}

void openViewMenu(RosePlannerContext* context) {
    if (context->watchMode) {
        openWatchViewMenu(context);
        return;
    }
    if (context->menuScrim != nullptr || context->menuButton == nullptr) return;
    closeQuickAddDialog(context);
    context->menuOpenedAt = lv_tick_get();

    constexpr int MENU_WIDTH = 240;
    constexpr int MENU_PAD = 6;
    constexpr int ROW_HEIGHT = 52;
    constexpr int MENU_ROWS = 4;
    constexpr int MENU_HEIGHT = 2 * MENU_PAD + MENU_ROWS * ROW_HEIGHT;

    lv_obj_t* scrim = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(scrim);
    lv_obj_set_pos(scrim, 0, 0);
    lv_obj_set_size(scrim, LV_PCT(100), LV_PCT(100));
    lv_obj_set_clickable(scrim, true);
    lv_obj_set_scrollable(scrim, false);
    lv_obj_set_style_bg_color(scrim, lv_color_black(), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(scrim, 64, LV_PART_MAIN);
    lv_obj_add_event_cb(scrim, onViewMenuScrimClicked, LV_EVENT_CLICKED, context);
    context->menuScrim = scrim;

    lv_area_t buttonArea {};
    lv_obj_get_coords(context->menuButton, &buttonArea);
    // Anchor overlays to the app's window content area, not the whole display:
    // on SDK 0.12 (PR 905) windows can be moved, resized or stacked.
    lv_area_t area {};
    lv_obj_t* root = context->board != nullptr ? lv_obj_get_parent(context->board) : nullptr;
    if (root != nullptr) {
        lv_obj_get_coords(root, &area);
    } else {
        area.x1 = 0;
        area.y1 = 0;
        area.x2 = lv_display_get_horizontal_resolution(nullptr) - 1;
        area.y2 = lv_display_get_vertical_resolution(nullptr) - 1;
    }

    int32_t x = buttonArea.x2 - MENU_WIDTH + 1;
    int32_t y = buttonArea.y2 + 6;
    x = std::max<int32_t>(area.x1 + 8, std::min<int32_t>(x, area.x2 + 1 - MENU_WIDTH - 8));
    if (y + MENU_HEIGHT > area.y2 - 8 + 1) {
        y = std::max<int32_t>(area.y1 + 8, buttonArea.y1 - MENU_HEIGHT - 6);
    }

    lv_obj_t* card = lv_obj_create(scrim);
    lv_obj_remove_style_all(card);
    lv_obj_set_clickable(card, true);
    lv_obj_set_scrollable(card, false);
    lv_obj_set_pos(card, x, y);
    lv_obj_set_size(card, MENU_WIDTH, MENU_HEIGHT);
    lv_obj_set_style_radius(card, 0, LV_PART_MAIN);
    lv_obj_set_style_bg_color(card, context->surfaces.weekdayCell, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(card, OPA_FULL, LV_PART_MAIN);
    lv_obj_set_style_border_width(card, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(card, context->surfaces.ink, LV_PART_MAIN);
    lv_obj_set_style_border_opa(card, 40, LV_PART_MAIN);
    lv_obj_set_style_shadow_width(card, 28, LV_PART_MAIN);
    lv_obj_set_style_shadow_offset_y(card, 8, LV_PART_MAIN);
    lv_obj_set_style_shadow_color(card, lv_color_black(), LV_PART_MAIN);
    lv_obj_set_style_shadow_opa(card, 140, LV_PART_MAIN);
    context->menuCard = card;

    addMenuItem(context, card, MENU_PAD, "Month view", context->view == PlannerView::Month, onMonthViewClicked);
    addMenuItem(context, card, MENU_PAD + ROW_HEIGHT, "Week view", context->view == PlannerView::Week, onWeekViewClicked);
    addMenuItem(context, card, MENU_PAD + 2 * ROW_HEIGHT, "Day view", context->view == PlannerView::Day, onDayViewClicked);
    addMenuItem(context, card, MENU_PAD + 3 * ROW_HEIGHT, "Options", context->view == PlannerView::Options, onOptionsViewClicked);
}

void onOpenViewMenu(lv_event_t* event) {
    openViewMenu(static_cast<RosePlannerContext*>(lv_event_get_user_data(event)));
}

// ---------------------------------------------------------------------------
// Navigation, timer and board size events
// ---------------------------------------------------------------------------

void onCellLongPressed(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    auto* cell = static_cast<lv_obj_t*>(lv_event_get_current_target(event));
    const auto raw = reinterpret_cast<uintptr_t>(lv_obj_get_user_data(cell));
    if (raw == 0 || raw > board::CELL_COUNT) return;
    const PlannerDate date = context->cellDates[raw - 1];
    context->selected = date;
    context->shownYear = date.year;
    context->shownMonth = date.month;
    resetDayEdit(context);
    // The release after a long press must not turn into a tap (which would open
    // Day view) or click the freshly created scrim.
    if (lv_indev_t* indev = lv_indev_active(); indev != nullptr) lv_indev_wait_release(indev);
    openQuickAddDialog(context);
}

void onCellClicked(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    // Use the current target: in week view a click may bubble up from a cell's
    // scrollable item viewport, and the cell is the object whose callback runs.
    auto* cell = static_cast<lv_obj_t*>(lv_event_get_current_target(event));
    const auto raw = reinterpret_cast<uintptr_t>(lv_obj_get_user_data(cell));
    if (raw == 0 || raw > board::CELL_COUNT) return;

    const PlannerDate date = context->cellDates[raw - 1];
    context->selected = date;
    context->shownYear = date.year;
    context->shownMonth = date.month;
    resetDayEdit(context);
    context->watchDayPage = 0;
    // Tapping a day selects it and opens Day view straight away; the overflow
    // menu (or Today / previous / next) leads back to the other views, and the
    // toolbar's back arrow returns to the Month/Week view we came from.
    context->returnView = context->view == PlannerView::Week ? PlannerView::Week : PlannerView::Month;
    context->view = PlannerView::Day;
    refreshAll(context);
}

void onMinuteTimer(lv_timer_t* timer) {
    auto* context = static_cast<RosePlannerContext*>(lv_timer_get_user_data(timer));
    if (context == nullptr) return;

    const PlannerDate now = todayLocal();
    const int nowMinutes = minutesSinceMidnightLocal();
    const int panelNow = board::dayPanelForMinutes(nowMinutes);
    const int weekHourNow = board::weekHourForMinutes(nowMinutes);
    const bool dateChanged = now != context->today;
    const bool panelChanged = context->view == PlannerView::Day && panelNow != context->nowPanel;
    const bool weekHourChanged = context->view == PlannerView::Week && weekHourNow != context->weekNowHour;
    if (!dateChanged && !panelChanged && !weekHourChanged) return;

    const bool followingToday = context->selected == context->today &&
        context->shownYear == context->today.year &&
        context->shownMonth == context->today.month;

    context->today = now;
    if (dateChanged && followingToday && context->view != PlannerView::Calendars && context->view != PlannerView::Options) {
        context->shownYear = now.year;
        context->shownMonth = now.month;
        context->selected = now;
    }
    // Keep text that is being typed in the Day editor or quick-add field.
    captureDraft(context);
    refreshAll(context);
}

void onBoardSizeChanged(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    if (context->refreshing) return;
    if (context->view != PlannerView::Month && context->view != PlannerView::Week) return;
    if (context->cells[board::CELL_COUNT - 1] == nullptr) return;
    if (context->watchMode) {
        refreshAll(context);
        return;
    }
    refreshAll(context);
}

void onDayPanelSizeChanged(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    if (context->refreshing || context->view != PlannerView::Day || context->dayPanel == nullptr) return;
    captureDraft(context);
    if (context->watchMode) {
        refreshAll(context);
        return;
    }
    refreshDayPanel(context);
}

void onCalendarsPanelSizeChanged(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    if (context->refreshing || context->rebuildingCalendars) return;
    if (context->view != PlannerView::Calendars || context->calendarsPanel == nullptr) return;
    if (context->watchMode) {
        refreshAll(context);
        return;
    }
    refreshCalendarsPanel(context);
}

void onOptionsPanelSizeChanged(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    if (context->refreshing || context->rebuildingOptions) return;
    if (context->view != PlannerView::Options || context->optionsPanel == nullptr) return;
    if (context->watchMode) {
        refreshAll(context);
        return;
    }
    refreshOptionsPanel(context);
}

// ---------------------------------------------------------------------------
// Board (month and week views)
// ---------------------------------------------------------------------------

void createHeaderChip(RosePlannerContext* context, int column) {
    lv_obj_t* chip = lv_obj_create(context->board);
    lv_obj_remove_style_all(chip);
    lv_obj_set_clickable(chip, false);
    lv_obj_set_scrollable(chip, false);
    lv_obj_set_style_radius(chip, 0, LV_PART_MAIN);

    lv_obj_t* label = lv_label_create(chip);
    lv_label_set_text(label, weekdayShortName(column));
    lv_obj_set_style_text_font(label, lvgl_get_text_font(FONT_SIZE_SMALL), LV_PART_MAIN);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_center(label);

    context->headerCells[column] = chip;
}

void createCell(RosePlannerContext* context, int index) {
    lv_obj_t* cell = lv_obj_create(context->board);
    lv_obj_remove_style_all(cell);
    lv_obj_set_scrollable(cell, false);
    lv_obj_set_clickable(cell, true);
    lv_obj_set_style_radius(cell, 0, LV_PART_MAIN);
    lv_obj_set_user_data(cell, reinterpret_cast<void*>(static_cast<uintptr_t>(index + 1)));
    lv_obj_add_event_cb(cell, onCellClicked, LV_EVENT_CLICKED, context);
    lv_obj_add_event_cb(cell, onCellLongPressed, LV_EVENT_LONG_PRESSED, context);
    context->cells[index] = cell;
}

void layoutHeader(RosePlannerContext* context, const board::Metrics& metrics) {
    const bool week = context->view == PlannerView::Week;
    const lv_font_t* smallFont = lvgl_get_text_font(FONT_SIZE_SMALL);

    for (int column = 0; column < board::COLUMNS; ++column) {
        lv_obj_t* chip = context->headerCells[column];
        if (chip == nullptr) continue;

        lv_obj_set_pos(chip, board::cellX(metrics, column), metrics.headerY);
        lv_obj_set_size(chip, metrics.cellWidth, metrics.headerHeight);

        const PlannerDate columnDate = context->cellDates[column];
        const bool weekend = isWeekendColumn(column);
        const bool banded = context->bandedColumns && (column % 2 == 1);
        const bool isToday = week && columnDate == context->today;
        const bool isSelected = week && columnDate == context->selected;

        lv_color_t headerColor = context->surfaces.weekdayCell;
        if (isToday) {
            headerColor = context->surfaces.primary;
        } else if (weekend) {
            headerColor = banded ? context->surfaces.bandedWeekendCell : context->surfaces.weekendCell;
        } else if (banded) {
            headerColor = context->surfaces.bandedCell;
        }
        lv_obj_set_style_bg_color(chip, headerColor, LV_PART_MAIN);
        lv_obj_set_style_bg_opa(chip, (isToday || weekend || banded) ? OPA_FULL : OPA_TRANSP, LV_PART_MAIN);
        lv_obj_set_style_border_width(chip, (isSelected && !isToday) ? 2 : 0, LV_PART_MAIN);
        lv_obj_set_style_border_color(chip, context->surfaces.primary, LV_PART_MAIN);
        lv_obj_set_style_border_opa(chip, OPA_FULL, LV_PART_MAIN);

        lv_obj_t* label = lv_obj_get_child(chip, 0);
        if (label == nullptr) continue;
        if (week && !context->watchMode) {
            char text[24] {};
            snprintf(text, sizeof(text), "%s %d", weekdayShortName(column), columnDate.day);
            lv_label_set_text(label, text);
        } else {
            lv_label_set_text(label, weekdayShortName(column));
        }
        lv_obj_set_style_text_font(label, smallFont, LV_PART_MAIN);
        if (isToday) {
            lv_obj_set_style_text_color(label, inkOn(context->surfaces.primary), LV_PART_MAIN);
            lv_obj_set_style_text_opa(label, OPA_FULL, LV_PART_MAIN);
        } else {
            lv_obj_set_style_text_color(label, context->surfaces.ink, LV_PART_MAIN);
            lv_obj_set_style_text_opa(label, (week || weekend) ? OPA_FULL : OPA_WEEKDAY_HEADER, LV_PART_MAIN);
        }
    }
}

void applyCellState(RosePlannerContext* context, lv_obj_t* cell, int column, bool selected) {
    const bool weekend = isWeekendColumn(column);
    const bool banded = context->bandedColumns && (column % 2 == 1);
    lv_color_t cellColor = context->surfaces.weekdayCell;
    if (weekend) {
        cellColor = banded ? context->surfaces.bandedWeekendCell : context->surfaces.weekendCell;
    } else if (banded) {
        cellColor = context->surfaces.bandedCell;
    }
    lv_obj_set_style_bg_color(cell, cellColor, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(cell, OPA_FULL, LV_PART_MAIN);
    lv_obj_set_style_border_width(cell, selected ? 2 : 0, LV_PART_MAIN);
    lv_obj_set_style_border_color(cell, context->surfaces.primary, LV_PART_MAIN);
    lv_obj_set_style_border_opa(cell, OPA_FULL, LV_PART_MAIN);
}

void addBarLabel(lv_obj_t* bar, const char* text, int x, int width, int barHeightPx, int smallFontHeight,
                 const lv_font_t* smallFont, lv_color_t color, lv_opa_t opacity) {
    lv_obj_t* label = lv_label_create(bar);
    lv_label_set_text(label, text);
    lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_width(label, std::max(1, width));
    lv_obj_set_pos(label, x, std::max(0, (barHeightPx - smallFontHeight) / 2));
    lv_obj_set_style_text_font(label, smallFont, LV_PART_MAIN);
    lv_obj_set_style_text_color(label, color, LV_PART_MAIN);
    lv_obj_set_style_text_opa(label, opacity, LV_PART_MAIN);
}

lv_obj_t* createEventBar(lv_obj_t* parent, const PlannerItem& item, int x, int y, int width,
                         int height, int smallFontHeight, const lv_font_t* smallFont) {
    lv_obj_t* bar = lv_obj_create(parent);
    lv_obj_remove_style_all(bar);
    lv_obj_set_clickable(bar, false);
    lv_obj_set_scrollable(bar, false);
    lv_obj_set_pos(bar, x, y);
    lv_obj_set_size(bar, width, height);
    lv_obj_set_style_radius(bar, 0, LV_PART_MAIN);

    const lv_color_t color = swatchColor(item.color);
    lv_obj_set_style_bg_color(bar, color, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(bar, OPA_FULL, LV_PART_MAIN);

    addBarLabel(bar, item.title.c_str(), 8, width - 14, height, smallFontHeight, smallFont, inkOn(color), OPA_FULL);
    return bar;
}

lv_obj_t* createTaskBar(RosePlannerContext* context, lv_obj_t* parent, const PlannerItem& item, int x, int y, int width,
                        int height, int smallFontHeight, const lv_font_t* smallFont) {
    lv_obj_t* bar = lv_obj_create(parent);
    lv_obj_remove_style_all(bar);
    lv_obj_set_clickable(bar, false);
    lv_obj_set_scrollable(bar, false);
    lv_obj_set_pos(bar, x, y);
    lv_obj_set_size(bar, width, height);
    lv_obj_set_style_radius(bar, 0, LV_PART_MAIN);

    const lv_color_t color = swatchColor(item.color);
    lv_obj_set_style_bg_color(bar, color, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(bar, item.done ? OPA_TASK_DONE_BG : OPA_TASK_BG, LV_PART_MAIN);

    // Short colour stripe on the left.
    const int stripeHeight = std::max(6, height - 12);
    lv_obj_t* stripe = lv_obj_create(bar);
    lv_obj_remove_style_all(stripe);
    lv_obj_set_clickable(stripe, false);
    lv_obj_set_scrollable(stripe, false);
    lv_obj_set_pos(stripe, 4, (height - stripeHeight) / 2);
    lv_obj_set_size(stripe, 2, stripeHeight);
    lv_obj_set_style_radius(stripe, 0, LV_PART_MAIN);
    lv_obj_set_style_bg_color(stripe, color, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(stripe, OPA_FULL, LV_PART_MAIN);

    // Status ring: hollow while open, filled once completed.
    constexpr int RING_SIZE = 10;
    lv_obj_t* ring = lv_obj_create(bar);
    lv_obj_remove_style_all(ring);
    lv_obj_set_clickable(ring, false);
    lv_obj_set_scrollable(ring, false);
    lv_obj_set_pos(ring, 9, (height - RING_SIZE) / 2);
    lv_obj_set_size(ring, RING_SIZE, RING_SIZE);
    lv_obj_set_style_radius(ring, 0, LV_PART_MAIN);
    lv_obj_set_style_border_width(ring, 2, LV_PART_MAIN);
    lv_obj_set_style_border_color(ring, color, LV_PART_MAIN);
    lv_obj_set_style_border_opa(ring, OPA_FULL, LV_PART_MAIN);
    lv_obj_set_style_bg_color(ring, color, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(ring, item.done ? OPA_FULL : OPA_TRANSP, LV_PART_MAIN);

    addBarLabel(bar, item.title.c_str(), 23, width - 28, height, smallFontHeight, smallFont,
                context->surfaces.ink, item.done ? OPA_TASK_DONE_TEXT : OPA_FULL);
    return bar;
}

/** Notes are neutral: a quiet ink tint with a muted stripe and no palette hue. */
lv_obj_t* createNoteBar(RosePlannerContext* context, lv_obj_t* parent, const PlannerItem& item, int x, int y, int width,
                        int height, int smallFontHeight, const lv_font_t* smallFont) {
    lv_obj_t* bar = lv_obj_create(parent);
    lv_obj_remove_style_all(bar);
    lv_obj_set_clickable(bar, false);
    lv_obj_set_scrollable(bar, false);
    lv_obj_set_pos(bar, x, y);
    lv_obj_set_size(bar, width, height);
    lv_obj_set_style_radius(bar, 0, LV_PART_MAIN);
    lv_obj_set_style_bg_color(bar, context->surfaces.ink, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(bar, 26, LV_PART_MAIN);
    lv_obj_set_style_border_width(bar, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(bar, context->surfaces.ink, LV_PART_MAIN);
    lv_obj_set_style_border_opa(bar, 55, LV_PART_MAIN);

    const int stripeHeight = std::max(6, height - 12);
    lv_obj_t* stripe = lv_obj_create(bar);
    lv_obj_remove_style_all(stripe);
    lv_obj_set_clickable(stripe, false);
    lv_obj_set_scrollable(stripe, false);
    lv_obj_set_pos(stripe, 4, (height - stripeHeight) / 2);
    lv_obj_set_size(stripe, 2, stripeHeight);
    lv_obj_set_style_radius(stripe, 0, LV_PART_MAIN);
    lv_obj_set_style_bg_color(stripe, context->surfaces.ink, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(stripe, 165, LV_PART_MAIN);

    addBarLabel(bar, item.title.c_str(), 12, width - 17, height, smallFontHeight, smallFont,
                context->surfaces.ink, 235);
    return bar;
}

void addItemBar(RosePlannerContext* context, lv_obj_t* parent, const PlannerItem& item, int x, int y, int width,
                int height, int smallFontHeight, const lv_font_t* smallFont, bool dimmed) {
    lv_obj_t* bar = nullptr;
    switch (item.kind) {
        case PlannerItemKind::Event:
            bar = createEventBar(parent, item, x, y, width, height, smallFontHeight, smallFont);
            break;
        case PlannerItemKind::Task:
            bar = createTaskBar(context, parent, item, x, y, width, height, smallFontHeight, smallFont);
            break;
        case PlannerItemKind::Note:
            bar = createNoteBar(context, parent, item, x, y, width, height, smallFontHeight, smallFont);
            break;
    }
    if (bar != nullptr && dimmed) {
        lv_obj_set_style_opa(bar, OPA_DIM, LV_PART_MAIN);
    }
}

/**
 * Small square for an item in a Month or Week cell that overflowed its
 * titled-bar capacity (or is too small for bars): solid for events, tinted with
 * a coloured border for tasks (dimmer when done), neutral with a quiet outline
 * for notes. Tapping the cell opens Day view.
 */
lv_obj_t* createItemSquare(RosePlannerContext* context, lv_obj_t* parent, const PlannerItem& item, int x, int y,
                           int size, bool dimmed) {
    lv_obj_t* square = lv_obj_create(parent);
    lv_obj_remove_style_all(square);
    lv_obj_set_clickable(square, false);
    lv_obj_set_scrollable(square, false);
    lv_obj_set_pos(square, x, y);
    lv_obj_set_size(square, size, size);
    lv_obj_set_style_radius(square, 0, LV_PART_MAIN);

    const lv_color_t color = swatchColor(item.color);
    switch (item.kind) {
        case PlannerItemKind::Event:
            lv_obj_set_style_bg_color(square, color, LV_PART_MAIN);
            lv_obj_set_style_bg_opa(square, OPA_FULL, LV_PART_MAIN);
            break;
        case PlannerItemKind::Task:
            lv_obj_set_style_bg_color(square, color, LV_PART_MAIN);
            lv_obj_set_style_bg_opa(square, item.done ? OPA_TASK_DONE_BG : OPA_TASK_BG, LV_PART_MAIN);
            lv_obj_set_style_border_width(square, 2, LV_PART_MAIN);
            lv_obj_set_style_border_color(square, color, LV_PART_MAIN);
            lv_obj_set_style_border_opa(square, item.done ? OPA_TASK_DONE_TEXT : OPA_FULL, LV_PART_MAIN);
            break;
        case PlannerItemKind::Note:
            lv_obj_set_style_bg_color(square, context->surfaces.ink, LV_PART_MAIN);
            lv_obj_set_style_bg_opa(square, 26, LV_PART_MAIN);
            lv_obj_set_style_border_width(square, 1, LV_PART_MAIN);
            lv_obj_set_style_border_color(square, context->surfaces.ink, LV_PART_MAIN);
            lv_obj_set_style_border_opa(square, 90, LV_PART_MAIN);
            break;
    }
    if (dimmed) lv_obj_set_style_opa(square, OPA_DIM, LV_PART_MAIN);
    return square;
}

constexpr int SQUARE_SIZE = 9;
constexpr int SQUARE_GAP = 3;
constexpr int SQUARE_STEP = SQUARE_SIZE + SQUARE_GAP;
constexpr int SQUARE_LABEL_GAP = 6;
constexpr int SQUARE_EDGE_PAD = 6;
constexpr int SQUARE_BOTTOM_PAD = 4;

int labelRightEdge(lv_obj_t* cell, lv_obj_t* label) {
    // The label was just created; refresh its coordinates so the square row
    // starts right after the cell's day number / time label.
    lv_obj_update_layout(cell);
    return static_cast<int>(lv_obj_get_x(label) + lv_obj_get_width(label));
}

/**
 * Draws one square per item starting immediately to the right of the cell's
 * top-left label (day number in Month, four-hour slot in Week), wrapping onto
 * extra rows below if a cell is very busy.
 */
template <typename ItemAt>
void drawSquaresNextToLabel(RosePlannerContext* context, lv_obj_t* cell, lv_obj_t* label,
                            const board::Metrics& metrics, int itemCount, int topY, bool dimmed, ItemAt itemAt) {
    int firstX = labelRightEdge(cell, label) + SQUARE_LABEL_GAP;
    const int maxFirstX = std::max(0, metrics.cellWidth - SQUARE_EDGE_PAD - SQUARE_SIZE);
    if (firstX > maxFirstX) firstX = maxFirstX;
    int perRow = (metrics.cellWidth - firstX - SQUARE_EDGE_PAD + SQUARE_GAP) / SQUARE_STEP;
    if (perRow < 1) perRow = 1;
    int maxRows = (metrics.cellHeight - topY - SQUARE_BOTTOM_PAD + SQUARE_GAP) / SQUARE_STEP;
    if (maxRows < 1) maxRows = 1;
    const int squares = std::min(itemCount, perRow * maxRows);
    int squareIndex = 0;
    for (int row = 0; row < maxRows && squareIndex < squares; ++row) {
        const int inRow = std::min(perRow, squares - squareIndex);
        for (int column = 0; column < inRow; ++column) {
            const int x = firstX + column * SQUARE_STEP;
            const int y = topY + row * SQUARE_STEP;
            createItemSquare(context, cell, itemAt(squareIndex), x, y, SQUARE_SIZE, dimmed);
            ++squareIndex;
        }
    }
}

/** Compact watch cell markers: up to four 7 px squares along the bottom edge. */
void drawWatchItemSquares(RosePlannerContext* context, lv_obj_t* cell, const std::vector<const PlannerItem*>& items,
                          int cellWidth, int cellHeight, bool dimmed) {
    if (items.empty()) return;
    constexpr int SIZE = 7;
    constexpr int GAP = 2;
    const int x0 = board::DAY_LABEL_X + board::DAY_LABEL_PAD_X;
    const int available = std::max(SIZE, cellWidth - 2 * x0);
    const int perRow = std::max(1, (available + GAP) / (SIZE + GAP));
    const int topY = std::max(board::DAY_LABEL_Y + board::dayRowHeight(static_cast<int>(lvgl_get_text_font_height(FONT_SIZE_SMALL))),
                              cellHeight - 4 - SIZE);
    const int count = std::min(static_cast<int>(items.size()), perRow);
    for (int index = 0; index < count; ++index) {
        createItemSquare(context, cell, *items[static_cast<size_t>(index)], x0 + index * (SIZE + GAP), topY, SIZE,
                         dimmed);
    }
}

void populateMonthCell(RosePlannerContext* context, int index, const board::Metrics& metrics, int smallFontHeight,
                       const lv_font_t* smallFont) {
    lv_obj_t* cell = context->cells[index];
    if (cell == nullptr) return;
    lv_obj_clean(cell);

    const PlannerDate date = context->cellDates[index];
    const bool inMonth = date.year == context->shownYear && date.month == context->shownMonth;
    const bool isToday = inMonth && date == context->today;

    char dayText[16] {};
    snprintf(dayText, sizeof(dayText), "%d", date.day);

    lv_obj_t* dayLabel = lv_label_create(cell);
    lv_label_set_text(dayLabel, dayText);
    lv_obj_set_style_text_font(dayLabel, smallFont, LV_PART_MAIN);
    lv_obj_set_style_pad_left(dayLabel, board::DAY_LABEL_PAD_X, LV_PART_MAIN);
    lv_obj_set_style_pad_right(dayLabel, board::DAY_LABEL_PAD_X, LV_PART_MAIN);
    lv_obj_set_style_pad_top(dayLabel, board::DAY_LABEL_PAD_Y, LV_PART_MAIN);
    lv_obj_set_style_pad_bottom(dayLabel, board::DAY_LABEL_PAD_Y, LV_PART_MAIN);
    lv_obj_set_style_radius(dayLabel, 0, LV_PART_MAIN);
    lv_obj_set_pos(dayLabel, board::DAY_LABEL_X, board::DAY_LABEL_Y);

    if (isToday) {
        lv_obj_set_style_bg_color(dayLabel, context->surfaces.primary, LV_PART_MAIN);
        lv_obj_set_style_bg_opa(dayLabel, OPA_FULL, LV_PART_MAIN);
        lv_obj_set_style_text_color(dayLabel, inkOn(context->surfaces.primary), LV_PART_MAIN);
        lv_obj_set_style_text_opa(dayLabel, OPA_FULL, LV_PART_MAIN);
    } else {
        lv_obj_set_style_text_color(dayLabel, context->surfaces.ink, LV_PART_MAIN);
        lv_obj_set_style_text_opa(dayLabel, inMonth ? OPA_FULL : OPA_OUTSIDE_DAY, LV_PART_MAIN);
    }

    std::vector<const PlannerItem*> items;
    for (const PlannerItem& item : itemsForDate(context, date)) {
        if (isCalendarVisible(context, item.calendarId)) items.push_back(&item);
    }
    const int itemCount = static_cast<int>(items.size());
    if (context->watchMode) {
        drawWatchItemSquares(context, cell, items, metrics.cellWidth, metrics.cellHeight, !inMonth);
        return;
    }
    const int barWidth = metrics.cellWidth - 2 * board::CELL_PAD_X;
    const int barHeight = board::barHeight(smallFontHeight);
    const bool canDrawBars = barWidth > 24 && barHeight > 0;
    const int capacity = canDrawBars ? std::min(itemCount, metrics.maxBars) : 0;
    // Once a day holds more items than fit as titled bars, the whole cell
    // switches to squares: no bars, every item becomes a square instead of a
    // "+N" count. Days that fit keep their titled bars. The squares start just
    // after the day number at the top-left of the cell.
    const bool squaresOnly = board::cellUsesSquares(itemCount, capacity);
    const int visible = squaresOnly ? 0 : capacity;

    if (squaresOnly) {
        const int topY = board::DAY_LABEL_Y + (board::dayRowHeight(smallFontHeight) - SQUARE_SIZE) / 2;
        drawSquaresNextToLabel(context, cell, dayLabel, metrics, itemCount, topY, !inMonth,
                               [&items](int itemIndex) -> const PlannerItem& {
                                   return *items[static_cast<size_t>(itemIndex)];
                               });
    }

    const int firstY = board::firstBarY(smallFontHeight);
    for (int barIndex = 0; barIndex < visible; ++barIndex) {
        const PlannerItem& item = *items[static_cast<size_t>(barIndex)];
        const int x = board::CELL_PAD_X;
        const int y = firstY + barIndex * (barHeight + board::BAR_GAP);
        addItemBar(context, cell, item, x, y, barWidth, barHeight, smallFontHeight, smallFont, !inMonth);
    }
}

void populateWeekCell(RosePlannerContext* context, int index, const board::Metrics& metrics, int smallFontHeight,
                      const lv_font_t* smallFont, int nowMinutes) {
    lv_obj_t* cell = context->cells[index];
    if (cell == nullptr) return;
    lv_obj_clean(cell);

    const int slot = index / board::COLUMNS;
    const PlannerDate date = context->cellDates[index];
    const bool isNowCell = date == context->today && slot == board::weekSlotForMinutes(nowMinutes);

    // Each box is labelled with its four-hour range instead of a day number;
    // the weekday and date already sit in the column header.
    lv_obj_t* slotLabel = lv_label_create(cell);
    char slotText[16] {};
    if (context->watchMode) {
        // A two-digit slot start fits a watch cell; the full 4-hour range does
        // not. Keep the squares at the bottom, slot label at the top-left.
        snprintf(slotText, sizeof(slotText), "%02d", slot * 4);
        lv_obj_set_style_pad_hor(slotLabel, 3, LV_PART_MAIN);
        lv_obj_set_style_radius(slotLabel, 0, LV_PART_MAIN);
        lv_obj_set_pos(slotLabel, board::DAY_LABEL_X + 1, board::DAY_LABEL_Y);
    } else {
        snprintf(slotText, sizeof(slotText), "%s", board::weekSlotLabel(slot));
        lv_obj_set_pos(slotLabel, board::DAY_LABEL_X + board::DAY_LABEL_PAD_X,
                       board::DAY_LABEL_Y + board::DAY_LABEL_PAD_Y);
    }
    lv_label_set_text(slotLabel, slotText);
    lv_obj_set_style_text_font(slotLabel, smallFont, LV_PART_MAIN);
    lv_obj_set_style_text_color(slotLabel, context->surfaces.ink, LV_PART_MAIN);
    lv_obj_set_style_text_opa(slotLabel, OPA_WEEK_ROW_LABEL, LV_PART_MAIN);

    if (isNowCell && context->watchMode) {
        // The outline plus a primary-filled slot label marks the current
        // four-hour block without a 76 px HH:00 badge that cannot fit.
        lv_obj_set_style_border_width(cell, 2, LV_PART_MAIN);
        lv_obj_set_style_border_color(cell, context->surfaces.primary, LV_PART_MAIN);
        lv_obj_set_style_border_opa(cell, OPA_FULL, LV_PART_MAIN);
        lv_obj_set_style_bg_color(slotLabel, context->surfaces.primary, LV_PART_MAIN);
        lv_obj_set_style_bg_opa(slotLabel, OPA_FULL, LV_PART_MAIN);
        lv_obj_set_style_text_color(slotLabel, inkOn(context->surfaces.primary), LV_PART_MAIN);
        lv_obj_set_style_text_opa(slotLabel, OPA_FULL, LV_PART_MAIN);
    } else if (isNowCell) {
        // Week view marks today's current four-hour block: primary outline and
        // a compact current-hour badge in the top-right corner of the cell.
        constexpr int NOW_BADGE_W = 76;
        constexpr int NOW_BADGE_PAD = 5;
        const int hour = board::weekHourForMinutes(nowMinutes);
        char nowText[16] {};
        snprintf(nowText, sizeof(nowText), "%02d:00", hour);
        lv_obj_set_style_border_width(cell, 2, LV_PART_MAIN);
        lv_obj_set_style_border_color(cell, context->surfaces.primary, LV_PART_MAIN);
        lv_obj_set_style_border_opa(cell, OPA_FULL, LV_PART_MAIN);
        lv_obj_update_layout(cell);
        int badgeHeight = lv_obj_get_height(slotLabel);
        if (badgeHeight <= 0) badgeHeight = smallFontHeight;
        lv_obj_t* badge = lv_obj_create(cell);
        lv_obj_remove_style_all(badge);
        lv_obj_set_clickable(badge, false);
        lv_obj_set_scrollable(badge, false);
        lv_obj_set_pos(badge, metrics.cellWidth - 6 - NOW_BADGE_W,
                       board::DAY_LABEL_Y + board::DAY_LABEL_PAD_Y);
        lv_obj_set_size(badge, NOW_BADGE_W, badgeHeight);
        lv_obj_set_style_radius(badge, 0, LV_PART_MAIN);
        lv_obj_set_style_bg_color(badge, context->surfaces.primary, LV_PART_MAIN);
        lv_obj_set_style_bg_opa(badge, OPA_FULL, LV_PART_MAIN);
        lv_obj_t* nowLabel = lv_label_create(badge);
        lv_label_set_text(nowLabel, nowText);
        lv_obj_set_style_text_font(nowLabel, smallFont, LV_PART_MAIN);
        lv_obj_set_style_text_color(nowLabel, inkOn(context->surfaces.primary), LV_PART_MAIN);
        lv_obj_set_style_text_opa(nowLabel, OPA_FULL, LV_PART_MAIN);
        lv_obj_set_style_pad_hor(nowLabel, NOW_BADGE_PAD, LV_PART_MAIN);
        lv_obj_center(nowLabel);
    }

    const std::vector<PlannerItem> items = weekSlotItems(context, date, slot);
    if (items.empty()) return;

    if (context->watchMode) {
        std::vector<const PlannerItem*> pointers;
        pointers.reserve(items.size());
        for (const PlannerItem& item : items) pointers.push_back(&item);
        drawWatchItemSquares(context, cell, pointers, metrics.cellWidth, metrics.cellHeight, false);
        return;
    }

    const int itemCount = static_cast<int>(items.size());
    const int barWidth = metrics.cellWidth - 2 * board::CELL_PAD_X;
    const int barHeight = board::barHeight(smallFontHeight);
    const bool canDrawBars = barWidth > 24 && barHeight > 0;
    const int capacity = canDrawBars ? std::min(itemCount, metrics.maxBars) : 0;
    // Mirrors Month view: a block whose items fit keeps its titled bars; once
    // it overflows, every item in the block becomes a square next to the slot
    // label at the top-left of the cell.
    const bool squaresOnly = board::cellUsesSquares(itemCount, capacity);
    if (squaresOnly) {
        const int labelTop = board::DAY_LABEL_Y + board::DAY_LABEL_PAD_Y;
        // The current-hour badge occupies the top-right corner, so squares in
        // that one cell start below the label row rather than beside it.
        const int topY = isNowCell ? std::max(labelTop + (smallFontHeight - SQUARE_SIZE) / 2,
                                              board::firstBarY(smallFontHeight))
                                   : labelTop + (smallFontHeight - SQUARE_SIZE) / 2;
        drawSquaresNextToLabel(context, cell, slotLabel, metrics, itemCount, topY, false,
                               [&items](int itemIndex) -> const PlannerItem& {
                                   return items[static_cast<size_t>(itemIndex)];
                               });
        return;
    }

    const int firstY = board::firstBarY(smallFontHeight);
    for (int barIndex = 0; barIndex < capacity; ++barIndex) {
        const int x = board::CELL_PAD_X;
        const int y = firstY + barIndex * (barHeight + board::BAR_GAP);
        addItemBar(context, cell, items[static_cast<size_t>(barIndex)], x, y, barWidth, barHeight, smallFontHeight,
                   smallFont, false);
    }
}

void populateBoard(RosePlannerContext* context) {
    if (context->board == nullptr) return;
    const int32_t width = lv_obj_get_width(context->board);
    const int32_t height = lv_obj_get_height(context->board);
    if (width <= 0 || height <= 0) return;

    const int smallFontHeight = static_cast<int>(lvgl_get_text_font_height(FONT_SIZE_SMALL));
    const lv_font_t* smallFont = lvgl_get_text_font(FONT_SIZE_SMALL);
    const board::Metrics metrics = board::computeMetrics(width, height, smallFontHeight);
    const bool week = context->view == PlannerView::Week;
    const int nowMinutes = minutesSinceMidnightLocal();
    if (week) context->weekNowHour = board::weekHourForMinutes(nowMinutes);

    if (week) {
        const PlannerDate start = weekStartFor(context->selected);
        for (int index = 0; index < board::CELL_COUNT; ++index) {
            context->cellDates[index] = addDays(start, index % board::COLUMNS);
        }
    } else {
        const PlannerDate start = monthGridStart({context->shownYear, context->shownMonth, 1});
        for (int index = 0; index < board::CELL_COUNT; ++index) {
            context->cellDates[index] = addDays(start, index);
        }
    }

    layoutHeader(context, metrics);

    for (int index = 0; index < board::CELL_COUNT; ++index) {
        lv_obj_t* cell = context->cells[index];
        if (cell == nullptr) continue;
        const int row = index / board::COLUMNS;
        const int column = index % board::COLUMNS;
        const PlannerDate date = context->cellDates[index];

        lv_obj_set_pos(cell, board::cellX(metrics, column), board::cellY(metrics, row));
        lv_obj_set_size(cell, metrics.cellWidth, metrics.cellHeight);
        applyCellState(context, cell, column, date == context->selected);

        if (week) {
            populateWeekCell(context, index, metrics, smallFontHeight, smallFont, nowMinutes);
        } else {
            populateMonthCell(context, index, metrics, smallFontHeight, smallFont);
        }
    }
}

// ---------------------------------------------------------------------------
// Day view building blocks
// ---------------------------------------------------------------------------

lv_obj_t* createDayBox(lv_obj_t* parent, int x, int y, int w, int h) {
    lv_obj_t* obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_set_clickable(obj, false);
    lv_obj_set_scrollable(obj, false);
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_size(obj, w, h);
    return obj;
}

lv_obj_t* createDayLabel(lv_obj_t* parent, const char* text, int x, int y, int w, int h, const lv_font_t* font,
                         lv_color_t color, lv_opa_t opa) {
    lv_obj_t* label = lv_label_create(parent);
    lv_label_set_text(label, text);
    lv_obj_set_pos(label, x, y);
    if (w > 0) lv_obj_set_width(label, w);
    if (h > 0) lv_obj_set_height(label, h);
    lv_obj_set_style_text_font(label, font, LV_PART_MAIN);
    lv_obj_set_style_text_color(label, color, LV_PART_MAIN);
    lv_obj_set_style_text_opa(label, opa, LV_PART_MAIN);
    return label;
}

lv_obj_t* createDayButton(lv_obj_t* parent, const char* text, int x, int y, int w, int h, lv_color_t bg,
                          lv_color_t fg, lv_color_t borderColor, lv_opa_t borderOpa, const lv_font_t* font,
                          lv_event_cb_t callback, RosePlannerContext* context) {
    lv_obj_t* button = createDayBox(parent, x, y, w, h);
    lv_obj_set_clickable(button, true);
    lv_obj_set_style_radius(button, 0, LV_PART_MAIN);
    lv_obj_set_style_bg_color(button, bg, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(button, OPA_FULL, LV_PART_MAIN);
    if (borderOpa > 0) {
        lv_obj_set_style_border_width(button, 1, LV_PART_MAIN);
        lv_obj_set_style_border_color(button, borderColor, LV_PART_MAIN);
        lv_obj_set_style_border_opa(button, borderOpa, LV_PART_MAIN);
    }
    lv_obj_t* label = lv_label_create(button);
    lv_label_set_text(label, text);
    lv_obj_set_style_text_font(label, font, LV_PART_MAIN);
    lv_obj_set_style_text_color(label, fg, LV_PART_MAIN);
    lv_obj_center(label);
    lv_obj_add_event_cb(button, callback, LV_EVENT_CLICKED, context);
    return button;
}

lv_obj_t* createDayTextArea(RosePlannerContext* context, lv_obj_t* parent, int x, int y, int w, int h, bool oneLine,
                            const char* placeholder, uint32_t maxLength) {
    lv_obj_t* area = lv_textarea_create(parent);
    lv_textarea_set_one_line(area, oneLine);
    lv_textarea_set_max_length(area, maxLength);
    lv_textarea_set_placeholder_text(area, placeholder);
    lv_obj_set_pos(area, x, y);
    lv_obj_set_size(area, w, h);
    lv_obj_set_style_bg_color(area, context->surfaces.weekdayCell, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(area, OPA_FULL, LV_PART_MAIN);
    lv_obj_set_style_border_width(area, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(area, context->surfaces.ink, LV_PART_MAIN);
    lv_obj_set_style_border_opa(area, 60, LV_PART_MAIN);
    lv_obj_set_style_radius(area, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_left(area, 10, LV_PART_MAIN);
    lv_obj_set_style_pad_right(area, 10, LV_PART_MAIN);
    lv_obj_set_style_pad_top(area, oneLine ? 2 : 8, LV_PART_MAIN);
    lv_obj_set_style_pad_bottom(area, oneLine ? 0 : 8, LV_PART_MAIN);
    lv_obj_set_style_text_font(area, lvgl_get_text_font(FONT_SIZE_DEFAULT), LV_PART_MAIN);
    lv_obj_set_style_text_color(area, context->surfaces.ink, LV_PART_MAIN);
    lv_obj_set_style_text_opa(area, OPA_FULL, LV_PART_MAIN);
    lv_obj_set_style_text_color(area, context->surfaces.ink, LV_PART_TEXTAREA_PLACEHOLDER);
    lv_obj_set_style_text_opa(area, 115, LV_PART_TEXTAREA_PLACEHOLDER);
    lv_obj_set_style_border_width(area, 2, FOCUSED_SELECTOR);
    lv_obj_set_style_border_color(area, context->surfaces.primary, FOCUSED_SELECTOR);
    lv_obj_set_style_border_opa(area, OPA_FULL, FOCUSED_SELECTOR);
    lv_obj_set_scrollbar_mode(area, LV_SCROLLBAR_MODE_AUTO);
    return area;
}

void closeQuickAddDialog(RosePlannerContext* context) {
    if (context->quickAddScrim != nullptr) {
        releaseKeyboard();
        lv_obj_delete(context->quickAddScrim);
    }
    context->quickAddScrim = nullptr;
    context->quickAddDialogInput = nullptr;
}

// ---------------------------------------------------------------------------
// Sync status dialog (shared by Tab5 and watch, built on lv_layer_top)
// ---------------------------------------------------------------------------

std::string syncDialogStatusText(const RosePlannerContext* context) {
    return context->syncStatus.empty() ? "No sync status yet" : context->syncStatus;
}

void closeSyncDialog(RosePlannerContext* context) {
    if (context == nullptr) return;
    if (context->syncDialogScrim != nullptr) {
        lv_obj_delete(context->syncDialogScrim);
    }
    context->syncDialogScrim = nullptr;
    context->syncDialogStatusLabel = nullptr;
    context->syncDialogSyncButton = nullptr;
}

void updateSyncDialog(RosePlannerContext* context) {
    if (context == nullptr || context->syncDialogScrim == nullptr) return;
    if (context->syncDialogStatusLabel != nullptr) {
        lv_label_set_text(context->syncDialogStatusLabel, syncDialogStatusText(context).c_str());
    }
    if (context->syncDialogSyncButton != nullptr) {
        lv_obj_t* label = lv_obj_get_child(context->syncDialogSyncButton, 0);
        if (label != nullptr) lv_label_set_text(label, context->caldavBusy ? "Syncing..." : "Sync now");
    }
}

void onSyncDialogScrimClicked(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    if (context == nullptr) return;
    if (lv_tick_elaps(context->syncDialogOpenedAt) < 180) return;
    closeSyncDialog(context);
}

void onSyncDialogCloseClicked(lv_event_t* event) {
    closeSyncDialog(static_cast<RosePlannerContext*>(lv_event_get_user_data(event)));
}

void onSyncDialogSyncClicked(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    if (context == nullptr) return;
    if (!context->caldavBusy) {
        startCaldavSync(context);
        scheduleCalendarsRefresh(context);
    }
    updateSyncDialog(context);
}

void openSyncDialog(RosePlannerContext* context) {
    if (context == nullptr) return;
    if (context->watchMode) {
        openWatchSyncDialog(context);
        return;
    }
    if (context->syncDialogScrim != nullptr) {
        updateSyncDialog(context);
        return;
    }
    closeViewMenu(context);
    closeQuickAddDialog(context);

    const lv_font_t* smallFont = lvgl_get_text_font(FONT_SIZE_SMALL);
    const lv_font_t* defaultFont = lvgl_get_text_font(FONT_SIZE_DEFAULT);
    const lv_color_t ink = context->surfaces.ink;
    const lv_color_t primary = context->surfaces.primary;

    // Center in the app's window content area: under SDK 0.12 (PR 905) a
    // window can be smaller than the display and can move or resize.
    lv_area_t area {};
    lv_obj_t* root = context->board != nullptr ? lv_obj_get_parent(context->board) : nullptr;
    if (root != nullptr) {
        lv_obj_get_coords(root, &area);
    } else {
        area.x1 = 0;
        area.y1 = 0;
        area.x2 = lv_display_get_horizontal_resolution(nullptr) - 1;
        area.y2 = lv_display_get_vertical_resolution(nullptr) - 1;
    }
    const int areaW = static_cast<int>(area.x2 - area.x1 + 1);
    const int areaH = static_cast<int>(area.y2 - area.y1 + 1);
    const int cardW = std::min(560, areaW - 48);
    const int cardH = 224;
    const int cardX = static_cast<int>(area.x1) + (areaW - cardW) / 2;
    int cardY = static_cast<int>(area.y1) + (areaH - cardH) / 2;
    if (cardY + cardH > area.y2 - 8 + 1) cardY = std::max<int32_t>(area.y1 + 8, area.y2 - 8 - cardH + 1);

    lv_obj_t* scrim = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(scrim);
    lv_obj_set_pos(scrim, 0, 0);
    lv_obj_set_size(scrim, LV_PCT(100), LV_PCT(100));
    lv_obj_set_clickable(scrim, true);
    lv_obj_set_scrollable(scrim, false);
    lv_obj_set_style_bg_color(scrim, lv_color_black(), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(scrim, 64, LV_PART_MAIN);
    lv_obj_add_event_cb(scrim, onSyncDialogScrimClicked, LV_EVENT_CLICKED, context);
    context->syncDialogScrim = scrim;
    context->syncDialogOpenedAt = lv_tick_get();

    lv_obj_t* card = lv_obj_create(scrim);
    lv_obj_remove_style_all(card);
    lv_obj_set_clickable(card, true);
    lv_obj_set_scrollable(card, false);
    lv_obj_set_pos(card, cardX, cardY);
    lv_obj_set_size(card, cardW, cardH);
    lv_obj_set_style_radius(card, 0, LV_PART_MAIN);
    lv_obj_set_style_bg_color(card, context->surfaces.weekdayCell, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(card, OPA_FULL, LV_PART_MAIN);
    lv_obj_set_style_border_width(card, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(card, ink, LV_PART_MAIN);
    lv_obj_set_style_border_opa(card, 40, LV_PART_MAIN);
    lv_obj_set_style_shadow_width(card, 28, LV_PART_MAIN);
    lv_obj_set_style_shadow_offset_y(card, 8, LV_PART_MAIN);
    lv_obj_set_style_shadow_color(card, lv_color_black(), LV_PART_MAIN);
    lv_obj_set_style_shadow_opa(card, 140, LV_PART_MAIN);

    createDayLabel(card, "Sync status", 20, 14, 0, 0, defaultFont, ink, OPA_FULL);

    lv_obj_t* statusBox = createDayBox(card, 20, 56, cardW - 40, 100);
    lv_obj_set_style_bg_color(statusBox, context->surfaces.nightCell, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(statusBox, OPA_FULL, LV_PART_MAIN);
    lv_obj_set_style_border_width(statusBox, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(statusBox, ink, LV_PART_MAIN);
    lv_obj_set_style_border_opa(statusBox, 45, LV_PART_MAIN);
    lv_obj_set_scrollable(statusBox, true);
    lv_obj_set_scroll_dir(statusBox, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(statusBox, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_t* statusLabel = createDayLabel(statusBox, syncDialogStatusText(context).c_str(), 10, 10,
                                           cardW - 40 - 28, 0, smallFont, ink, OPA_FULL);
    lv_label_set_long_mode(statusLabel, LV_LABEL_LONG_MODE_WRAP);
    context->syncDialogStatusLabel = statusLabel;

    constexpr int SYNC_W = 132;
    constexpr int CLOSE_W = 100;
    constexpr int BTN_H = 44;
    const int buttonY = cardH - 16 - BTN_H;
    const int syncX = cardW - 20 - SYNC_W;
    context->syncDialogSyncButton =
        createDayButton(card, context->caldavBusy ? "Syncing..." : "Sync now", syncX, buttonY, SYNC_W, BTN_H, primary,
                        inkOn(primary), ink, 0, defaultFont, onSyncDialogSyncClicked, context);
    createDayButton(card, "Close", syncX - 8 - CLOSE_W, buttonY, CLOSE_W, BTN_H, context->surfaces.nightCell, ink, ink,
                    55, defaultFont, onSyncDialogCloseClicked, context);
}

void onQuickAddScrimClicked(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    if (lv_tick_elaps(context->quickAddOpenedAt) < 180) return;
    closeQuickAddDialog(context);
    refreshAll(context);
}

void onQuickAddDialogCancel(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    closeQuickAddDialog(context);
    refreshAll(context);
}

void openQuickAddDialog(RosePlannerContext* context) {
    if (context->watchMode) {
        openWatchQuickAddDialog(context);
        return;
    }
    if (context->quickAddScrim != nullptr) return;
    closeViewMenu(context);

    const lv_font_t* smallFont = lvgl_get_text_font(FONT_SIZE_SMALL);
    const lv_font_t* defaultFont = lvgl_get_text_font(FONT_SIZE_DEFAULT);
    const lv_color_t ink = context->surfaces.ink;
    const lv_color_t primary = context->surfaces.primary;

    // Center in the app's window content area: under SDK 0.12 (PR 905) a
    // window can be smaller than the display and can move or resize.
    lv_area_t area {};
    lv_obj_t* root = context->board != nullptr ? lv_obj_get_parent(context->board) : nullptr;
    if (root != nullptr) {
        lv_obj_get_coords(root, &area);
    } else {
        area.x1 = 0;
        area.y1 = 0;
        area.x2 = lv_display_get_horizontal_resolution(nullptr) - 1;
        area.y2 = lv_display_get_vertical_resolution(nullptr) - 1;
    }
    const int areaW = static_cast<int>(area.x2 - area.x1 + 1);
    const int areaH = static_cast<int>(area.y2 - area.y1 + 1);
    const int cardW = std::min(700, areaW - 48);
    const int cardH = 208;
    const int cardX = static_cast<int>(area.x1) + (areaW - cardW) / 2;
    int cardY = static_cast<int>(area.y1) + std::max(8, (areaH - cardH) / 2 - 80);
    if (cardY + cardH > area.y2 - 8 + 1) cardY = std::max<int32_t>(area.y1 + 8, area.y2 - 8 - cardH + 1);

    lv_obj_t* scrim = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(scrim);
    lv_obj_set_pos(scrim, 0, 0);
    lv_obj_set_size(scrim, LV_PCT(100), LV_PCT(100));
    lv_obj_set_clickable(scrim, true);
    lv_obj_set_scrollable(scrim, false);
    lv_obj_set_style_bg_color(scrim, lv_color_black(), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(scrim, 64, LV_PART_MAIN);
    lv_obj_add_event_cb(scrim, onQuickAddScrimClicked, LV_EVENT_CLICKED, context);
    context->quickAddScrim = scrim;
    context->quickAddOpenedAt = lv_tick_get();

    lv_obj_t* card = lv_obj_create(scrim);
    lv_obj_remove_style_all(card);
    lv_obj_set_clickable(card, true);
    lv_obj_set_scrollable(card, false);
    lv_obj_set_pos(card, cardX, cardY);
    lv_obj_set_size(card, cardW, cardH);
    lv_obj_set_style_radius(card, 0, LV_PART_MAIN);
    lv_obj_set_style_bg_color(card, context->surfaces.weekdayCell, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(card, OPA_FULL, LV_PART_MAIN);
    lv_obj_set_style_border_width(card, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(card, ink, LV_PART_MAIN);
    lv_obj_set_style_border_opa(card, 40, LV_PART_MAIN);
    lv_obj_set_style_shadow_width(card, 28, LV_PART_MAIN);
    lv_obj_set_style_shadow_offset_y(card, 8, LV_PART_MAIN);
    lv_obj_set_style_shadow_color(card, lv_color_black(), LV_PART_MAIN);
    lv_obj_set_style_shadow_opa(card, 140, LV_PART_MAIN);

    createDayLabel(card, "Quick add", 20, 14, 0, 0, defaultFont, ink, OPA_FULL);
    const std::string dateText = dayTitle(context->selected);
    lv_obj_t* dateLabel = createDayLabel(card, dateText.c_str(), 0, 0, 0, 0, smallFont, ink, 185);
    lv_obj_align(dateLabel, LV_ALIGN_TOP_RIGHT, -20, 20);
    createDayLabel(card, "/event /todo /note /today /week /day /calendars /options /sync", 20, 48, cardW - 40, 0,
                   smallFont, ink, 160);

    context->quickAddDialogInput = createDayTextArea(context, card, 20, 76, cardW - 40, 46, true,
                                                     "Lunch with Sam Friday 1pm or /todo pay rent", 160);
    constexpr int ADD_W = 112;
    constexpr int CANCEL_W = 100;
    constexpr int BTN_H = 42;
    const int buttonY = cardH - 18 - BTN_H;
    const int addX = cardW - 20 - ADD_W;
    createDayButton(card, "Add", addX, buttonY, ADD_W, BTN_H, primary, inkOn(primary), ink, 0, defaultFont,
                    onQuickAddDialogSubmit, context);
    createDayButton(card, "Cancel", addX - 8 - CANCEL_W, buttonY, CANCEL_W, BTN_H, context->surfaces.nightCell, ink,
                    ink, 55, defaultFont, onQuickAddDialogCancel, context);

    // Open the on-screen keyboard straight away on the quick-add field.
    if (lvgl_software_keyboard_is_enabled()) {
        LvglSoftwareKeyboard* keyboard = lvgl_software_keyboard_get_last();
        if (keyboard != nullptr && keyboard->object != nullptr) {
            lvgl_keyboard_add_textarea(keyboard, context->quickAddDialogInput);
            lvgl_software_keyboard_show(keyboard, context->quickAddDialogInput);
        }
    }
}

void onQuickAddShortcut(lv_event_t* event) {
    openQuickAddDialog(static_cast<RosePlannerContext*>(lv_event_get_user_data(event)));
}

void addItemFromQuickAdd(RosePlannerContext* context, const QuickAddResult& result, const PlannerDate& target) {
    std::vector<PlannerItem>& targetItems = itemsForDate(context, target);
    PlannerItem item = result.item;
    item.calendarId = targetCalendarForNewItems(context);
    item.id = allocateItemId(context);
    item.created = nowSeconds();
    item.modified = item.created;
    item.dirty = isRemoteCalendar(context, item.calendarId);
    targetItems.push_back(item);
    normalizeOrder(targetItems);
    persistItems(context);
}

void applyQuickAddResult(RosePlannerContext* context, const QuickAddResult& result, bool fromDialog) {
    const PlannerDate target = result.hasDate ? result.date : context->selected;
    addItemFromQuickAdd(context, result, target);
    if (fromDialog) {
        closeQuickAddDialog(context);
        if (target != context->selected) {
            context->selected = target;
            context->shownYear = target.year;
            context->shownMonth = target.month;
        }
        refreshAll(context);
        return;
    }
    if (target != context->selected) {
        // The phrase named another day: follow it so the new item is visible.
        moveSelectedTo(context, target);
    } else {
        requestDayRefresh(context);
    }
}

/**
 * Runs an app-level "/" quick action from either quick-add field. Returns true
 * whenever the text started with '/', so the caller leaves it alone.
 */
bool runQuickCommand(RosePlannerContext* context, const std::string& text, bool fromDialog) {
    const QuickCommandResult command = parseQuickCommand(text);
    if (!command.isCommand) return false;
    if (!command.valid) return true;
    switch (command.command) {
        case QuickCommand::None:
            return true;
        case QuickCommand::Event:
        case QuickCommand::Todo:
        case QuickCommand::Note: {
            if (command.argument.empty()) return true;
            const QuickAddResult result = parseQuickAdd(text, context->today, context->selected);
            if (result.valid) applyQuickAddResult(context, result, fromDialog);
            return true;
        }
        case QuickCommand::Today:
            if (fromDialog) closeQuickAddDialog(context);
            context->today = todayLocal();
            moveSelectedTo(context, context->today);
            return true;
        case QuickCommand::Month:
        case QuickCommand::Week:
        case QuickCommand::Day:
        case QuickCommand::Calendars:
        case QuickCommand::Options: {
            if (fromDialog) closeQuickAddDialog(context);
            PlannerView view = PlannerView::Month;
            if (command.command == QuickCommand::Week) view = PlannerView::Week;
            else if (command.command == QuickCommand::Day) view = PlannerView::Day;
            else if (command.command == QuickCommand::Calendars) view = PlannerView::Calendars;
            else if (command.command == QuickCommand::Options) view = PlannerView::Options;
            setView(context, view);
            return true;
        }
        case QuickCommand::Sync:
            if (fromDialog) closeQuickAddDialog(context);
            setView(context, PlannerView::Calendars);
            startCaldavSync(context);
            return true;
    }
    return true;
}

void onQuickAddDialogSubmit(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    if (context->quickAddDialogInput == nullptr) return;
    const std::string text = lv_textarea_get_text(context->quickAddDialogInput);
    if (runQuickCommand(context, text, true)) return;
    const QuickAddResult result = parseQuickAdd(text, context->today, context->selected);
    if (!result.valid) return;
    applyQuickAddResult(context, result, true);
}

void addFieldLabel(lv_obj_t* form, const char* text, int y, lv_color_t ink) {
    lv_obj_t* label = lv_label_create(form);
    lv_label_set_text(label, text);
    lv_obj_set_style_text_font(label, lvgl_get_text_font(FONT_SIZE_SMALL), LV_PART_MAIN);
    lv_obj_set_style_text_color(label, ink, LV_PART_MAIN);
    lv_obj_set_style_text_opa(label, 185, LV_PART_MAIN);
    lv_obj_set_pos(label, 2, y);
}

/** One colored dot + title chip inside a two-hour panel. */
void createPanelChip(RosePlannerContext* context, lv_obj_t* panel, const PlannerItem& item, int x, int y, int w, int h,
                     const lv_font_t* smallFont, int smallFontHeight) {
    lv_obj_t* chip = createDayBox(panel, x, y, w, h);
    lv_obj_set_style_radius(chip, 0, LV_PART_MAIN);
    const lv_color_t color = swatchColor(item.color);

    if (item.kind == PlannerItemKind::Event) {
        lv_obj_set_style_bg_color(chip, color, LV_PART_MAIN);
        lv_obj_set_style_bg_opa(chip, OPA_FULL, LV_PART_MAIN);
        addBarLabel(chip, item.title.c_str(), 6, w - 10, h, smallFontHeight, smallFont, inkOn(color), OPA_FULL);
    } else {
        lv_obj_set_style_bg_color(chip, color, LV_PART_MAIN);
        lv_obj_set_style_bg_opa(chip, item.done ? OPA_TASK_DONE_BG : OPA_TASK_BG, LV_PART_MAIN);
        lv_obj_t* dot = createDayBox(chip, 6, (h - 8) / 2, 8, 8);
        lv_obj_set_style_radius(dot, 0, LV_PART_MAIN);
        lv_obj_set_style_bg_color(dot, color, LV_PART_MAIN);
        lv_obj_set_style_bg_opa(dot, item.done ? OPA_TASK_DONE_TEXT : OPA_FULL, LV_PART_MAIN);
        addBarLabel(chip, item.title.c_str(), 19, w - 24, h, smallFontHeight, smallFont, context->surfaces.ink,
                    item.done ? OPA_TASK_DONE_TEXT : OPA_FULL);
    }
}

void scaleDayGlyph(lv_obj_t* label) {
    lv_obj_set_style_transform_scale(label, DAY_GLYPH_SCALE, LV_PART_MAIN);
}

void buildDayTimeline(RosePlannerContext* context, const std::vector<PlannerItem>& items, int leftW, int innerH) {
    lv_obj_t* left = createDayBox(context->dayPanel, DAY_PAD, DAY_PAD, leftW, innerH);
    const lv_font_t* smallFont = lvgl_get_text_font(FONT_SIZE_SMALL);
    const int smallH = static_cast<int>(lvgl_get_text_font_height(FONT_SIZE_SMALL));
    const lv_color_t ink = context->surfaces.ink;

    // Glyph headings and Day/Night legend (bulb = day, moon = night) using the
    // configured day window; night is the complement of day. Labels size to
    // their content and align from the right, so no text measuring API is
    // needed.
    const std::string dayRange = formatHourBoundary(context->dayStartMinutes) + "-" +
        formatHourBoundary(context->dayEndMinutes);
    const std::string nightRange = formatHourBoundary(context->dayEndMinutes) + "-" +
        formatHourBoundary(context->dayStartMinutes);
    const lv_font_t* iconFont = lvgl_get_shared_icon_default_font();
    const int iconH = static_cast<int>(lvgl_get_shared_icon_default_font_height());
    lv_obj_t* headingGlyph = createDayLabel(left, LVGL_ICON_SHARED_LIGHTBULB LVGL_ICON_SHARED_BEDTIME, 4,
                                            (DAY_HEADER_H - iconH) / 2, 0, 0, iconFont, ink, OPA_FULL);
    scaleDayGlyph(headingGlyph);
    const int labelY = (DAY_HEADER_H - smallH) / 2;
    lv_obj_t* nightLabel = createDayLabel(left, nightRange.c_str(), 0, 0, 0, 0, smallFont, ink, 190);
    lv_obj_align(nightLabel, LV_ALIGN_TOP_RIGHT, -4, labelY);
    lv_obj_update_layout(left);
    lv_obj_t* nightGlyph = createDayLabel(left, LVGL_ICON_SHARED_BEDTIME, 0, 0, 0, 0, iconFont, ink, 210);
    scaleDayGlyph(nightGlyph);
    lv_obj_align_to(nightGlyph, nightLabel, LV_ALIGN_OUT_LEFT_MID, -3, 0);
    lv_obj_update_layout(left);
    if (leftW >= 440) {
        lv_obj_t* nightSwatch = createDayBox(left, 0, 0, 12, 12);
        lv_obj_set_style_radius(nightSwatch, 0, LV_PART_MAIN);
        lv_obj_set_style_bg_color(nightSwatch, context->surfaces.nightCell, LV_PART_MAIN);
        lv_obj_set_style_bg_opa(nightSwatch, OPA_FULL, LV_PART_MAIN);
        lv_obj_set_style_border_width(nightSwatch, 1, LV_PART_MAIN);
        lv_obj_set_style_border_color(nightSwatch, ink, LV_PART_MAIN);
        lv_obj_set_style_border_opa(nightSwatch, 120, LV_PART_MAIN);
        lv_obj_align_to(nightSwatch, nightGlyph, LV_ALIGN_OUT_LEFT_MID, -8, 0);
        lv_obj_update_layout(left);

        lv_obj_t* dayLabel = createDayLabel(left, dayRange.c_str(), 0, 0, 0, 0, smallFont, ink, 190);
        lv_obj_align_to(dayLabel, nightSwatch, LV_ALIGN_OUT_LEFT_MID, -14, 0);
        lv_obj_update_layout(left);
        lv_obj_t* dayGlyph = createDayLabel(left, LVGL_ICON_SHARED_LIGHTBULB, 0, 0, 0, 0, iconFont, ink, 210);
        scaleDayGlyph(dayGlyph);
        lv_obj_align_to(dayGlyph, dayLabel, LV_ALIGN_OUT_LEFT_MID, -3, 0);
        lv_obj_update_layout(left);

        lv_obj_t* daySwatch = createDayBox(left, 0, 0, 12, 12);
        lv_obj_set_style_radius(daySwatch, 0, LV_PART_MAIN);
        lv_obj_set_style_bg_color(daySwatch, context->surfaces.weekdayCell, LV_PART_MAIN);
        lv_obj_set_style_bg_opa(daySwatch, OPA_FULL, LV_PART_MAIN);
        lv_obj_set_style_border_width(daySwatch, 1, LV_PART_MAIN);
        lv_obj_set_style_border_color(daySwatch, ink, LV_PART_MAIN);
        lv_obj_set_style_border_opa(daySwatch, 120, LV_PART_MAIN);
        lv_obj_align_to(daySwatch, dayGlyph, LV_ALIGN_OUT_LEFT_MID, -8, 0);
    } else {
        lv_obj_t* dayLabel = createDayLabel(left, dayRange.c_str(), 0, 0, 0, 0, smallFont, ink, 190);
        lv_obj_align_to(dayLabel, nightGlyph, LV_ALIGN_OUT_LEFT_MID, -10, 0);
        lv_obj_update_layout(left);
        lv_obj_t* dayGlyph = createDayLabel(left, LVGL_ICON_SHARED_LIGHTBULB, 0, 0, 0, 0, iconFont, ink, 210);
        scaleDayGlyph(dayGlyph);
        lv_obj_align_to(dayGlyph, dayLabel, LV_ALIGN_OUT_LEFT_MID, -3, 0);
    }

    // Twelve two-hour panels: 00-02 ... 22-24. Panels whose midpoint falls in
    // the configured day window use the normal cell tone; the rest use the
    // deeper night tone.
    const int available = innerH - DAY_HEADER_H;
    int panelH = (available - (board::DAY_PANEL_COUNT - 1) * DAY_PANEL_GAP) / board::DAY_PANEL_COUNT;
    if (panelH < 12) panelH = 12;
    const bool selectedIsToday = context->selected == context->today;

    for (int panelIndex = 0; panelIndex < board::DAY_PANEL_COUNT; ++panelIndex) {
        const int y = DAY_HEADER_H + panelIndex * (panelH + DAY_PANEL_GAP);
        const bool dayBand = board::isDayPanel(panelIndex, context->dayStartMinutes, context->dayEndMinutes);
        lv_obj_t* panel = createDayBox(left, 0, y, leftW, panelH);
        lv_obj_set_style_radius(panel, 0, LV_PART_MAIN);
        lv_obj_set_style_bg_color(panel, dayBand ? context->surfaces.weekdayCell : context->surfaces.nightCell, LV_PART_MAIN);
        lv_obj_set_style_bg_opa(panel, OPA_FULL, LV_PART_MAIN);
        if (selectedIsToday && panelIndex == context->nowPanel) {
            lv_obj_set_style_border_width(panel, 2, LV_PART_MAIN);
            lv_obj_set_style_border_color(panel, context->surfaces.primary, LV_PART_MAIN);
            lv_obj_set_style_border_opa(panel, OPA_FULL, LV_PART_MAIN);
        }

        // Auto-width label: fixing the width would wrap "00-02" onto two lines.
        createDayLabel(panel, board::dayPanelLabel(panelIndex), 10, (panelH - smallH) / 2, 0, 0,
                       smallFont, ink, dayBand ? OPA_FULL : 210);

        std::vector<const PlannerItem*> panelItems;
        for (const PlannerItem& item : items) {
            if (item.kind == PlannerItemKind::Note) continue;
            if (!isCalendarVisible(context, item.calendarId)) continue;
            if (board::dayPanelForMinutes(item.startMinutes) == panelIndex) panelItems.push_back(&item);
        }
        if (panelItems.empty()) continue;
        std::stable_sort(panelItems.begin(), panelItems.end(), [](const PlannerItem* leftItem, const PlannerItem* rightItem) {
            return leftItem->startMinutes < rightItem->startMinutes;
        });

        constexpr int MAX_CHIPS = 2;
        const int shown = std::min(static_cast<int>(panelItems.size()), MAX_CHIPS);
        const bool overflow = static_cast<int>(panelItems.size()) > shown;
        const int areaX = DAY_TL_LABEL_W;
        const int areaW = leftW - areaX - 6;
        const int overflowW = overflow ? 34 : 0;
        const int chipW = (areaW - overflowW - DAY_PANEL_CHIP_GAP * (shown - 1)) / shown;
        if (chipW < 24) continue;
        const int chipH = std::min(DAY_PANEL_CHIP_H, panelH - 8);
        const int chipY = (panelH - chipH) / 2;
        int x = areaX;
        for (int chipIndex = 0; chipIndex < shown; ++chipIndex) {
            createPanelChip(context, panel, *panelItems[static_cast<size_t>(chipIndex)], x, chipY, chipW, chipH,
                            smallFont, smallH);
            x += chipW + DAY_PANEL_CHIP_GAP;
        }
        if (overflow) {
            char overflowText[16] {};
            snprintf(overflowText, sizeof(overflowText), "+%d", static_cast<int>(panelItems.size()) - shown);
            createDayLabel(panel, overflowText, x + 2, (panelH - smallH) / 2, 0, 0, smallFont, ink, 185);
        }
    }
}

// ---------------------------------------------------------------------------
// Day view: list mode + quick add
// ---------------------------------------------------------------------------

void buildDayList(RosePlannerContext* context, const std::vector<PlannerItem>& items, int rightW, int innerH, int rightX) {
    const lv_font_t* smallFont = lvgl_get_text_font(FONT_SIZE_SMALL);
    const lv_font_t* defaultFont = lvgl_get_text_font(FONT_SIZE_DEFAULT);
    const lv_font_t* iconFont = lvgl_get_shared_icon_default_font();
    const int iconH = static_cast<int>(lvgl_get_shared_icon_default_font_height());
    const lv_color_t ink = context->surfaces.ink;
    const lv_color_t primary = context->surfaces.primary;

    lv_obj_t* right = createDayBox(context->dayPanel, rightX, DAY_PAD, rightW, innerH);

    // Quick add sits at the top of the right column: one natural-language field
    // feeding the same item draft, submitted with a compact plus-only button.
    constexpr int QUICK_ADD_BTN_W = 52;
    context->quickAddInput = createDayTextArea(context, right, 0, DAY_QUICK_TOP, rightW - QUICK_ADD_BTN_W - 6,
                                               DAY_QUICK_H, true, "Quick add or / for actions", 140);
    createDayButton(right, "+", rightW - QUICK_ADD_BTN_W, DAY_QUICK_TOP, QUICK_ADD_BTN_W, DAY_QUICK_H, primary,
                    inkOn(primary), ink, 0, defaultFont, onQuickAddSubmit, context);

    // Section glyph under the quick-add row (list/details icon).
    lv_obj_t* detailsGlyph = createDayLabel(right, LVGL_ICON_SHARED_LISTS, 4,
                                            DAY_DETAILS_TOP + std::max(0, (34 - iconH) / 2), 0, 0,
                                            iconFont, ink, OPA_FULL);
    scaleDayGlyph(detailsGlyph);

    // The full editor opener lives at the bottom of Day view.
    const int addY = innerH - DAY_ADD_H;
    createDayButton(right, "+ Add", 0, addY, rightW, DAY_ADD_H, primary, inkOn(primary), ink, 0, defaultFont,
                    onAddItemClicked, context);

    const int bodyH = addY - DAY_ADD_GAP - DAY_BODY_TOP;
    if (bodyH <= 40) return;
    lv_obj_t* body = createDayBox(right, 0, DAY_BODY_TOP, rightW, bodyH);
    lv_obj_set_scrollable(body, true);
    lv_obj_set_scroll_dir(body, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(body, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(body, DAY_ROW_GAP, LV_PART_MAIN);
    const int rowW = rightW - 8; // leave room for the scrollbar

    auto addSection = [&](const char* title, int count) {
        char text[48] {};
        snprintf(text, sizeof(text), "%s (%d)", title, count);
        lv_obj_t* label = lv_label_create(body);
        lv_label_set_text(label, text);
        lv_obj_set_size(label, rowW, 28);
        lv_obj_set_style_pad_left(label, 4, LV_PART_MAIN);
        lv_obj_set_style_text_font(label, smallFont, LV_PART_MAIN);
        lv_obj_set_style_text_color(label, ink, LV_PART_MAIN);
        lv_obj_set_style_text_opa(label, 190, LV_PART_MAIN);
    };
    auto addEmpty = [&](const char* text) {
        lv_obj_t* label = lv_label_create(body);
        lv_label_set_text(label, text);
        lv_obj_set_size(label, rowW, 28);
        lv_obj_set_style_pad_left(label, 8, LV_PART_MAIN);
        lv_obj_set_style_text_font(label, smallFont, LV_PART_MAIN);
        lv_obj_set_style_text_color(label, ink, LV_PART_MAIN);
        lv_obj_set_style_text_opa(label, 140, LV_PART_MAIN);
    };
    auto addRow = [&](int itemIndex, bool note) {
        const PlannerItem& item = items[static_cast<size_t>(itemIndex)];
        const lv_color_t color = swatchColor(item.color);
        const bool eventRow = !note && item.kind == PlannerItemKind::Event;
        lv_obj_t* row = lv_obj_create(body);
        lv_obj_remove_style_all(row);
        lv_obj_set_size(row, rowW, DAY_ROW_H);
        lv_obj_set_clickable(row, true);
        lv_obj_set_scrollable(row, false);
        lv_obj_set_style_radius(row, 0, LV_PART_MAIN);
        if (note) {
            // Notes are neutral: no palette hue, own quiet surface.
            lv_obj_set_style_bg_color(row, ink, LV_PART_MAIN);
            lv_obj_set_style_bg_opa(row, 22, LV_PART_MAIN);
            lv_obj_set_style_border_width(row, 1, LV_PART_MAIN);
            lv_obj_set_style_border_color(row, ink, LV_PART_MAIN);
            lv_obj_set_style_border_opa(row, 45, LV_PART_MAIN);
        } else if (eventRow) {
            // Events and todos take their palette colour as the row background,
            // matching the timeline chips: solid for events, tinted for todos.
            lv_obj_set_style_bg_color(row, color, LV_PART_MAIN);
            lv_obj_set_style_bg_opa(row, OPA_FULL, LV_PART_MAIN);
        } else {
            lv_obj_set_style_bg_color(row, color, LV_PART_MAIN);
            lv_obj_set_style_bg_opa(row, item.done ? OPA_TASK_DONE_BG : OPA_TASK_BG, LV_PART_MAIN);
            lv_obj_set_style_border_width(row, 1, LV_PART_MAIN);
            lv_obj_set_style_border_color(row, color, LV_PART_MAIN);
            lv_obj_set_style_border_opa(row, item.done ? 70 : 135, LV_PART_MAIN);
        }
        lv_obj_set_user_data(row, reinterpret_cast<void*>(static_cast<uintptr_t>(itemIndex + 1)));
        lv_obj_add_event_cb(row, onDayRowClicked, LV_EVENT_CLICKED, context);
        if (note) {
            lv_obj_t* glyph = lv_label_create(row);
            lv_label_set_text(glyph, LVGL_ICON_SHARED_EDIT_NOTE);
            lv_obj_set_style_text_font(glyph, iconFont, LV_PART_MAIN);
            lv_obj_set_style_text_color(glyph, ink, LV_PART_MAIN);
            lv_obj_set_style_text_opa(glyph, 200, LV_PART_MAIN);
            lv_obj_set_pos(glyph, 8, (DAY_ROW_H - iconH) / 2);
        } else if (item.kind == PlannerItemKind::Event) {
            lv_obj_t* dot = createDayBox(row, 16, (DAY_ROW_H - 14) / 2, 14, 14);
            lv_obj_set_style_radius(dot, 0, LV_PART_MAIN);
            lv_obj_set_style_bg_color(dot, inkOn(color), LV_PART_MAIN);
            lv_obj_set_style_bg_opa(dot, 210, LV_PART_MAIN);
        } else {
            lv_obj_t* ring = createDayBox(row, 14, (DAY_ROW_H - 18) / 2, 18, 18);
            lv_obj_set_style_radius(ring, 0, LV_PART_MAIN);
            lv_obj_set_style_border_width(ring, 2, LV_PART_MAIN);
            lv_obj_set_style_border_color(ring, color, LV_PART_MAIN);
            lv_obj_set_style_border_opa(ring, OPA_FULL, LV_PART_MAIN);
            lv_obj_set_style_bg_color(ring, color, LV_PART_MAIN);
            lv_obj_set_style_bg_opa(ring, item.done ? OPA_FULL : OPA_TRANSP, LV_PART_MAIN);
        }

        // Title and meta are direct children of the clickable row, so the row is
        // named by its title in the widget tree (and for Automatron).
        const bool taskDone = item.kind == PlannerItemKind::Task && item.done;
        lv_obj_t* title = lv_label_create(row);
        lv_label_set_text(title, item.title.c_str());
        lv_label_set_long_mode(title, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_pos(title, 46, 1);
        lv_obj_set_size(title, rowW - 56, 40);
        lv_obj_set_style_text_font(title, defaultFont, LV_PART_MAIN);
        lv_obj_set_style_text_color(title, eventRow ? inkOn(color) : ink, LV_PART_MAIN);
        lv_obj_set_style_text_opa(title, taskDone ? 150 : OPA_FULL, LV_PART_MAIN);

        std::string meta;
        if (note) {
            meta = item.notes.empty() ? "No note text" : item.notes;
        } else if (item.startMinutes < 0) {
            meta = "Anytime  ";
            meta += item.kind == PlannerItemKind::Event ? "Event" : "Todo";
        } else {
            meta = formatTime(item.startMinutes);
            meta += item.kind == PlannerItemKind::Event ? "  Event" : "  Todo";
        }
        if (item.kind == PlannerItemKind::Event && item.startMinutes >= 0 && item.reminderMinutes >= 0) {
            meta += "  \xC2\xB7  ";
            meta += reminderSummary(item.reminderMinutes);
        }
        if (taskDone) meta += "  Done";
        lv_obj_t* metaLabel = lv_label_create(row);
        lv_label_set_text(metaLabel, meta.c_str());
        lv_label_set_long_mode(metaLabel, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_pos(metaLabel, 46, 41);
        lv_obj_set_size(metaLabel, rowW - 56, 30);
        lv_obj_set_style_text_font(metaLabel, smallFont, LV_PART_MAIN);
        lv_obj_set_style_text_color(metaLabel, eventRow ? inkOn(color) : ink, LV_PART_MAIN);
        lv_obj_set_style_text_opa(metaLabel, eventRow ? 220 : 170, LV_PART_MAIN);
    };

    std::vector<int> scheduled;
    std::vector<int> notes;
    for (int index = 0; index < static_cast<int>(items.size()); ++index) {
        const PlannerItem& item = items[static_cast<size_t>(index)];
        if (!isCalendarVisible(context, item.calendarId)) continue;
        if (item.kind == PlannerItemKind::Note) notes.push_back(index);
        else scheduled.push_back(index);
    }
    std::stable_sort(scheduled.begin(), scheduled.end(), [&](int leftIndex, int rightIndex) {
        return startOrLate(items[static_cast<size_t>(leftIndex)]) < startOrLate(items[static_cast<size_t>(rightIndex)]);
    });

    addSection("Scheduled", static_cast<int>(scheduled.size()));
    if (scheduled.empty()) addEmpty("No events or todos");
    for (int index : scheduled) addRow(index, false);

    // Notes are their own section, separate from the scheduled items.
    addSection("Notes", static_cast<int>(notes.size()));
    if (notes.empty()) addEmpty("No notes");
    for (int index : notes) addRow(index, true);
}

// ---------------------------------------------------------------------------
// Day view: editor mode
// ---------------------------------------------------------------------------

void buildDayEditor(RosePlannerContext* context, int rightW, int innerH, int rightX) {
    const lv_font_t* smallFont = lvgl_get_text_font(FONT_SIZE_SMALL);
    const lv_font_t* defaultFont = lvgl_get_text_font(FONT_SIZE_DEFAULT);
    const lv_color_t ink = context->surfaces.ink;
    const lv_color_t primary = context->surfaces.primary;
    const DayEditState& edit = context->dayEdit;
    const PlannerItem& draft = edit.draft;
    // The editor takes the item's own background treatment: solid palette
    // colour for events, tinted for todos and neutral for notes, exactly like
    // the Day list rows. Field labels over a solid event panel flip contrast.
    const lv_color_t itemColor = swatchColor(draft.kind == PlannerItemKind::Note ? 0 : draft.color);
    const bool eventEditor = draft.kind == PlannerItemKind::Event;
    const lv_color_t editorInk = eventEditor ? inkOn(itemColor) : ink;

    lv_obj_t* right = createDayBox(context->dayPanel, rightX, DAY_PAD, rightW, innerH);
    lv_obj_set_style_radius(right, 0, LV_PART_MAIN);
    if (eventEditor) {
        lv_obj_set_style_bg_color(right, itemColor, LV_PART_MAIN);
        lv_obj_set_style_bg_opa(right, OPA_FULL, LV_PART_MAIN);
    } else if (draft.kind == PlannerItemKind::Task) {
        lv_obj_set_style_bg_color(right, itemColor, LV_PART_MAIN);
        lv_obj_set_style_bg_opa(right, draft.done ? OPA_TASK_DONE_BG : OPA_TASK_BG, LV_PART_MAIN);
        lv_obj_set_style_border_width(right, 1, LV_PART_MAIN);
        lv_obj_set_style_border_color(right, itemColor, LV_PART_MAIN);
        lv_obj_set_style_border_opa(right, draft.done ? 95 : 160, LV_PART_MAIN);
    } else {
        lv_obj_set_style_bg_color(right, ink, LV_PART_MAIN);
        lv_obj_set_style_bg_opa(right, 22, LV_PART_MAIN);
        lv_obj_set_style_border_width(right, 1, LV_PART_MAIN);
        lv_obj_set_style_border_color(right, ink, LV_PART_MAIN);
        lv_obj_set_style_border_opa(right, 45, LV_PART_MAIN);
    }

    // Header: title and icon-labelled actions [Delete] [Cancel] [Save].
    createDayLabel(right, edit.isNew ? "New item" : "Edit item", 2, 3, 0, 0, defaultFont, editorInk, OPA_FULL);
    constexpr int SAVE_W = 84;
    constexpr int CANCEL_W = 96;
    constexpr int DELETE_W = 96;
    constexpr int ACTION_GAP = 6;
    constexpr int ACTION_H = 42;
    constexpr int ACTION_Y = 2;
    int actionX = rightW - SAVE_W;
    createDayButton(right, "Save", actionX, ACTION_Y, SAVE_W, ACTION_H, primary, inkOn(primary), ink, 0,
                    defaultFont, onEditorSave, context);
    actionX -= ACTION_GAP + CANCEL_W;
    createDayButton(right, "Cancel", actionX, ACTION_Y, CANCEL_W, ACTION_H, context->surfaces.weekdayCell, ink, ink, 55,
                    defaultFont, onEditorCancel, context);
    if (!edit.isNew) {
        actionX -= ACTION_GAP + DELETE_W;
        const lv_color_t danger = swatchColor(5);
        createDayButton(right, "Delete", actionX, ACTION_Y, DELETE_W, ACTION_H, danger, inkOn(danger), ink, 0,
                        defaultFont, onEditorDelete, context);
    }

    const int formW = rightW;
    const int formH = innerH - DAY_FORM_TOP;
    lv_obj_t* form = createDayBox(right, 0, DAY_FORM_TOP, formW, formH);

    constexpr int CONTROL_X = 106;
    const int controlW = formW - CONTROL_X;
    int y = 0;

    // Title
    addFieldLabel(form, "Title", y + 8, editorInk);
    context->titleInput = createDayTextArea(context, form, CONTROL_X, y, controlW, 46, true, "Title", 80);
    lv_textarea_set_text(context->titleInput, draft.title.c_str());
    y += 46 + 8;

    // Type: Event / Task / Note.
    addFieldLabel(form, "Type", y + 5, editorInk);
    static constexpr const char* TYPE_NAMES[3] = {"Event", "Todo", "Note"};
    constexpr int TYPE_W = 96;
    constexpr int TYPE_GAP = 6;
    constexpr int TYPE_H = 40;
    for (int index = 0; index < 3; ++index) {
        const bool active = static_cast<int>(draft.kind) == index;
        lv_obj_t* chip = createDayButton(form, TYPE_NAMES[index], CONTROL_X + index * (TYPE_W + TYPE_GAP), y, TYPE_W,
                                         TYPE_H, active ? primary : context->surfaces.weekdayCell,
                                         active ? inkOn(primary) : ink, ink, active ? 0 : 55, smallFont,
                                         onEditorTypeClicked, context);
        lv_obj_set_user_data(chip, reinterpret_cast<void*>(static_cast<uintptr_t>(index + 1)));
        lv_obj_set_state(chip, LV_STATE_CHECKED, active);
    }
    y += TYPE_H + 8;

    // Calendar: a new item can be placed in any visible calendar (including an
    // existing CalDAV calendar); an existing item shows its own calendar.
    addFieldLabel(form, "Calendar", y + 5, editorInk);
    const PlannerCalendar* currentCalendar = findCalendar(context->data, draft.calendarId);
    const std::string calendarName = currentCalendar != nullptr ? currentCalendar->name : "Personal";
    constexpr int CAL_STEP_W = 42;
    constexpr int CAL_H = 40;
    constexpr int CAL_LABEL_W = 380;
    lv_obj_t* calPrev = createDayButton(form, LVGL_ICON_SHARED_KEYBOARD_ARROW_LEFT, CONTROL_X, y, CAL_STEP_W, CAL_H,
                                        context->surfaces.weekdayCell, ink, ink, 55,
                                        lvgl_get_shared_icon_default_font(), onEditorCalendarStep, context);
    lv_obj_set_user_data(calPrev, reinterpret_cast<void*>(static_cast<uintptr_t>(1)));
    lv_obj_t* calLabel = createDayLabel(form, calendarName.c_str(), CONTROL_X + CAL_STEP_W + 6, y + 5, CAL_LABEL_W, 30,
                                        smallFont, editorInk, OPA_FULL);
    lv_label_set_long_mode(calLabel, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_style_text_align(calLabel, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_t* calNext = createDayButton(form, LVGL_ICON_SHARED_KEYBOARD_ARROW_RIGHT,
                                        CONTROL_X + CAL_STEP_W + 6 + CAL_LABEL_W + 6, y, CAL_STEP_W, CAL_H,
                                        context->surfaces.weekdayCell, ink, ink, 55,
                                        lvgl_get_shared_icon_default_font(), onEditorCalendarStep, context);
    lv_obj_set_user_data(calNext, reinterpret_cast<void*>(static_cast<uintptr_t>(2)));
    y += 40 + 8;

    if (draft.kind != PlannerItemKind::Note) {
        // Time stepper: [- ] 09:00 [+].
        addFieldLabel(form, "Time", y + 5, editorInk);
        constexpr int STEP_W = 42;
        constexpr int STEP_H = 40;
        lv_obj_t* minus = createDayButton(form, "-", CONTROL_X, y, STEP_W, STEP_H, context->surfaces.weekdayCell, ink,
                                          ink, 55, defaultFont, onEditorTimeStep, context);
        lv_obj_set_user_data(minus, reinterpret_cast<void*>(static_cast<uintptr_t>(1)));
        const std::string timeText = formatTime(draft.startMinutes);
        lv_obj_t* timeLabel = createDayLabel(form, timeText.c_str(), CONTROL_X + STEP_W + 6, y + 5, 92, 30, smallFont,
                                             editorInk, OPA_FULL);
        lv_obj_set_style_text_align(timeLabel, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
        lv_obj_t* plus = createDayButton(form, "+", CONTROL_X + STEP_W + 6 + 92 + 6, y, STEP_W, STEP_H,
                                         context->surfaces.weekdayCell, ink, ink, 55, defaultFont, onEditorTimeStep,
                                         context);
        lv_obj_set_user_data(plus, reinterpret_cast<void*>(static_cast<uintptr_t>(2)));
        y += STEP_H + 8;

        // Event reminder: Off, At start, or a lead time before the event.
        if (draft.kind == PlannerItemKind::Event && draft.startMinutes >= 0) {
            addFieldLabel(form, "Reminder", y + 6, editorInk);
            constexpr int REMINDER_H = 36;
            constexpr int REMINDER_GAP = 5;
            const int chipW = (controlW - REMINDER_GAP * (REMINDER_PRESET_COUNT - 1)) / REMINDER_PRESET_COUNT;
            for (int index = 0; index < REMINDER_PRESET_COUNT; ++index) {
                const int preset = REMINDER_PRESETS[index];
                const bool active = draft.reminderMinutes == preset;
                lv_obj_t* chip = createDayButton(
                    form, reminderPresetLabel(preset), CONTROL_X + index * (chipW + REMINDER_GAP), y, chipW,
                    REMINDER_H, active ? primary : context->surfaces.weekdayCell, active ? inkOn(primary) : ink, ink,
                    active ? 0 : 55, smallFont, onEditorReminderClicked, context);
                lv_obj_set_user_data(chip, reinterpret_cast<void*>(static_cast<uintptr_t>(index + 1)));
                lv_obj_set_state(chip, LV_STATE_CHECKED, active);
            }
            y += REMINDER_H + 8;
        }

        // Colour swatches.
        addFieldLabel(form, "Color", y + 6, editorInk);
        constexpr int SWATCH = 36;
        constexpr int SWATCH_STEP = 44;
        for (int index = 0; index < ROSE_SWATCH_COUNT; ++index) {
            lv_obj_t* swatch = createDayBox(form, CONTROL_X + index * SWATCH_STEP, y + 1, SWATCH, SWATCH);
            lv_obj_set_clickable(swatch, true);
            lv_obj_set_style_radius(swatch, 0, LV_PART_MAIN);
            lv_obj_set_style_bg_color(swatch, swatchColor(index), LV_PART_MAIN);
            lv_obj_set_style_bg_opa(swatch, OPA_FULL, LV_PART_MAIN);
            if (draft.color == index) {
                lv_obj_set_style_outline_width(swatch, 2, LV_PART_MAIN);
                lv_obj_set_style_outline_color(swatch, editorInk, LV_PART_MAIN);
                lv_obj_set_style_outline_opa(swatch, OPA_FULL, LV_PART_MAIN);
                lv_obj_set_style_outline_pad(swatch, 2, LV_PART_MAIN);
            }
            lv_obj_set_user_data(swatch, reinterpret_cast<void*>(static_cast<uintptr_t>(index + 1)));
            lv_obj_set_state(swatch, LV_STATE_CHECKED, draft.color == index);
            lv_obj_add_event_cb(swatch, onEditorColorClicked, LV_EVENT_CLICKED, context);
        }
        y += 42 + 8;
    }

    if (draft.kind == PlannerItemKind::Task) {
        // Completion toggle.
        addFieldLabel(form, "Status", y + 5, editorInk);
        lv_obj_t* doneButton = createDayButton(form, "Completed", CONTROL_X, y, 220, 40,
                                               context->surfaces.weekdayCell, ink, ink, 45, smallFont,
                                               onEditorDoneToggled, context);
        lv_obj_t* doneLabel = lv_obj_get_child(doneButton, 0);
        if (doneLabel != nullptr) lv_obj_align(doneLabel, LV_ALIGN_LEFT_MID, 40, 0);
        lv_obj_t* ring = createDayBox(doneButton, 12, 11, 18, 18);
        lv_obj_set_style_radius(ring, 0, LV_PART_MAIN);
        lv_obj_set_style_border_width(ring, 2, LV_PART_MAIN);
        lv_obj_set_style_border_color(ring, primary, LV_PART_MAIN);
        lv_obj_set_style_border_opa(ring, OPA_FULL, LV_PART_MAIN);
        lv_obj_set_style_bg_color(ring, primary, LV_PART_MAIN);
        lv_obj_set_style_bg_opa(ring, draft.done ? OPA_FULL : OPA_TRANSP, LV_PART_MAIN);
        lv_obj_set_state(doneButton, LV_STATE_CHECKED, draft.done);
        y += 40 + 10;
    }

    // Details / note text. Task and Event details get a little outer and inner
    // padding so the multiline field doesn't sit flush against the panel edge.
    const bool noteDraft = draft.kind == PlannerItemKind::Note;
    addFieldLabel(form, noteDraft ? "Note text" : "Details", y + 2, editorInk);
    y += 36;
    const int detailsInsetX = noteDraft ? 0 : 6;
    const int detailsInsetY = noteDraft ? 2 : 4;
    const int notesH = std::max(70, formH - y - detailsInsetY);
    context->notesInput = createDayTextArea(context, form, detailsInsetX, y, formW - 2 * detailsInsetX, notesH, false,
                                            noteDraft ? "Write a note..." : "Add details (optional)", 800);
    if (!noteDraft) {
        lv_obj_set_style_pad_left(context->notesInput, 14, LV_PART_MAIN);
        lv_obj_set_style_pad_right(context->notesInput, 14, LV_PART_MAIN);
        lv_obj_set_style_pad_top(context->notesInput, 10, LV_PART_MAIN);
        lv_obj_set_style_pad_bottom(context->notesInput, 10, LV_PART_MAIN);
    }
    lv_textarea_set_text(context->notesInput, draft.notes.c_str());
}

// ---------------------------------------------------------------------------
// Day view: callbacks
// ---------------------------------------------------------------------------

void captureDraft(RosePlannerContext* context) {
    if (!context->dayEdit.active) return;
    if (context->titleInput != nullptr) context->dayEdit.draft.title = lv_textarea_get_text(context->titleInput);
    if (context->notesInput != nullptr) context->dayEdit.draft.notes = lv_textarea_get_text(context->notesInput);
}

void onDayRowClicked(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    auto* row = static_cast<lv_obj_t*>(lv_event_get_current_target(event));
    const auto raw = reinterpret_cast<uintptr_t>(lv_obj_get_user_data(row));
    std::vector<PlannerItem>& items = itemsForDate(context, context->selected);
    if (raw == 0 || raw > items.size()) return;

    const size_t index = static_cast<size_t>(raw - 1);
    context->dayEdit = DayEditState {};
    context->dayEdit.active = true;
    context->dayEdit.isNew = false;
    context->dayEdit.index = static_cast<int>(index);
    context->dayEdit.draft = items[index];
    context->watchEditorPage = 0;
    requestDayRefresh(context);
}

void onAddItemClicked(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    context->dayEdit = DayEditState {};
    context->dayEdit.active = true;
    context->dayEdit.isNew = true;
    context->dayEdit.index = -1;
    context->dayEdit.draft = PlannerItem {};
    context->dayEdit.draft.kind = PlannerItemKind::Event;
    context->dayEdit.draft.color = 0;
    context->dayEdit.draft.startMinutes = 9 * 60;
    context->dayEdit.draft.calendarId = targetCalendarForNewItems(context);
    context->watchEditorPage = 0;
    requestDayRefresh(context);
}

void onEditorCancel(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    resetDayEdit(context);
    requestDayRefresh(context);
}

void onEditorDelete(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    if (!context->dayEdit.active) return;
    if (!context->dayEdit.isNew && context->dayEdit.index >= 0) {
        std::vector<PlannerItem>& items = itemsForDate(context, context->selected);
        if (context->dayEdit.index < static_cast<int>(items.size())) {
            const PlannerItem removed = items[static_cast<size_t>(context->dayEdit.index)];
            items.erase(items.begin() + context->dayEdit.index);
            if (!removed.uid.empty()) {
                // Synced item: keep a tombstone so the next sync deletes the remote resource.
                PlannerTombstone tombstone;
                tombstone.dateKey = dateKey(context->selected);
                tombstone.calendarId = removed.calendarId;
                tombstone.uid = removed.uid;
                tombstone.etag = removed.etag;
                context->data.tombstones.push_back(std::move(tombstone));
            }
            persistItems(context);
        }
    }
    resetDayEdit(context);
    requestDayRefresh(context);
}

void onEditorSave(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    if (!context->dayEdit.active) return;
    captureDraft(context);

    DayEditState edit = context->dayEdit;
    edit.draft.title = trim(edit.draft.title);
    if (edit.draft.title.empty()) edit.draft.title = defaultTitleFor(edit.draft.kind);
    if (edit.draft.kind == PlannerItemKind::Note) {
        edit.draft.startMinutes = -1;
        edit.draft.reminderMinutes = REMINDER_NONE;
        edit.draft.done = false;
        edit.draft.color = 0;
    } else {
        if (edit.draft.startMinutes < 0) edit.draft.startMinutes = 9 * 60;
        if (edit.draft.startMinutes >= 24 * 60) edit.draft.startMinutes = 23 * 60 + 30;
        if (edit.draft.kind == PlannerItemKind::Event) edit.draft.done = false;
        else edit.draft.reminderMinutes = REMINDER_NONE;
        if (!reminderValid(edit.draft.reminderMinutes)) edit.draft.reminderMinutes = REMINDER_NONE;
        if (edit.draft.color >= ROSE_SWATCH_COUNT) edit.draft.color = 0;
    }

    if (edit.draft.calendarId == 0 || findCalendar(context->data, edit.draft.calendarId) == nullptr) {
        edit.draft.calendarId = targetCalendarForNewItems(context);
    }
    const bool remote = isRemoteCalendar(context, edit.draft.calendarId);

    std::vector<PlannerItem>& items = itemsForDate(context, context->selected);
    const uint32_t now = nowSeconds();
    if (edit.isNew) {
        edit.draft.id = allocateItemId(context);
        edit.draft.created = now;
        edit.draft.modified = now;
        edit.draft.dirty = remote;
        items.push_back(edit.draft);
    } else if (edit.index >= 0 && edit.index < static_cast<int>(items.size())) {
        PlannerItem& existing = items[static_cast<size_t>(edit.index)];
        const bool calendarChanged = existing.calendarId != edit.draft.calendarId;
        if (calendarChanged && !existing.uid.empty()) {
            // Moving a synced item to another calendar deletes it from the old
            // remote calendar; the copy in the new calendar starts with fresh
            // sync metadata and uploads on the next sync if it is remote.
            PlannerTombstone tombstone;
            tombstone.dateKey = dateKey(context->selected);
            tombstone.calendarId = existing.calendarId;
            tombstone.uid = existing.uid;
            tombstone.etag = existing.etag;
            context->data.tombstones.push_back(std::move(tombstone));
        }
        if (calendarChanged) {
            edit.draft.uid.clear();
            edit.draft.etag.clear();
            edit.draft.syncedModified = 0;
            edit.draft.remoteModified = 0;
        }
        edit.draft.id = existing.id != 0 ? existing.id : allocateItemId(context);
        edit.draft.created = existing.created != 0 ? existing.created : now;
        edit.draft.modified = now;
        // Uploaded items and items in a remote calendar are marked dirty so the
        // next sync plan pushes the edit. Local-only items stay clean; a moved
        // item is dirty only when its new calendar is remote.
        if (calendarChanged) edit.draft.dirty = remote;
        else if (!edit.draft.uid.empty() || remote) edit.draft.dirty = true;
        existing = edit.draft;
    }
    normalizeOrder(items);
    resetDayEdit(context);
    persistItems(context);
    requestDayRefresh(context);
}

void onEditorTypeClicked(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    auto* button = static_cast<lv_obj_t*>(lv_event_get_current_target(event));
    const auto raw = reinterpret_cast<uintptr_t>(lv_obj_get_user_data(button));
    if (raw == 0 || raw > 3 || !context->dayEdit.active) return;
    const auto kind = static_cast<PlannerItemKind>(raw - 1);

    captureDraft(context);
    PlannerItem& draft = context->dayEdit.draft;
    if (draft.kind != kind) {
        draft.kind = kind;
        if (kind == PlannerItemKind::Note) {
            draft.startMinutes = -1;
            draft.reminderMinutes = REMINDER_NONE;
            draft.done = false;
            draft.color = 0;
        } else {
            if (draft.startMinutes < 0) draft.startMinutes = 9 * 60;
            if (kind == PlannerItemKind::Event) draft.done = false;
            else draft.reminderMinutes = REMINDER_NONE;
            if (draft.color >= ROSE_SWATCH_COUNT) draft.color = 0;
        }
    }
    requestDayRefresh(context);
}

void onEditorCalendarStep(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    auto* button = static_cast<lv_obj_t*>(lv_event_get_current_target(event));
    const auto raw = reinterpret_cast<uintptr_t>(lv_obj_get_user_data(button));
    if (!context->dayEdit.active) return;
    const bool backwards = raw == 1;

    captureDraft(context);
    std::vector<uint32_t> selectable;
    for (const PlannerCalendar& calendar : context->data.calendars) {
        if (calendar.visible) selectable.push_back(calendar.id);
    }
    if (selectable.empty()) selectable.push_back(PLANNER_DEFAULT_CALENDAR_ID);
    PlannerItem& draft = context->dayEdit.draft;
    int index = 0;
    for (int i = 0; i < static_cast<int>(selectable.size()); ++i) {
        if (selectable[static_cast<size_t>(i)] == draft.calendarId) {
            index = i;
            break;
        }
    }
    const int count = static_cast<int>(selectable.size());
    index = backwards ? (index - 1 + count) % count : (index + 1) % count;
    draft.calendarId = selectable[static_cast<size_t>(index)];
    requestDayRefresh(context);
}

void onEditorTimeStep(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    auto* button = static_cast<lv_obj_t*>(lv_event_get_current_target(event));
    const auto raw = reinterpret_cast<uintptr_t>(lv_obj_get_user_data(button));
    if (!context->dayEdit.active || context->dayEdit.draft.kind == PlannerItemKind::Note) return;
    const bool backwards = raw == 1;

    captureDraft(context);
    int& start = context->dayEdit.draft.startMinutes;
    if (start < 0) {
        start = backwards ? 8 * 60 + 30 : 9 * 60;
    } else {
        start += backwards ? -30 : 30;
        start %= 24 * 60;
        if (start < 0) start += 24 * 60;
    }
    requestDayRefresh(context);
}

void onEditorColorClicked(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    auto* swatch = static_cast<lv_obj_t*>(lv_event_get_current_target(event));
    const auto raw = reinterpret_cast<uintptr_t>(lv_obj_get_user_data(swatch));
    if (!context->dayEdit.active || raw == 0 || raw > ROSE_SWATCH_COUNT) return;
    if (context->dayEdit.draft.kind == PlannerItemKind::Note) return;
    captureDraft(context);
    context->dayEdit.draft.color = static_cast<uint8_t>(raw - 1);
    requestDayRefresh(context);
}

void onEditorReminderClicked(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    auto* chip = static_cast<lv_obj_t*>(lv_event_get_current_target(event));
    const auto raw = reinterpret_cast<uintptr_t>(lv_obj_get_user_data(chip));
    if (!context->dayEdit.active || raw == 0 || raw > REMINDER_PRESET_COUNT) return;
    if (context->dayEdit.draft.kind != PlannerItemKind::Event) return;
    captureDraft(context);
    context->dayEdit.draft.reminderMinutes = REMINDER_PRESETS[raw - 1];
    requestDayRefresh(context);
}

void onEditorDoneToggled(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    if (!context->dayEdit.active || context->dayEdit.draft.kind != PlannerItemKind::Task) return;
    captureDraft(context);
    context->dayEdit.draft.done = !context->dayEdit.draft.done;
    requestDayRefresh(context);
}

void onQuickAddSubmit(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    if (context->quickAddInput == nullptr) return;
    const std::string text = lv_textarea_get_text(context->quickAddInput);
    if (runQuickCommand(context, text, false)) return;
    const QuickAddResult result = parseQuickAdd(text, context->today, context->selected);
    if (!result.valid) return;
    applyQuickAddResult(context, result, false);
}

void refreshDayPanel(RosePlannerContext* context) {
    if (context->dayPanel == nullptr) return;
    const int32_t width = lv_obj_get_width(context->dayPanel);
    const int32_t height = lv_obj_get_height(context->dayPanel);
    if (context->watchMode) {
        if (width > 0 && height > 0) buildWatchDayPanel(context, width, height);
        return;
    }
    if (width < 360 || height < 240) return;

    releaseKeyboard();
    context->titleInput = nullptr;
    context->notesInput = nullptr;
    context->quickAddInput = nullptr;
    lv_obj_clean(context->dayPanel);

    context->nowPanel = board::dayPanelForMinutes(minutesSinceMidnightLocal());

    const int leftW = std::max(200, static_cast<int>((width - 2 * DAY_PAD - DAY_GAP) * 42 / 100));
    const int rightW = width - 2 * DAY_PAD - DAY_GAP - leftW;
    const int innerH = height - 2 * DAY_PAD;
    const int rightX = DAY_PAD + leftW + DAY_GAP;

    const std::vector<PlannerItem>& items = itemsForDate(context, context->selected);
    buildDayTimeline(context, items, leftW, innerH);
    if (context->dayEdit.active) {
        buildDayEditor(context, rightW, innerH, rightX);
    } else {
        buildDayList(context, items, rightW, innerH, rightX);
    }
}

// ---------------------------------------------------------------------------
// Calendars panel: local calendars, CalDAV accounts and sync
// ---------------------------------------------------------------------------

std::string caldavSettingsPath(RosePlannerContext* context) {
    if (context->store.getRoot().empty()) return {};
    return context->store.getRoot() + "/settings.properties";
}

int parseSettingInt(const char* text, int fallback) {
    if (text == nullptr || text[0] == '\0') return fallback;
    char* end = nullptr;
    const long value = std::strtol(text, &end, 10);
    if (end == text) return fallback;
    return static_cast<int>(value);
}

void loadDayWindowOptions(RosePlannerContext* context) {
    context->dayStartMinutes = DAY_WINDOW_DEFAULT_START;
    context->dayEndMinutes = DAY_WINDOW_DEFAULT_END;
    context->defaultWeekView = false;
    context->bandedColumns = false;
    context->weekNumberTitle = false;
    context->defaultCalendarId = 0;
    const std::string path = caldavSettingsPath(context);
    if (path.empty()) return;
    Preferences* preferences = preferences_open(path.c_str());
    if (preferences == nullptr) return;
    char startText[16] {};
    char endText[16] {};
    char viewText[16] {};
    char bandedText[16] {};
    char weekNumberText[16] {};
    char defaultCalendarText[16] {};
    if (preferences_opt_string(preferences, DAY_START_SETTING, startText, sizeof(startText)) == ERROR_NONE) {
        context->dayStartMinutes = parseSettingInt(startText, DAY_WINDOW_DEFAULT_START);
    }
    if (preferences_opt_string(preferences, DAY_END_SETTING, endText, sizeof(endText)) == ERROR_NONE) {
        context->dayEndMinutes = parseSettingInt(endText, DAY_WINDOW_DEFAULT_END);
    }
    if (preferences_opt_string(preferences, DEFAULT_VIEW_SETTING, viewText, sizeof(viewText)) == ERROR_NONE) {
        context->defaultWeekView = std::string(viewText) == "week";
    }
    if (preferences_opt_string(preferences, BANDED_COLUMNS_SETTING, bandedText, sizeof(bandedText)) == ERROR_NONE) {
        context->bandedColumns = std::string(bandedText) == "1" || std::string(bandedText) == "true";
    }
    if (preferences_opt_string(preferences, WEEK_NUMBER_SETTING, weekNumberText, sizeof(weekNumberText)) == ERROR_NONE) {
        context->weekNumberTitle = std::string(weekNumberText) == "1" || std::string(weekNumberText) == "true";
    }
    if (preferences_opt_string(preferences, DEFAULT_CALENDAR_SETTING, defaultCalendarText, sizeof(defaultCalendarText)) == ERROR_NONE) {
        const int id = parseSettingInt(defaultCalendarText, 0);
        context->defaultCalendarId = id > 0 ? static_cast<uint32_t>(id) : 0;
    }
    preferences_close(preferences);
    normalizeDayWindow(context->dayStartMinutes, context->dayEndMinutes);
}

void saveDayWindowOptions(RosePlannerContext* context) {
    const std::string path = caldavSettingsPath(context);
    if (path.empty()) return;
    Preferences* preferences = preferences_open(path.c_str());
    if (preferences == nullptr) return;
    const std::string startText = std::to_string(context->dayStartMinutes);
    const std::string endText = std::to_string(context->dayEndMinutes);
    preferences_put_string(preferences, DAY_START_SETTING, startText.c_str());
    preferences_put_string(preferences, DAY_END_SETTING, endText.c_str());
    preferences_close(preferences);
}

void saveDefaultViewOption(RosePlannerContext* context) {
    const std::string path = caldavSettingsPath(context);
    if (path.empty()) return;
    Preferences* preferences = preferences_open(path.c_str());
    if (preferences == nullptr) return;
    preferences_put_string(preferences, DEFAULT_VIEW_SETTING, context->defaultWeekView ? "week" : "month");
    preferences_close(preferences);
}

void saveBandedColumnsOption(RosePlannerContext* context) {
    const std::string path = caldavSettingsPath(context);
    if (path.empty()) return;
    Preferences* preferences = preferences_open(path.c_str());
    if (preferences == nullptr) return;
    preferences_put_string(preferences, BANDED_COLUMNS_SETTING, context->bandedColumns ? "1" : "0");
    preferences_close(preferences);
}

void saveWeekNumberOption(RosePlannerContext* context) {
    const std::string path = caldavSettingsPath(context);
    if (path.empty()) return;
    Preferences* preferences = preferences_open(path.c_str());
    if (preferences == nullptr) return;
    preferences_put_string(preferences, WEEK_NUMBER_SETTING, context->weekNumberTitle ? "1" : "0");
    preferences_close(preferences);
}

void saveDefaultCalendarOption(RosePlannerContext* context) {
    const std::string path = caldavSettingsPath(context);
    if (path.empty()) return;
    Preferences* preferences = preferences_open(path.c_str());
    if (preferences == nullptr) return;
    const std::string value = std::to_string(context->defaultCalendarId);
    preferences_put_string(preferences, DEFAULT_CALENDAR_SETTING, value.c_str());
    preferences_close(preferences);
}

bool hasVibrationMotor() {
    Device* device = nullptr;
    if (device_get_first_active_by_type(&VIBRATION_TYPE, &device) == ERROR_NONE && device != nullptr) {
        device_put(device);
        return true;
    }
    return false;
}

void loadDailySummaryOptions(RosePlannerContext* context) {
    context->dailySummaryEnabled = false;
    context->dailySummaryMinutes = DAILY_SUMMARY_DEFAULT_MINUTES;
    context->dailySummaryPending = true;
    context->dailySummaryEvents = true;
    context->dailySummaryDue = true;
    context->notifyVibrate = false;
    context->vibrationAvailable = hasVibrationMotor();
    const std::string path = caldavSettingsPath(context);
    if (path.empty()) return;
    Preferences* preferences = preferences_open(path.c_str());
    if (preferences == nullptr) return;
    char buffer[16] {};
    const auto readFlag = [&](const char* key, bool fallback) {
        if (preferences_opt_string(preferences, key, buffer, sizeof(buffer)) != ERROR_NONE) return fallback;
        return std::string(buffer) == "1" || std::string(buffer) == "true";
    };
    context->dailySummaryEnabled = readFlag(DAILY_SUMMARY_ENABLED_SETTING, false);
    context->dailySummaryPending = readFlag(DAILY_SUMMARY_PENDING_SETTING, true);
    context->dailySummaryEvents = readFlag(DAILY_SUMMARY_EVENTS_SETTING, true);
    context->dailySummaryDue = readFlag(DAILY_SUMMARY_DUE_SETTING, true);
    context->notifyVibrate = readFlag(NOTIFY_VIBRATE_SETTING, false);
    if (preferences_opt_string(preferences, DAILY_SUMMARY_TIME_SETTING, buffer, sizeof(buffer)) == ERROR_NONE) {
        context->dailySummaryMinutes = parseSettingInt(buffer, DAILY_SUMMARY_DEFAULT_MINUTES);
    }
    preferences_close(preferences);
    DailySummarySettings settings;
    settings.minutes = context->dailySummaryMinutes;
    normalizeDailySummarySettings(settings);
    context->dailySummaryMinutes = settings.minutes;
}

void saveDailySummaryOptions(RosePlannerContext* context) {
    const std::string path = caldavSettingsPath(context);
    if (path.empty()) return;
    Preferences* preferences = preferences_open(path.c_str());
    if (preferences == nullptr) return;
    preferences_put_string(preferences, DAILY_SUMMARY_ENABLED_SETTING, context->dailySummaryEnabled ? "1" : "0");
    const std::string timeText = std::to_string(context->dailySummaryMinutes);
    preferences_put_string(preferences, DAILY_SUMMARY_TIME_SETTING, timeText.c_str());
    preferences_put_string(preferences, DAILY_SUMMARY_PENDING_SETTING, context->dailySummaryPending ? "1" : "0");
    preferences_put_string(preferences, DAILY_SUMMARY_EVENTS_SETTING, context->dailySummaryEvents ? "1" : "0");
    preferences_put_string(preferences, DAILY_SUMMARY_DUE_SETTING, context->dailySummaryDue ? "1" : "0");
    preferences_put_string(preferences, NOTIFY_VIBRATE_SETTING, context->notifyVibrate ? "1" : "0");
    preferences_close(preferences);
}

std::string caldavPasswordKey(uint32_t accountId) {
    return "caldav_account_" + std::to_string(accountId) + "_password";
}

std::string loadAccountPassword(RosePlannerContext* context, uint32_t accountId) {
    const std::string path = caldavSettingsPath(context);
    if (path.empty()) return {};
    Preferences* preferences = preferences_open(path.c_str());
    if (preferences == nullptr) return {};
    char buffer[256] {};
    std::string password;
    if (preferences_opt_string(preferences, caldavPasswordKey(accountId).c_str(), buffer, sizeof(buffer)) == ERROR_NONE) {
        password = buffer;
    }
    preferences_close(preferences);
    return password;
}

void saveAccountPassword(RosePlannerContext* context, uint32_t accountId, const std::string& password) {
    const std::string path = caldavSettingsPath(context);
    if (path.empty()) return;
    Preferences* preferences = preferences_open(path.c_str());
    if (preferences == nullptr) return;
    preferences_put_string(preferences, caldavPasswordKey(accountId).c_str(), password.c_str());
    preferences_close(preferences);
}

std::string caldavProviderKey(uint32_t accountId) {
    return "caldav_account_" + std::to_string(accountId) + "_provider";
}

void saveAccountProvider(RosePlannerContext* context, uint32_t accountId, int provider) {
    const std::string path = caldavSettingsPath(context);
    if (path.empty()) return;
    Preferences* preferences = preferences_open(path.c_str());
    if (preferences == nullptr) return;
    const char* value = provider == 1 ? "parden" : (provider == 2 ? "ics" : "custom");
    preferences_put_string(preferences, caldavProviderKey(accountId).c_str(), value);
    preferences_close(preferences);
}

/** 0 = Custom CalDAV, 1 = PARDEN, 2 = HTTPS .ics subscription. */
int loadAccountProvider(RosePlannerContext* context, uint32_t accountId) {
    const std::string path = caldavSettingsPath(context);
    if (path.empty()) return 0;
    Preferences* preferences = preferences_open(path.c_str());
    if (preferences == nullptr) return 0;
    char value[16] {};
    int provider = 0;
    if (preferences_opt_string(preferences, caldavProviderKey(accountId).c_str(), value, sizeof(value)) == ERROR_NONE) {
        const std::string text(value);
        if (text == "parden") provider = 1;
        else if (text == "ics") provider = 2;
    }
    preferences_close(preferences);
    return provider;
}

std::string hostFromUrl(const std::string& url) {
    const size_t scheme = url.find("://");
    const size_t start = scheme == std::string::npos ? 0 : scheme + 3;
    const size_t slash = url.find('/', start);
    std::string host = url.substr(start, slash == std::string::npos ? std::string::npos : slash - start);
    return host.empty() ? "CalDAV" : host;
}

std::string readTextArea(lv_obj_t* object) {
    return object == nullptr ? std::string() : std::string(lv_textarea_get_text(object));
}

std::string trimCopy(const std::string& text) {
    return trim(text);
}

void buildCaldavAccountForm(RosePlannerContext* context, int width, int height) {
    const lv_font_t* smallFont = lvgl_get_text_font(FONT_SIZE_SMALL);
    const lv_font_t* defaultFont = lvgl_get_text_font(FONT_SIZE_DEFAULT);
    const lv_color_t ink = context->surfaces.ink;
    const lv_color_t primary = context->surfaces.primary;

    constexpr int PANEL_PAD = 16;
    const int contentW = width - 2 * PANEL_PAD;
    const int panelH = height - 2 * PANEL_PAD;
    const bool busy = context->caldavBusy;
    const bool parden = context->caldavDraftProvider == 1;
    const bool ics = context->caldavDraftProvider == 2;

    createDayLabel(context->calendarsPanel, ics ? "ICS subscription" : "CalDAV account", PANEL_PAD, PANEL_PAD, 0, 0,
                   defaultFont, ink, OPA_FULL);

    constexpr int CANCEL_W = 96;
    constexpr int CONNECT_W = 156;
    constexpr int BUTTON_H = 44;
    const int connectX = PANEL_PAD + contentW - CONNECT_W;
    createDayButton(context->calendarsPanel,
                    busy ? (ics ? "Subscribing..." : "Connecting...") : (ics ? "Subscribe" : "Connect"),
                    connectX, PANEL_PAD - 2, CONNECT_W, BUTTON_H, primary, inkOn(primary), ink, 0, defaultFont,
                    onCaldavConnectClicked, context);
    createDayButton(context->calendarsPanel, "Cancel", connectX - 8 - CANCEL_W, PANEL_PAD - 2, CANCEL_W, BUTTON_H,
                    context->surfaces.weekdayCell, ink, ink, 55, defaultFont, onCaldavCancelClicked, context);

    const int boxTop = PANEL_PAD + 58;
    const int boxH = panelH - 58;
    if (boxH <= 120) return;
    lv_obj_t* box = createDayBox(context->calendarsPanel, PANEL_PAD, boxTop, contentW, boxH);
    constexpr int FIELD_X = 18;
    const int fieldW = contentW - 2 * FIELD_X;

    // Provider preset: all resulting fields stay editable and are saved in the
    // account settings; PARDEN is just the cloudflared SSOT endpoint preset.
    createDayLabel(box, "Provider", FIELD_X, 12, 0, 0, smallFont, ink, 205);
    constexpr int PROVIDER_X = 96;
    constexpr int PROVIDER_W = 124;
    constexpr int PROVIDER_H = 38;
    const bool custom = !parden && !ics;
    createDayButton(box, "PARDEN", PROVIDER_X, 1, PROVIDER_W, PROVIDER_H,
                    parden ? primary : context->surfaces.nightCell, parden ? inkOn(primary) : ink, ink,
                    parden ? 0 : 55, smallFont, onCaldavPardenClicked, context);
    createDayButton(box, "Custom", PROVIDER_X + PROVIDER_W + 8, 1, PROVIDER_W, PROVIDER_H,
                    custom ? primary : context->surfaces.nightCell, custom ? inkOn(primary) : ink, ink,
                    custom ? 0 : 55, smallFont, onCaldavCustomClicked, context);
    createDayButton(box, "ICS", PROVIDER_X + 2 * (PROVIDER_W + 8), 1, PROVIDER_W, PROVIDER_H,
                    ics ? primary : context->surfaces.nightCell, ics ? inkOn(primary) : ink, ink,
                    ics ? 0 : 55, smallFont, onCaldavIcsClicked, context);

    createDayLabel(box, ics ? "ICS URL" : "Server URL", FIELD_X, 56, 0, 0, smallFont, ink, 205);
    context->caldavUrlInput = createDayTextArea(context, box, FIELD_X, 80, fieldW, 44, true,
                                                ics ? "https://example.com/calendar.ics"
                                                    : (parden ? PARDEN_CALDAV_SERVER : "https://your-server.example"), 400);
    lv_textarea_set_text(context->caldavUrlInput, context->caldavDraftUrl.c_str());

    if (ics) {
        createDayLabel(box, "HTTPS link to an .ics calendar feed (webcal:// is converted to HTTPS).", FIELD_X, 140,
                       fieldW, 0, smallFont, ink, 205);
        createDayLabel(box, "Read-only subscription: synced on launch, manual refresh and sync.", FIELD_X, 184, fieldW, 0,
                       smallFont, ink, 165);
        createDayLabel(box, "No username or password is needed for public HTTPS feeds.", FIELD_X, 228, fieldW, 0,
                       smallFont, ink, 165);
    } else {
        createDayLabel(box, "Username", FIELD_X, 134, 0, 0, smallFont, ink, 205);
        context->caldavUserInput = createDayTextArea(context, box, FIELD_X, 158, fieldW, 44, true,
                                                     parden ? "PARDEN username" : "CalDAV username", 100);
        lv_textarea_set_text(context->caldavUserInput, context->caldavDraftUser.c_str());

        createDayLabel(box, "Password", FIELD_X, 212, 0, 0, smallFont, ink, 205);
        context->caldavPasswordInput = createDayTextArea(context, box, FIELD_X, 236, fieldW, 44, true,
                                                         parden ? "PARDEN password" : "Password or app password", 128);
        lv_textarea_set_password_mode(context->caldavPasswordInput, true);
        lv_textarea_set_text(context->caldavPasswordInput, context->caldavDraftPassword.c_str());

        createDayLabel(box, "Calendars", FIELD_X, 290, 0, 0, smallFont, ink, 205);
        context->caldavCalendarsInput = createDayTextArea(
            context, box, FIELD_X, 314, fieldW, 44, true,
            parden ? "ingest-and-info, journal (paths, comma-separated)" : "personal, work (names or paths, comma-separated)", 400);
        lv_textarea_set_text(context->caldavCalendarsInput, context->caldavDraftCalendars.c_str());
    }

    const std::string message = busy ? "Checking calendars on the server..." : context->caldavMessage;
    if (!message.empty()) {
        lv_obj_t* label = createDayLabel(box, message.c_str(), FIELD_X, 370, fieldW, 0, smallFont, ink, 225);
        lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_WRAP);
        lv_obj_set_style_text_color(label, busy ? ink : swatchColor(5), LV_PART_MAIN);
    }
    createDayLabel(box,
                   ics ? "Subscribed ICS feeds are read-only; recurring events import once at DTSTART for now."
                       : (parden
                              ? "PARDEN is the cloudflared SSOT endpoint; use calendar paths such as ingest-and-info, journal."
                              : "Password stays in app settings, not planner.db. Recurring events import once at DTSTART for now."),
                   FIELD_X, 430, fieldW, 0, smallFont, ink, 140);
}

void buildCalendarEditor(RosePlannerContext* context, int width, int height) {
    const lv_font_t* iconFont = lvgl_get_shared_icon_default_font();
    const lv_color_t ink = context->surfaces.ink;
    const lv_color_t primary = context->surfaces.primary;

    constexpr int PANEL_PAD = 16;
    const int contentW = width - 2 * PANEL_PAD;
    const int panelH = height - 2 * PANEL_PAD;

    // Glyph header: calendar + pencil on the left, Cancel and Save on the
    // right. The name field and colour swatches carry glyph cues too.
    createDayLabel(context->calendarsPanel, LVGL_ICON_SHARED_CALENDAR_MONTH LVGL_ICON_SHARED_EDIT, PANEL_PAD,
                   PANEL_PAD - 2, 0, 0, iconFont, ink, OPA_FULL);

    constexpr int ACTION_W = 60;
    constexpr int ACTION_H = 44;
    int actionX = PANEL_PAD + contentW - ACTION_W;
    createDayButton(context->calendarsPanel, LVGL_ICON_SHARED_CHECK, actionX, PANEL_PAD - 2, ACTION_W, ACTION_H, primary,
                    inkOn(primary), ink, 0, iconFont, onCalendarEditSaveClicked, context);
    actionX -= 8 + ACTION_W;
    createDayButton(context->calendarsPanel, LVGL_ICON_SHARED_CLOSE, actionX, PANEL_PAD - 2, ACTION_W, ACTION_H,
                    context->surfaces.weekdayCell, ink, ink, 55, iconFont, onCalendarEditCancelClicked, context);

    const int boxTop = PANEL_PAD + 58;
    const int boxH = panelH - 58;
    if (boxH <= 120) return;
    lv_obj_t* box = createDayBox(context->calendarsPanel, PANEL_PAD, boxTop, contentW, boxH);
    constexpr int FIELD_X = 18;
    constexpr int GLYPH_COL = 46;
    const int fieldW = contentW - 2 * FIELD_X - GLYPH_COL;

    createDayLabel(box, LVGL_ICON_SHARED_EDIT, FIELD_X, 33, 0, 0, iconFont, ink, 220);
    context->calendarNameInput = createDayTextArea(context, box, FIELD_X + GLYPH_COL, 28, fieldW, 48, true,
                                                   "Calendar name", 80);
    lv_textarea_set_text(context->calendarNameInput, context->calendarEditName.c_str());

    createDayLabel(box, LVGL_ICON_SHARED_PALETTE, FIELD_X, 122, 0, 0, iconFont, ink, 220);
    constexpr int SWATCH = 48;
    constexpr int SWATCH_STEP = 58;
    for (int index = 0; index < ROSE_SWATCH_COUNT; ++index) {
        lv_obj_t* swatch = createDayBox(box, FIELD_X + GLYPH_COL + index * SWATCH_STEP, 116, SWATCH, SWATCH);
        lv_obj_set_clickable(swatch, true);
        lv_obj_set_style_radius(swatch, 0, LV_PART_MAIN);
        lv_obj_set_style_bg_color(swatch, swatchColor(index), LV_PART_MAIN);
        lv_obj_set_style_bg_opa(swatch, OPA_FULL, LV_PART_MAIN);
        if (context->calendarEditColor == index) {
            lv_obj_set_style_outline_width(swatch, 3, LV_PART_MAIN);
            lv_obj_set_style_outline_color(swatch, ink, LV_PART_MAIN);
            lv_obj_set_style_outline_opa(swatch, OPA_FULL, LV_PART_MAIN);
            lv_obj_set_style_outline_pad(swatch, 2, LV_PART_MAIN);
        }
        lv_obj_set_user_data(swatch, reinterpret_cast<void*>(static_cast<uintptr_t>(index + 1)));
        lv_obj_set_state(swatch, LV_STATE_CHECKED, context->calendarEditColor == index);
        lv_obj_add_event_cb(swatch, onCalendarEditColorClicked, LV_EVENT_CLICKED, context);
    }
}

void refreshCalendarsPanel(RosePlannerContext* context) {
    if (context->calendarsPanel == nullptr || context->rebuildingCalendars) return;
    const int32_t width = lv_obj_get_width(context->calendarsPanel);
    const int32_t height = lv_obj_get_height(context->calendarsPanel);
    if (context->watchMode) {
        if (width > 0 && height > 0) buildWatchCalendarsPanel(context, width, height);
        return;
    }
    if (width < 360 || height < 240) return;
    // Layout updates below may emit size-change events; ignore them while the
    // children are being replaced so LVGL never walks a half-built panel.
    context->rebuildingCalendars = true;
    releaseKeyboard();
    context->caldavUrlInput = nullptr;
    context->caldavUserInput = nullptr;
    context->caldavPasswordInput = nullptr;
    context->caldavCalendarsInput = nullptr;
    context->calendarNameInput = nullptr;
    lv_obj_clean(context->calendarsPanel);

    if (context->caldavFormOpen) {
        buildCaldavAccountForm(context, width, height);
        lv_obj_update_layout(context->calendarsPanel);
        context->rebuildingCalendars = false;
        return;
    }
    if (context->calendarEditOpen) {
        buildCalendarEditor(context, width, height);
        lv_obj_update_layout(context->calendarsPanel);
        context->rebuildingCalendars = false;
        return;
    }

    const lv_font_t* smallFont = lvgl_get_text_font(FONT_SIZE_SMALL);
    const lv_font_t* defaultFont = lvgl_get_text_font(FONT_SIZE_DEFAULT);
    const lv_font_t* largeFont = lvgl_get_text_font(FONT_SIZE_LARGE);
    const lv_font_t* iconFont = lvgl_get_shared_icon_default_font();
    const int iconH = static_cast<int>(lvgl_get_shared_icon_default_font_height());
    const lv_color_t ink = context->surfaces.ink;
    const lv_color_t primary = context->surfaces.primary;

    constexpr int PANEL_PAD = 16;
    constexpr int HEADER_BTN_H = 44;
    constexpr int ACTION_W = 60;
    const int contentW = width - 2 * PANEL_PAD;
    const int panelH = height - 2 * PANEL_PAD;

    // Glyphs replace the worded heading and action buttons: calendar glyph +
    // calendar count, then icon buttons for Sync, Add account and Add calendar.
    const int iconY = PANEL_PAD + (HEADER_BTN_H - iconH) / 2;
    createDayLabel(context->calendarsPanel, LVGL_ICON_SHARED_CALENDAR_MONTH, PANEL_PAD, iconY, 0, 0, iconFont, ink,
                   OPA_FULL);
    const std::string calendarCount = std::to_string(context->data.calendars.size());
    createDayLabel(context->calendarsPanel, calendarCount.c_str(), PANEL_PAD + 46, PANEL_PAD, 0, 0, defaultFont, ink,
                   OPA_FULL);

    int actionX = PANEL_PAD + contentW - ACTION_W;
    createDayButton(context->calendarsPanel, LVGL_ICON_SHARED_ADD, actionX, PANEL_PAD - 2, ACTION_W, HEADER_BTN_H,
                    primary, inkOn(primary), ink, 0, iconFont, onCalendarAddClicked, context);
    actionX -= 8 + ACTION_W;
    createDayButton(context->calendarsPanel, LVGL_ICON_SHARED_CLOUD, actionX, PANEL_PAD - 2, ACTION_W, HEADER_BTN_H,
                    context->surfaces.weekdayCell, ink, ink, 55, iconFont, onCaldavAddAccountClicked, context);
    if (!context->data.accounts.empty()) {
        actionX -= 8 + ACTION_W;
        createDayButton(context->calendarsPanel, LVGL_ICON_SHARED_REFRESH, actionX, PANEL_PAD - 2, ACTION_W,
                        HEADER_BTN_H, context->surfaces.weekdayCell, ink, ink, 55, iconFont, onCaldavSyncClicked,
                        context);
    }

    if (!context->syncStatus.empty()) {
        createDayLabel(context->calendarsPanel, context->syncStatus.c_str(), PANEL_PAD + 2, PANEL_PAD + 70, contentW, 0,
                       smallFont, ink, 215);
    }

    const int listTop = PANEL_PAD + 106;
    const int listH = panelH - 106;
    if (listH <= 40) {
        context->rebuildingCalendars = false;
        return;
    }
    lv_obj_t* list = createDayBox(context->calendarsPanel, PANEL_PAD, listTop, contentW, listH);
    lv_obj_set_scrollable(list, true);
    lv_obj_set_scroll_dir(list, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(list, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(list, 10, LV_PART_MAIN);

    constexpr int ROW_H = 96;
    constexpr int BTN_W = 60;
    constexpr int BTN_H = 44;
    constexpr int DEFAULT_BTN_W = 112;
    const int rowW = contentW - 8;
    const uint32_t effectiveDefault = targetCalendarForNewItems(context);

    for (const PlannerCalendar& calendar : context->data.calendars) {
        lv_obj_t* row = createDayBox(list, 0, 0, rowW, ROW_H);
        lv_obj_set_style_radius(row, 0, LV_PART_MAIN);
        lv_obj_set_style_bg_color(row, context->surfaces.weekdayCell, LV_PART_MAIN);
        lv_obj_set_style_bg_opa(row, OPA_FULL, LV_PART_MAIN);

        lv_obj_t* swatch = createDayBox(row, 16, (ROW_H - 22) / 2, 22, 22);
        lv_obj_set_style_radius(swatch, 0, LV_PART_MAIN);
        lv_obj_set_style_bg_color(swatch, swatchColor(calendar.color), LV_PART_MAIN);
        lv_obj_set_style_bg_opa(swatch, calendar.visible ? OPA_FULL : 80, LV_PART_MAIN);
        if (!calendar.visible) {
            lv_obj_set_style_border_width(swatch, 1, LV_PART_MAIN);
            lv_obj_set_style_border_color(swatch, ink, LV_PART_MAIN);
            lv_obj_set_style_border_opa(swatch, 90, LV_PART_MAIN);
        }
        // Tapping the colour swatch opens the same rename/colour editor as the
        // pencil button.
        lv_obj_set_clickable(swatch, true);
        lv_obj_set_user_data(swatch, reinterpret_cast<void*>(static_cast<uintptr_t>(calendar.id)));
        lv_obj_add_event_cb(swatch, onCalendarEditClicked, LV_EVENT_CLICKED, context);

        const size_t itemCount = countCalendarItems(context->data, calendar.id);
        const bool canDelete = calendar.id != PLANNER_DEFAULT_CALENDAR_ID &&
            calendar.accountId == PLANNER_LOCAL_ACCOUNT_ID && itemCount == 0;
        int buttonX = rowW - 12 - BTN_W;
        const int buttonY = (ROW_H - BTN_H) / 2;

        lv_obj_t* toggle = createDayButton(
            row, calendar.visible ? LVGL_ICON_SHARED_CHECK : LVGL_ICON_SHARED_CLOSE, buttonX, buttonY, BTN_W, BTN_H,
            calendar.visible ? context->surfaces.weekdayCell : context->surfaces.nightCell, ink, ink, 55, iconFont,
            onCalendarToggleClicked, context);
        lv_obj_set_user_data(toggle, reinterpret_cast<void*>(static_cast<uintptr_t>(calendar.id)));
        buttonX -= 8 + BTN_W;
        lv_obj_t* editButton = createDayButton(row, LVGL_ICON_SHARED_EDIT, buttonX, buttonY, BTN_W, BTN_H,
                                               context->surfaces.weekdayCell, ink, ink, 55, iconFont,
                                               onCalendarEditClicked, context);
        lv_obj_set_user_data(editButton, reinterpret_cast<void*>(static_cast<uintptr_t>(calendar.id)));
        if (canDelete) {
            buttonX -= 8 + BTN_W;
            const lv_color_t danger = swatchColor(5);
            lv_obj_t* removeButton = createDayButton(row, LVGL_ICON_SHARED_DELETE, buttonX, buttonY, BTN_W, BTN_H,
                                                     danger, inkOn(danger), ink, 0, iconFont,
                                                     onCalendarDeleteClicked, context);
            lv_obj_set_user_data(removeButton, reinterpret_cast<void*>(static_cast<uintptr_t>(calendar.id)));
        }
        // Default target for new items (quick add and the Day editor).
        const bool isDefault = calendar.id == effectiveDefault;
        buttonX -= 8 + DEFAULT_BTN_W;
        lv_obj_t* defaultButton = createDayButton(
            row, "Default", buttonX, buttonY, DEFAULT_BTN_W, BTN_H,
            isDefault ? primary : context->surfaces.weekdayCell, isDefault ? inkOn(primary) : ink, ink,
            isDefault ? 0 : 55, smallFont, onCalendarDefaultClicked, context);
        lv_obj_set_user_data(defaultButton, reinterpret_cast<void*>(static_cast<uintptr_t>(calendar.id)));
        lv_obj_set_state(defaultButton, LV_STATE_CHECKED, isDefault);

        const int textX = 52;
        const int textW = std::max(60, buttonX - textX - 12);
        lv_obj_t* name = lv_label_create(row);
        lv_label_set_text(name, calendar.name.c_str());
        lv_label_set_long_mode(name, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_pos(name, textX, 6);
        lv_obj_set_size(name, textW, 50);
        lv_obj_set_style_text_font(name, largeFont, LV_PART_MAIN);
        lv_obj_set_style_text_color(name, ink, LV_PART_MAIN);
        lv_obj_set_style_text_opa(name, calendar.visible ? OPA_FULL : 150, LV_PART_MAIN);

        std::string info;
        if (calendar.accountId == PLANNER_LOCAL_ACCOUNT_ID) {
            info = "Local calendar";
        } else {
            const PlannerAccount* account = findAccount(context->data, calendar.accountId);
            info = account != nullptr ? account->name : "Remote account";
            if (account != nullptr && loadAccountProvider(context, account->id) == 2) {
                info += " - ICS subscription";
            } else {
                info += calendar.readOnly ? " - read-only CalDAV" : " - CalDAV";
            }
        }
        info += " - " + std::to_string(itemCount) + (itemCount == 1 ? " item" : " items");
        if (isDefault) info += " - default";
        if (!calendar.visible) info += " - hidden";
        createDayLabel(row, info.c_str(), textX, 56, textW, 0, smallFont, ink, 170);
    }
    // Compute the new children's coordinates before the next refresh checks visibility.
    lv_obj_update_layout(context->calendarsPanel);
    context->rebuildingCalendars = false;
}

void onCalendarDefaultClicked(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    auto* target = static_cast<lv_obj_t*>(lv_event_get_current_target(event));
    const auto id = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(lv_obj_get_user_data(target)));
    if (findCalendar(context->data, id) == nullptr) return;
    context->defaultCalendarId = id;
    saveDefaultCalendarOption(context);
    scheduleCalendarsRefresh(context);
}

void onCalendarEditClicked(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    auto* target = static_cast<lv_obj_t*>(lv_event_get_current_target(event));
    const auto id = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(lv_obj_get_user_data(target)));
    PlannerCalendar* calendar = findCalendar(context->data, id);
    if (calendar == nullptr) return;
    resetCalendarEdit(context);
    context->caldavFormOpen = false;
    context->caldavMessage.clear();
    context->calendarEditOpen = true;
    context->calendarEditId = id;
    context->calendarEditName = calendar->name;
    context->calendarEditColor = calendar->color;
    scheduleCalendarsRefresh(context);
}

void onCalendarEditColorClicked(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    if (!context->calendarEditOpen) return;
    if (context->calendarNameInput != nullptr) context->calendarEditName = readTextArea(context->calendarNameInput);
    auto* target = static_cast<lv_obj_t*>(lv_event_get_current_target(event));
    const auto raw = reinterpret_cast<uintptr_t>(lv_obj_get_user_data(target));
    if (raw == 0 || raw > ROSE_SWATCH_COUNT) return;
    context->calendarEditColor = static_cast<int>(raw - 1);
    scheduleCalendarsRefresh(context);
}

void onCalendarEditSaveClicked(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    if (!context->calendarEditOpen) return;
    PlannerCalendar* calendar = findCalendar(context->data, context->calendarEditId);
    if (calendar != nullptr) {
        const std::string name = trimCopy(readTextArea(context->calendarNameInput));
        if (!name.empty()) calendar->name = name;
        if (context->calendarEditColor >= 0 && context->calendarEditColor < ROSE_SWATCH_COUNT) {
            calendar->color = static_cast<uint8_t>(context->calendarEditColor);
        }
        persistItems(context);
    }
    resetCalendarEdit(context);
    scheduleCalendarsRefresh(context);
}

void onCalendarEditCancelClicked(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    resetCalendarEdit(context);
    scheduleCalendarsRefresh(context);
}

void onCalendarToggleClicked(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    auto* button = static_cast<lv_obj_t*>(lv_event_get_current_target(event));
    const auto raw = reinterpret_cast<uintptr_t>(lv_obj_get_user_data(button));
    PlannerCalendar* calendar = findCalendar(context->data, static_cast<uint32_t>(raw));
    if (calendar == nullptr) return;
    calendar->visible = !calendar->visible;
    persistItems(context);
    scheduleCalendarsRefresh(context);
}

void onCalendarAddClicked(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    addLocalCalendar(context->data);
    persistItems(context);
    scheduleCalendarsRefresh(context);
}

void onCalendarDeleteClicked(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    auto* button = static_cast<lv_obj_t*>(lv_event_get_current_target(event));
    const auto id = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(lv_obj_get_user_data(button)));
    if (id == PLANNER_DEFAULT_CALENDAR_ID) return;
    PlannerCalendar* calendar = findCalendar(context->data, id);
    if (calendar == nullptr || calendar->accountId != PLANNER_LOCAL_ACCOUNT_ID) return;
    if (countCalendarItems(context->data, id) != 0) return;

    std::vector<PlannerCalendar>& calendars = context->data.calendars;
    calendars.erase(std::remove_if(calendars.begin(), calendars.end(), [&](const PlannerCalendar& entry) {
        return entry.id == id;
    }), calendars.end());
    std::vector<PlannerTombstone>& tombstones = context->data.tombstones;
    tombstones.erase(std::remove_if(tombstones.begin(), tombstones.end(), [&](const PlannerTombstone& tombstone) {
        return tombstone.calendarId == id;
    }), tombstones.end());
    if (context->defaultCalendarId == id) {
        context->defaultCalendarId = 0;
        saveDefaultCalendarOption(context);
    }
    persistItems(context);
    scheduleCalendarsRefresh(context);
}

void refreshOptionsPanel(RosePlannerContext* context) {
    if (context->optionsPanel == nullptr || context->rebuildingOptions) return;
    const int32_t width = lv_obj_get_width(context->optionsPanel);
    const int32_t height = lv_obj_get_height(context->optionsPanel);
    if (context->watchMode) {
        if (width > 0 && height > 0) buildWatchOptionsPanel(context, width, height);
        return;
    }
    if (width < 360 || height < 240) return;
    context->rebuildingOptions = true;
    const int32_t optionsScrollY = lv_obj_get_scroll_y(context->optionsPanel);
    releaseKeyboard();
    lv_obj_clean(context->optionsPanel);

    const lv_font_t* smallFont = lvgl_get_text_font(FONT_SIZE_SMALL);
    const lv_font_t* defaultFont = lvgl_get_text_font(FONT_SIZE_DEFAULT);
    const lv_font_t* iconFont = lvgl_get_shared_icon_default_font();
    const int iconH = static_cast<int>(lvgl_get_shared_icon_default_font_height());
    const lv_color_t ink = context->surfaces.ink;
    const lv_color_t primary = context->surfaces.primary;
    constexpr int PANEL_PAD = 16;
    const int contentW = width - 2 * PANEL_PAD;

    // Glyph heading (day bulb + night moon) followed by a card previewing the
    // current day/night ranges and two one-hour steppers.
    createDayLabel(context->optionsPanel, LVGL_ICON_SHARED_LIGHTBULB LVGL_ICON_SHARED_BEDTIME, PANEL_PAD,
                   PANEL_PAD - 2, 0, 0, iconFont, ink, OPA_FULL);

    const int cardTop = PANEL_PAD + 56;
    constexpr int CARD_H = 170;
    lv_obj_t* card = createDayBox(context->optionsPanel, PANEL_PAD, cardTop, contentW, CARD_H);
    lv_obj_set_style_radius(card, 0, LV_PART_MAIN);
    lv_obj_set_style_bg_color(card, context->surfaces.weekdayCell, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(card, OPA_FULL, LV_PART_MAIN);

    const std::string dayRange =
        formatHourBoundary(context->dayStartMinutes) + "-" + formatHourBoundary(context->dayEndMinutes);
    const std::string nightRange =
        formatHourBoundary(context->dayEndMinutes) + "-" + formatHourBoundary(context->dayStartMinutes);
    const int half = contentW / 2;

    // Day preview (left half): bulb + hour range + swatch.
    createDayLabel(card, LVGL_ICON_SHARED_LIGHTBULB, 18, 14, 0, 0, iconFont, ink, 215);
    createDayLabel(card, dayRange.c_str(), 64, 15, 0, 0, defaultFont, ink, OPA_FULL);
    lv_obj_t* daySwatch = createDayBox(card, 194, 26, 16, 16);
    lv_obj_set_style_radius(daySwatch, 0, LV_PART_MAIN);
    lv_obj_set_style_bg_color(daySwatch, context->surfaces.weekdayCell, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(daySwatch, OPA_FULL, LV_PART_MAIN);
    lv_obj_set_style_border_width(daySwatch, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(daySwatch, ink, LV_PART_MAIN);
    lv_obj_set_style_border_opa(daySwatch, 70, LV_PART_MAIN);

    // Night preview (right half): moon + hour range + swatch.
    createDayLabel(card, LVGL_ICON_SHARED_BEDTIME, half + 18, 14, 0, 0, iconFont, ink, 215);
    createDayLabel(card, nightRange.c_str(), half + 64, 15, 0, 0, defaultFont, ink, OPA_FULL);
    lv_obj_t* nightSwatch = createDayBox(card, half + 194, 26, 16, 16);
    lv_obj_set_style_radius(nightSwatch, 0, LV_PART_MAIN);
    lv_obj_set_style_bg_color(nightSwatch, context->surfaces.nightCell, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(nightSwatch, OPA_FULL, LV_PART_MAIN);
    lv_obj_set_style_border_width(nightSwatch, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(nightSwatch, ink, LV_PART_MAIN);
    lv_obj_set_style_border_opa(nightSwatch, 70, LV_PART_MAIN);

    // Stepper rows: [Day starts] [-] 06:00 [+], [Day ends] [-] 18:00 [+].
    constexpr int BTN_W = 56;
    constexpr int BTN_H = 44;
    constexpr int TIME_W = 120;
    constexpr int GAP = 12;
    const int plusX = contentW - 18 - BTN_W;
    const int timeX = plusX - GAP - TIME_W;
    const int minusX = timeX - GAP - BTN_W;
    constexpr int LABEL_Y_1 = 65;
    constexpr int LABEL_Y_2 = 119;
    constexpr int BTN_Y_1 = 62;
    constexpr int BTN_Y_2 = 116;

    createDayLabel(card, "Day starts", 18, LABEL_Y_1 + 3, 0, 0, defaultFont, ink, OPA_FULL);
    createDayButton(card, "-", minusX, BTN_Y_1, BTN_W, BTN_H, context->surfaces.nightCell, ink, ink, 55, defaultFont,
                    onDayStartMinus, context);
    const std::string startText = formatClockBoundary(context->dayStartMinutes);
    lv_obj_t* startLabel =
        createDayLabel(card, startText.c_str(), timeX, BTN_Y_1 + 5, TIME_W, 0, defaultFont, ink, OPA_FULL);
    lv_obj_set_style_text_align(startLabel, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    createDayButton(card, "+", plusX, BTN_Y_1, BTN_W, BTN_H, primary, inkOn(primary), ink, 0, defaultFont,
                    onDayStartPlus, context);

    createDayLabel(card, "Day ends", 18, LABEL_Y_2 + 3, 0, 0, defaultFont, ink, OPA_FULL);
    createDayButton(card, "-", minusX, BTN_Y_2, BTN_W, BTN_H, context->surfaces.nightCell, ink, ink, 55, defaultFont,
                    onDayEndMinus, context);
    const std::string endText = formatClockBoundary(context->dayEndMinutes);
    lv_obj_t* endLabel =
        createDayLabel(card, endText.c_str(), timeX, BTN_Y_2 + 5, TIME_W, 0, defaultFont, ink, OPA_FULL);
    lv_obj_set_style_text_align(endLabel, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    createDayButton(card, "+", plusX, BTN_Y_2, BTN_W, BTN_H, primary, inkOn(primary), ink, 0, defaultFont,
                    onDayEndPlus, context);

    createDayLabel(context->optionsPanel, "Night is the rest of the day. Day view shading and legend follow these times.",
                   PANEL_PAD + 2, cardTop + CARD_H + 10, contentW, 0, smallFont, ink, 175);

    // Calendars entry: the calendar manager now lives under Options.
    constexpr int ENTRY_H = 68;
    const int entryTop = cardTop + CARD_H + 46;
    lv_obj_t* entry = createDayBox(context->optionsPanel, PANEL_PAD, entryTop, contentW, ENTRY_H);
    lv_obj_set_clickable(entry, true);
    lv_obj_set_style_radius(entry, 0, LV_PART_MAIN);
    lv_obj_set_style_bg_color(entry, context->surfaces.weekdayCell, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(entry, OPA_FULL, LV_PART_MAIN);
    lv_obj_add_event_cb(entry, onCalendarsViewClicked, LV_EVENT_CLICKED, context);
    const int entryGlyphY = (ENTRY_H - iconH) / 2;
    createDayLabel(entry, LVGL_ICON_SHARED_CALENDAR_MONTH, 18, entryGlyphY, 0, 0, iconFont, ink, OPA_FULL);
    createDayLabel(entry, "Calendars", 66, 14, 0, 0, defaultFont, ink, OPA_FULL);
    const std::string entryCount = std::to_string(context->data.calendars.size());
    lv_obj_t* countLabel =
        createDayLabel(entry, entryCount.c_str(), contentW - 154, 14, 80, 0, defaultFont, ink, 185);
    lv_obj_set_style_text_align(countLabel, LV_TEXT_ALIGN_RIGHT, LV_PART_MAIN);
    createDayLabel(entry, LVGL_ICON_SHARED_KEYBOARD_ARROW_RIGHT, contentW - 56, entryGlyphY, 0, 0, iconFont, ink, 190);

    // Default view: choose whether the app opens on the Monthly or Weekly board.
    constexpr int VIEW_CARD_H = 88;
    const int viewTop = entryTop + ENTRY_H + 10;
    lv_obj_t* viewCard = createDayBox(context->optionsPanel, PANEL_PAD, viewTop, contentW, VIEW_CARD_H);
    lv_obj_set_style_radius(viewCard, 0, LV_PART_MAIN);
    lv_obj_set_style_bg_color(viewCard, context->surfaces.weekdayCell, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(viewCard, OPA_FULL, LV_PART_MAIN);
    createDayLabel(viewCard, "Default view", 18, 8, 0, 0, defaultFont, ink, OPA_FULL);
    createDayLabel(viewCard, "Board shown when RosePlanner opens", 18, 48, 0, 0, smallFont, ink, 155);
    constexpr int VIEW_BTN_W = 150;
    constexpr int VIEW_BTN_H = 44;
    const int monthlyX = contentW - 18 - VIEW_BTN_W * 2 - 12;
    const int weeklyX = monthlyX + VIEW_BTN_W + 12;
    constexpr int VIEW_BTN_Y = 22;
    const bool monthActive = !context->defaultWeekView;
    lv_obj_t* monthButton = createDayButton(viewCard, "Monthly", monthlyX, VIEW_BTN_Y, VIEW_BTN_W, VIEW_BTN_H,
                                            monthActive ? primary : context->surfaces.nightCell,
                                            monthActive ? inkOn(primary) : ink, ink, monthActive ? 0 : 55, smallFont,
                                            onDefaultMonthClicked, context);
    lv_obj_set_state(monthButton, LV_STATE_CHECKED, monthActive);
    lv_obj_t* weekButton = createDayButton(viewCard, "Weekly", weeklyX, VIEW_BTN_Y, VIEW_BTN_W, VIEW_BTN_H,
                                           context->defaultWeekView ? primary : context->surfaces.nightCell,
                                           context->defaultWeekView ? inkOn(primary) : ink, ink,
                                           context->defaultWeekView ? 0 : 55, smallFont, onDefaultWeekClicked, context);
    lv_obj_set_state(weekButton, LV_STATE_CHECKED, context->defaultWeekView);

    // Daily summary: one notification at a chosen time with today's counts.
    constexpr int DAILY_CARD_H = 164;
    const int dailyTop = viewTop + VIEW_CARD_H + 10;
    lv_obj_t* dailyCard = createDayBox(context->optionsPanel, PANEL_PAD, dailyTop, contentW, DAILY_CARD_H);
    lv_obj_set_style_radius(dailyCard, 0, LV_PART_MAIN);
    lv_obj_set_style_bg_color(dailyCard, context->surfaces.weekdayCell, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(dailyCard, OPA_FULL, LV_PART_MAIN);
    createDayLabel(dailyCard, "Daily summary", 18, 8, 0, 0, defaultFont, ink, OPA_FULL);
    constexpr int SUMMARY_TOGGLE_W = 96;
    constexpr int SUMMARY_TOGGLE_H = 40;
    lv_obj_t* summaryToggle = createDayButton(
        dailyCard, context->dailySummaryEnabled ? "On" : "Off", contentW - 18 - SUMMARY_TOGGLE_W, 8, SUMMARY_TOGGLE_W,
        SUMMARY_TOGGLE_H, context->dailySummaryEnabled ? primary : context->surfaces.nightCell,
        context->dailySummaryEnabled ? inkOn(primary) : ink, ink, context->dailySummaryEnabled ? 0 : 55, defaultFont,
        onDailySummaryToggleClicked, context);
    lv_obj_set_state(summaryToggle, LV_STATE_CHECKED, context->dailySummaryEnabled);

    // Notify at: [-] 08:00 [+]
    constexpr int SUMMARY_BTN_W = 44;
    constexpr int SUMMARY_TIME_W = 90;
    constexpr int SUMMARY_GAP = 8;
    constexpr int SUMMARY_ROW_H = 40;
    constexpr int SUMMARY_TIME_Y = 50;
    const int summaryPlusX = contentW - 18 - SUMMARY_BTN_W;
    const int summaryTimeX = summaryPlusX - SUMMARY_GAP - SUMMARY_TIME_W;
    const int summaryMinusX = summaryTimeX - SUMMARY_GAP - SUMMARY_BTN_W;
    createDayLabel(dailyCard, "Notify at", 18, SUMMARY_TIME_Y, 0, 0, defaultFont, ink, OPA_FULL);
    createDayButton(dailyCard, "-", summaryMinusX, SUMMARY_TIME_Y, SUMMARY_BTN_W, SUMMARY_ROW_H,
                    context->surfaces.nightCell, ink, ink, 55, defaultFont, onDailySummaryMinus, context);
    const std::string summaryTime = formatClockBoundary(context->dailySummaryMinutes);
    lv_obj_t* summaryTimeLabel = createDayLabel(dailyCard, summaryTime.c_str(), summaryTimeX, SUMMARY_TIME_Y + 1,
                                                SUMMARY_TIME_W, SUMMARY_ROW_H, defaultFont, ink, OPA_FULL);
    lv_obj_set_style_text_align(summaryTimeLabel, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    createDayButton(dailyCard, "+", summaryPlusX, SUMMARY_TIME_Y, SUMMARY_BTN_W, SUMMARY_ROW_H, primary,
                    inkOn(primary), ink, 0, defaultFont, onDailySummaryPlus, context);

    // Counts to include: Pending tasks, Events, Tasks due.
    constexpr int CHIP_Y = 94;
    constexpr int CHIP_H = 32;
    constexpr int CHIP_GAP = 10;
    constexpr int PENDING_W = 200;
    constexpr int EVENTS_W = 140;
    constexpr int DUE_W = 170;
    lv_obj_t* pendingButton = createDayButton(
        dailyCard, "Pending tasks", 18, CHIP_Y, PENDING_W, CHIP_H,
        context->dailySummaryPending ? primary : context->surfaces.nightCell,
        context->dailySummaryPending ? inkOn(primary) : ink, ink, context->dailySummaryPending ? 0 : 55, smallFont,
        onDailySummaryPendingClicked, context);
    lv_obj_set_state(pendingButton, LV_STATE_CHECKED, context->dailySummaryPending);
    const int eventsX = 18 + PENDING_W + CHIP_GAP;
    lv_obj_t* eventsButton = createDayButton(
        dailyCard, "Events", eventsX, CHIP_Y, EVENTS_W, CHIP_H,
        context->dailySummaryEvents ? primary : context->surfaces.nightCell,
        context->dailySummaryEvents ? inkOn(primary) : ink, ink, context->dailySummaryEvents ? 0 : 55, smallFont,
        onDailySummaryEventsClicked, context);
    lv_obj_set_state(eventsButton, LV_STATE_CHECKED, context->dailySummaryEvents);
    const int dueX = eventsX + EVENTS_W + CHIP_GAP;
    lv_obj_t* dueButton = createDayButton(
        dailyCard, "Tasks due", dueX, CHIP_Y, DUE_W, CHIP_H,
        context->dailySummaryDue ? primary : context->surfaces.nightCell,
        context->dailySummaryDue ? inkOn(primary) : ink, ink, context->dailySummaryDue ? 0 : 55, smallFont,
        onDailySummaryDueClicked, context);
    lv_obj_set_state(dueButton, LV_STATE_CHECKED, context->dailySummaryDue);

    // Vibration: only offered when the device has a vibration motor.
    constexpr int VIBRATE_Y = 128;
    constexpr int VIBRATE_BTN_W = 140;
    constexpr int VIBRATE_BTN_H = 32;
    createDayLabel(dailyCard, "Vibration", 18, VIBRATE_Y + 1, 0, 0, smallFont, ink, OPA_FULL);
    if (context->vibrationAvailable) {
        lv_obj_t* vibrateButton = createDayButton(
            dailyCard, context->notifyVibrate ? "On" : "Off", contentW - 18 - VIBRATE_BTN_W, VIBRATE_Y,
            VIBRATE_BTN_W, VIBRATE_BTN_H, context->notifyVibrate ? primary : context->surfaces.nightCell,
            context->notifyVibrate ? inkOn(primary) : ink, ink, context->notifyVibrate ? 0 : 55, smallFont,
            onNotifyVibrateClicked, context);
        lv_obj_set_state(vibrateButton, LV_STATE_CHECKED, context->notifyVibrate);
    } else {
        lv_obj_t* vibrateButton = createDayButton(
            dailyCard, "Unavailable", contentW - 18 - VIBRATE_BTN_W, VIBRATE_Y, VIBRATE_BTN_W, VIBRATE_BTN_H,
            context->surfaces.nightCell, ink, ink, 55, smallFont, onNotifyVibrateClicked, context);
        lv_obj_set_state(vibrateButton, LV_STATE_DISABLED, true);
    }

    // Banded columns: alternate-column shading for the Month and Week boards.
    constexpr int BANDED_CARD_H = 88;
    const int bandedTop = dailyTop + DAILY_CARD_H + 10;
    lv_obj_t* bandedCard = createDayBox(context->optionsPanel, PANEL_PAD, bandedTop, contentW, BANDED_CARD_H);
    lv_obj_set_style_radius(bandedCard, 0, LV_PART_MAIN);
    lv_obj_set_style_bg_color(bandedCard, context->surfaces.weekdayCell, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(bandedCard, OPA_FULL, LV_PART_MAIN);
    createDayLabel(bandedCard, "Banded columns", 18, 8, 0, 0, defaultFont, ink, OPA_FULL);
    createDayLabel(bandedCard, "Shade alternate columns in Month and Week views", 18, 48, 0, 0, smallFont, ink, 155);
    constexpr int BANDED_BTN_W = 120;
    constexpr int BANDED_BTN_H = 40;
    lv_obj_t* bandedButton = createDayButton(
        bandedCard, context->bandedColumns ? "On" : "Off", contentW - 18 - BANDED_BTN_W, 24, BANDED_BTN_W,
        BANDED_BTN_H, context->bandedColumns ? primary : context->surfaces.nightCell,
        context->bandedColumns ? inkOn(primary) : ink, ink, context->bandedColumns ? 0 : 55, defaultFont,
        onBandedColumnsClicked, context);
    lv_obj_set_state(bandedButton, LV_STATE_CHECKED, context->bandedColumns);
    // Week view title: optionally prefix the ISO week number and abbreviate months.
    constexpr int WEEK_TITLE_CARD_H = 88;
    const int weekTitleTop = bandedTop + BANDED_CARD_H + 10;
    lv_obj_t* weekTitleCard =
        createDayBox(context->optionsPanel, PANEL_PAD, weekTitleTop, contentW, WEEK_TITLE_CARD_H);
    lv_obj_set_style_radius(weekTitleCard, 0, LV_PART_MAIN);
    lv_obj_set_style_bg_color(weekTitleCard, context->surfaces.weekdayCell, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(weekTitleCard, OPA_FULL, LV_PART_MAIN);
    createDayLabel(weekTitleCard, "Week view title", 18, 8, 0, 0, defaultFont, ink, OPA_FULL);
    createDayLabel(weekTitleCard, "Show week number and 3-letter month names", 18, 48, 0, 0, smallFont, ink, 155);
    lv_obj_t* weekTitleButton = createDayButton(
        weekTitleCard, context->weekNumberTitle ? "On" : "Off", contentW - 18 - BANDED_BTN_W, 24, BANDED_BTN_W,
        BANDED_BTN_H, context->weekNumberTitle ? primary : context->surfaces.nightCell,
        context->weekNumberTitle ? inkOn(primary) : ink, ink, context->weekNumberTitle ? 0 : 55, defaultFont,
        onWeekNumberTitleClicked, context);
    lv_obj_set_state(weekTitleButton, LV_STATE_CHECKED, context->weekNumberTitle);

    // Default calendar: target for quick add and new items.
    constexpr int DEFAULT_CAL_CARD_H = 88;
    const int defaultCalTop = weekTitleTop + WEEK_TITLE_CARD_H + 10;
    lv_obj_t* defaultCalCard =
        createDayBox(context->optionsPanel, PANEL_PAD, defaultCalTop, contentW, DEFAULT_CAL_CARD_H);
    lv_obj_set_style_radius(defaultCalCard, 0, LV_PART_MAIN);
    lv_obj_set_style_bg_color(defaultCalCard, context->surfaces.weekdayCell, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(defaultCalCard, OPA_FULL, LV_PART_MAIN);
    createDayLabel(defaultCalCard, "Default calendar", 18, 8, 0, 0, defaultFont, ink, OPA_FULL);
    createDayLabel(defaultCalCard, "Calendar used for quick add and new items", 18, 48, 0, 0, smallFont, ink, 155);
    const PlannerCalendar* defaultCal = findCalendar(context->data, targetCalendarForNewItems(context));
    const std::string defaultCalName = defaultCal != nullptr ? defaultCal->name : "Personal";
    constexpr int CAL_ARROW_W = 44;
    constexpr int CAL_LABEL_W = 300;
    constexpr int CAL_GAP = 8;
    const int calNextX = contentW - 18 - CAL_ARROW_W;
    const int calLabelX = calNextX - CAL_GAP - CAL_LABEL_W;
    const int calPrevX = calLabelX - CAL_GAP - CAL_ARROW_W;
    createDayButton(defaultCalCard, LVGL_ICON_SHARED_KEYBOARD_ARROW_LEFT, calPrevX, 24, CAL_ARROW_W, 40,
                    context->surfaces.nightCell, ink, ink, 55, iconFont, onDefaultCalendarPrevClicked, context);
    lv_obj_t* calNameLabel = createDayLabel(defaultCalCard, defaultCalName.c_str(), calLabelX + 4, 29, CAL_LABEL_W - 8,
                                            30, smallFont, ink, OPA_FULL);
    lv_label_set_long_mode(calNameLabel, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_style_text_align(calNameLabel, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    createDayButton(defaultCalCard, LVGL_ICON_SHARED_KEYBOARD_ARROW_RIGHT, calNextX, 24, CAL_ARROW_W, 40,
                    primary, inkOn(primary), ink, 0, iconFont, onDefaultCalendarNextClicked, context);
    // Bottom spacer so the last card clears the panel edge when scrolled down.
    createDayBox(context->optionsPanel, 0, defaultCalTop + DEFAULT_CAL_CARD_H + 12, 1, 1);

    lv_obj_update_layout(context->optionsPanel);
    if (optionsScrollY > 0) lv_obj_scroll_to_y(context->optionsPanel, optionsScrollY, LV_ANIM_OFF);
    context->rebuildingOptions = false;
}

void adjustDayWindow(RosePlannerContext* context, bool adjustStart, int delta) {
    if (context == nullptr) return;
    int start = context->dayStartMinutes;
    int end = context->dayEndMinutes;
    if (adjustStart) {
        start += delta;
    } else {
        end += delta;
    }
    normalizeDayWindow(start, end);
    if (start == context->dayStartMinutes && end == context->dayEndMinutes) return;
    context->dayStartMinutes = start;
    context->dayEndMinutes = end;
    saveDayWindowOptions(context);
    scheduleOptionsRefresh(context);
}

void onDayStartMinus(lv_event_t* event) {
    adjustDayWindow(static_cast<RosePlannerContext*>(lv_event_get_user_data(event)), true, -DAY_WINDOW_STEP_MINUTES);
}

void onDayStartPlus(lv_event_t* event) {
    adjustDayWindow(static_cast<RosePlannerContext*>(lv_event_get_user_data(event)), true, DAY_WINDOW_STEP_MINUTES);
}

void onDayEndMinus(lv_event_t* event) {
    adjustDayWindow(static_cast<RosePlannerContext*>(lv_event_get_user_data(event)), false, -DAY_WINDOW_STEP_MINUTES);
}

void onDayEndPlus(lv_event_t* event) {
    adjustDayWindow(static_cast<RosePlannerContext*>(lv_event_get_user_data(event)), false, DAY_WINDOW_STEP_MINUTES);
}

void setDefaultWeekView(RosePlannerContext* context, bool weekly) {
    if (context == nullptr || context->defaultWeekView == weekly) return;
    context->defaultWeekView = weekly;
    saveDefaultViewOption(context);
    scheduleOptionsRefresh(context);
}

void onDefaultMonthClicked(lv_event_t* event) {
    setDefaultWeekView(static_cast<RosePlannerContext*>(lv_event_get_user_data(event)), false);
}

void onDefaultWeekClicked(lv_event_t* event) {
    setDefaultWeekView(static_cast<RosePlannerContext*>(lv_event_get_user_data(event)), true);
}

void onBandedColumnsClicked(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    if (context == nullptr) return;
    context->bandedColumns = !context->bandedColumns;
    saveBandedColumnsOption(context);
    scheduleOptionsRefresh(context);
}

void onWeekNumberTitleClicked(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    if (context == nullptr) return;
    context->weekNumberTitle = !context->weekNumberTitle;
    saveWeekNumberOption(context);
    scheduleOptionsRefresh(context);
}

void stepDefaultCalendar(RosePlannerContext* context, int delta) {
    if (context == nullptr) return;
    std::vector<uint32_t> selectable;
    for (const PlannerCalendar& calendar : context->data.calendars) {
        if (calendar.visible) selectable.push_back(calendar.id);
    }
    if (selectable.empty()) selectable.push_back(PLANNER_DEFAULT_CALENDAR_ID);
    const uint32_t current = targetCalendarForNewItems(context);
    int index = 0;
    for (int i = 0; i < static_cast<int>(selectable.size()); ++i) {
        if (selectable[static_cast<size_t>(i)] == current) {
            index = i;
            break;
        }
    }
    const int count = static_cast<int>(selectable.size());
    index = (index + delta + count) % count;
    context->defaultCalendarId = selectable[static_cast<size_t>(index)];
    saveDefaultCalendarOption(context);
    scheduleOptionsRefresh(context);
}

void onDefaultCalendarPrevClicked(lv_event_t* event) {
    stepDefaultCalendar(static_cast<RosePlannerContext*>(lv_event_get_user_data(event)), -1);
}

void onDefaultCalendarNextClicked(lv_event_t* event) {
    stepDefaultCalendar(static_cast<RosePlannerContext*>(lv_event_get_user_data(event)), 1);
}

void onDailySummaryToggleClicked(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    if (context == nullptr) return;
    context->dailySummaryEnabled = !context->dailySummaryEnabled;
    saveDailySummaryOptions(context);
    scheduleOptionsRefresh(context);
}

void adjustDailySummaryTime(RosePlannerContext* context, int delta) {
    if (context == nullptr) return;
    constexpr int DAY_MINUTES = 24 * 60;
    int minutes = (context->dailySummaryMinutes + delta) % DAY_MINUTES;
    if (minutes < 0) minutes += DAY_MINUTES;
    minutes -= minutes % DAILY_SUMMARY_STEP_MINUTES;
    if (minutes == context->dailySummaryMinutes) return;
    context->dailySummaryMinutes = minutes;
    saveDailySummaryOptions(context);
    scheduleOptionsRefresh(context);
}

void onDailySummaryMinus(lv_event_t* event) {
    adjustDailySummaryTime(static_cast<RosePlannerContext*>(lv_event_get_user_data(event)), -DAILY_SUMMARY_STEP_MINUTES);
}

void onDailySummaryPlus(lv_event_t* event) {
    adjustDailySummaryTime(static_cast<RosePlannerContext*>(lv_event_get_user_data(event)), DAILY_SUMMARY_STEP_MINUTES);
}

void toggleDailySummaryCategory(RosePlannerContext* context, bool& field) {
    if (context == nullptr) return;
    if (field) {
        const int selected = (context->dailySummaryPending ? 1 : 0) + (context->dailySummaryEvents ? 1 : 0) +
            (context->dailySummaryDue ? 1 : 0);
        if (selected <= 1) return;
        field = false;
    } else {
        field = true;
    }
    saveDailySummaryOptions(context);
    scheduleOptionsRefresh(context);
}

void onDailySummaryPendingClicked(lv_event_t* event) {
    toggleDailySummaryCategory(static_cast<RosePlannerContext*>(lv_event_get_user_data(event)),
                               static_cast<RosePlannerContext*>(lv_event_get_user_data(event))->dailySummaryPending);
}

void onDailySummaryEventsClicked(lv_event_t* event) {
    toggleDailySummaryCategory(static_cast<RosePlannerContext*>(lv_event_get_user_data(event)),
                               static_cast<RosePlannerContext*>(lv_event_get_user_data(event))->dailySummaryEvents);
}

void onDailySummaryDueClicked(lv_event_t* event) {
    toggleDailySummaryCategory(static_cast<RosePlannerContext*>(lv_event_get_user_data(event)),
                               static_cast<RosePlannerContext*>(lv_event_get_user_data(event))->dailySummaryDue);
}

void onNotifyVibrateClicked(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    if (context == nullptr || !context->vibrationAvailable) return;
    context->notifyVibrate = !context->notifyVibrate;
    saveDailySummaryOptions(context);
    scheduleOptionsRefresh(context);
}

void onCaldavAddAccountClicked(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    if (context->caldavBusy) return;
    resetCalendarEdit(context);
    context->caldavFormOpen = true;
    context->watchAccountPage = 0;
    context->caldavMessage.clear();
    scheduleCalendarsRefresh(context);
}

void onCaldavCancelClicked(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    if (context->caldavBusy) return;
    context->caldavFormOpen = false;
    context->watchAccountPage = 0;
    context->caldavMessage.clear();
    scheduleCalendarsRefresh(context);
}

std::string urlEncodePathSegment(const std::string& text) {
    static const char* HEX = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : text) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~' || c == '@' || c == '+') {
            out += static_cast<char>(c);
        } else {
            out += '%';
            out += HEX[(c >> 4) & 15];
            out += HEX[c & 15];
        }
    }
    return out;
}

std::string encodeCaldavPath(const std::string& path) {
    std::string out;
    std::string segment;
    for (size_t i = 0; i <= path.size(); ++i) {
        if (i == path.size() || path[i] == '/') {
            if (!segment.empty()) {
                if (!out.empty()) out += '/';
                out += urlEncodePathSegment(segment);
                segment.clear();
            }
        } else {
            segment += path[i];
        }
    }
    return out;
}

std::vector<CaldavDiscoveredCollection> buildCaldavCandidates(const std::string& server,
                                                              const std::string& username,
                                                              const std::string& input, int provider,
                                                              std::string& error) {
    std::vector<CaldavDiscoveredCollection> candidates;
    const size_t scheme = server.find("://");
    const bool serverHasPath = scheme != std::string::npos &&
        server.find('/', scheme + 3) != std::string::npos;
    size_t position = 0;
    while (position <= input.size()) {
        size_t end = input.find_first_of(",;\n", position);
        if (end == std::string::npos) end = input.size();
        std::string token = trimCopy(input.substr(position, end - position));
        position = end + 1;
        if (token.empty()) continue;

        std::string url;
        if (token.rfind("https://", 0) == 0 || token.rfind("http://", 0) == 0) {
            url = token;
        } else if (token[0] == '/') {
            url = resolveCaldavUrl(server + "/", token);
        } else {
            const std::string encoded = encodeCaldavPath(token);
            if (serverHasPath || username.empty()) {
                url = server + "/" + encoded;
            } else {
                url = server + "/" + urlEncodePathSegment(username) + "/" + encoded;
            }
        }
        if (url.empty()) continue;
        if (url.back() != '/') url += '/';
        const bool duplicate = std::any_of(candidates.begin(), candidates.end(), [&](const CaldavDiscoveredCollection& other) {
            return other.href == url;
        });
        if (duplicate) continue;
        CaldavDiscoveredCollection collection;
        collection.href = url;
        collection.displayName = caldavCollectionNameFromHref(token);
        candidates.push_back(std::move(collection));
    }
    if (candidates.empty()) {
        error = provider == 1 ? "Enter at least one PARDEN calendar path or CalDAV URL"
                              : "Enter at least one calendar name (e.g. personal, work)";
    }
    return candidates;
}

void setCaldavProvider(RosePlannerContext* context, int provider) {
    if (context->caldavBusy) return;
    // Fields only exist on the connection page (and on the regular Tab5 form).
    // Keep the saved draft when the watch wizard is showing the provider page.
    if (context->caldavUrlInput != nullptr) context->caldavDraftUrl = trimCopy(readTextArea(context->caldavUrlInput));
    if (context->caldavUserInput != nullptr) context->caldavDraftUser = trimCopy(readTextArea(context->caldavUserInput));
    if (context->caldavPasswordInput != nullptr) context->caldavDraftPassword = readTextArea(context->caldavPasswordInput);
    if (context->caldavCalendarsInput != nullptr) {
        context->caldavDraftCalendars = trimCopy(readTextArea(context->caldavCalendarsInput));
    }
    const int previous = context->caldavDraftProvider;
    context->caldavDraftProvider = provider;
    if (provider == 1) {
        if (context->caldavDraftUrl.empty() || context->caldavDraftUrl == PARDEN_CALDAV_SERVER || previous == 2) {
            context->caldavDraftUrl = PARDEN_CALDAV_SERVER;
        }
    } else if (provider == 0 && previous == 1 && context->caldavDraftUrl == PARDEN_CALDAV_SERVER) {
        context->caldavDraftUrl.clear();
    } else if (provider == 2 && (context->caldavDraftUrl.empty() || context->caldavDraftUrl == PARDEN_CALDAV_SERVER)) {
        context->caldavDraftUrl.clear();
    }
    context->caldavMessage.clear();
    scheduleCalendarsRefresh(context);
}

void onCaldavPardenClicked(lv_event_t* event) {
    setCaldavProvider(static_cast<RosePlannerContext*>(lv_event_get_user_data(event)), 1);
}

void onCaldavCustomClicked(lv_event_t* event) {
    setCaldavProvider(static_cast<RosePlannerContext*>(lv_event_get_user_data(event)), 0);
}

void onCaldavIcsClicked(lv_event_t* event) {
    setCaldavProvider(static_cast<RosePlannerContext*>(lv_event_get_user_data(event)), 2);
}

void onCaldavConnectClicked(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    if (context->caldavBusy || context->caldav == nullptr) return;
    if (context->caldavUrlInput != nullptr) context->caldavDraftUrl = trimCopy(readTextArea(context->caldavUrlInput));
    if (context->caldavUserInput != nullptr) context->caldavDraftUser = trimCopy(readTextArea(context->caldavUserInput));
    if (context->caldavPasswordInput != nullptr) context->caldavDraftPassword = readTextArea(context->caldavPasswordInput);
    if (context->caldavCalendarsInput != nullptr) {
        context->caldavDraftCalendars = trimCopy(readTextArea(context->caldavCalendarsInput));
    }
    const bool ics = context->caldavDraftProvider == 2;
    std::string normalized;
    std::vector<CaldavDiscoveredCollection> candidates;
    if (ics) {
        if (!normalizeIcsSubscriptionUrl(context->caldavDraftUrl, normalized)) {
            context->caldavMessage = "Enter an HTTPS .ics calendar link";
            scheduleCalendarsRefresh(context);
            return;
        }
        std::string name = caldavCollectionNameFromHref(normalized);
        if (name.size() > 4) {
            std::string tail = name.substr(name.size() - 4);
            for (char& c : tail) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (tail == ".ics") name.resize(name.size() - 4);
        }
        CaldavDiscoveredCollection collection;
        collection.href = normalized;
        collection.displayName = name.empty() || name == "Calendar" ? hostFromUrl(normalized) : name;
        collection.readOnly = true;
        candidates.push_back(std::move(collection));
    } else {
        if (!normalizeCaldavServerUrl(context->caldavDraftUrl, normalized)) {
            context->caldavMessage = "Enter a server URL starting with https://";
            scheduleCalendarsRefresh(context);
            return;
        }
        std::string candidateError;
        candidates = buildCaldavCandidates(normalized, context->caldavDraftUser, context->caldavDraftCalendars,
                                           context->caldavDraftProvider, candidateError);
        if (candidates.empty()) {
            context->caldavMessage = candidateError;
            scheduleCalendarsRefresh(context);
            return;
        }
    }
    context->caldavMessage = ics ? "Subscribing..." : "Connecting...";
    context->caldavBusy = true;
    const std::string user = ics ? std::string() : context->caldavDraftUser;
    const std::string password = ics ? std::string() : context->caldavDraftPassword;
    if (!context->caldav->startConnect(normalized, user, password, std::move(candidates),
                                       context->caldavDraftProvider)) {
        context->caldavBusy = false;
        context->caldavMessage = "Can't start the network task";
    }
    scheduleCalendarsRefresh(context);
}

void onCaldavSyncClicked(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    if (context == nullptr) return;
    openSyncDialog(context);
    if (!context->caldavBusy) {
        startCaldavSync(context);
        scheduleCalendarsRefresh(context);
    }
    updateSyncDialog(context);
}

/** System-bar refresh button, mirroring the Calendar app's sync main action. */
void onSyncMainAction(void* userData) {
    auto* context = static_cast<RosePlannerContext*>(userData);
    if (context == nullptr) return;
    if (!context->caldavBusy) startCaldavSync(context);
    openSyncDialog(context);
    updateSyncDialog(context);
    if (context->view == PlannerView::Calendars) scheduleCalendarsRefresh(context);
}

void startCaldavSync(RosePlannerContext* context) {
    if (context == nullptr || context->caldav == nullptr) return;
    if (context->caldav->busy() || context->caldavBusy) return;

    std::vector<CaldavSyncJob> jobs;
    const uint32_t now = nowSeconds();
    for (const PlannerCalendar& calendar : context->data.calendars) {
        if (calendar.accountId == PLANNER_LOCAL_ACCOUNT_ID || calendar.remoteUrl.empty()) continue;
        const PlannerAccount* account = findAccount(context->data, calendar.accountId);
        if (account == nullptr) continue;
        const int provider = loadAccountProvider(context, account->id);
        CaldavSyncJob job;
        job.calendarId = calendar.id;
        job.url = calendar.remoteUrl;
        job.username = account->username;
        job.password = provider == 2 ? std::string() : loadAccountPassword(context, account->id);
        job.readOnly = calendar.readOnly || provider == 2;
        job.icsFeed = provider == 2;
        job.fallbackColor = calendar.color;
        job.local = collectCalendarItems(context->data, calendar.id);
        for (const PlannerTombstone& tombstone : context->data.tombstones) {
            if (tombstone.calendarId == calendar.id) job.tombstones.push_back(tombstone);
        }
        job.now = now;
        job.nextId = context->data.nextId;
        jobs.push_back(std::move(job));
    }
    if (jobs.empty()) {
        context->syncStatus = "No CalDAV calendars to sync";
        updateSyncDialog(context);
        scheduleCalendarsRefresh(context);
        return;
    }

    context->caldavPendingGeneration = context->dataGeneration;
    context->caldavBusy = true;
    char status[96] {};
    snprintf(status, sizeof(status), "Syncing %u calendar%s...", static_cast<unsigned>(jobs.size()),
             jobs.size() == 1 ? "" : "s");
    context->syncStatus = status;
    updateSyncDialog(context);
    if (!context->caldav->startSync(std::move(jobs))) {
        context->caldavBusy = false;
        context->syncStatus = "Can't start the network task";
        updateSyncDialog(context);
        return;
    }
    scheduleCalendarsRefresh(context);
}

void refreshCalendarsPanelDeferred(void* userData) {
    (void)userData;
    RosePlannerContext* context = pendingCalendarsRefresh;
    pendingCalendarsRefresh = nullptr;
    if (context == nullptr || context->calendarsPanel == nullptr || context->caldav == nullptr) return;
    if (context->watchMode) {
        clampWatchPages(context);
        refreshAll(context);
        return;
    }
    if (context->caldavFormOpen || context->view == PlannerView::Calendars) {
        if (context->view == PlannerView::Calendars || context->caldavFormOpen) refreshCalendarsPanel(context);
    }
}

void refreshOptionsPanelDeferred(void* userData) {
    (void)userData;
    RosePlannerContext* context = pendingOptionsRefresh;
    pendingOptionsRefresh = nullptr;
    if (context == nullptr || context->optionsPanel == nullptr) return;
    if (context->watchMode) {
        refreshAll(context);
        return;
    }
    if (context->view == PlannerView::Options) refreshOptionsPanel(context);
}

void handleCaldavDone(RosePlannerContext* context) {
    if (context == nullptr || context->caldav == nullptr || !context->caldav->isDone()) return;
    CaldavJobResult result = context->caldav->finish();
    context->caldavBusy = false;

    if (result.type == CaldavJobResult::Type::Verify) {
        std::string server;
        if (!result.ok || !normalizeCaldavServerUrl(result.accountUrl, server) || result.collections.empty()) {
            context->caldavMessage = !result.error.empty() ? result.error : "No calendars found for that account";
            if (!result.ok && context->caldavMessage.empty()) context->caldavMessage = "Connection failed";
            updateSyncDialog(context);
            refreshAll(context);
            return;
        }
        PlannerDb& db = context->data;
        PlannerAccount* account = nullptr;
        for (PlannerAccount& candidate : db.accounts) {
            if (candidate.serverUrl == server && candidate.username == result.accountUser) {
                account = &candidate;
                break;
            }
        }
        if (account == nullptr) {
            if (db.nextAccountId == 0) db.nextAccountId = 1;
            PlannerAccount created;
            created.id = db.nextAccountId++;
            created.name = result.provider == 1 ? "PARDEN" : hostFromUrl(server);
            created.serverUrl = server;
            created.username = result.accountUser;
            db.accounts.push_back(created);
            account = &db.accounts.back();
        } else {
            account->name = result.provider == 1 ? "PARDEN" : hostFromUrl(server);
        }
        const uint32_t accountId = account->id;
        if (result.provider != 2) saveAccountPassword(context, accountId, result.accountPassword);
        saveAccountProvider(context, accountId, result.provider);

        int added = 0;
        for (const CaldavDiscoveredCollection& collection : result.collections) {
            PlannerCalendar* existing = nullptr;
            for (PlannerCalendar& calendar : db.calendars) {
                if (calendar.accountId == accountId && calendar.remoteUrl == collection.href) {
                    existing = &calendar;
                    break;
                }
            }
            const uint8_t fallbackColor =
                static_cast<uint8_t>((db.nextCalendarId + db.calendars.size()) % ROSE_SWATCH_COUNT);
            const uint8_t color = caldavPaletteIndexFromColor(collection.colorHex, fallbackColor);
            const std::string name = collection.displayName.empty()
                ? caldavCollectionNameFromHref(collection.href) : collection.displayName;
            if (existing != nullptr) {
                existing->name = name;
                existing->color = color;
                existing->readOnly = collection.readOnly;
                continue;
            }
            PlannerCalendar calendar;
            calendar.id = db.nextCalendarId++;
            calendar.accountId = accountId;
            calendar.name = name;
            calendar.color = color;
            calendar.visible = true;
            calendar.readOnly = collection.readOnly;
            calendar.remoteUrl = collection.href;
            db.calendars.push_back(calendar);
            added++;
        }
        persistItems(context);
        context->caldavFormOpen = false;
        context->watchAccountPage = 0;
        context->caldavMessage.clear();
        char status[128] {};
        if (result.provider == 2) {
            const std::string subscribedName = result.collections.empty() || result.collections[0].displayName.empty()
                ? std::string("calendar") : result.collections[0].displayName;
            snprintf(status, sizeof(status), "Subscribed: %s", subscribedName.c_str());
        } else {
            snprintf(status, sizeof(status), "Connected: %u calendar%s (%d new)",
                     static_cast<unsigned>(result.collections.size()),
                     result.collections.size() == 1 ? "" : "s", added);
        }
        context->syncStatus = status;
        updateSyncDialog(context);
        refreshAll(context);
        startCaldavSync(context);
        return;
    }

    if (result.type == CaldavJobResult::Type::Sync) {
        if (context->caldavPendingGeneration != context->dataGeneration) {
            context->syncStatus = "Planner changed during sync; tap Sync again";
        } else {
            PlannerDb& db = context->data;
            int applied = 0;
            int downloaded = 0;
            int uploaded = 0;
            int failed = 0;
            std::string firstError = result.error;
            for (const CaldavSyncOutcome& outcome : result.calendars) {
                if (!outcome.ok) {
                    failed++;
                    if (firstError.empty()) firstError = outcome.error.empty() ? "Sync failed" : outcome.error;
                    continue;
                }
                applySyncPlan(db, outcome.calendarId, outcome.plan);
                if (outcome.nextId > db.nextId) db.nextId = outcome.nextId;
                PlannerCalendar* calendar = findCalendar(db, outcome.calendarId);
                if (calendar != nullptr) calendar->lastSync = nowSeconds();
                applied++;
                downloaded += outcome.downloaded;
                uploaded += outcome.uploaded;
                if (!outcome.error.empty()) {
                    failed++;
                    if (firstError.empty()) firstError = outcome.error;
                }
            }
            if (applied > 0) persistItems(context);
            char status[192] {};
            if (failed > 0) {
                if (firstError.empty()) firstError = "Sync failed";
                snprintf(status, sizeof(status), "Sync issue: %s (%d down, %d up)", firstError.c_str(), downloaded,
                         uploaded);
                context->syncStatus = status;
            } else if (applied > 0) {
                snprintf(status, sizeof(status), "Synced: %d downloaded, %d uploaded", downloaded, uploaded);
                context->syncStatus = status;
            } else {
                context->syncStatus = result.error.empty() ? "Sync finished" : result.error;
            }
        }
        updateSyncDialog(context);
        refreshAll(context);
        return;
    }

    if (!result.error.empty()) context->syncStatus = result.error;
    updateSyncDialog(context);
    refreshAll(context);
}

bool hasRemoteCalendars(const RosePlannerContext* context) {
    for (const PlannerCalendar& calendar : context->data.calendars) {
        if (calendar.accountId != PLANNER_LOCAL_ACCOUNT_ID && !calendar.remoteUrl.empty()) return true;
    }
    return false;
}

// ---------------------------------------------------------------------------
// Compact watch UI (410x502 T-Watch Ultra; 410x410 app slot between system bars)
// ---------------------------------------------------------------------------

constexpr int WATCH_BAR_H = 44;
constexpr int WATCH_PAD = 8;

lv_obj_t* watchButton(lv_obj_t* parent, const char* text, int x, int y, int w, int h, lv_color_t bg, lv_color_t fg,
                      const lv_font_t* font, lv_event_cb_t callback, RosePlannerContext* context) {
    return createDayButton(parent, text, x, y, w, h, bg, fg, context->surfaces.ink, 0, font, callback, context);
}

lv_obj_t* watchCard(lv_obj_t* parent, int x, int y, int w, int h, RosePlannerContext* context) {
    lv_obj_t* card = createDayBox(parent, x, y, w, h);
    lv_obj_set_style_radius(card, 0, LV_PART_MAIN);
    lv_obj_set_style_bg_color(card, context->surfaces.weekdayCell, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(card, OPA_FULL, LV_PART_MAIN);
    return card;
}

void watchStyleChoice(lv_obj_t* button, bool active, RosePlannerContext* context) {
    lv_obj_set_style_bg_color(button, active ? context->surfaces.primary : context->surfaces.weekdayCell, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(button, OPA_FULL, LV_PART_MAIN);
    lv_obj_t* label = lv_obj_get_child(button, 0);
    if (label != nullptr) {
        lv_obj_set_style_text_color(label, active ? inkOn(context->surfaces.primary) : context->surfaces.ink, LV_PART_MAIN);
    }
    lv_obj_set_state(button, LV_STATE_CHECKED, active);
}

void captureWatchAccountDraft(RosePlannerContext* context) {
    if (context->caldavUrlInput != nullptr) context->caldavDraftUrl = trimCopy(readTextArea(context->caldavUrlInput));
    if (context->caldavUserInput != nullptr) context->caldavDraftUser = trimCopy(readTextArea(context->caldavUserInput));
    if (context->caldavPasswordInput != nullptr) context->caldavDraftPassword = readTextArea(context->caldavPasswordInput);
    if (context->caldavCalendarsInput != nullptr) {
        context->caldavDraftCalendars = trimCopy(readTextArea(context->caldavCalendarsInput));
    }
}

void clampWatchPages(RosePlannerContext* context) {
    context->watchDayPage = std::max(0, std::min(1, context->watchDayPage));
    const int editorPages = context->dayEdit.active && context->dayEdit.draft.kind == PlannerItemKind::Event ? 3 : 2;
    context->watchEditorPage = std::max(0, std::min(editorPages - 1, context->watchEditorPage));
    context->watchOptionsPage = std::max(0, std::min(2, context->watchOptionsPage));
    context->watchAccountPage = std::max(0, std::min(2, context->watchAccountPage));
    const int pages = std::max(1, (static_cast<int>(context->data.calendars.size()) + 1) / 2);
    context->watchCalendarsPage = std::max(0, std::min(pages - 1, context->watchCalendarsPage));
}

void onWatchNoop(lv_event_t* event) {
    (void)event;
}

void onWatchPagePrev(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    if (context == nullptr || context->caldavBusy) return;
    bool changed = false;
    if (context->view == PlannerView::Calendars) {
        if (context->caldavFormOpen) {
            if (context->watchAccountPage > 0) {
                if (context->watchAccountPage == 1) captureWatchAccountDraft(context);
                --context->watchAccountPage;
                changed = true;
            }
        } else if (!context->calendarEditOpen && context->watchCalendarsPage > 0) {
            --context->watchCalendarsPage;
            changed = true;
        }
    } else if (context->view == PlannerView::Options && context->watchOptionsPage > 0) {
        --context->watchOptionsPage;
        changed = true;
    }
    if (changed) {
        if (context->view == PlannerView::Options && context->optionsPanel != nullptr) {
            lv_obj_scroll_to_y(context->optionsPanel, 0, LV_ANIM_OFF);
        }
        refreshAll(context);
    }
}

void onWatchPageNext(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    if (context == nullptr || context->caldavBusy) return;
    bool changed = false;
    if (context->view == PlannerView::Calendars) {
        if (context->caldavFormOpen) {
            if (context->watchAccountPage < 2) {
                if (context->watchAccountPage == 1) captureWatchAccountDraft(context);
                ++context->watchAccountPage;
                changed = true;
            }
        } else if (!context->calendarEditOpen) {
            const int pages = std::max(1, (static_cast<int>(context->data.calendars.size()) + 1) / 2);
            if (context->watchCalendarsPage + 1 < pages) {
                ++context->watchCalendarsPage;
                changed = true;
            }
        }
    } else if (context->view == PlannerView::Options && context->watchOptionsPage < 2) {
        ++context->watchOptionsPage;
        changed = true;
    }
    if (changed) {
        if (context->view == PlannerView::Options && context->optionsPanel != nullptr) {
            lv_obj_scroll_to_y(context->optionsPanel, 0, LV_ANIM_OFF);
        }
        refreshAll(context);
    }
}

void onWatchDayAgenda(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    if (context == nullptr) return;
    captureDraft(context);
    context->watchDayPage = 0;
    refreshAll(context);
}

void onWatchDayHours(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    if (context == nullptr) return;
    captureDraft(context);
    context->watchDayPage = 1;
    refreshAll(context);
}

void onWatchEditorDetails(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    if (context == nullptr || !context->dayEdit.active) return;
    captureDraft(context);
    context->watchEditorPage = 0;
    refreshAll(context);
}

void onWatchEditorOptions(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    if (context == nullptr || !context->dayEdit.active) return;
    captureDraft(context);
    context->watchEditorPage = 1;
    refreshAll(context);
}

void onWatchEditorNotes(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    if (context == nullptr || !context->dayEdit.active) return;
    captureDraft(context);
    context->watchEditorPage = 2;
    refreshAll(context);
}

void addWatchMenuItem(RosePlannerContext* context, lv_obj_t* card, int y, int width, const char* text, bool active,
                      lv_event_cb_t callback) {
    constexpr int PAD = 6;
    constexpr int ROW_H = 48;
    lv_obj_t* row = createDayBox(card, PAD, y, width - 2 * PAD, ROW_H);
    lv_obj_set_clickable(row, true);
    lv_obj_add_event_cb(row, callback, LV_EVENT_CLICKED, context);

    lv_obj_t* label = lv_label_create(row);
    lv_label_set_text(label, text);
    lv_obj_set_style_text_font(label, lvgl_get_text_font(FONT_SIZE_DEFAULT), LV_PART_MAIN);
    lv_obj_set_style_text_color(label, context->surfaces.ink, LV_PART_MAIN);
    lv_obj_align(label, LV_ALIGN_LEFT_MID, 10, 0);
    if (active) {
        lv_obj_t* check = lv_label_create(row);
        lv_label_set_text(check, LVGL_ICON_SHARED_CHECK);
        lv_obj_set_style_text_font(check, lvgl_get_shared_icon_default_font(), LV_PART_MAIN);
        lv_obj_set_style_text_color(check, context->surfaces.primary, LV_PART_MAIN);
        lv_obj_align(check, LV_ALIGN_RIGHT_MID, -10, 0);
    }
}

void openWatchViewMenu(RosePlannerContext* context) {
    if (context == nullptr || context->menuScrim != nullptr) return;
    closeQuickAddDialog(context);
    context->menuOpenedAt = lv_tick_get();

    lv_obj_t* scrim = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(scrim);
    lv_obj_set_pos(scrim, 0, 0);
    lv_obj_set_size(scrim, LV_PCT(100), LV_PCT(100));
    lv_obj_set_clickable(scrim, true);
    lv_obj_set_scrollable(scrim, false);
    lv_obj_set_style_bg_color(scrim, lv_color_black(), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(scrim, 64, LV_PART_MAIN);
    lv_obj_add_event_cb(scrim, onViewMenuScrimClicked, LV_EVENT_CLICKED, context);
    context->menuScrim = scrim;

    const int areaW = context->watchArea.x2 - context->watchArea.x1 + 1;
    const int areaH = context->watchArea.y2 - context->watchArea.y1 + 1;
    const int cardW = std::max(220, areaW - 40);
    constexpr int ROW_H = 48;
    constexpr int PAD = 6;
    constexpr int ROWS = 5;
    const int cardH = 2 * PAD + ROWS * ROW_H;
    const int cardX = context->watchArea.x1 + (areaW - cardW) / 2;
    const int cardY = context->watchArea.y1 + std::max(0, (areaH - cardH) / 2);

    lv_obj_t* card = lv_obj_create(scrim);
    lv_obj_remove_style_all(card);
    lv_obj_set_clickable(card, true);
    lv_obj_set_scrollable(card, false);
    lv_obj_set_pos(card, cardX, cardY);
    lv_obj_set_size(card, cardW, cardH);
    lv_obj_set_style_radius(card, 0, LV_PART_MAIN);
    lv_obj_set_style_bg_color(card, context->surfaces.weekdayCell, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(card, OPA_FULL, LV_PART_MAIN);
    lv_obj_set_style_border_width(card, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(card, context->surfaces.ink, LV_PART_MAIN);
    lv_obj_set_style_border_opa(card, 40, LV_PART_MAIN);
    lv_obj_set_style_shadow_width(card, 24, LV_PART_MAIN);
    lv_obj_set_style_shadow_offset_y(card, 6, LV_PART_MAIN);
    lv_obj_set_style_shadow_color(card, lv_color_black(), LV_PART_MAIN);
    lv_obj_set_style_shadow_opa(card, 140, LV_PART_MAIN);
    context->menuCard = card;

    addWatchMenuItem(context, card, PAD, cardW, "Month view", context->view == PlannerView::Month, onMonthViewClicked);
    addWatchMenuItem(context, card, PAD + ROW_H, cardW, "Week view", context->view == PlannerView::Week,
                     onWeekViewClicked);
    addWatchMenuItem(context, card, PAD + 2 * ROW_H, cardW, "Day view", context->view == PlannerView::Day,
                     onDayViewClicked);
    addWatchMenuItem(context, card, PAD + 3 * ROW_H, cardW, "Calendars", context->view == PlannerView::Calendars,
                     onCalendarsViewClicked);
    addWatchMenuItem(context, card, PAD + 4 * ROW_H, cardW, "Options", context->view == PlannerView::Options,
                     onOptionsViewClicked);
}

void openWatchQuickAddDialog(RosePlannerContext* context) {
    if (context == nullptr || context->quickAddScrim != nullptr) return;
    closeViewMenu(context);

    const lv_font_t* defaultFont = lvgl_get_text_font(FONT_SIZE_DEFAULT);
    const lv_color_t ink = context->surfaces.ink;
    const lv_color_t primary = context->surfaces.primary;

    const int areaW = context->watchArea.x2 - context->watchArea.x1 + 1;
    const int cardW = std::max(220, areaW - 28);
    const int cardH = 160;
    const int cardX = context->watchArea.x1 + 14;
    const int cardY = context->watchArea.y1 + 6;

    lv_obj_t* scrim = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(scrim);
    lv_obj_set_pos(scrim, 0, 0);
    lv_obj_set_size(scrim, LV_PCT(100), LV_PCT(100));
    lv_obj_set_clickable(scrim, true);
    lv_obj_set_scrollable(scrim, false);
    lv_obj_set_style_bg_color(scrim, lv_color_black(), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(scrim, 64, LV_PART_MAIN);
    lv_obj_add_event_cb(scrim, onQuickAddScrimClicked, LV_EVENT_CLICKED, context);
    context->quickAddScrim = scrim;
    context->quickAddOpenedAt = lv_tick_get();

    lv_obj_t* card = lv_obj_create(scrim);
    lv_obj_remove_style_all(card);
    lv_obj_set_clickable(card, true);
    lv_obj_set_scrollable(card, false);
    lv_obj_set_pos(card, cardX, cardY);
    lv_obj_set_size(card, cardW, cardH);
    lv_obj_set_style_radius(card, 0, LV_PART_MAIN);
    lv_obj_set_style_bg_color(card, context->surfaces.weekdayCell, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(card, OPA_FULL, LV_PART_MAIN);
    lv_obj_set_style_border_width(card, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(card, ink, LV_PART_MAIN);
    lv_obj_set_style_border_opa(card, 40, LV_PART_MAIN);

    createDayLabel(card, "Quick add", 12, 6, 0, 0, defaultFont, ink, OPA_FULL);
    context->quickAddDialogInput = createDayTextArea(context, card, 12, 42, cardW - 24, 46, true,
                                                     "Quick add or / for actions", 160);
    constexpr int ADD_W = 84;
    constexpr int CANCEL_W = 96;
    constexpr int BTN_H = 44;
    const int buttonY = cardH - 12 - BTN_H;
    const int addX = cardW - 12 - ADD_W;
    watchButton(card, "Add", addX, buttonY, ADD_W, BTN_H, primary, inkOn(primary), defaultFont, onQuickAddDialogSubmit,
                context);
    watchButton(card, "Cancel", addX - 6 - CANCEL_W, buttonY, CANCEL_W, BTN_H, context->surfaces.nightCell, ink,
                defaultFont, onQuickAddDialogCancel, context);

    if (lvgl_software_keyboard_is_enabled()) {
        LvglSoftwareKeyboard* keyboard = lvgl_software_keyboard_get_last();
        if (keyboard != nullptr && keyboard->object != nullptr) {
            lvgl_keyboard_add_textarea(keyboard, context->quickAddDialogInput);
            lvgl_software_keyboard_show(keyboard, context->quickAddDialogInput);
        }
    }
}

void openWatchSyncDialog(RosePlannerContext* context) {
    if (context == nullptr) return;
    if (context->syncDialogScrim != nullptr) {
        updateSyncDialog(context);
        return;
    }
    closeViewMenu(context);
    closeQuickAddDialog(context);

    const lv_font_t* smallFont = lvgl_get_text_font(FONT_SIZE_SMALL);
    const lv_font_t* defaultFont = lvgl_get_text_font(FONT_SIZE_DEFAULT);
    const lv_color_t ink = context->surfaces.ink;
    const lv_color_t primary = context->surfaces.primary;

    const int areaW = context->watchArea.x2 - context->watchArea.x1 + 1;
    const int areaH = context->watchArea.y2 - context->watchArea.y1 + 1;
    const int cardW = std::max(220, std::min(areaW - 28, 420));
    const int cardH = std::min(224, std::max(170, areaH - 20));
    const int cardX = context->watchArea.x1 + (areaW - cardW) / 2;
    const int cardY = context->watchArea.y1 + std::max(0, (areaH - cardH) / 2);

    lv_obj_t* scrim = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(scrim);
    lv_obj_set_pos(scrim, 0, 0);
    lv_obj_set_size(scrim, LV_PCT(100), LV_PCT(100));
    lv_obj_set_clickable(scrim, true);
    lv_obj_set_scrollable(scrim, false);
    lv_obj_set_style_bg_color(scrim, lv_color_black(), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(scrim, 64, LV_PART_MAIN);
    lv_obj_add_event_cb(scrim, onSyncDialogScrimClicked, LV_EVENT_CLICKED, context);
    context->syncDialogScrim = scrim;
    context->syncDialogOpenedAt = lv_tick_get();

    lv_obj_t* card = lv_obj_create(scrim);
    lv_obj_remove_style_all(card);
    lv_obj_set_clickable(card, true);
    lv_obj_set_scrollable(card, false);
    lv_obj_set_pos(card, cardX, cardY);
    lv_obj_set_size(card, cardW, cardH);
    lv_obj_set_style_radius(card, 0, LV_PART_MAIN);
    lv_obj_set_style_bg_color(card, context->surfaces.weekdayCell, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(card, OPA_FULL, LV_PART_MAIN);
    lv_obj_set_style_border_width(card, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(card, ink, LV_PART_MAIN);
    lv_obj_set_style_border_opa(card, 40, LV_PART_MAIN);
    lv_obj_set_style_shadow_width(card, 24, LV_PART_MAIN);
    lv_obj_set_style_shadow_offset_y(card, 6, LV_PART_MAIN);
    lv_obj_set_style_shadow_color(card, lv_color_black(), LV_PART_MAIN);
    lv_obj_set_style_shadow_opa(card, 140, LV_PART_MAIN);

    createDayLabel(card, "Sync status", 12, 8, 0, 0, defaultFont, ink, OPA_FULL);

    constexpr int BTN_H = 44;
    const int buttonY = cardH - 10 - BTN_H;
    const int statusY = 46;
    const int statusH = std::max(40, buttonY - 8 - statusY);
    lv_obj_t* statusBox = createDayBox(card, 12, statusY, cardW - 24, statusH);
    lv_obj_set_style_bg_color(statusBox, context->surfaces.nightCell, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(statusBox, OPA_FULL, LV_PART_MAIN);
    lv_obj_set_style_border_width(statusBox, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(statusBox, ink, LV_PART_MAIN);
    lv_obj_set_style_border_opa(statusBox, 45, LV_PART_MAIN);
    lv_obj_set_scrollable(statusBox, true);
    lv_obj_set_scroll_dir(statusBox, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(statusBox, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_t* statusLabel =
        createDayLabel(statusBox, syncDialogStatusText(context).c_str(), 8, 8, cardW - 24 - 24, 0, smallFont, ink, 230);
    lv_label_set_long_mode(statusLabel, LV_LABEL_LONG_MODE_WRAP);
    context->syncDialogStatusLabel = statusLabel;

    const int buttonW = std::max(80, (cardW - 24 - 8) / 2);
    context->syncDialogSyncButton =
        watchButton(card, context->caldavBusy ? "Syncing..." : "Sync now", cardW - 12 - buttonW, buttonY, buttonW, BTN_H,
                    primary, inkOn(primary), defaultFont, onSyncDialogSyncClicked, context);
    watchButton(card, "Close", 12, buttonY, buttonW, BTN_H, context->surfaces.nightCell, ink, defaultFont,
                onSyncDialogCloseClicked, context);
}

void buildWatchPagerBar(RosePlannerContext* context) {
    lv_obj_t* bar = context->watchPagerBar;
    if (bar == nullptr) return;
    lv_obj_clean(bar);
    lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_all(bar, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_column(bar, 4, LV_PART_MAIN);

    const lv_font_t* iconFont = lvgl_get_shared_icon_default_font();
    const lv_font_t* defaultFont = lvgl_get_text_font(FONT_SIZE_DEFAULT);
    const lv_color_t ink = context->surfaces.ink;
    const lv_color_t primary = context->surfaces.primary;

    bool periodNav = context->view == PlannerView::Month || context->view == PlannerView::Week;
    int page = 0;
    int pages = 1;
    std::string centerText = "Today";
    lv_event_cb_t centerCallback = onWatchNoop;

    if (periodNav) {
        centerText = "Today";
        centerCallback = onToday;
    } else if (context->view == PlannerView::Calendars) {
        if (context->caldavFormOpen) {
            pages = 3;
            page = context->watchAccountPage;
            static constexpr const char* NAMES[3] = {"Provider", "Connection", "Connect"};
            centerText = std::string(NAMES[std::max(0, std::min(2, page))]) + " " + std::to_string(page + 1) + "/" + std::to_string(pages);
        } else {
            pages = std::max(1, (static_cast<int>(context->data.calendars.size()) + 1) / 2);
            page = context->watchCalendarsPage;
            centerText = std::to_string(page + 1) + " / " + std::to_string(pages);
        }
    } else if (context->view == PlannerView::Options) {
        pages = 3;
        page = context->watchOptionsPage;
        static constexpr const char* NAMES[3] = {"Display", "Alerts", "Calendars"};
        centerText = std::string(NAMES[std::max(0, std::min(2, page))]) + " " + std::to_string(page + 1) + "/" + std::to_string(pages);
    }

    lv_obj_t* prev = watchButton(bar, LVGL_ICON_SHARED_KEYBOARD_ARROW_LEFT, 0, 0, WATCH_BAR_H, WATCH_BAR_H,
                                 context->surfaces.weekdayCell, ink, iconFont, periodNav ? onPrevious : onWatchPagePrev,
                                 context);
    lv_obj_set_flex_grow(prev, 0);
    if (!periodNav && page <= 0) {
        lv_obj_add_state(prev, LV_STATE_DISABLED);
        lv_obj_set_style_opa(prev, 90, LV_PART_MAIN);
    }

    lv_obj_t* center = watchButton(bar, centerText.c_str(), 0, 0, 10, WATCH_BAR_H,
                                   periodNav ? primary : context->surfaces.weekdayCell,
                                   periodNav ? inkOn(primary) : ink, defaultFont, centerCallback, context);
    lv_obj_set_flex_grow(center, 1);
    lv_obj_set_height(center, WATCH_BAR_H);
    lv_obj_t* centerLabel = lv_obj_get_child(center, 0);
    if (centerLabel != nullptr) {
        lv_label_set_long_mode(centerLabel, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_width(centerLabel, LV_PCT(100));
        lv_obj_set_style_text_align(centerLabel, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    }

    lv_obj_t* next = watchButton(bar, LVGL_ICON_SHARED_KEYBOARD_ARROW_RIGHT, 0, 0, WATCH_BAR_H, WATCH_BAR_H,
                                 periodNav ? context->surfaces.weekdayCell : primary,
                                 periodNav ? ink : inkOn(primary), iconFont,
                                 periodNav ? onNext : onWatchPageNext, context);
    lv_obj_set_flex_grow(next, 0);
    if (!periodNav && page + 1 >= pages) {
        lv_obj_add_state(next, LV_STATE_DISABLED);
        lv_obj_set_style_opa(next, 90, LV_PART_MAIN);
    }
}

void buildWatchToolbar(RosePlannerContext* context, lv_obj_t* parent, int width) {
    const lv_font_t* iconFont = lvgl_get_shared_icon_default_font();
    const lv_font_t* defaultFont = lvgl_get_text_font(FONT_SIZE_DEFAULT);
    const lv_color_t ink = context->surfaces.ink;

    lv_obj_t* bar = createDayBox(parent, 0, 0, width, WATCH_BAR_H);
    lv_obj_set_size(bar, LV_PCT(100), WATCH_BAR_H);
    lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_all(bar, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_column(bar, 4, LV_PART_MAIN);
    context->watchToolbar = bar;

    context->watchNavButton = watchButton(bar, LVGL_ICON_SHARED_CLOSE, 0, 0, WATCH_BAR_H, WATCH_BAR_H,
                                          context->surfaces.weekdayCell, ink, iconFont, onToolbarNav, context);
    lv_obj_set_flex_grow(context->watchNavButton, 0);

    context->watchTitleButton = createDayBox(bar, 0, 0, 10, WATCH_BAR_H);
    lv_obj_set_clickable(context->watchTitleButton, true);
    lv_obj_add_event_cb(context->watchTitleButton, onOpenViewMenu, LV_EVENT_CLICKED, context);
    lv_obj_set_flex_grow(context->watchTitleButton, 1);
    lv_obj_set_height(context->watchTitleButton, WATCH_BAR_H);
    context->watchTitleLabel = lv_label_create(context->watchTitleButton);
    lv_label_set_text(context->watchTitleLabel, "RosePlanner");
    lv_label_set_long_mode(context->watchTitleLabel, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_width(context->watchTitleLabel, LV_PCT(100));
    lv_obj_set_style_text_align(context->watchTitleLabel, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_set_style_text_font(context->watchTitleLabel, defaultFont, LV_PART_MAIN);
    lv_obj_set_style_text_color(context->watchTitleLabel, ink, LV_PART_MAIN);
    lv_obj_center(context->watchTitleLabel);

    context->watchQuickAddButton = watchButton(bar, LVGL_ICON_SHARED_ADD, 0, 0, WATCH_BAR_H, WATCH_BAR_H,
                                               context->surfaces.weekdayCell, ink, iconFont, onQuickAddShortcut, context);
    lv_obj_set_flex_grow(context->watchQuickAddButton, 0);

    context->watchMenuButton = watchButton(bar, LVGL_ICON_SHARED_MORE_VERT, 0, 0, WATCH_BAR_H, WATCH_BAR_H,
                                           context->surfaces.weekdayCell, ink, iconFont, onOpenViewMenu, context);
    lv_obj_set_flex_grow(context->watchMenuButton, 0);
}

void buildWatchDayHours(RosePlannerContext* context, int width, int bodyY, int bodyH,
                        const std::vector<PlannerItem>& items) {
    const lv_font_t* smallFont = lvgl_get_text_font(FONT_SIZE_SMALL);
    const int smallH = static_cast<int>(lvgl_get_text_font_height(FONT_SIZE_SMALL));
    const lv_color_t ink = context->surfaces.ink;
    constexpr int GAP = 4;
    const int colW = (width - GAP) / 2;
    const int rowH = std::max(34, (bodyH - (board::DAY_PANEL_COUNT / 2 - 1) * GAP) / (board::DAY_PANEL_COUNT / 2));
    const bool selectedIsToday = context->selected == context->today;

    for (int panelIndex = 0; panelIndex < board::DAY_PANEL_COUNT; ++panelIndex) {
        const int column = panelIndex % 2;
        const int row = panelIndex / 2;
        lv_obj_t* panel = createDayBox(context->dayPanel, column * (colW + GAP), bodyY + row * (rowH + GAP), colW,
                                       rowH);
        const bool dayBand = board::isDayPanel(panelIndex, context->dayStartMinutes, context->dayEndMinutes);
        lv_obj_set_style_bg_color(panel, dayBand ? context->surfaces.weekdayCell : context->surfaces.nightCell,
                                  LV_PART_MAIN);
        lv_obj_set_style_bg_opa(panel, OPA_FULL, LV_PART_MAIN);
        if (selectedIsToday && panelIndex == context->nowPanel) {
            lv_obj_set_style_border_width(panel, 2, LV_PART_MAIN);
            lv_obj_set_style_border_color(panel, context->surfaces.primary, LV_PART_MAIN);
            lv_obj_set_style_border_opa(panel, OPA_FULL, LV_PART_MAIN);
        }
        createDayLabel(panel, board::dayPanelLabel(panelIndex), 8, (rowH - smallH) / 2, 0, 0, smallFont, ink,
                       dayBand ? OPA_FULL : 210);

        std::vector<const PlannerItem*> panelItems;
        for (const PlannerItem& item : items) {
            if (item.kind == PlannerItemKind::Note) continue;
            if (!isCalendarVisible(context, item.calendarId)) continue;
            if (board::dayPanelForMinutes(item.startMinutes) == panelIndex) panelItems.push_back(&item);
        }
        if (panelItems.empty()) continue;
        std::stable_sort(panelItems.begin(), panelItems.end(), [](const PlannerItem* left, const PlannerItem* right) {
            return startOrLate(*left) < startOrLate(*right);
        });
        constexpr int SIZE = 7;
        constexpr int SQUARE_GAP = 2;
        const int shown = std::min(static_cast<int>(panelItems.size()), 3);
        int x = colW - 8 - shown * SIZE - (shown - 1) * SQUARE_GAP;
        const int y = (rowH - SIZE) / 2;
        for (int index = 0; index < shown; ++index) {
            createItemSquare(context, panel, *panelItems[static_cast<size_t>(index)], x, y, SIZE, false);
            x += SIZE + SQUARE_GAP;
        }
    }
}

void buildWatchDayAgenda(RosePlannerContext* context, int width, int bodyY, int bodyH,
                         const std::vector<PlannerItem>& items) {
    const lv_font_t* smallFont = lvgl_get_text_font(FONT_SIZE_SMALL);
    const lv_font_t* defaultFont = lvgl_get_text_font(FONT_SIZE_DEFAULT);
    const lv_font_t* iconFont = lvgl_get_shared_icon_default_font();
    const int iconH = static_cast<int>(lvgl_get_shared_icon_default_font_height());
    const lv_color_t ink = context->surfaces.ink;
    const lv_color_t primary = context->surfaces.primary;

    constexpr int QUICK_H = 44;
    constexpr int ADD_H = 44;
    constexpr int BTN_W = 48;
    context->quickAddInput = createDayTextArea(context, context->dayPanel, 0, bodyY, width - BTN_W - 4, QUICK_H, true,
                                               "Quick add or / for actions", 140);
    watchButton(context->dayPanel, "+", width - BTN_W, bodyY, BTN_W, QUICK_H, primary, inkOn(primary), defaultFont,
                onQuickAddSubmit, context);

    const int addY = bodyY + bodyH - ADD_H;
    if (addY > bodyY + QUICK_H + 4) {
        watchButton(context->dayPanel, "+ Add", 0, addY, width, ADD_H, primary, inkOn(primary), defaultFont,
                    onAddItemClicked, context);
    } else {
        return;
    }

    const int listY = bodyY + QUICK_H + 4;
    const int listH = addY - 4 - listY;
    if (listH <= 20) return;
    lv_obj_t* body = createDayBox(context->dayPanel, 0, listY, width, listH);
    lv_obj_set_scrollable(body, true);
    lv_obj_set_scroll_dir(body, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(body, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(body, 4, LV_PART_MAIN);
    const int rowW = width - 2;
    constexpr int ROW_H = 64;

    auto addSection = [&](const char* title, int count) {
        char text[48] {};
        snprintf(text, sizeof(text), "%s (%d)", title, count);
        lv_obj_t* label = lv_label_create(body);
        lv_label_set_text(label, text);
        lv_obj_set_size(label, rowW, 28);
        lv_obj_set_style_pad_left(label, 4, LV_PART_MAIN);
        lv_obj_set_style_text_font(label, smallFont, LV_PART_MAIN);
        lv_obj_set_style_text_color(label, ink, LV_PART_MAIN);
        lv_obj_set_style_text_opa(label, 190, LV_PART_MAIN);
    };
    auto addEmpty = [&](const char* text) {
        lv_obj_t* label = lv_label_create(body);
        lv_label_set_text(label, text);
        lv_obj_set_size(label, rowW, 28);
        lv_obj_set_style_pad_left(label, 8, LV_PART_MAIN);
        lv_obj_set_style_text_font(label, smallFont, LV_PART_MAIN);
        lv_obj_set_style_text_color(label, ink, LV_PART_MAIN);
        lv_obj_set_style_text_opa(label, 140, LV_PART_MAIN);
    };
    auto addRow = [&](int itemIndex, bool note) {
        const PlannerItem& item = items[static_cast<size_t>(itemIndex)];
        const lv_color_t color = swatchColor(item.color);
        const bool eventRow = !note && item.kind == PlannerItemKind::Event;
        lv_obj_t* row = createDayBox(body, 0, 0, rowW, ROW_H);
        lv_obj_set_clickable(row, true);
        lv_obj_set_style_radius(row, 0, LV_PART_MAIN);
        if (note) {
            lv_obj_set_style_bg_color(row, ink, LV_PART_MAIN);
            lv_obj_set_style_bg_opa(row, 22, LV_PART_MAIN);
            lv_obj_set_style_border_width(row, 1, LV_PART_MAIN);
            lv_obj_set_style_border_color(row, ink, LV_PART_MAIN);
            lv_obj_set_style_border_opa(row, 45, LV_PART_MAIN);
        } else if (eventRow) {
            lv_obj_set_style_bg_color(row, color, LV_PART_MAIN);
            lv_obj_set_style_bg_opa(row, OPA_FULL, LV_PART_MAIN);
        } else {
            lv_obj_set_style_bg_color(row, color, LV_PART_MAIN);
            lv_obj_set_style_bg_opa(row, item.done ? OPA_TASK_DONE_BG : OPA_TASK_BG, LV_PART_MAIN);
            lv_obj_set_style_border_width(row, 1, LV_PART_MAIN);
            lv_obj_set_style_border_color(row, color, LV_PART_MAIN);
            lv_obj_set_style_border_opa(row, item.done ? 70 : 135, LV_PART_MAIN);
        }
        lv_obj_set_user_data(row, reinterpret_cast<void*>(static_cast<uintptr_t>(itemIndex + 1)));
        lv_obj_add_event_cb(row, onDayRowClicked, LV_EVENT_CLICKED, context);
        if (note) {
            lv_obj_t* glyph = lv_label_create(row);
            lv_label_set_text(glyph, LVGL_ICON_SHARED_EDIT_NOTE);
            lv_obj_set_style_text_font(glyph, iconFont, LV_PART_MAIN);
            lv_obj_set_style_text_color(glyph, ink, LV_PART_MAIN);
            lv_obj_set_style_text_opa(glyph, 200, LV_PART_MAIN);
            lv_obj_set_pos(glyph, 6, (ROW_H - iconH) / 2);
        } else if (eventRow) {
            lv_obj_t* dot = createDayBox(row, 12, (ROW_H - 12) / 2, 12, 12);
            lv_obj_set_style_bg_color(dot, inkOn(color), LV_PART_MAIN);
            lv_obj_set_style_bg_opa(dot, 210, LV_PART_MAIN);
        } else {
            lv_obj_t* ring = createDayBox(row, 10, (ROW_H - 16) / 2, 16, 16);
            lv_obj_set_style_border_width(ring, 2, LV_PART_MAIN);
            lv_obj_set_style_border_color(ring, color, LV_PART_MAIN);
            lv_obj_set_style_border_opa(ring, OPA_FULL, LV_PART_MAIN);
            lv_obj_set_style_bg_color(ring, color, LV_PART_MAIN);
            lv_obj_set_style_bg_opa(ring, item.done ? OPA_FULL : OPA_TRANSP, LV_PART_MAIN);
        }

        const bool taskDone = item.kind == PlannerItemKind::Task && item.done;
        lv_obj_t* title = lv_label_create(row);
        lv_label_set_text(title, item.title.c_str());
        lv_label_set_long_mode(title, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_pos(title, 40, 1);
        lv_obj_set_size(title, rowW - 46, 32);
        lv_obj_set_style_text_font(title, defaultFont, LV_PART_MAIN);
        lv_obj_set_style_text_color(title, eventRow ? inkOn(color) : ink, LV_PART_MAIN);
        lv_obj_set_style_text_opa(title, taskDone ? 150 : OPA_FULL, LV_PART_MAIN);

        std::string meta;
        if (note) {
            meta = item.notes.empty() ? "No note text" : item.notes;
        } else if (item.startMinutes < 0) {
            meta = "Anytime  ";
            meta += item.kind == PlannerItemKind::Event ? "Event" : "Todo";
        } else {
            meta = formatTime(item.startMinutes);
            meta += item.kind == PlannerItemKind::Event ? "  Event" : "  Todo";
        }
        if (taskDone) meta += "  Done";
        lv_obj_t* metaLabel = lv_label_create(row);
        lv_label_set_text(metaLabel, meta.c_str());
        lv_label_set_long_mode(metaLabel, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_pos(metaLabel, 40, 33);
        lv_obj_set_size(metaLabel, rowW - 46, 28);
        lv_obj_set_style_text_font(metaLabel, smallFont, LV_PART_MAIN);
        lv_obj_set_style_text_color(metaLabel, eventRow ? inkOn(color) : ink, LV_PART_MAIN);
        lv_obj_set_style_text_opa(metaLabel, eventRow ? 220 : 170, LV_PART_MAIN);
    };

    std::vector<int> scheduled;
    std::vector<int> notes;
    for (int index = 0; index < static_cast<int>(items.size()); ++index) {
        const PlannerItem& item = items[static_cast<size_t>(index)];
        if (!isCalendarVisible(context, item.calendarId)) continue;
        if (item.kind == PlannerItemKind::Note) notes.push_back(index);
        else scheduled.push_back(index);
    }
    std::stable_sort(scheduled.begin(), scheduled.end(), [&](int leftIndex, int rightIndex) {
        return startOrLate(items[static_cast<size_t>(leftIndex)]) < startOrLate(items[static_cast<size_t>(rightIndex)]);
    });
    addSection("Scheduled", static_cast<int>(scheduled.size()));
    if (scheduled.empty()) addEmpty("No events or todos");
    for (int index : scheduled) addRow(index, false);
    addSection("Notes", static_cast<int>(notes.size()));
    if (notes.empty()) addEmpty("No notes");
    for (int index : notes) addRow(index, true);
}

void buildWatchDayEditor(RosePlannerContext* context, int width, int height) {
    const lv_font_t* smallFont = lvgl_get_text_font(FONT_SIZE_SMALL);
    const lv_font_t* defaultFont = lvgl_get_text_font(FONT_SIZE_DEFAULT);
    const lv_font_t* iconFont = lvgl_get_shared_icon_default_font();
    const lv_color_t ink = context->surfaces.ink;
    const lv_color_t primary = context->surfaces.primary;
    const DayEditState& edit = context->dayEdit;
    const PlannerItem& draft = edit.draft;
    const bool isEvent = draft.kind == PlannerItemKind::Event;
    const bool isNote = draft.kind == PlannerItemKind::Note;
    const int pageCount = isEvent ? 3 : 2;
    if (context->watchEditorPage >= pageCount) context->watchEditorPage = pageCount - 1;

    // Pinned action bar: Cancel, title, optional Delete, Save.
    watchButton(context->dayPanel, LVGL_ICON_SHARED_CLOSE, 0, 0, 44, 44, context->surfaces.weekdayCell, ink, iconFont,
                onEditorCancel, context);
    constexpr int SAVE_W = 76;
    const int saveX = width - SAVE_W;
    watchButton(context->dayPanel, "Save", saveX, 0, SAVE_W, 44, primary, inkOn(primary), defaultFont, onEditorSave,
                context);
    int titleRight = saveX - 4;
    if (!edit.isNew) {
        constexpr int DELETE_W = 44;
        const int deleteX = titleRight - DELETE_W;
        const lv_color_t danger = swatchColor(5);
        watchButton(context->dayPanel, LVGL_ICON_SHARED_DELETE, deleteX, 0, DELETE_W, 44, danger, inkOn(danger), iconFont,
                    onEditorDelete, context);
        titleRight = deleteX - 4;
    }
    lv_obj_t* title = createDayLabel(context->dayPanel, edit.isNew ? "New item" : "Edit item", 50, 8,
                                     std::max(40, titleRight - 50), 30, defaultFont, ink, OPA_FULL);
    lv_label_set_long_mode(title, LV_LABEL_LONG_MODE_DOTS);

    // Paged editor. Event: Details / Options / Notes. Task: Details / Options
    // (Options contains completion, colour and details). Note: Details / Notes.
    // Every page fits without a scroll container around the text fields.
    constexpr int TABS_Y = 48;
    const int tabW = (width - (pageCount - 1) * 4) / pageCount;
    const char* tabNames[3] = {"Details", "Options", "Notes"};
    if (isNote) tabNames[1] = "Notes";
    lv_event_cb_t tabCallbacks[3] = {onWatchEditorDetails, onWatchEditorOptions, onWatchEditorNotes};
    for (int index = 0; index < pageCount; ++index) {
        const bool active = context->watchEditorPage == index;
        lv_obj_t* tab = watchButton(context->dayPanel, tabNames[index], index * (tabW + 4), TABS_Y, tabW, 44,
                                    active ? primary : context->surfaces.weekdayCell,
                                    active ? inkOn(primary) : ink, defaultFont, tabCallbacks[index], context);
        watchStyleChoice(tab, active, context);
    }

    const int formY = 96;
    const int formH = height - formY;
    if (formH <= 20) return;
    lv_obj_t* form = createDayBox(context->dayPanel, 0, formY, width, formH);
    constexpr int PAD = 8;
    const int fieldW = width - 2 * PAD;
    const int page = context->watchEditorPage;

    auto page0 = [&]() {
        constexpr int ROW_H = 44;
        constexpr int ROW_STEP = 50;
        constexpr int LABEL_W = 86;
        const int controlX = PAD + LABEL_W;
        const int controlW = fieldW - LABEL_W;
        int y = PAD;

        createDayLabel(form, "Title", PAD, y + 8, LABEL_W, 0, smallFont, ink, 205);
        context->titleInput =
            createDayTextArea(context, form, controlX, y, controlW, ROW_H, true, "Title", 80);
        lv_textarea_set_text(context->titleInput, draft.title.c_str());
        y += ROW_STEP;

        createDayLabel(form, "Type", PAD, y + 8, LABEL_W, 0, smallFont, ink, 205);
        static constexpr const char* TYPE_NAMES[3] = {"Event", "Todo", "Note"};
        const int typeW = (controlW - 8) / 3;
        for (int index = 0; index < 3; ++index) {
            const bool active = static_cast<int>(draft.kind) == index;
            lv_obj_t* chip = watchButton(form, TYPE_NAMES[index], controlX + index * (typeW + 4), y, typeW, ROW_H,
                                         active ? primary : context->surfaces.weekdayCell,
                                         active ? inkOn(primary) : ink, smallFont, onEditorTypeClicked, context);
            lv_obj_set_user_data(chip, reinterpret_cast<void*>(static_cast<uintptr_t>(index + 1)));
            watchStyleChoice(chip, active, context);
        }
        y += ROW_STEP;

        createDayLabel(form, "Calendar", PAD, y + 8, LABEL_W, 0, smallFont, ink, 205);
        const PlannerCalendar* currentCalendar = findCalendar(context->data, draft.calendarId);
        const std::string calendarName = currentCalendar != nullptr ? currentCalendar->name : "Personal";
        lv_obj_t* calPrev = watchButton(form, LVGL_ICON_SHARED_KEYBOARD_ARROW_LEFT, controlX, y, 44, ROW_H,
                                        context->surfaces.weekdayCell, ink, iconFont, onEditorCalendarStep, context);
        lv_obj_set_user_data(calPrev, reinterpret_cast<void*>(static_cast<uintptr_t>(1)));
        lv_obj_t* calHolder = createDayBox(form, controlX + 48, y, controlW - 96, ROW_H);
        lv_obj_t* calLabel = createDayLabel(calHolder, calendarName.c_str(), 0, 0, controlW - 96, 0, smallFont, ink,
                                            OPA_FULL);
        lv_label_set_long_mode(calLabel, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_width(calLabel, controlW - 96);
        lv_obj_set_style_text_align(calLabel, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
        lv_obj_center(calLabel);
        lv_obj_t* calNext = watchButton(form, LVGL_ICON_SHARED_KEYBOARD_ARROW_RIGHT, controlX + controlW - 44, y, 44,
                                        ROW_H, context->surfaces.weekdayCell, ink, iconFont, onEditorCalendarStep,
                                        context);
        lv_obj_set_user_data(calNext, reinterpret_cast<void*>(static_cast<uintptr_t>(2)));
        y += ROW_STEP;

        if (!isNote) {
            createDayLabel(form, "Time", PAD, y + 8, LABEL_W, 0, smallFont, ink, 205);
            lv_obj_t* minus = watchButton(form, "-", controlX, y, 44, ROW_H, context->surfaces.weekdayCell, ink,
                                          defaultFont, onEditorTimeStep, context);
            lv_obj_set_user_data(minus, reinterpret_cast<void*>(static_cast<uintptr_t>(1)));
            lv_obj_t* timeHolder = createDayBox(form, controlX + 48, y, controlW - 96, ROW_H);
            lv_obj_t* timeLabel = createDayLabel(timeHolder, formatTime(draft.startMinutes).c_str(), 0, 0,
                                                 controlW - 96, 0, defaultFont, ink, OPA_FULL);
            lv_label_set_long_mode(timeLabel, LV_LABEL_LONG_MODE_DOTS);
            lv_obj_set_width(timeLabel, controlW - 96);
            lv_obj_set_style_text_align(timeLabel, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
            lv_obj_center(timeLabel);
            lv_obj_t* plus = watchButton(form, "+", controlX + controlW - 44, y, 44, ROW_H,
                                         context->surfaces.weekdayCell, ink, defaultFont, onEditorTimeStep, context);
            lv_obj_set_user_data(plus, reinterpret_cast<void*>(static_cast<uintptr_t>(2)));
        }
    };

    auto addSwatches = [&](int gridY) {
        constexpr int SWATCH_W = 42;
        constexpr int SWATCH_H = 44;
        for (int index = 0; index < ROSE_SWATCH_COUNT; ++index) {
            lv_obj_t* swatch = createDayBox(form, PAD + index * (SWATCH_W + 4), gridY, SWATCH_W, SWATCH_H);
            lv_obj_set_clickable(swatch, true);
            lv_obj_set_style_bg_color(swatch, swatchColor(index), LV_PART_MAIN);
            lv_obj_set_style_bg_opa(swatch, OPA_FULL, LV_PART_MAIN);
            if (draft.color == index) {
                lv_obj_set_style_outline_width(swatch, 2, LV_PART_MAIN);
                lv_obj_set_style_outline_color(swatch, ink, LV_PART_MAIN);
                lv_obj_set_style_outline_opa(swatch, OPA_FULL, LV_PART_MAIN);
                lv_obj_set_style_outline_pad(swatch, 2, LV_PART_MAIN);
            }
            lv_obj_set_user_data(swatch, reinterpret_cast<void*>(static_cast<uintptr_t>(index + 1)));
            lv_obj_set_state(swatch, LV_STATE_CHECKED, draft.color == index);
            lv_obj_add_event_cb(swatch, onEditorColorClicked, LV_EVENT_CLICKED, context);
        }
    };

    if (page == 0) {
        page0();
    } else if (isEvent && page == 1) {
        // Reminder presets in a three-column grid, then the colour row.
        createDayLabel(form, "Reminder", PAD, PAD, fieldW, 0, smallFont, ink, 205);
        const int gridY = PAD + 30;
        const int chipW = (fieldW - 8) / 3;
        for (int index = 0; index < REMINDER_PRESET_COUNT; ++index) {
            const int preset = REMINDER_PRESETS[index];
            const bool active = draft.reminderMinutes == preset;
            const int column = index % 3;
            const int row = index / 3;
            lv_obj_t* chip = watchButton(form, reminderPresetLabel(preset), PAD + column * (chipW + 4),
                                         gridY + row * 48, chipW, 44,
                                         active ? primary : context->surfaces.weekdayCell,
                                         active ? inkOn(primary) : ink, smallFont, onEditorReminderClicked, context);
            lv_obj_set_user_data(chip, reinterpret_cast<void*>(static_cast<uintptr_t>(index + 1)));
            watchStyleChoice(chip, active, context);
        }
        const int colorLabelY = gridY + 3 * 48 - 4 + 4;
        createDayLabel(form, "Color", PAD, colorLabelY, fieldW, 0, smallFont, ink, 205);
        addSwatches(colorLabelY + 30);
    } else if (page == 1) {
        if (isNote) {
            context->notesInput = createDayTextArea(context, form, PAD, PAD, fieldW, formH - 2 * PAD, false,
                                                    "Write a note...", 800);
            lv_textarea_set_text(context->notesInput, draft.notes.c_str());
        } else {
            // Task options: completion, colour, details.
            int y = PAD;
            lv_obj_t* doneButton = watchButton(form, draft.done ? "Completed: On" : "Completed: Off", PAD, y, fieldW,
                                               44, draft.done ? primary : context->surfaces.weekdayCell,
                                               draft.done ? inkOn(primary) : ink, defaultFont, onEditorDoneToggled,
                                               context);
            watchStyleChoice(doneButton, draft.done, context);
            y += 50;
            createDayLabel(form, "Color", PAD, y, fieldW, 0, smallFont, ink, 205);
            y += 30;
            addSwatches(y);
            y += 50;
            createDayLabel(form, "Details", PAD, y, fieldW, 0, smallFont, ink, 205);
            y += 30;
            const int notesH = std::max(44, formH - y - PAD);
            context->notesInput = createDayTextArea(context, form, PAD, y, fieldW, notesH, false,
                                                    "Add details (optional)", 800);
            lv_textarea_set_text(context->notesInput, draft.notes.c_str());
        }
    } else {
        // Event notes page.
        createDayLabel(form, "Notes", PAD, PAD, fieldW, 0, smallFont, ink, 205);
        const int notesY = PAD + 30;
        context->notesInput = createDayTextArea(context, form, PAD, notesY, fieldW, formH - notesY - PAD, false,
                                                "Add details (optional)", 800);
        lv_textarea_set_text(context->notesInput, draft.notes.c_str());
    }
}

void buildWatchDayPanel(RosePlannerContext* context, int width, int height) {
    releaseKeyboard();
    context->titleInput = nullptr;
    context->notesInput = nullptr;
    context->quickAddInput = nullptr;
    lv_obj_clean(context->dayPanel);
    context->nowPanel = board::dayPanelForMinutes(minutesSinceMidnightLocal());

    if (context->dayEdit.active) {
        buildWatchDayEditor(context, width, height);
        return;
    }

    const lv_font_t* defaultFont = lvgl_get_text_font(FONT_SIZE_DEFAULT);
    const lv_font_t* iconFont = lvgl_get_shared_icon_default_font();
    const lv_color_t ink = context->surfaces.ink;
    const lv_color_t primary = context->surfaces.primary;
    constexpr int BAR = 44;

    // Day navigation and the Agenda / Hours page tabs share one compact row.
    watchButton(context->dayPanel, LVGL_ICON_SHARED_KEYBOARD_ARROW_LEFT, 0, 0, BAR, BAR,
                context->surfaces.weekdayCell, ink, iconFont, onPrevious, context);
    const int tabW = (width - 2 * BAR - 3 * 4) / 2;
    lv_obj_t* agendaTab = watchButton(context->dayPanel, "Agenda", BAR + 4, 0, tabW, BAR,
                                      context->watchDayPage == 0 ? primary : context->surfaces.weekdayCell,
                                      context->watchDayPage == 0 ? inkOn(primary) : ink, defaultFont, onWatchDayAgenda,
                                      context);
    watchStyleChoice(agendaTab, context->watchDayPage == 0, context);
    lv_obj_t* hoursTab = watchButton(context->dayPanel, "Hours", BAR + 4 + tabW + 4, 0, tabW, BAR,
                                     context->watchDayPage == 1 ? primary : context->surfaces.weekdayCell,
                                     context->watchDayPage == 1 ? inkOn(primary) : ink, defaultFont, onWatchDayHours,
                                     context);
    watchStyleChoice(hoursTab, context->watchDayPage == 1, context);
    watchButton(context->dayPanel, LVGL_ICON_SHARED_KEYBOARD_ARROW_RIGHT, width - BAR, 0, BAR, BAR,
                context->surfaces.weekdayCell, ink, iconFont, onNext, context);

    const int bodyY = BAR + 4;
    const int bodyH = height - bodyY;
    if (bodyH <= 20) return;
    const std::vector<PlannerItem>& items = itemsForDate(context, context->selected);
    if (context->watchDayPage == 1) {
        buildWatchDayHours(context, width, bodyY, bodyH, items);
    } else {
        buildWatchDayAgenda(context, width, bodyY, bodyH, items);
    }
}

void buildWatchCalendarsList(RosePlannerContext* context, int width, int height) {
    const lv_font_t* smallFont = lvgl_get_text_font(FONT_SIZE_SMALL);
    const lv_font_t* defaultFont = lvgl_get_text_font(FONT_SIZE_DEFAULT);
    const lv_font_t* iconFont = lvgl_get_shared_icon_default_font();
    const int iconH = static_cast<int>(lvgl_get_shared_icon_default_font_height());
    const lv_color_t ink = context->surfaces.ink;
    const lv_color_t primary = context->surfaces.primary;

    const int contentW = width - 2 * WATCH_PAD;
    const int iconY = WATCH_PAD + (44 - iconH) / 2;
    createDayLabel(context->calendarsPanel, LVGL_ICON_SHARED_CALENDAR_MONTH, WATCH_PAD, iconY, 0, 0, iconFont, ink,
                   OPA_FULL);
    const std::string calendarCount = std::to_string(context->data.calendars.size());
    createDayLabel(context->calendarsPanel, calendarCount.c_str(), WATCH_PAD + 44, WATCH_PAD + 4, 0, 0, defaultFont, ink,
                   OPA_FULL);

    int actionX = width - WATCH_PAD - 44;
    watchButton(context->calendarsPanel, LVGL_ICON_SHARED_ADD, actionX, WATCH_PAD, 44, 44, primary, inkOn(primary),
                iconFont, onCalendarAddClicked, context);
    actionX -= 48;
    watchButton(context->calendarsPanel, LVGL_ICON_SHARED_CLOUD, actionX, WATCH_PAD, 44, 44,
                context->surfaces.weekdayCell, ink, iconFont, onCaldavAddAccountClicked, context);
    if (!context->data.accounts.empty()) {
        actionX -= 48;
        watchButton(context->calendarsPanel, LVGL_ICON_SHARED_REFRESH, actionX, WATCH_PAD, 44, 44,
                    context->surfaces.weekdayCell, ink, iconFont, onCaldavSyncClicked, context);
    }

    int listTop = WATCH_PAD + 50;
    if (!context->syncStatus.empty()) {
        lv_obj_t* status = createDayLabel(context->calendarsPanel, context->syncStatus.c_str(), WATCH_PAD,
                                          WATCH_PAD + 46, contentW, 28, smallFont, ink, 215);
        lv_label_set_long_mode(status, LV_LABEL_LONG_MODE_DOTS);
        listTop = WATCH_PAD + 80;
    }

    constexpr int PER_PAGE = 2;
    constexpr int CARD_H = 108;
    constexpr int CARD_GAP = 8;
    const int page = context->watchCalendarsPage;
    const int first = page * PER_PAGE;
    const int total = static_cast<int>(context->data.calendars.size());
    const uint32_t effectiveDefault = targetCalendarForNewItems(context);

    for (int slot = 0; slot < PER_PAGE; ++slot) {
        const int index = first + slot;
        if (index >= total) break;
        const int y = listTop + slot * (CARD_H + CARD_GAP);
        if (y + CARD_H > height - WATCH_PAD + 2) break;
        const PlannerCalendar& calendar = context->data.calendars[static_cast<size_t>(index)];
        lv_obj_t* card = watchCard(context->calendarsPanel, WATCH_PAD, y, contentW, CARD_H, context);

        lv_obj_t* swatch = createDayBox(card, 10, 8, 20, 20);
        lv_obj_set_style_bg_color(swatch, swatchColor(calendar.color), LV_PART_MAIN);
        lv_obj_set_style_bg_opa(swatch, calendar.visible ? OPA_FULL : 80, LV_PART_MAIN);
        if (!calendar.visible) {
            lv_obj_set_style_border_width(swatch, 1, LV_PART_MAIN);
            lv_obj_set_style_border_color(swatch, ink, LV_PART_MAIN);
            lv_obj_set_style_border_opa(swatch, 90, LV_PART_MAIN);
        }
        lv_obj_set_clickable(swatch, true);
        lv_obj_set_user_data(swatch, reinterpret_cast<void*>(static_cast<uintptr_t>(calendar.id)));
        lv_obj_add_event_cb(swatch, onCalendarEditClicked, LV_EVENT_CLICKED, context);

        lv_obj_t* name = lv_label_create(card);
        lv_label_set_text(name, calendar.name.c_str());
        lv_label_set_long_mode(name, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_pos(name, 38, 2);
        lv_obj_set_size(name, contentW - 46, 30);
        lv_obj_set_style_text_font(name, defaultFont, LV_PART_MAIN);
        lv_obj_set_style_text_color(name, ink, LV_PART_MAIN);
        lv_obj_set_style_text_opa(name, calendar.visible ? OPA_FULL : 150, LV_PART_MAIN);

        const size_t itemCount = countCalendarItems(context->data, calendar.id);
        std::string info;
        if (calendar.accountId == PLANNER_LOCAL_ACCOUNT_ID) {
            info = "Local";
        } else {
            const PlannerAccount* account = findAccount(context->data, calendar.accountId);
            info = account != nullptr ? account->name : "Remote";
            if (account != nullptr && loadAccountProvider(context, account->id) == 2) info += " - ICS";
            else info += calendar.readOnly ? " - read-only" : " - CalDAV";
        }
        info += " - " + std::to_string(itemCount) + (itemCount == 1 ? " item" : " items");
        if (calendar.id == effectiveDefault) info += " - default";
        if (!calendar.visible) info += " - hidden";
        lv_obj_t* infoLabel = lv_label_create(card);
        lv_label_set_text(infoLabel, info.c_str());
        lv_label_set_long_mode(infoLabel, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_pos(infoLabel, 10, 32);
        lv_obj_set_size(infoLabel, contentW - 20, 28);
        lv_obj_set_style_text_font(infoLabel, smallFont, LV_PART_MAIN);
        lv_obj_set_style_text_color(infoLabel, ink, LV_PART_MAIN);
        lv_obj_set_style_text_opa(infoLabel, 170, LV_PART_MAIN);

        constexpr int BTN = 44;
        constexpr int BTN_Y = 60;
        constexpr int DEFAULT_W = 112;
        const bool canDelete = calendar.id != PLANNER_DEFAULT_CALENDAR_ID &&
            calendar.accountId == PLANNER_LOCAL_ACCOUNT_ID && itemCount == 0;
        const bool isDefault = calendar.id == effectiveDefault;

        int buttonX = 8;
        lv_obj_t* defaultButton = watchButton(card, "Default", buttonX, BTN_Y, DEFAULT_W, BTN, context->surfaces.weekdayCell,
                                              ink, smallFont, onCalendarDefaultClicked, context);
        lv_obj_set_user_data(defaultButton, reinterpret_cast<void*>(static_cast<uintptr_t>(calendar.id)));
        watchStyleChoice(defaultButton, isDefault, context);
        buttonX += DEFAULT_W + 6;

        lv_obj_t* editButton = watchButton(card, LVGL_ICON_SHARED_EDIT, buttonX, BTN_Y, BTN, BTN,
                                           context->surfaces.weekdayCell, ink, iconFont, onCalendarEditClicked, context);
        lv_obj_set_user_data(editButton, reinterpret_cast<void*>(static_cast<uintptr_t>(calendar.id)));
        buttonX += BTN + 4;

        lv_obj_t* toggle = watchButton(card, calendar.visible ? LVGL_ICON_SHARED_CHECK : LVGL_ICON_SHARED_CLOSE, buttonX,
                                       BTN_Y, BTN, BTN,
                                       calendar.visible ? context->surfaces.weekdayCell : context->surfaces.nightCell,
                                       ink, iconFont, onCalendarToggleClicked, context);
        lv_obj_set_user_data(toggle, reinterpret_cast<void*>(static_cast<uintptr_t>(calendar.id)));
        buttonX += BTN + 4;

        if (canDelete) {
            const lv_color_t danger = swatchColor(5);
            lv_obj_t* removeButton = watchButton(card, LVGL_ICON_SHARED_DELETE, buttonX, BTN_Y, BTN, BTN, danger,
                                                 inkOn(danger), iconFont, onCalendarDeleteClicked, context);
            lv_obj_set_user_data(removeButton, reinterpret_cast<void*>(static_cast<uintptr_t>(calendar.id)));
        }
    }
}

void buildWatchCalendarEditor(RosePlannerContext* context, int width, int height) {
    (void)height;
    const lv_font_t* smallFont = lvgl_get_text_font(FONT_SIZE_SMALL);
    const lv_font_t* defaultFont = lvgl_get_text_font(FONT_SIZE_DEFAULT);
    const lv_font_t* iconFont = lvgl_get_shared_icon_default_font();
    const lv_color_t ink = context->surfaces.ink;
    const lv_color_t primary = context->surfaces.primary;
    const int contentW = width - 2 * WATCH_PAD;

    createDayLabel(context->calendarsPanel, "Edit calendar", WATCH_PAD, WATCH_PAD + 8, 0, 0, defaultFont, ink,
                   OPA_FULL);
    watchButton(context->calendarsPanel, LVGL_ICON_SHARED_CHECK, width - WATCH_PAD - 44, WATCH_PAD, 44, 44, primary,
                inkOn(primary), iconFont, onCalendarEditSaveClicked, context);
    watchButton(context->calendarsPanel, LVGL_ICON_SHARED_CLOSE, width - WATCH_PAD - 44 - 48, WATCH_PAD, 44, 44,
                context->surfaces.weekdayCell, ink, iconFont, onCalendarEditCancelClicked, context);

    context->calendarNameInput = createDayTextArea(context, context->calendarsPanel, WATCH_PAD, WATCH_PAD + 52,
                                                   contentW, 48, true, "Calendar name", 80);
    lv_textarea_set_text(context->calendarNameInput, context->calendarEditName.c_str());

    createDayLabel(context->calendarsPanel, "Color", WATCH_PAD, WATCH_PAD + 112, 0, 0, smallFont, ink, 205);
    lv_obj_t* grid = createDayBox(context->calendarsPanel, WATCH_PAD, WATCH_PAD + 148, contentW, 106);
    lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_all(grid, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_row(grid, 10, LV_PART_MAIN);
    lv_obj_set_style_pad_column(grid, 10, LV_PART_MAIN);
    constexpr int SWATCH = 48;
    for (int index = 0; index < ROSE_SWATCH_COUNT; ++index) {
        lv_obj_t* swatch = createDayBox(grid, 0, 0, SWATCH, SWATCH);
        lv_obj_set_clickable(swatch, true);
        lv_obj_set_style_bg_color(swatch, swatchColor(index), LV_PART_MAIN);
        lv_obj_set_style_bg_opa(swatch, OPA_FULL, LV_PART_MAIN);
        if (context->calendarEditColor == index) {
            lv_obj_set_style_outline_width(swatch, 3, LV_PART_MAIN);
            lv_obj_set_style_outline_color(swatch, ink, LV_PART_MAIN);
            lv_obj_set_style_outline_opa(swatch, OPA_FULL, LV_PART_MAIN);
            lv_obj_set_style_outline_pad(swatch, 2, LV_PART_MAIN);
        }
        lv_obj_set_user_data(swatch, reinterpret_cast<void*>(static_cast<uintptr_t>(index + 1)));
        lv_obj_set_state(swatch, LV_STATE_CHECKED, context->calendarEditColor == index);
        lv_obj_add_event_cb(swatch, onCalendarEditColorClicked, LV_EVENT_CLICKED, context);
    }
    lv_obj_update_layout(context->calendarsPanel);
}

void buildWatchAccountForm(RosePlannerContext* context, int width, int height) {
    const lv_font_t* smallFont = lvgl_get_text_font(FONT_SIZE_SMALL);
    const lv_font_t* defaultFont = lvgl_get_text_font(FONT_SIZE_DEFAULT);
    const lv_color_t ink = context->surfaces.ink;
    const lv_color_t primary = context->surfaces.primary;
    const int contentW = width - 2 * WATCH_PAD;
    const int page = context->watchAccountPage;
    const int provider = context->caldavDraftProvider;
    const bool ics = provider == 2;
    const bool parden = provider == 1;

    if (page == 0) {
        createDayLabel(context->calendarsPanel, "Provider", WATCH_PAD, WATCH_PAD, 0, 0, smallFont, ink, 205);
        static constexpr const char* NAMES[3] = {"PARDEN", "Custom", "ICS"};
        static constexpr const char* DESCRIPTIONS[3] = {
            "Loelin cloudflared calendar server",
            "Your own Radicale-style CalDAV server",
            "Read-only public HTTPS .ics feed",
        };
        static constexpr lv_event_cb_t CALLBACKS[3] = {onCaldavPardenClicked, onCaldavCustomClicked, onCaldavIcsClicked};
        const int activeIndex = provider == 1 ? 0 : (provider == 2 ? 2 : 1);
        constexpr int CARD_H = 84;
        constexpr int CARD_GAP = 6;
        int y = WATCH_PAD + 34;
        for (int index = 0; index < 3; ++index) {
            const bool active = index == activeIndex;
            const lv_color_t bg = active ? primary : context->surfaces.weekdayCell;
            const lv_color_t fg = active ? inkOn(primary) : ink;
            lv_obj_t* card = createDayBox(context->calendarsPanel, WATCH_PAD, y, contentW, CARD_H);
            lv_obj_set_style_radius(card, 0, LV_PART_MAIN);
            lv_obj_set_style_bg_color(card, bg, LV_PART_MAIN);
            lv_obj_set_style_bg_opa(card, OPA_FULL, LV_PART_MAIN);
            lv_obj_set_clickable(card, true);
            lv_obj_add_event_cb(card, CALLBACKS[index], LV_EVENT_CLICKED, context);
            createDayLabel(card, NAMES[index], 10, 4, contentW - 20, 30, defaultFont, fg, OPA_FULL);
            lv_obj_t* desc = createDayLabel(card, DESCRIPTIONS[index], 10, 42, contentW - 20, 28, smallFont, fg,
                                            active ? 230 : 175);
            lv_label_set_long_mode(desc, LV_LABEL_LONG_MODE_DOTS);
            y += CARD_H + CARD_GAP;
        }
        return;
    }

    if (page == 1) {
        // Connection fields in inline rows. No scrolling around text inputs:
        // the URL/credential rows fit the watch panel directly.
        constexpr int ROW_H = 44;
        constexpr int ROW_STEP = 50;
        constexpr int LABEL_W = 142;
        const int inputX = WATCH_PAD + LABEL_W + 6;
        const int inputW = width - WATCH_PAD - inputX;
        int y = WATCH_PAD;

        if (ics) {
            createDayLabel(context->calendarsPanel, "ICS URL", WATCH_PAD, y + 8, LABEL_W, 0, smallFont, ink, 205);
            context->caldavUrlInput = createDayTextArea(context, context->calendarsPanel, inputX, y, inputW, ROW_H,
                                                        true, "https://example.com/calendar.ics", 400);
            lv_textarea_set_text(context->caldavUrlInput, context->caldavDraftUrl.c_str());
            y += ROW_STEP + 4;
            lv_obj_t* help = createDayLabel(context->calendarsPanel,
                                            "Public HTTPS .ics link. webcal:// becomes HTTPS. Read-only; synced on launch and refresh.",
                                            WATCH_PAD, y, contentW, 88, smallFont, ink, 165);
            lv_label_set_long_mode(help, LV_LABEL_LONG_MODE_WRAP);
        } else {
            createDayLabel(context->calendarsPanel, "Server URL", WATCH_PAD, y + 8, LABEL_W, 0, smallFont, ink, 205);
            context->caldavUrlInput = createDayTextArea(context, context->calendarsPanel, inputX, y, inputW, ROW_H,
                                                        true,
                                                        parden ? PARDEN_CALDAV_SERVER : "https://your-server.example",
                                                        400);
            lv_textarea_set_text(context->caldavUrlInput, context->caldavDraftUrl.c_str());
            y += ROW_STEP;
            createDayLabel(context->calendarsPanel, "Username", WATCH_PAD, y + 8, LABEL_W, 0, smallFont, ink, 205);
            context->caldavUserInput = createDayTextArea(context, context->calendarsPanel, inputX, y, inputW, ROW_H,
                                                         true, parden ? "PARDEN username" : "CalDAV username", 100);
            lv_textarea_set_text(context->caldavUserInput, context->caldavDraftUser.c_str());
            y += ROW_STEP;
            createDayLabel(context->calendarsPanel, "Password", WATCH_PAD, y + 8, LABEL_W, 0, smallFont, ink, 205);
            context->caldavPasswordInput = createDayTextArea(context, context->calendarsPanel, inputX, y, inputW,
                                                             ROW_H, true,
                                                             parden ? "PARDEN password" : "Password or app password",
                                                             128);
            lv_textarea_set_password_mode(context->caldavPasswordInput, true);
            lv_textarea_set_text(context->caldavPasswordInput, context->caldavDraftPassword.c_str());
            y += ROW_STEP;
            createDayLabel(context->calendarsPanel, "Calendars", WATCH_PAD, y + 8, LABEL_W, 0, smallFont, ink, 205);
            context->caldavCalendarsInput = createDayTextArea(
                context, context->calendarsPanel, inputX, y, inputW, ROW_H, true,
                parden ? "ingest-and-info, journal" : "personal, work", 400);
            lv_textarea_set_text(context->caldavCalendarsInput, context->caldavDraftCalendars.c_str());
        }
        lv_obj_update_layout(context->calendarsPanel);
        return;
    }

    // Review / connect page. Inputs were captured when leaving page 1; the
    // Connect callback consumes the saved drafts when no input widgets exist.
    constexpr int ROW_H = 34;
    int y = WATCH_PAD;
    auto addReviewRow = [&](const char* labelText, const std::string& value) {
        createDayLabel(context->calendarsPanel, labelText, WATCH_PAD, y + 3, 96, 0, smallFont, ink, 180);
        const int valueX = WATCH_PAD + 100;
        lv_obj_t* valueLabel = createDayLabel(context->calendarsPanel, value.c_str(), valueX, y + 3,
                                              width - WATCH_PAD - valueX, 0, smallFont, ink, OPA_FULL);
        lv_label_set_long_mode(valueLabel, LV_LABEL_LONG_MODE_DOTS);
        y += ROW_H;
    };
    addReviewRow("Provider", ics ? "ICS subscription" : (parden ? "PARDEN" : "Custom CalDAV"));
    addReviewRow(ics ? "ICS URL" : "Server URL",
                 context->caldavDraftUrl.empty() ? "(not set)" : context->caldavDraftUrl);
    if (!ics) {
        addReviewRow("Username", context->caldavDraftUser.empty() ? "(not set)" : context->caldavDraftUser);
        addReviewRow("Calendars", context->caldavDraftCalendars.empty() ? "(default)" : context->caldavDraftCalendars);
    }

    if (!context->caldavMessage.empty()) {
        const bool busy = context->caldavBusy;
        lv_obj_t* message = createDayLabel(context->calendarsPanel, context->caldavMessage.c_str(), WATCH_PAD, y + 2,
                                           contentW, 56, smallFont, busy ? ink : swatchColor(5), 235);
        lv_label_set_long_mode(message, LV_LABEL_LONG_MODE_WRAP);
        y += 60;
    } else {
        y += 4;
    }
    const std::string actionText = context->caldavBusy ? (ics ? "Subscribing..." : "Connecting...")
                                                       : (ics ? "Subscribe" : "Connect");
    lv_obj_t* connect = watchButton(context->calendarsPanel, actionText.c_str(), WATCH_PAD, y, contentW, 44, primary,
                                    inkOn(primary), defaultFont, onCaldavConnectClicked, context);
    if (context->caldavBusy) lv_obj_add_state(connect, LV_STATE_DISABLED);
    y += 50;
    lv_obj_t* help = createDayLabel(
        context->calendarsPanel,
        ics ? "Read-only subscription. Recurring events import once at DTSTART for now."
            : "Password stays in app settings, not planner.db. Recurring events import once at DTSTART for now.",
        WATCH_PAD, y, contentW, 56, smallFont, ink, 155);
    lv_label_set_long_mode(help, LV_LABEL_LONG_MODE_WRAP);
    (void)height;
    (void)defaultFont;
    lv_obj_update_layout(context->calendarsPanel);
}

void buildWatchCalendarsPanel(RosePlannerContext* context, int width, int height) {
    if (context->calendarsPanel == nullptr || context->rebuildingCalendars) return;
    context->rebuildingCalendars = true;
    releaseKeyboard();
    context->caldavUrlInput = nullptr;
    context->caldavUserInput = nullptr;
    context->caldavPasswordInput = nullptr;
    context->caldavCalendarsInput = nullptr;
    context->calendarNameInput = nullptr;
    lv_obj_clean(context->calendarsPanel);

    if (context->caldavFormOpen) {
        buildWatchAccountForm(context, width, height);
    } else if (context->calendarEditOpen) {
        buildWatchCalendarEditor(context, width, height);
    } else {
        buildWatchCalendarsList(context, width, height);
    }
    lv_obj_update_layout(context->calendarsPanel);
    context->rebuildingCalendars = false;
}

void buildWatchOptionsPanel(RosePlannerContext* context, int width, int height) {
    (void)height;
    if (context->optionsPanel == nullptr || context->rebuildingOptions) return;
    context->rebuildingOptions = true;
    const int32_t optionsScrollY = lv_obj_get_scroll_y(context->optionsPanel);
    releaseKeyboard();
    lv_obj_clean(context->optionsPanel);

    const lv_font_t* smallFont = lvgl_get_text_font(FONT_SIZE_SMALL);
    const lv_font_t* defaultFont = lvgl_get_text_font(FONT_SIZE_DEFAULT);
    const lv_font_t* iconFont = lvgl_get_shared_icon_default_font();
    const int iconH = static_cast<int>(lvgl_get_shared_icon_default_font_height());
    const lv_color_t ink = context->surfaces.ink;
    const lv_color_t primary = context->surfaces.primary;
    const int x = WATCH_PAD;
    const int w = width - 2 * WATCH_PAD;
    const int page = context->watchOptionsPage;

    auto toggleButton = [&](lv_obj_t* parent, int bx, int by, int bw, int bh, bool on, lv_event_cb_t callback) {
        lv_obj_t* button = watchButton(parent, on ? "On" : "Off", bx, by, bw, bh,
                                       on ? primary : context->surfaces.nightCell, on ? inkOn(primary) : ink,
                                       defaultFont, callback, context);
        watchStyleChoice(button, on, context);
        return button;
    };

    if (page == 0) {
        int y = WATCH_PAD;
        // Day/Night window: two one-hour steppers.
        lv_obj_t* dayCard = watchCard(context->optionsPanel, x, y, w, 124, context);
        auto addDayRow = [&](const char* labelText, int rowY, const std::string& value, lv_event_cb_t minusCb,
                             lv_event_cb_t plusCb) {
            createDayLabel(dayCard, labelText, 10, rowY + 6, 0, 0, defaultFont, ink, OPA_FULL);
            constexpr int PLUS_W = 44;
            constexpr int TIME_W = 70;
            const int plusX = w - 10 - PLUS_W;
            const int timeX = plusX - 6 - TIME_W;
            const int minusX = timeX - 6 - PLUS_W;
            watchButton(dayCard, "-", minusX, rowY, PLUS_W, 44, context->surfaces.nightCell, ink, defaultFont, minusCb,
                        context);
            lv_obj_t* valueLabel = createDayLabel(dayCard, value.c_str(), timeX, rowY + 6, TIME_W, 32, defaultFont, ink,
                                                  OPA_FULL);
            lv_obj_set_style_text_align(valueLabel, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
            watchButton(dayCard, "+", plusX, rowY, PLUS_W, 44, primary, inkOn(primary), defaultFont, plusCb, context);
        };
        addDayRow("Day starts", 12, formatClockBoundary(context->dayStartMinutes), onDayStartMinus, onDayStartPlus);
        addDayRow("Day ends", 68, formatClockBoundary(context->dayEndMinutes), onDayEndMinus, onDayEndPlus);
        y += 124 + 8;

        // Default view.
        lv_obj_t* viewCard = watchCard(context->optionsPanel, x, y, w, 96, context);
        createDayLabel(viewCard, "Default view", 10, 4, 0, 0, defaultFont, ink, OPA_FULL);
        const int viewBtnW = (w - 20 - 8) / 2;
        const bool monthActive = !context->defaultWeekView;
        lv_obj_t* monthButton = watchButton(viewCard, "Monthly", 10, 44, viewBtnW, 44,
                                            monthActive ? primary : context->surfaces.nightCell,
                                            monthActive ? inkOn(primary) : ink, defaultFont, onDefaultMonthClicked, context);
        watchStyleChoice(monthButton, monthActive, context);
        lv_obj_t* weekButton = watchButton(viewCard, "Weekly", 10 + viewBtnW + 8, 44, viewBtnW, 44,
                                           context->defaultWeekView ? primary : context->surfaces.nightCell,
                                           context->defaultWeekView ? inkOn(primary) : ink, defaultFont,
                                           onDefaultWeekClicked, context);
        watchStyleChoice(weekButton, context->defaultWeekView, context);
        y += 96 + 8;

        // Banded columns.
        lv_obj_t* bandedCard = watchCard(context->optionsPanel, x, y, w, 92, context);
        createDayLabel(bandedCard, "Banded columns", 10, 4, w - 110, 30, defaultFont, ink, OPA_FULL);
        lv_obj_t* bandedDesc = createDayLabel(bandedCard, "Alternate board columns", 10, 38, w - 110, 28, smallFont, ink,
                                              155);
        lv_label_set_long_mode(bandedDesc, LV_LABEL_LONG_MODE_DOTS);
        toggleButton(bandedCard, w - 10 - 84, 40, 84, 44, context->bandedColumns, onBandedColumnsClicked);
        y += 92 + 8;

        // Week view title.
        lv_obj_t* weekTitleCard = watchCard(context->optionsPanel, x, y, w, 92, context);
        createDayLabel(weekTitleCard, "Week view title", 10, 4, w - 110, 30, defaultFont, ink, OPA_FULL);
        lv_obj_t* weekDesc = createDayLabel(weekTitleCard, "Week number + short month", 10, 38, w - 110, 28, smallFont,
                                            ink, 155);
        lv_label_set_long_mode(weekDesc, LV_LABEL_LONG_MODE_DOTS);
        toggleButton(weekTitleCard, w - 10 - 84, 40, 84, 44, context->weekNumberTitle, onWeekNumberTitleClicked);
    } else if (page == 1) {
        int y = WATCH_PAD;
        lv_obj_t* dailyCard = watchCard(context->optionsPanel, x, y, w, 210, context);
        lv_obj_t* title = createDayLabel(dailyCard, "Daily summary", 10, 4, w - 110, 30, defaultFont, ink, OPA_FULL);
        lv_label_set_long_mode(title, LV_LABEL_LONG_MODE_DOTS);
        toggleButton(dailyCard, w - 10 - 84, 2, 84, 44, context->dailySummaryEnabled, onDailySummaryToggleClicked);

        // Notify at: [-] 08:00 [+].
        createDayLabel(dailyCard, "Notify at", 10, 58, 0, 0, defaultFont, ink, OPA_FULL);
        constexpr int PLUS_W = 44;
        constexpr int TIME_W = 70;
        const int plusX = w - 10 - PLUS_W;
        const int timeX = plusX - 6 - TIME_W;
        const int minusX = timeX - 6 - PLUS_W;
        watchButton(dailyCard, "-", minusX, 52, PLUS_W, 44, context->surfaces.nightCell, ink, defaultFont,
                    onDailySummaryMinus, context);
        lv_obj_t* timeLabel = createDayLabel(dailyCard, formatClockBoundary(context->dailySummaryMinutes).c_str(), timeX,
                                             58, TIME_W, 32, defaultFont, ink, OPA_FULL);
        lv_obj_set_style_text_align(timeLabel, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
        watchButton(dailyCard, "+", plusX, 52, PLUS_W, 44, primary, inkOn(primary), defaultFont, onDailySummaryPlus,
                    context);

        // Counts: Pending, Events, Due.
        const int chipW = (w - 20 - 2 * 4) / 3;
        static constexpr const char* CHIP_NAMES[3] = {"Pending", "Events", "Due"};
        const bool chipActive[3] = {context->dailySummaryPending, context->dailySummaryEvents, context->dailySummaryDue};
        lv_event_cb_t chipCallbacks[3] = {onDailySummaryPendingClicked, onDailySummaryEventsClicked,
                                          onDailySummaryDueClicked};
        for (int index = 0; index < 3; ++index) {
            lv_obj_t* chip = watchButton(dailyCard, CHIP_NAMES[index], 10 + index * (chipW + 4), 104, chipW, 44,
                                         chipActive[index] ? primary : context->surfaces.nightCell,
                                         chipActive[index] ? inkOn(primary) : ink, smallFont, chipCallbacks[index],
                                         context);
            watchStyleChoice(chip, chipActive[index], context);
        }

        createDayLabel(dailyCard, "Vibration", 10, 162, 0, 0, smallFont, ink, OPA_FULL);
        constexpr int VIB_W = 104;
        if (context->vibrationAvailable) {
            toggleButton(dailyCard, w - 10 - VIB_W, 156, VIB_W, 44, context->notifyVibrate, onNotifyVibrateClicked);
        } else {
            lv_obj_t* unavailable = watchButton(dailyCard, "Unavailable", w - 10 - VIB_W, 156, VIB_W, 44,
                                                context->surfaces.nightCell, ink, smallFont, onNotifyVibrateClicked,
                                                context);
            lv_obj_add_state(unavailable, LV_STATE_DISABLED);
            lv_obj_set_style_opa(unavailable, 130, LV_PART_MAIN);
        }
        y += 210 + 8;
        lv_obj_t* hint = createDayLabel(context->optionsPanel,
                                        "Daily summary and reminders arrive as Tactility notifications.", x, y, w, 56,
                                        smallFont, ink, 150);
        lv_label_set_long_mode(hint, LV_LABEL_LONG_MODE_WRAP);
        (void)y;
    } else {
        int y = WATCH_PAD;
        lv_obj_t* manage = watchCard(context->optionsPanel, x, y, w, 64, context);
        lv_obj_set_clickable(manage, true);
        lv_obj_add_event_cb(manage, onCalendarsViewClicked, LV_EVENT_CLICKED, context);
        createDayLabel(manage, LVGL_ICON_SHARED_CALENDAR_MONTH, 10, (64 - iconH) / 2, 0, 0, iconFont, ink, OPA_FULL);
        createDayLabel(manage, "Manage calendars", 52, 16, w - 130, 32, defaultFont, ink, OPA_FULL);
        const std::string calCount = std::to_string(context->data.calendars.size());
        lv_obj_t* countLabel = createDayLabel(manage, calCount.c_str(), w - 66, 16, 42, 32, defaultFont, ink, 185);
        lv_obj_set_style_text_align(countLabel, LV_TEXT_ALIGN_RIGHT, LV_PART_MAIN);
        createDayLabel(manage, LVGL_ICON_SHARED_KEYBOARD_ARROW_RIGHT, w - 34, (64 - iconH) / 2, 0, 0, iconFont, ink, 190);
        y += 64 + 8;

        lv_obj_t* defaultCard = watchCard(context->optionsPanel, x, y, w, 124, context);
        createDayLabel(defaultCard, "Default calendar", 10, 4, w - 20, 30, defaultFont, ink, OPA_FULL);
        lv_obj_t* desc = createDayLabel(defaultCard, "Used for quick add and new items", 10, 36, w - 20, 28, smallFont,
                                        ink, 155);
        lv_label_set_long_mode(desc, LV_LABEL_LONG_MODE_DOTS);
        constexpr int ARROW = 44;
        const int nextX = w - 10 - ARROW;
        const int labelX = 10 + ARROW + 6;
        const int labelW = nextX - 6 - labelX;
        watchButton(defaultCard, LVGL_ICON_SHARED_KEYBOARD_ARROW_LEFT, 10, 72, ARROW, 44,
                    context->surfaces.nightCell, ink, iconFont, onDefaultCalendarPrevClicked, context);
        const PlannerCalendar* defaultCal = findCalendar(context->data, targetCalendarForNewItems(context));
        const std::string defaultCalName = defaultCal != nullptr ? defaultCal->name : "Personal";
        lv_obj_t* calName = createDayLabel(defaultCard, defaultCalName.c_str(), labelX, 80, labelW, 30, smallFont, ink,
                                           OPA_FULL);
        lv_label_set_long_mode(calName, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_style_text_align(calName, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
        watchButton(defaultCard, LVGL_ICON_SHARED_KEYBOARD_ARROW_RIGHT, nextX, 72, ARROW, 44, primary, inkOn(primary),
                    iconFont, onDefaultCalendarNextClicked, context);
    }

    lv_obj_update_layout(context->optionsPanel);
    if (optionsScrollY > 0) {
        const int32_t maxScroll = lv_obj_get_scroll_bottom(context->optionsPanel);
        lv_obj_scroll_to_y(context->optionsPanel, std::min<int32_t>(optionsScrollY, std::max<int32_t>(0, maxScroll)),
                           LV_ANIM_OFF);
    }
    context->rebuildingOptions = false;
}

std::string watchDayTitle(const PlannerDate& date) {
    static constexpr const char* SHORT_MONTHS[] = {
        "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec",
    };
    const int month = std::max(1, std::min(12, date.month));
    char text[32] {};
    snprintf(text, sizeof(text), "%s %d %s", weekdayShortName(weekdayMondayFirst(date)), date.day,
             SHORT_MONTHS[month - 1]);
    return text;
}

void refreshWatchAll(RosePlannerContext* context) {
    if (context == nullptr || context->watchToolbar == nullptr) return;
    if (context->refreshing) return;
    clampWatchPages(context);

    std::string title;
    switch (context->view) {
        case PlannerView::Week:
            title = context->weekNumberTitle ? weekTitleNumbered(context->selected) : weekTitle(context->selected);
            break;
        case PlannerView::Day:
            title = context->dayEdit.active
                ? (context->dayEdit.isNew ? "New item" : "Edit item") : watchDayTitle(context->selected);
            break;
        case PlannerView::Calendars:
            if (context->caldavFormOpen) title = "Add account";
            else if (context->calendarEditOpen) title = "Edit calendar";
            else title = "Calendars";
            break;
        case PlannerView::Options: title = "Options"; break;
        case PlannerView::Month: title = monthTitle(context->shownYear, context->shownMonth); break;
    }
    if (context->watchTitleLabel != nullptr) lv_label_set_text(context->watchTitleLabel, title.c_str());

    const bool boardView = context->view == PlannerView::Month || context->view == PlannerView::Week;
    if (context->watchNavButton != nullptr) {
        lv_obj_t* navLabel = lv_obj_get_child(context->watchNavButton, 0);
        if (navLabel != nullptr) {
            lv_label_set_text(navLabel, boardView ? LVGL_ICON_SHARED_CLOSE : LVGL_ICON_SHARED_KEYBOARD_ARROW_LEFT);
        }
    }
    if (context->watchQuickAddButton != nullptr) {
        lv_obj_set_hidden(context->watchQuickAddButton, !boardView);
    }

    const bool dayVisible = context->view == PlannerView::Day;
    const bool calendarsVisible = context->view == PlannerView::Calendars;
    const bool optionsVisible = context->view == PlannerView::Options;
    const bool pagerVisible = !dayVisible && !(calendarsVisible && context->calendarEditOpen);
    if (context->board != nullptr) lv_obj_set_hidden(context->board, boardView ? false : true);
    if (context->dayPanel != nullptr) lv_obj_set_hidden(context->dayPanel, !dayVisible);
    if (context->calendarsPanel != nullptr) lv_obj_set_hidden(context->calendarsPanel, !calendarsVisible);
    if (context->optionsPanel != nullptr) lv_obj_set_hidden(context->optionsPanel, !optionsVisible);
    if (context->watchPagerBar != nullptr) lv_obj_set_hidden(context->watchPagerBar, !pagerVisible);

    // Give every content panel an explicit height derived from the app slot.
    // With flex-grow alone LVGL derives the basis from the children, so swapping
    // an empty Agenda page for a taller editor could resize dayPanel, fire
    // LV_EVENT_SIZE_CHANGED, and rebuild the editor forever. The watch layout
    // is a simple stack: toolbar + content + optional pager bar.
    const lv_obj_t* root = lv_obj_get_parent(context->watchToolbar);
    const int rootHeight = root != nullptr ? lv_obj_get_height(root) : 0;
    const int contentHeight = std::max(40, rootHeight - WATCH_BAR_H - (pagerVisible ? WATCH_BAR_H : 0));
    lv_obj_t* watchPanels[4] = {context->board, context->dayPanel, context->calendarsPanel, context->optionsPanel};
    for (lv_obj_t* panel : watchPanels) {
        if (panel == nullptr) continue;
        lv_obj_set_flex_grow(panel, 0);
        lv_obj_set_height(panel, contentHeight);
    }

    context->refreshing = true;
    lv_obj_update_layout(root);
    if (dayVisible) {
        refreshDayPanel(context);
    } else if (calendarsVisible) {
        refreshCalendarsPanel(context);
    } else if (optionsVisible) {
        refreshOptionsPanel(context);
    } else {
        populateBoard(context);
    }
    if (pagerVisible) buildWatchPagerBar(context);
    context->refreshing = false;
}

} // namespace

void rosePlannerHandleCaldavDone(RosePlannerContext* context) {
    handleCaldavDone(context);
}

void rosePlannerCreateWidgets(lv_obj_t* parent, void* userData) {
    auto* context = static_cast<RosePlannerContext*>(userData);
    if (context == nullptr) return;

    context->today = todayLocal();
    if (context->shownYear == 0 || context->shownMonth == 0) {
        context->shownYear = context->today.year;
        context->shownMonth = context->today.month;
        context->selected = context->today;
    }
    initPlannerStorage(context);
    loadDayWindowOptions(context);
    loadDailySummaryOptions(context);
    context->view = context->defaultWeekView ? PlannerView::Week : PlannerView::Month;
    context->returnView = context->view;

    lv_obj_update_layout(parent);
    lv_obj_get_coords(parent, &context->watchArea);
    const int32_t parentWidth = lv_obj_get_width(parent);
    const int32_t parentHeight = lv_obj_get_height(parent);
    context->watchMode = parentWidth > 0 && parentHeight > 0 && (parentWidth < 600 || parentHeight < 600);

    lv_obj_set_flex_flow(parent, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(parent, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_gap(parent, 0, LV_PART_MAIN);
    lv_obj_set_style_border_width(parent, 0, LV_PART_MAIN);
    lv_obj_set_scrollable(parent, false);
    if (context->watchMode) {
        // The rounded display needs about 14 px of side clearance inside the
        // 410 px app slot; the system bars already cover the top/bottom arcs.
        lv_obj_set_style_pad_left(parent, 14, LV_PART_MAIN);
        lv_obj_set_style_pad_right(parent, 14, LV_PART_MAIN);
    }

    context->surfaces = makePlannerSurfaces(parent);

    if (context->watchMode) {
        buildWatchToolbar(context, parent, static_cast<int>(parentWidth) - 28);
    } else {
        context->toolbar = window_manager_toolbar_create(parent, context->appInstanceId, "RosePlanner");
        lv_obj_set_width(context->toolbar, LV_PCT(100));
        context->quickAddButton = addToolbarAction(context->toolbar, LVGL_ICON_SHARED_ADD, onQuickAddShortcut, context);
        addToolbarAction(context->toolbar, LVGL_ICON_SHARED_CIRCLE, onToday, context);
        addToolbarAction(context->toolbar, LVGL_ICON_SHARED_KEYBOARD_ARROW_LEFT, onPrevious, context);
        addToolbarAction(context->toolbar, LVGL_ICON_SHARED_KEYBOARD_ARROW_RIGHT, onNext, context);
        context->menuButton = addToolbarAction(context->toolbar, LVGL_ICON_SHARED_MORE_VERT, onOpenViewMenu, context);
        lv_obj_set_style_radius(context->toolbar, 0, LV_PART_MAIN);
        for (uint32_t index = 0; index < lv_obj_get_child_count(context->toolbar); ++index) {
            lv_obj_t* child = lv_obj_get_child(context->toolbar, static_cast<int32_t>(index));
            lv_obj_set_style_radius(child, 0, LV_PART_MAIN);
        }
    }
    system_bars_set_main_action(LVGL_ICON_SHARED_REFRESH, onSyncMainAction, context);

    context->board = lv_obj_create(parent);
    lv_obj_remove_style_all(context->board);
    lv_obj_set_width(context->board, LV_PCT(100));
    lv_obj_set_flex_grow(context->board, 1);
    lv_obj_set_scrollable(context->board, false);
    // Receive swipes from cells (they bubble gestures up) and stop them here so
    // they don't continue to the screen.
    lv_obj_set_gesture_bubble(context->board, false);
    lv_obj_add_event_cb(context->board, onBoardSizeChanged, LV_EVENT_SIZE_CHANGED, context);
    lv_obj_add_event_cb(context->board, onBoardGesture, LV_EVENT_GESTURE, context);

    for (int column = 0; column < board::COLUMNS; ++column) {
        createHeaderChip(context, column);
    }
    for (int index = 0; index < board::CELL_COUNT; ++index) {
        createCell(context, index);
    }

    // Day view fills the same content slot as the board; only one is visible.
    context->dayPanel = lv_obj_create(parent);
    lv_obj_remove_style_all(context->dayPanel);
    lv_obj_set_width(context->dayPanel, LV_PCT(100));
    lv_obj_set_flex_grow(context->dayPanel, 1);
    lv_obj_set_clickable(context->dayPanel, false);
    lv_obj_set_scrollable(context->dayPanel, false);
    lv_obj_add_event_cb(context->dayPanel, onDayPanelSizeChanged, LV_EVENT_SIZE_CHANGED, context);
    lv_obj_set_hidden(context->dayPanel, true);

    // Calendars panel: same content slot, hidden unless the Calendars view is active.
    context->calendarsPanel = lv_obj_create(parent);
    lv_obj_remove_style_all(context->calendarsPanel);
    lv_obj_set_width(context->calendarsPanel, LV_PCT(100));
    lv_obj_set_flex_grow(context->calendarsPanel, 1);
    lv_obj_set_clickable(context->calendarsPanel, false);
    lv_obj_set_scrollable(context->calendarsPanel, false);
    lv_obj_add_event_cb(context->calendarsPanel, onCalendarsPanelSizeChanged, LV_EVENT_SIZE_CHANGED, context);
    lv_obj_set_hidden(context->calendarsPanel, true);

    // Options panel: same content slot, hidden unless the Options view is active.
    context->optionsPanel = lv_obj_create(parent);
    lv_obj_remove_style_all(context->optionsPanel);
    lv_obj_set_width(context->optionsPanel, LV_PCT(100));
    lv_obj_set_flex_grow(context->optionsPanel, 1);
    lv_obj_set_clickable(context->optionsPanel, true);
    lv_obj_set_scrollable(context->optionsPanel, true);
    lv_obj_set_scroll_dir(context->optionsPanel, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(context->optionsPanel, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_add_event_cb(context->optionsPanel, onOptionsPanelSizeChanged, LV_EVENT_SIZE_CHANGED, context);
    lv_obj_set_hidden(context->optionsPanel, true);

    if (context->watchMode) {
        context->watchPagerBar = createDayBox(parent, 0, 0, 10, WATCH_BAR_H);
        lv_obj_set_size(context->watchPagerBar, LV_PCT(100), WATCH_BAR_H);
        lv_obj_set_flex_grow(context->watchPagerBar, 0);
        lv_obj_set_hidden(context->watchPagerBar, true);
    }

    lv_obj_update_layout(parent);
    refreshAll(context);

    context->minuteTimer = lv_timer_create(onMinuteTimer, 30000, context);

    // Sync configured CalDAV calendars once on launch; the worker runs on its
    // own task and applies its plans on the main task.
    if (context->caldav != nullptr && hasRemoteCalendars(context)) startCaldavSync(context);
}

void rosePlannerDestroyWidgets(void* userData) {
    auto* context = static_cast<RosePlannerContext*>(userData);
    if (context == nullptr) return;

    closeQuickAddDialog(context);
    closeSyncDialog(context);
    releaseKeyboard();
    closeViewMenu(context);
    system_bars_set_main_action(nullptr, nullptr, nullptr);
    pendingCalendarsRefresh = nullptr;
    pendingOptionsRefresh = nullptr;
    pendingWatchDayRefresh = nullptr;
    if (context->minuteTimer != nullptr) {
        lv_timer_delete(context->minuteTimer);
        context->minuteTimer = nullptr;
    }
    resetDayEdit(context);
    context->toolbar = nullptr;
    context->toolbarShowsBack = false;
    context->quickAddButton = nullptr;
    context->menuButton = nullptr;
    context->watchToolbar = nullptr;
    context->watchTitleButton = nullptr;
    context->watchTitleLabel = nullptr;
    context->watchNavButton = nullptr;
    context->watchQuickAddButton = nullptr;
    context->watchMenuButton = nullptr;
    context->watchPagerBar = nullptr;
    context->watchMode = false;
    context->quickAddScrim = nullptr;
    context->quickAddDialogInput = nullptr;
    context->board = nullptr;
    context->dayPanel = nullptr;
    context->calendarsPanel = nullptr;
    context->optionsPanel = nullptr;
    context->quickAddInput = nullptr;
    context->caldavUrlInput = nullptr;
    context->caldavUserInput = nullptr;
    context->caldavPasswordInput = nullptr;
    context->caldavCalendarsInput = nullptr;
    context->caldavBusy = false;
    for (auto& headerCell : context->headerCells) headerCell = nullptr;
    for (auto& cell : context->cells) cell = nullptr;
}
