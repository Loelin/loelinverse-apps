#include "RosePlannerApp.h"

#include "DemoData.h"
#include "QuickAdd.h"

#include <lvgl/devices/keyboard.h>
#include <lvgl/fonts.h>
#include <lvgl/icons/shared.h>
#include <lvgl/widgets/toolbar.h>
#include <app/event.h>
#include <tactility/log.h>

#include <algorithm>
#include <cctype>
#include <climits>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <string>
#include <utility>
#include <vector>

namespace {

/** Must match manifest.properties' app.id; used for the user data directory. */
constexpr const char* APP_ID = "com.oneill.roseplanner";
constexpr auto* TAG = "RosePlanner";

/**
 * Context with a queued Calendars-panel rebuild. lv_async_call_cancel is not
 * exported by the firmware, so destroy clears this pointer and the deferred
 * callback becomes a no-op when it runs after the window is gone.
 */
RosePlannerContext* pendingCalendarsRefresh = nullptr;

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

void refreshAll(RosePlannerContext* context);
void populateBoard(RosePlannerContext* context);
void refreshDayPanel(RosePlannerContext* context);
void refreshCalendarsPanel(RosePlannerContext* context);
void closeViewMenu(RosePlannerContext* context);
void setView(RosePlannerContext* context, PlannerView view);
void captureDraft(RosePlannerContext* context);
void onToolbarNav(lv_event_t* event);

// Day view callbacks (defined after the builders that reference them).
void onDayRowClicked(lv_event_t* event);
void onAddItemClicked(lv_event_t* event);
void onQuickAddSubmit(lv_event_t* event);
void onEditorSave(lv_event_t* event);
void onEditorCancel(lv_event_t* event);
void onEditorDelete(lv_event_t* event);
void onEditorTypeClicked(lv_event_t* event);
void onEditorTimeStep(lv_event_t* event);
void onEditorColorClicked(lv_event_t* event);
void onEditorDoneToggled(lv_event_t* event);

// Calendars panel callbacks.
void onCalendarToggleClicked(lv_event_t* event);
void onCalendarAddClicked(lv_event_t* event);
void onCalendarDeleteClicked(lv_event_t* event);

/** Deferred rebuild used by the Calendars buttons, so the clicked row is not
 *  deleted while its own event is still being handled. */
void refreshCalendarsPanelDeferred(void* userData);

void scheduleCalendarsRefresh(RosePlannerContext* context) {
    pendingCalendarsRefresh = context;
    lv_async_call(refreshCalendarsPanelDeferred, nullptr);
}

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
        case PlannerItemKind::Task: return "New task";
        case PlannerItemKind::Event: break;
    }
    return "New event";
}

void resetDayEdit(RosePlannerContext* context) {
    context->dayEdit = DayEditState {};
    context->titleInput = nullptr;
    context->notesInput = nullptr;
}

void refreshAll(RosePlannerContext* context) {
    if (context->toolbar != nullptr) {
        std::string title;
        switch (context->view) {
            case PlannerView::Week: title = weekTitle(context->selected); break;
            case PlannerView::Day: title = dayTitle(context->selected); break;
            case PlannerView::Calendars: title = "Calendars"; break;
            case PlannerView::Month: title = monthTitle(context->shownYear, context->shownMonth); break;
        }
        lvgl_toolbar_set_title(context->toolbar, title.c_str());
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
    if (context->board != nullptr) lv_obj_set_hidden(context->board, !boardVisible);
    if (context->dayPanel != nullptr) lv_obj_set_hidden(context->dayPanel, !dayVisible);
    if (context->calendarsPanel != nullptr) lv_obj_set_hidden(context->calendarsPanel, !calendarsVisible);
    if (context->board != nullptr) {
        // Recompute the flex sizes now that the inactive views are hidden, so
        // the newly visible view has a real width and height before it is built.
        lv_obj_update_layout(lv_obj_get_parent(context->board));
    }

    if (dayVisible) {
        refreshDayPanel(context);
    } else if (calendarsVisible) {
        refreshCalendarsPanel(context);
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
    if (context->view == view) return;
    if (view == PlannerView::Month || view == PlannerView::Week) context->returnView = view;
    context->view = view;
    resetDayEdit(context);
    if (view == PlannerView::Month) {
        context->shownYear = context->selected.year;
        context->shownMonth = context->selected.month;
    }
    refreshAll(context);
}

void onToolbarNav(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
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
    if (context->view == PlannerView::Calendars) return;
    context->today = todayLocal();
    moveSelectedTo(context, context->today);
}

void onPrevious(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    if (context->view == PlannerView::Calendars) return;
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
    if (context->view == PlannerView::Calendars) return;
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
    lv_obj_set_style_radius(row, 8, LV_PART_MAIN);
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
    if (context->menuScrim != nullptr || context->menuButton == nullptr) return;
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
    const int32_t screenWidth = lv_display_get_horizontal_resolution(nullptr);
    const int32_t screenHeight = lv_display_get_vertical_resolution(nullptr);

    int32_t x = buttonArea.x2 - MENU_WIDTH + 1;
    int32_t y = buttonArea.y2 + 6;
    x = std::max<int32_t>(8, std::min<int32_t>(x, screenWidth - MENU_WIDTH - 8));
    if (y + MENU_HEIGHT > screenHeight - 8) y = std::max<int32_t>(8, buttonArea.y1 - MENU_HEIGHT - 6);

    lv_obj_t* card = lv_obj_create(scrim);
    lv_obj_remove_style_all(card);
    lv_obj_set_clickable(card, true);
    lv_obj_set_scrollable(card, false);
    lv_obj_set_pos(card, x, y);
    lv_obj_set_size(card, MENU_WIDTH, MENU_HEIGHT);
    lv_obj_set_style_radius(card, 12, LV_PART_MAIN);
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
    addMenuItem(context, card, MENU_PAD + 3 * ROW_HEIGHT, "Calendars", context->view == PlannerView::Calendars, onCalendarsViewClicked);
}

void onOpenViewMenu(lv_event_t* event) {
    openViewMenu(static_cast<RosePlannerContext*>(lv_event_get_user_data(event)));
}

// ---------------------------------------------------------------------------
// Navigation, timer and board size events
// ---------------------------------------------------------------------------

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
    const int panelNow = board::dayPanelForMinutes(minutesSinceMidnightLocal());
    const bool dateChanged = now != context->today;
    const bool panelChanged = context->view == PlannerView::Day && panelNow != context->nowPanel;
    if (!dateChanged && !panelChanged) return;

    const bool followingToday = context->selected == context->today &&
        context->shownYear == context->today.year &&
        context->shownMonth == context->today.month;

    context->today = now;
    if (dateChanged && followingToday && context->view != PlannerView::Calendars) {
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
    refreshAll(context);
}

void onDayPanelSizeChanged(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    if (context->refreshing || context->view != PlannerView::Day || context->dayPanel == nullptr) return;
    captureDraft(context);
    refreshDayPanel(context);
}

void onCalendarsPanelSizeChanged(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    if (context->refreshing || context->rebuildingCalendars) return;
    if (context->view != PlannerView::Calendars || context->calendarsPanel == nullptr) return;
    refreshCalendarsPanel(context);
}

// ---------------------------------------------------------------------------
// Board (month and week views)
// ---------------------------------------------------------------------------

void createHeaderChip(RosePlannerContext* context, int column) {
    lv_obj_t* chip = lv_obj_create(context->board);
    lv_obj_remove_style_all(chip);
    lv_obj_set_clickable(chip, false);
    lv_obj_set_scrollable(chip, false);
    lv_obj_set_style_radius(chip, board::HEADER_RADIUS, LV_PART_MAIN);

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
    lv_obj_set_style_radius(cell, board::CELL_RADIUS, LV_PART_MAIN);
    lv_obj_set_user_data(cell, reinterpret_cast<void*>(static_cast<uintptr_t>(index + 1)));
    lv_obj_add_event_cb(cell, onCellClicked, LV_EVENT_CLICKED, context);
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
        const bool isToday = week && columnDate == context->today;
        const bool isSelected = week && columnDate == context->selected;

        lv_obj_set_style_bg_color(chip, isToday ? context->surfaces.primary : context->surfaces.weekendCell, LV_PART_MAIN);
        lv_obj_set_style_bg_opa(chip, (isToday || weekend) ? OPA_FULL : OPA_TRANSP, LV_PART_MAIN);
        lv_obj_set_style_border_width(chip, (isSelected && !isToday) ? 2 : 0, LV_PART_MAIN);
        lv_obj_set_style_border_color(chip, context->surfaces.primary, LV_PART_MAIN);
        lv_obj_set_style_border_opa(chip, OPA_FULL, LV_PART_MAIN);

        lv_obj_t* label = lv_obj_get_child(chip, 0);
        if (label == nullptr) continue;
        if (week) {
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

void applyCellState(RosePlannerContext* context, lv_obj_t* cell, bool weekend, bool selected) {
    lv_obj_set_style_bg_color(cell, weekend ? context->surfaces.weekendCell : context->surfaces.weekdayCell, LV_PART_MAIN);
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
    lv_obj_set_style_radius(bar, board::BAR_RADIUS, LV_PART_MAIN);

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
    lv_obj_set_style_radius(bar, board::BAR_RADIUS, LV_PART_MAIN);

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
    lv_obj_set_style_radius(stripe, 1, LV_PART_MAIN);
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
    lv_obj_set_style_radius(ring, LV_RADIUS_CIRCLE, LV_PART_MAIN);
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
    lv_obj_set_style_radius(bar, board::BAR_RADIUS, LV_PART_MAIN);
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
    lv_obj_set_style_radius(stripe, 1, LV_PART_MAIN);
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
    lv_obj_set_style_radius(square, 2, LV_PART_MAIN);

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
    lv_obj_set_style_radius(dayLabel, LV_RADIUS_CIRCLE, LV_PART_MAIN);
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
                      const lv_font_t* smallFont) {
    lv_obj_t* cell = context->cells[index];
    if (cell == nullptr) return;
    lv_obj_clean(cell);

    const int slot = index / board::COLUMNS;
    const PlannerDate date = context->cellDates[index];

    // Each box is labelled with its four-hour range instead of a day number;
    // the weekday and date already sit in the column header.
    lv_obj_t* slotLabel = lv_label_create(cell);
    lv_label_set_text(slotLabel, board::weekSlotLabel(slot));
    lv_obj_set_style_text_font(slotLabel, smallFont, LV_PART_MAIN);
    lv_obj_set_style_text_color(slotLabel, context->surfaces.ink, LV_PART_MAIN);
    lv_obj_set_style_text_opa(slotLabel, OPA_WEEK_ROW_LABEL, LV_PART_MAIN);
    lv_obj_set_pos(slotLabel, board::DAY_LABEL_X + board::DAY_LABEL_PAD_X, board::DAY_LABEL_Y + board::DAY_LABEL_PAD_Y);

    const std::vector<PlannerItem> items = weekSlotItems(context, date, slot);
    if (items.empty()) return;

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
        const int topY = labelTop + (smallFontHeight - SQUARE_SIZE) / 2;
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
        applyCellState(context, cell, isWeekendColumn(column), date == context->selected);

        if (week) {
            populateWeekCell(context, index, metrics, smallFontHeight, smallFont);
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
    lv_obj_set_style_radius(button, 8, LV_PART_MAIN);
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
    lv_obj_set_style_radius(area, 8, LV_PART_MAIN);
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
    lv_obj_set_style_radius(chip, board::BAR_RADIUS, LV_PART_MAIN);
    const lv_color_t color = swatchColor(item.color);

    if (item.kind == PlannerItemKind::Event) {
        lv_obj_set_style_bg_color(chip, color, LV_PART_MAIN);
        lv_obj_set_style_bg_opa(chip, OPA_FULL, LV_PART_MAIN);
        addBarLabel(chip, item.title.c_str(), 6, w - 10, h, smallFontHeight, smallFont, inkOn(color), OPA_FULL);
    } else {
        lv_obj_set_style_bg_color(chip, color, LV_PART_MAIN);
        lv_obj_set_style_bg_opa(chip, item.done ? OPA_TASK_DONE_BG : OPA_TASK_BG, LV_PART_MAIN);
        lv_obj_t* dot = createDayBox(chip, 6, (h - 8) / 2, 8, 8);
        lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, LV_PART_MAIN);
        lv_obj_set_style_bg_color(dot, color, LV_PART_MAIN);
        lv_obj_set_style_bg_opa(dot, item.done ? OPA_TASK_DONE_TEXT : OPA_FULL, LV_PART_MAIN);
        addBarLabel(chip, item.title.c_str(), 19, w - 24, h, smallFontHeight, smallFont, context->surfaces.ink,
                    item.done ? OPA_TASK_DONE_TEXT : OPA_FULL);
    }
}

void buildDayTimeline(RosePlannerContext* context, const std::vector<PlannerItem>& items, int leftW, int innerH) {
    lv_obj_t* left = createDayBox(context->dayPanel, DAY_PAD, DAY_PAD, leftW, innerH);
    const lv_font_t* smallFont = lvgl_get_text_font(FONT_SIZE_SMALL);
    const int smallH = static_cast<int>(lvgl_get_text_font_height(FONT_SIZE_SMALL));
    const lv_color_t ink = context->surfaces.ink;

    // Heading and Day/Night legend. Labels size to their content and align from
    // the right, so no text measuring API is needed.
    createDayLabel(left, "Day / Night", 2, 1, 0, 0, smallFont, ink, OPA_FULL);
    const int labelY = (DAY_HEADER_H - smallH) / 2;
    if (leftW >= 440) {
        lv_obj_t* nightLabel = createDayLabel(left, "Night 18-06", 0, 0, 0, 0, smallFont, ink, 190);
        lv_obj_align(nightLabel, LV_ALIGN_TOP_RIGHT, -4, labelY);
        lv_obj_update_layout(left);

        lv_obj_t* nightSwatch = createDayBox(left, 0, 0, 12, 12);
        lv_obj_set_style_radius(nightSwatch, 3, LV_PART_MAIN);
        lv_obj_set_style_bg_color(nightSwatch, context->surfaces.nightCell, LV_PART_MAIN);
        lv_obj_set_style_bg_opa(nightSwatch, OPA_FULL, LV_PART_MAIN);
        lv_obj_set_style_border_width(nightSwatch, 1, LV_PART_MAIN);
        lv_obj_set_style_border_color(nightSwatch, ink, LV_PART_MAIN);
        lv_obj_set_style_border_opa(nightSwatch, 70, LV_PART_MAIN);
        lv_obj_align_to(nightSwatch, nightLabel, LV_ALIGN_OUT_LEFT_MID, -8, 0);
        lv_obj_update_layout(left);

        lv_obj_t* dayLabel = createDayLabel(left, "Day 06-18", 0, 0, 0, 0, smallFont, ink, 190);
        lv_obj_align_to(dayLabel, nightSwatch, LV_ALIGN_OUT_LEFT_MID, -12, 0);
        lv_obj_update_layout(left);

        lv_obj_t* daySwatch = createDayBox(left, 0, 0, 12, 12);
        lv_obj_set_style_radius(daySwatch, 3, LV_PART_MAIN);
        lv_obj_set_style_bg_color(daySwatch, context->surfaces.weekdayCell, LV_PART_MAIN);
        lv_obj_set_style_bg_opa(daySwatch, OPA_FULL, LV_PART_MAIN);
        lv_obj_set_style_border_width(daySwatch, 1, LV_PART_MAIN);
        lv_obj_set_style_border_color(daySwatch, ink, LV_PART_MAIN);
        lv_obj_set_style_border_opa(daySwatch, 70, LV_PART_MAIN);
        lv_obj_align_to(daySwatch, dayLabel, LV_ALIGN_OUT_LEFT_MID, -8, 0);
    } else {
        lv_obj_t* legend = createDayLabel(left, "Day 06-18  Night 18-06", 0, 0, 0, 0, smallFont, ink, 170);
        lv_obj_align(legend, LV_ALIGN_TOP_RIGHT, -4, labelY);
    }

    // Twelve two-hour panels: 00-02 ... 22-24. Night panels (00-06 and 18-24)
    // use the deeper, quieter tone; day panels (06-18) use the normal cell tone.
    const int available = innerH - DAY_HEADER_H;
    int panelH = (available - (board::DAY_PANEL_COUNT - 1) * DAY_PANEL_GAP) / board::DAY_PANEL_COUNT;
    if (panelH < 12) panelH = 12;
    const bool selectedIsToday = context->selected == context->today;

    for (int panelIndex = 0; panelIndex < board::DAY_PANEL_COUNT; ++panelIndex) {
        const int y = DAY_HEADER_H + panelIndex * (panelH + DAY_PANEL_GAP);
        const bool dayBand = board::isDayPanel(panelIndex);
        lv_obj_t* panel = createDayBox(left, 0, y, leftW, panelH);
        lv_obj_set_style_radius(panel, 8, LV_PART_MAIN);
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
                                               DAY_QUICK_H, true, "Quick add: Dentist Thu 8am", 140);
    createDayButton(right, "+", rightW - QUICK_ADD_BTN_W, DAY_QUICK_TOP, QUICK_ADD_BTN_W, DAY_QUICK_H, primary,
                    inkOn(primary), ink, 0, defaultFont, onQuickAddSubmit, context);

    // Section title under the quick-add row.
    createDayLabel(right, "Details", 2, DAY_DETAILS_TOP + 2, 0, 0, defaultFont, ink, OPA_FULL);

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
        lv_obj_t* row = lv_obj_create(body);
        lv_obj_remove_style_all(row);
        lv_obj_set_size(row, rowW, DAY_ROW_H);
        lv_obj_set_clickable(row, true);
        lv_obj_set_scrollable(row, false);
        lv_obj_set_style_radius(row, 8, LV_PART_MAIN);
        if (note) {
            // Notes are neutral: no palette hue, own quiet surface.
            lv_obj_set_style_bg_color(row, ink, LV_PART_MAIN);
            lv_obj_set_style_bg_opa(row, 22, LV_PART_MAIN);
            lv_obj_set_style_border_width(row, 1, LV_PART_MAIN);
            lv_obj_set_style_border_color(row, ink, LV_PART_MAIN);
            lv_obj_set_style_border_opa(row, 45, LV_PART_MAIN);
        } else {
            lv_obj_set_style_bg_color(row, context->surfaces.weekdayCell, LV_PART_MAIN);
            lv_obj_set_style_bg_opa(row, OPA_FULL, LV_PART_MAIN);
        }
        lv_obj_set_user_data(row, reinterpret_cast<void*>(static_cast<uintptr_t>(itemIndex + 1)));
        lv_obj_add_event_cb(row, onDayRowClicked, LV_EVENT_CLICKED, context);

        const lv_color_t color = swatchColor(item.color);
        if (note) {
            lv_obj_t* glyph = lv_label_create(row);
            lv_label_set_text(glyph, LVGL_ICON_SHARED_EDIT_NOTE);
            lv_obj_set_style_text_font(glyph, iconFont, LV_PART_MAIN);
            lv_obj_set_style_text_color(glyph, ink, LV_PART_MAIN);
            lv_obj_set_style_text_opa(glyph, 200, LV_PART_MAIN);
            lv_obj_set_pos(glyph, 8, (DAY_ROW_H - iconH) / 2);
        } else if (item.kind == PlannerItemKind::Event) {
            lv_obj_t* dot = createDayBox(row, 16, (DAY_ROW_H - 14) / 2, 14, 14);
            lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, LV_PART_MAIN);
            lv_obj_set_style_bg_color(dot, color, LV_PART_MAIN);
            lv_obj_set_style_bg_opa(dot, OPA_FULL, LV_PART_MAIN);
        } else {
            lv_obj_t* ring = createDayBox(row, 14, (DAY_ROW_H - 18) / 2, 18, 18);
            lv_obj_set_style_radius(ring, LV_RADIUS_CIRCLE, LV_PART_MAIN);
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
        lv_obj_set_style_text_color(title, ink, LV_PART_MAIN);
        lv_obj_set_style_text_opa(title, taskDone ? 150 : OPA_FULL, LV_PART_MAIN);

        std::string meta;
        if (note) {
            meta = item.notes.empty() ? "No note text" : item.notes;
        } else if (item.startMinutes < 0) {
            meta = "Anytime  ";
            meta += item.kind == PlannerItemKind::Event ? "Event" : "Task";
        } else {
            meta = formatTime(item.startMinutes);
            meta += item.kind == PlannerItemKind::Event ? "  Event" : "  Task";
        }
        if (taskDone) meta += "  Done";
        lv_obj_t* metaLabel = lv_label_create(row);
        lv_label_set_text(metaLabel, meta.c_str());
        lv_label_set_long_mode(metaLabel, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_pos(metaLabel, 46, 41);
        lv_obj_set_size(metaLabel, rowW - 56, 30);
        lv_obj_set_style_text_font(metaLabel, smallFont, LV_PART_MAIN);
        lv_obj_set_style_text_color(metaLabel, ink, LV_PART_MAIN);
        lv_obj_set_style_text_opa(metaLabel, 170, LV_PART_MAIN);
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
    if (scheduled.empty()) addEmpty("No events or tasks");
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

    lv_obj_t* right = createDayBox(context->dayPanel, rightX, DAY_PAD, rightW, innerH);

    // Header: title and icon-labelled actions [Delete] [Cancel] [Save].
    createDayLabel(right, edit.isNew ? "New item" : "Edit item", 2, 3, 0, 0, defaultFont, ink, OPA_FULL);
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

    constexpr int CONTROL_X = 82;
    const int controlW = formW - CONTROL_X;
    int y = 0;

    // Title
    addFieldLabel(form, "Title", y + 8, ink);
    context->titleInput = createDayTextArea(context, form, CONTROL_X, y, controlW, 46, true, "Title", 80);
    lv_textarea_set_text(context->titleInput, draft.title.c_str());
    y += 46 + 8;

    // Type: Event / Task / Note.
    addFieldLabel(form, "Type", y + 5, ink);
    static constexpr const char* TYPE_NAMES[3] = {"Event", "Task", "Note"};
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

    if (draft.kind != PlannerItemKind::Note) {
        // Time stepper: [- ] 09:00 [+].
        addFieldLabel(form, "Time", y + 5, ink);
        constexpr int STEP_W = 42;
        constexpr int STEP_H = 40;
        lv_obj_t* minus = createDayButton(form, "-", CONTROL_X, y, STEP_W, STEP_H, context->surfaces.weekdayCell, ink,
                                          ink, 55, defaultFont, onEditorTimeStep, context);
        lv_obj_set_user_data(minus, reinterpret_cast<void*>(static_cast<uintptr_t>(1)));
        const std::string timeText = formatTime(draft.startMinutes);
        lv_obj_t* timeLabel = createDayLabel(form, timeText.c_str(), CONTROL_X + STEP_W + 6, y + 5, 92, 30, smallFont,
                                             ink, OPA_FULL);
        lv_obj_set_style_text_align(timeLabel, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
        lv_obj_t* plus = createDayButton(form, "+", CONTROL_X + STEP_W + 6 + 92 + 6, y, STEP_W, STEP_H,
                                         context->surfaces.weekdayCell, ink, ink, 55, defaultFont, onEditorTimeStep,
                                         context);
        lv_obj_set_user_data(plus, reinterpret_cast<void*>(static_cast<uintptr_t>(2)));
        y += STEP_H + 8;

        // Colour swatches.
        addFieldLabel(form, "Color", y + 6, ink);
        constexpr int SWATCH = 36;
        constexpr int SWATCH_STEP = 44;
        for (int index = 0; index < ROSE_SWATCH_COUNT; ++index) {
            lv_obj_t* swatch = createDayBox(form, CONTROL_X + index * SWATCH_STEP, y + 1, SWATCH, SWATCH);
            lv_obj_set_clickable(swatch, true);
            lv_obj_set_style_radius(swatch, 10, LV_PART_MAIN);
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
        y += 42 + 8;
    }

    if (draft.kind == PlannerItemKind::Task) {
        // Completion toggle.
        addFieldLabel(form, "Status", y + 5, ink);
        lv_obj_t* doneButton = createDayButton(form, "Completed", CONTROL_X, y, 220, 40,
                                               context->surfaces.weekdayCell, ink, ink, 45, smallFont,
                                               onEditorDoneToggled, context);
        lv_obj_t* doneLabel = lv_obj_get_child(doneButton, 0);
        if (doneLabel != nullptr) lv_obj_align(doneLabel, LV_ALIGN_LEFT_MID, 40, 0);
        lv_obj_t* ring = createDayBox(doneButton, 12, 11, 18, 18);
        lv_obj_set_style_radius(ring, LV_RADIUS_CIRCLE, LV_PART_MAIN);
        lv_obj_set_style_border_width(ring, 2, LV_PART_MAIN);
        lv_obj_set_style_border_color(ring, primary, LV_PART_MAIN);
        lv_obj_set_style_border_opa(ring, OPA_FULL, LV_PART_MAIN);
        lv_obj_set_style_bg_color(ring, primary, LV_PART_MAIN);
        lv_obj_set_style_bg_opa(ring, draft.done ? OPA_FULL : OPA_TRANSP, LV_PART_MAIN);
        lv_obj_set_state(doneButton, LV_STATE_CHECKED, draft.done);
        y += 40 + 10;
    }

    // Details / note text.
    addFieldLabel(form, draft.kind == PlannerItemKind::Note ? "Note text" : "Details", y + 2, ink);
    y += 36;
    const int notesH = std::max(70, formH - y - 2);
    context->notesInput = createDayTextArea(context, form, 0, y, formW, notesH, false,
                                            draft.kind == PlannerItemKind::Note ? "Write a note..." : "Add details (optional)",
                                            800);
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
    refreshDayPanel(context);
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
    refreshDayPanel(context);
}

void onEditorCancel(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    resetDayEdit(context);
    refreshDayPanel(context);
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
    refreshDayPanel(context);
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
        edit.draft.done = false;
        edit.draft.color = 0;
    } else {
        if (edit.draft.startMinutes < 0) edit.draft.startMinutes = 9 * 60;
        if (edit.draft.startMinutes >= 24 * 60) edit.draft.startMinutes = 23 * 60 + 30;
        if (edit.draft.kind == PlannerItemKind::Event) edit.draft.done = false;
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
        edit.draft.id = existing.id != 0 ? existing.id : allocateItemId(context);
        edit.draft.created = existing.created != 0 ? existing.created : now;
        edit.draft.modified = now;
        // Uploaded items and items in a remote calendar are marked dirty so the
        // next sync plan pushes the edit. Local-only items stay clean.
        if (!edit.draft.uid.empty() || remote) edit.draft.dirty = true;
        existing = edit.draft;
    }
    normalizeOrder(items);
    resetDayEdit(context);
    persistItems(context);
    refreshDayPanel(context);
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
            draft.done = false;
            draft.color = 0;
        } else {
            if (draft.startMinutes < 0) draft.startMinutes = 9 * 60;
            if (kind == PlannerItemKind::Event) draft.done = false;
            if (draft.color >= ROSE_SWATCH_COUNT) draft.color = 0;
        }
    }
    refreshDayPanel(context);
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
    refreshDayPanel(context);
}

void onEditorColorClicked(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    auto* swatch = static_cast<lv_obj_t*>(lv_event_get_current_target(event));
    const auto raw = reinterpret_cast<uintptr_t>(lv_obj_get_user_data(swatch));
    if (!context->dayEdit.active || raw == 0 || raw > ROSE_SWATCH_COUNT) return;
    if (context->dayEdit.draft.kind == PlannerItemKind::Note) return;
    captureDraft(context);
    context->dayEdit.draft.color = static_cast<uint8_t>(raw - 1);
    refreshDayPanel(context);
}

void onEditorDoneToggled(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    if (!context->dayEdit.active || context->dayEdit.draft.kind != PlannerItemKind::Task) return;
    captureDraft(context);
    context->dayEdit.draft.done = !context->dayEdit.draft.done;
    refreshDayPanel(context);
}

void onQuickAddSubmit(lv_event_t* event) {
    auto* context = static_cast<RosePlannerContext*>(lv_event_get_user_data(event));
    if (context->quickAddInput == nullptr) return;
    const std::string text = lv_textarea_get_text(context->quickAddInput);
    const QuickAddResult result = parseQuickAdd(text, context->today, context->selected);
    if (!result.valid) return;

    const PlannerDate target = result.hasDate ? result.date : context->selected;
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

    if (target != context->selected) {
        // The phrase named another day: follow it so the new item is visible.
        moveSelectedTo(context, target);
    } else {
        refreshDayPanel(context);
    }
}

void refreshDayPanel(RosePlannerContext* context) {
    if (context->dayPanel == nullptr) return;
    const int32_t width = lv_obj_get_width(context->dayPanel);
    const int32_t height = lv_obj_get_height(context->dayPanel);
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
// Calendars panel: local calendars now, remote (CalDAV) ones as scaffolding
// ---------------------------------------------------------------------------

void refreshCalendarsPanel(RosePlannerContext* context) {
    if (context->calendarsPanel == nullptr || context->rebuildingCalendars) return;
    const int32_t width = lv_obj_get_width(context->calendarsPanel);
    const int32_t height = lv_obj_get_height(context->calendarsPanel);
    if (width < 360 || height < 240) return;
    // Layout updates below may emit size-change events; ignore them while the
    // children are being replaced so LVGL never walks a half-built panel.
    context->rebuildingCalendars = true;
    lv_obj_clean(context->calendarsPanel);

    const lv_font_t* smallFont = lvgl_get_text_font(FONT_SIZE_SMALL);
    const lv_font_t* defaultFont = lvgl_get_text_font(FONT_SIZE_DEFAULT);
    const lv_color_t ink = context->surfaces.ink;
    const lv_color_t primary = context->surfaces.primary;

    constexpr int PANEL_PAD = 16;
    const int contentW = width - 2 * PANEL_PAD;
    const int panelH = height - 2 * PANEL_PAD;

    createDayLabel(context->calendarsPanel, "Calendars", PANEL_PAD, PANEL_PAD, 0, 0, defaultFont, ink, OPA_FULL);
    createDayButton(context->calendarsPanel, "+ Add", PANEL_PAD + contentW - 112, PANEL_PAD - 2, 112, 44, primary,
                    inkOn(primary), ink, 0, defaultFont, onCalendarAddClicked, context);

    char subtitle[128] {};
    snprintf(subtitle, sizeof(subtitle), "New items go to the first visible calendar. %u calendar%s, %u local account%s.",
             static_cast<unsigned>(context->data.calendars.size()), context->data.calendars.size() == 1 ? "" : "s",
             static_cast<unsigned>(context->data.accounts.size()), context->data.accounts.size() == 1 ? "" : "s");
    createDayLabel(context->calendarsPanel, subtitle, PANEL_PAD + 2, PANEL_PAD + 48, contentW, 0, smallFont, ink, 175);

    const int listTop = PANEL_PAD + 90;
    const int listH = panelH - 90;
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

    constexpr int ROW_H = 88;
    constexpr int BTN_W = 112;
    constexpr int BTN_H = 42;
    const int rowW = contentW - 8;

    for (const PlannerCalendar& calendar : context->data.calendars) {
        lv_obj_t* row = createDayBox(list, 0, 0, rowW, ROW_H);
        lv_obj_set_style_radius(row, 10, LV_PART_MAIN);
        lv_obj_set_style_bg_color(row, context->surfaces.weekdayCell, LV_PART_MAIN);
        lv_obj_set_style_bg_opa(row, OPA_FULL, LV_PART_MAIN);

        lv_obj_t* swatch = createDayBox(row, 16, (ROW_H - 22) / 2, 22, 22);
        lv_obj_set_style_radius(swatch, 6, LV_PART_MAIN);
        lv_obj_set_style_bg_color(swatch, swatchColor(calendar.color), LV_PART_MAIN);
        lv_obj_set_style_bg_opa(swatch, calendar.visible ? OPA_FULL : 80, LV_PART_MAIN);
        if (!calendar.visible) {
            lv_obj_set_style_border_width(swatch, 1, LV_PART_MAIN);
            lv_obj_set_style_border_color(swatch, ink, LV_PART_MAIN);
            lv_obj_set_style_border_opa(swatch, 90, LV_PART_MAIN);
        }

        const size_t itemCount = countCalendarItems(context->data, calendar.id);
        const bool canDelete = calendar.id != PLANNER_DEFAULT_CALENDAR_ID &&
            calendar.accountId == PLANNER_LOCAL_ACCOUNT_ID && itemCount == 0;
        int buttonX = rowW - 12 - BTN_W;
        const int buttonY = (ROW_H - BTN_H) / 2;

        const char* toggleText = calendar.visible ? "Hide" : "Show";
        lv_obj_t* toggle = createDayButton(row, toggleText, buttonX, buttonY, BTN_W, BTN_H,
                                           calendar.visible ? context->surfaces.nightCell : primary,
                                           calendar.visible ? ink : inkOn(primary), ink,
                                           calendar.visible ? 55 : 0, smallFont, onCalendarToggleClicked, context);
        lv_obj_set_user_data(toggle, reinterpret_cast<void*>(static_cast<uintptr_t>(calendar.id)));
        if (canDelete) {
            buttonX -= 8 + 96;
            const lv_color_t danger = swatchColor(5);
            lv_obj_t* removeButton = createDayButton(row, "Delete", buttonX, buttonY, 96, BTN_H, danger, inkOn(danger),
                                                     ink, 0, smallFont, onCalendarDeleteClicked, context);
            lv_obj_set_user_data(removeButton, reinterpret_cast<void*>(static_cast<uintptr_t>(calendar.id)));
        }

        const int textX = 52;
        const int textW = std::max(60, buttonX - textX - 12);
        lv_obj_t* name = lv_label_create(row);
        lv_label_set_text(name, calendar.name.c_str());
        lv_label_set_long_mode(name, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_pos(name, textX, 8);
        lv_obj_set_size(name, textW, 40);
        lv_obj_set_style_text_font(name, defaultFont, LV_PART_MAIN);
        lv_obj_set_style_text_color(name, ink, LV_PART_MAIN);
        lv_obj_set_style_text_opa(name, calendar.visible ? OPA_FULL : 150, LV_PART_MAIN);

        std::string info;
        if (calendar.accountId == PLANNER_LOCAL_ACCOUNT_ID) {
            info = "Local calendar";
        } else {
            const PlannerAccount* account = findAccount(context->data, calendar.accountId);
            info = account != nullptr ? account->name : "Remote account";
            info += calendar.readOnly ? " - read-only" : " - CalDAV";
        }
        info += " - " + std::to_string(itemCount) + (itemCount == 1 ? " item" : " items");
        if (!calendar.visible) info += " - hidden";
        createDayLabel(row, info.c_str(), textX, 48, textW, 0, smallFont, ink, 170);
    }
    // Compute the new children's coordinates before the next refresh checks visibility.
    lv_obj_update_layout(context->calendarsPanel);
    context->rebuildingCalendars = false;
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
    persistItems(context);
    scheduleCalendarsRefresh(context);
}

void refreshCalendarsPanelDeferred(void* userData) {
    (void)userData;
    RosePlannerContext* context = pendingCalendarsRefresh;
    pendingCalendarsRefresh = nullptr;
    if (context == nullptr || context->calendarsPanel == nullptr) return;
    if (context->view == PlannerView::Calendars) refreshCalendarsPanel(context);
}

} // namespace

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

    lv_obj_set_flex_flow(parent, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(parent, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_gap(parent, 0, LV_PART_MAIN);
    lv_obj_set_style_border_width(parent, 0, LV_PART_MAIN);
    lv_obj_set_scrollable(parent, false);

    context->surfaces = makePlannerSurfaces(parent);

    context->toolbar = window_manager_toolbar_create(parent, context->appInstanceId, "RosePlanner");
    lv_obj_set_width(context->toolbar, LV_PCT(100));
    addToolbarAction(context->toolbar, LVGL_ICON_SHARED_CIRCLE, onToday, context);
    addToolbarAction(context->toolbar, LVGL_ICON_SHARED_KEYBOARD_ARROW_LEFT, onPrevious, context);
    addToolbarAction(context->toolbar, LVGL_ICON_SHARED_KEYBOARD_ARROW_RIGHT, onNext, context);
    context->menuButton = addToolbarAction(context->toolbar, LVGL_ICON_SHARED_MORE_VERT, onOpenViewMenu, context);

    context->board = lv_obj_create(parent);
    lv_obj_remove_style_all(context->board);
    lv_obj_set_width(context->board, LV_PCT(100));
    lv_obj_set_flex_grow(context->board, 1);
    lv_obj_set_scrollable(context->board, false);
    lv_obj_add_event_cb(context->board, onBoardSizeChanged, LV_EVENT_SIZE_CHANGED, context);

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

    lv_obj_update_layout(parent);
    refreshAll(context);

    context->minuteTimer = lv_timer_create(onMinuteTimer, 30000, context);
}

void rosePlannerDestroyWidgets(void* userData) {
    auto* context = static_cast<RosePlannerContext*>(userData);
    if (context == nullptr) return;

    releaseKeyboard();
    closeViewMenu(context);
    pendingCalendarsRefresh = nullptr;
    if (context->minuteTimer != nullptr) {
        lv_timer_delete(context->minuteTimer);
        context->minuteTimer = nullptr;
    }
    resetDayEdit(context);
    context->toolbar = nullptr;
    context->toolbarShowsBack = false;
    context->menuButton = nullptr;
    context->board = nullptr;
    context->dayPanel = nullptr;
    context->calendarsPanel = nullptr;
    context->quickAddInput = nullptr;
    for (auto& headerCell : context->headerCells) headerCell = nullptr;
    for (auto& cell : context->cells) cell = nullptr;
}
