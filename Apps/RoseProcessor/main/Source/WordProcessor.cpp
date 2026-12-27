// SPDX-License-Identifier: Apache-2.0
//
// RoseProcessor: a rendered WYSIWYG Markdown editor.
//
// LVGL owns the window, toolbar, dialogs and the keyboard. The document itself is
// drawn with Gfx into an off-screen canvas, so headings, bold, italic (oblique),
// links and code all get their own face and colour. The on-disk format is Markdown.

#include "CanvasView.h"
#include "Document.h"
#include "SpellCheck.h"
#include "SystemFont.h"

#include <app/event.h>
#include <app/paths.h>
#include <app/scheduler.h>
#include <lvgl_window_manager/dialog.h>
#include <lvgl_window_manager/window_manager.h>
#include <tactility/check.h>
#include <tactility/concurrent/task_event_group.h>
#include <tactility/log.h>

#include <lvgl.h>
#include <lvgl/lvgl.h>
#include <lvgl/fonts.h>
#include <lvgl/icons/shared.h>
#include <lvgl/widgets/toolbar.h>

#include <sys/stat.h>

#include <algorithm>
#include <cerrno>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace wordprocessor {

namespace {

constexpr auto* TAG = "WordProcessor";
constexpr const char* DOCUMENTS_DIR = "/sdcard/documents";

using namespace wordprocessor;

enum class MenuAction { New, Open, Save, SaveAs, HeadingCycle, ListCycle, Quote, Code, Link, SelectWord, SelectAll, Undo, Redo, Settings, About };
enum class PendingAction { None, New, Open, Close };
enum class FormatAction { HeadingCycle, Bold, Italic, ListCycle, Quote, Code, Link };

constexpr std::size_t HISTORY_LIMIT = 5;

struct Snapshot {
    Document document;
    std::size_t activeIndex = 0;
};

struct Context;
struct SpellActionData {
    Context* context = nullptr;
    std::size_t index = 0;
};

struct SpellPopupAction {
    enum class Kind { Replace, Add, Ignore, Close };
    Kind kind = Kind::Replace;
    uint32_t start = 0;
    uint32_t end = 0;
    std::string word;
};

struct ChoiceData;

struct SettingsContext {
    Context* main = nullptr;
    lv_obj_t* panel = nullptr;
    // Staged values: only Apply copies them into the document view.
    uint16_t headingColor = 0xFFE0;
    uint16_t backgroundColor = 0x0000;
    int fontScale = 1;
    bool wordNav = false;
    bool lineNumbers = false;
    bool spellCheck = true;
    bool autocorrect = false;
    std::vector<ChoiceData*> allocations;
};

struct Context {
    AppInstanceId appInstanceId = 0;
    WindowId window = 0;
    TaskEventGroup* eventGroup = nullptr;
    uint32_t menuBit = 0;
    uint32_t fileBit = 0;
    uint32_t alertBit = 0;
    uint32_t linkBit = 0;
    uint32_t settingsBit = 0;
    uint32_t fontBit = 0;
    uint32_t spellWordBit = 0;

    int32_t menuResult = -1;
    std::string pickedPath;
    bool fileSaving = false;
    bool pendingIsNew = false;
    int32_t alertResult = -1;
    std::string linkUrl;
    std::string fontPath;
    std::string pendingSpellWord;

    PendingAction pendingAction = PendingAction::None;
    bool* shouldClose = nullptr;
    bool suppressInputEvents = false;
    Document document;
    std::string filePath;
    bool dirty = false;
    std::size_t activeIndex = 0;

    lv_obj_t* root = nullptr;
    lv_obj_t* toolbar = nullptr;
    lv_obj_t* container = nullptr;
    lv_obj_t* canvas = nullptr;
    lv_obj_t* input = nullptr;
    lv_obj_t* positionLabel = nullptr;
    CanvasView* view = nullptr;

    // LVGL textarea-style focus state. The hidden input stays in the app group in
    // editing mode; these fields reproduce the caret and focus feedback LVGL would draw.
    lv_group_t* group = nullptr;
    lv_timer_t* caretTimer = nullptr;
    bool focused = false;
    bool caretVisible = false;
    bool modalOpen = false;
    bool wordNav = false;
    bool lineNumbers = false;
    bool spellCheck = true;
    bool autocorrect = false;
    SpellCheck spell;
    lv_timer_t* spellTimer = nullptr;
    uint32_t spellLastSignature = 0;
    uint32_t spellLastChangeTick = 0;
    uint32_t spellCheckedSignature = 0;
    lv_obj_t* spellPopup = nullptr;
    lv_obj_t* spellBackdrop = nullptr;
    lv_timer_t* spellPopupTimer = nullptr;
    std::vector<SpellPopupAction> spellActions;
    std::vector<SpellActionData> spellActionData;
    uint32_t spellTapCharacter = 0;
    bool spellTapDragged = false;
    int spellTapX = 0;
    int spellTapY = 0;
    uint32_t selectionStart = 0;
    uint32_t selectionEnd = 0;
    bool selecting = false;
    uint32_t selectAnchor = 0;
    uint32_t lastTapTicks = 0;
    int lastTapX = 0;
    int lastTapY = 0;

    // Colours chosen in the LVGL settings window (RGB565, Gfx's native format).
    uint16_t backgroundColor = 0x0000;
    uint16_t headingColor = 0xFFE0;
    int fontScale = 1;
    bool settingsOpen = false;
    SettingsContext settings;
    std::vector<Snapshot> undoStack;
    std::vector<Snapshot> redoStack;
};

void updateTitle(Context* ctx) {
    if (ctx->toolbar == nullptr) {
        return;
    }
    std::string title = ctx->filePath.empty() ? std::string("Untitled") : ctx->filePath;
    const std::size_t slash = title.find_last_of('/');
    if (slash != std::string::npos) {
        title = title.substr(slash + 1);
    }
    if (ctx->dirty) {
        title += "*";
    }
    lvgl_toolbar_set_title(ctx->toolbar, title.c_str());
}

void redraw(Context* ctx) {
    if (ctx->view == nullptr || ctx->input == nullptr || ctx->document.blocks.empty()) {
        return;
    }
    if (ctx->activeIndex >= ctx->document.blocks.size()) {
        ctx->activeIndex = ctx->document.blocks.size() - 1;
    }
    ctx->view->ensureVisible(ctx->activeIndex);
    const uint32_t cursor = lv_textarea_get_cursor_pos(ctx->input);
    ctx->view->render(ctx->activeIndex, cursor, ctx->caretVisible,
                      ctx->selectionStart, ctx->selectionEnd);
    if (ctx->positionLabel != nullptr) {
        int line = 1;
        int column = 1;
        ctx->view->lineColumn(ctx->activeIndex, cursor, line, column);
        char text[48];
        snprintf(text, sizeof(text), "Ln %d, Col %d", line, column);
        lv_label_set_text(ctx->positionLabel, text);
    }
}

void activate(Context* ctx, std::size_t index);
void clearSpellRanges(Context* ctx);
void closeSpellPopup(Context* ctx);
void saveSettings(Context* ctx);
void chooseFont(Context* ctx);

struct ChoiceData {
    Context* main = nullptr;
    int target = 0; // 0 = heading, 1 = background, 2 = text size, 3 = cursor mode
    lv_obj_t* dropdown = nullptr;
};

constexpr uint16_t PALETTE[] = {
    0x0000, // black
    0xFFFF, // white
    0x8410, // grey
    0xF800, // red
    0x07E0, // green
    0x001F, // blue
    0xFFE0, // yellow
    0x07FF, // cyan
};
constexpr const char* COLOR_NAMES[] = {
    "Black", "White", "Grey", "Red", "Green", "Blue", "Yellow", "Cyan",
};
constexpr uint32_t PALETTE_SIZE = sizeof(PALETTE) / sizeof(PALETTE[0]);

int paletteIndex(uint16_t color) {
    for (uint32_t i = 0; i < PALETTE_SIZE; i++) {
        if (PALETTE[i] == color) {
            return static_cast<int>(i);
        }
    }
    return 0;
}

void onChoiceChanged(lv_event_t* event) {
    auto* data = static_cast<ChoiceData*>(lv_event_get_user_data(event));
    if (data == nullptr || data->main == nullptr || data->dropdown == nullptr) {
        return;
    }
    SettingsContext& settings = data->main->settings;
    const uint32_t selected = lv_dropdown_get_selected(data->dropdown);
    // Collapse the list after a choice so it can't cover the buttons.
    lv_dropdown_close(data->dropdown);
    if (data->target == 2) {
        settings.fontScale = static_cast<int>(selected) + 1;
    } else if (data->target == 3) {
        settings.wordNav = selected != 0;
    } else if (data->target == 4) {
        settings.lineNumbers = selected != 0;
    } else if (data->target == 5) {
        settings.spellCheck = selected != 0;
    } else if (data->target == 6) {
        settings.autocorrect = selected != 0;
    } else {
        const uint32_t index = selected < PALETTE_SIZE ? selected : PALETTE_SIZE - 1;
        if (data->target == 0) {
            settings.headingColor = PALETTE[index];
        } else {
            settings.backgroundColor = PALETTE[index];
        }
    }
}

/** Settings is a floating LVGL panel built from widgets - no Gfx is used for its UI. */
void closeSettings(Context* ctx) {
    SettingsContext& settings = ctx->settings;
    lvgl_lock();
    if (settings.panel != nullptr) {
        lv_obj_delete(settings.panel);
        settings.panel = nullptr;
    }
    lvgl_unlock();
    for (auto* data : settings.allocations) {
        delete data;
    }
    settings.allocations.clear();
    ctx->settingsOpen = false;
    ctx->modalOpen = false;
    activate(ctx, ctx->activeIndex);
}

void onApplyPressed(lv_event_t* event) {
    auto* settings = static_cast<SettingsContext*>(lv_event_get_user_data(event));
    if (settings == nullptr || settings->main == nullptr) {
        return;
    }
    Context* ctx = settings->main;
    ctx->headingColor = settings->headingColor;
    ctx->backgroundColor = settings->backgroundColor;
    ctx->fontScale = settings->fontScale;
    ctx->wordNav = settings->wordNav;
    ctx->lineNumbers = settings->lineNumbers;
    ctx->spellCheck = settings->spellCheck;
    ctx->autocorrect = settings->autocorrect;
    ctx->spellCheckedSignature = 0;
    ctx->spellLastSignature = 0;
    saveSettings(ctx);
    if (ctx->view != nullptr) {
        ctx->view->setLineNumbers(ctx->lineNumbers);
        ctx->view->setPalette(ctx->backgroundColor, ctx->headingColor);
        ctx->view->setFontScale(ctx->fontScale);
        redraw(ctx);
    }
}

void showSettings(Context* ctx) {
    if (ctx->settingsOpen || ctx->root == nullptr) {
        return;
    }
    SettingsContext& settings = ctx->settings;
    settings.main = ctx;
    settings.headingColor = ctx->headingColor;
    settings.backgroundColor = ctx->backgroundColor;
    settings.fontScale = ctx->fontScale;
    settings.wordNav = ctx->wordNav;
    settings.lineNumbers = ctx->lineNumbers;
    settings.spellCheck = ctx->spellCheck;
    settings.autocorrect = ctx->autocorrect;
    lvgl_lock();

    // Anchor to the document area's top edge so the panel sits directly under the
    // title bar and clearly takes priority over the text area below it.
    lv_obj_t* panel = lv_obj_create(ctx->container != nullptr ? ctx->container : ctx->root);
    lv_obj_add_flag(panel, LV_OBJ_FLAG_FLOATING);
    lv_obj_set_size(panel, LV_PCT(80), LV_PCT(85));
    lv_obj_set_align(panel, LV_ALIGN_TOP_MID);
    lv_obj_set_y(panel, 12);
    lv_obj_set_style_pad_all(panel, 12, 0);
    lv_obj_set_style_pad_gap(panel, 8, 0);
    lv_obj_set_flex_flow(panel, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_border_width(panel, 2, 0);

    lv_obj_t* title = lv_label_create(panel);
    lv_label_set_text(title, "Settings");

    // Scrollable body keeps every control reachable; the buttons stay in a fixed footer.
    lv_obj_t* content = lv_obj_create(panel);
    lv_obj_set_width(content, LV_PCT(100));
    lv_obj_set_flex_grow(content, 1);
    lv_obj_set_flex_flow(content, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scrollable(content, true);
    lv_obj_set_style_pad_all(content, 4, 0);
    lv_obj_set_style_pad_gap(content, 8, 0);
    lv_obj_set_style_border_width(content, 0, 0);
    lv_obj_set_style_bg_opa(content, LV_OPA_TRANSP, 0);

    std::string colorOptions;
    for (const char* name : COLOR_NAMES) {
        if (!colorOptions.empty()) {
            colorOptions += "\n";
        }
        colorOptions += name;
    }

    auto addDropdown = [&](const char* label, int target, const std::string& options, uint32_t selected) {
        lv_obj_t* caption = lv_label_create(content);
        lv_label_set_text(caption, label);
        lv_obj_t* dropdown = lv_dropdown_create(content);
        lv_obj_set_width(dropdown, LV_PCT(100));
        lv_dropdown_set_options(dropdown, options.c_str());
        lv_dropdown_set_selected(dropdown, selected);
        auto* data = new ChoiceData { ctx, target, dropdown };
        settings.allocations.push_back(data);
        lv_obj_add_event_cb(dropdown, onChoiceChanged, LV_EVENT_VALUE_CHANGED, data);
    };
    addDropdown("Heading colour", 0, colorOptions, static_cast<uint32_t>(paletteIndex(ctx->headingColor)));
    addDropdown("Background colour", 1, colorOptions, static_cast<uint32_t>(paletteIndex(ctx->backgroundColor)));
    addDropdown("Text size", 2, "Normal\nLarge\nExtra large", static_cast<uint32_t>(ctx->fontScale - 1));
    addDropdown("Cursor moves", 3, "Characters\nWords", ctx->wordNav ? 1U : 0U);
    addDropdown("Line numbers", 4, "Off\nOn", ctx->lineNumbers ? 1U : 0U);
    addDropdown("Spell check", 5, "Off\nOn", ctx->spellCheck ? 1U : 0U);
    addDropdown("Autocorrect", 6, "Off\nOn", ctx->autocorrect ? 1U : 0U);

    lv_obj_t* fontButton = lv_obj_create(content);
    lv_obj_set_width(fontButton, LV_PCT(100));
    lv_obj_set_height(fontButton, LV_SIZE_CONTENT);
    lv_obj_set_style_pad_all(fontButton, 8, 0);
    lv_obj_t* fontLabel = lv_label_create(fontButton);
    lv_label_set_text(fontLabel, "Choose font file (.bin)");
    lv_obj_add_flag(fontLabel, LV_OBJ_FLAG_EVENT_BUBBLE);
    auto onFontPressed = [](lv_event_t* event) {
        chooseFont(static_cast<Context*>(lv_event_get_user_data(event)));
    };
    for (lv_event_code_t code : { LV_EVENT_PRESSED, LV_EVENT_CLICKED, LV_EVENT_RELEASED }) {
        lv_obj_add_event_cb(fontButton, onFontPressed, code, ctx);
        lv_obj_add_event_cb(fontLabel, onFontPressed, code, ctx);
    }

    lv_obj_t* footer = lv_obj_create(panel);
    lv_obj_set_width(footer, LV_PCT(100));
    lv_obj_set_height(footer, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(footer, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_all(footer, 0, 0);
    lv_obj_set_style_pad_gap(footer, 8, 0);
    lv_obj_set_style_pad_top(footer, 8, 0);
    lv_obj_set_style_border_width(footer, 0, 0);
    lv_obj_set_style_bg_opa(footer, LV_OPA_TRANSP, 0);

    auto addButton = [&](const char* text, lv_event_cb_t callback, void* data) {
        lv_obj_t* button = lv_obj_create(footer);
        lv_obj_set_flex_grow(button, 1);
        lv_obj_set_height(button, LV_SIZE_CONTENT);
        lv_obj_set_style_pad_all(button, 8, 0);
        lv_obj_t* label = lv_label_create(button);
        lv_label_set_text(label, text);
        // Touch normally lands on the label, so register the handler on both objects.
        lv_obj_add_flag(label, LV_OBJ_FLAG_EVENT_BUBBLE);
        for (lv_event_code_t code : { LV_EVENT_PRESSED, LV_EVENT_CLICKED, LV_EVENT_RELEASED }) {
            lv_obj_add_event_cb(button, callback, code, data);
            lv_obj_add_event_cb(label, callback, code, data);
        }
    };
    addButton("Apply", onApplyPressed, &settings);
    addButton("Close", [](lv_event_t* event) {
        auto* context = static_cast<Context*>(lv_event_get_user_data(event));
        closeSettings(context);
    }, ctx);

    settings.panel = panel;
    ctx->settingsOpen = true;
    ctx->modalOpen = true;
    lvgl_unlock();
}

/** Mirrors LVGL's blinking LV_PART_CURSOR: toggled by a timer only while focused. */
void onCaretTimer(lv_timer_t* timer) {
    auto* ctx = static_cast<Context*>(lv_timer_get_user_data(timer));
    if (ctx == nullptr) {
        return;
    }
    ctx->caretVisible = !ctx->caretVisible;
    redraw(ctx);
}

/** LV_EVENT_FOCUSED equivalent: start blinking and take the focused look. */
void startCaret(Context* ctx) {
    if (ctx->caretTimer == nullptr) {
        ctx->caretTimer = lv_timer_create(onCaretTimer, 500, ctx);
    }
    ctx->caretVisible = true;
    if (ctx->canvas != nullptr) {
        lv_obj_add_state(ctx->canvas, LV_STATE_FOCUSED);
    }
    redraw(ctx);
}

/** LV_EVENT_DEFOCUSED equivalent: stop blinking and drop the focused look. */
void stopCaret(Context* ctx) {
    if (ctx->caretTimer != nullptr) {
        lv_timer_delete(ctx->caretTimer);
        ctx->caretTimer = nullptr;
    }
    ctx->caretVisible = false;
    if (ctx->canvas != nullptr) {
        lv_obj_remove_state(ctx->canvas, LV_STATE_FOCUSED);
    }
    redraw(ctx);
}

// The SDK doesn't export lv_group_set_focus_cb to app binaries, so focus tracking
// uses the textarea's own LV_EVENT_FOCUSED/DEFOCUSED events instead - the same
// signals LVGL's textarea uses to start and stop its cursor blink.

void onInputFocused(lv_event_t* event) {
    auto* ctx = static_cast<Context*>(lv_event_get_user_data(event));
    if (ctx == nullptr) {
        return;
    }
    // Tactility maps Up/Down to LV_KEY_PREV/NEXT. LVGL turns those into focus
    // navigation and switches editing mode off, so restore it to keep typing here.
    lv_group_t* group = lv_obj_get_group(ctx->input);
    if (group != nullptr) {
        lv_group_set_editing(group, true);
    }
    if (ctx->focused) {
        return;
    }
    ctx->focused = true;
    startCaret(ctx);

    if (ctx->view != nullptr) {
        uint32_t key = 0;
        lv_indev_t* indev = lv_indev_get_next(nullptr);
        while (indev != nullptr) {
            const uint32_t pressed = lv_indev_get_key(indev);
            if (pressed != 0) {
                key = pressed;
                break;
            }
            indev = lv_indev_get_next(indev);
        }
        if (key == LV_KEY_PREV) {
            ctx->view->scrollBy(-64);
            redraw(ctx);
        } else if (key == LV_KEY_NEXT) {
            ctx->view->scrollBy(64);
            redraw(ctx);
        }
    }
}

void onInputDefocused(lv_event_t* event) {
    auto* ctx = static_cast<Context*>(lv_event_get_user_data(event));
    if (ctx == nullptr || !ctx->focused) {
        return;
    }
    ctx->focused = false;
    stopCaret(ctx);
}

void activate(Context* ctx, std::size_t index) {
    if (ctx->input == nullptr || ctx->document.blocks.empty() || ctx->modalOpen) {
        return;
    }
    if (index >= ctx->document.blocks.size()) {
        index = ctx->document.blocks.size() - 1;
    }
    lvgl_lock();
    ctx->activeIndex = index;
    ctx->selectionStart = 0;
    ctx->selectionEnd = 0;
    ctx->selecting = false;
    ctx->suppressInputEvents = true;
    lv_textarea_set_text(ctx->input, ctx->document.blocks[index].text.c_str());
    lv_textarea_set_cursor_pos(ctx->input, LV_TEXTAREA_CURSOR_LAST);
    ctx->suppressInputEvents = false;

    lv_group_t* group = lv_obj_get_group(ctx->input);
    if (group != nullptr) {
        ctx->group = group;
        // The toolbar steals focus through its own grid navigation. Take its buttons out of
        // the group so the textarea is the only editable target and every key stays with the
        // caret, just like an lv_textarea in editing mode. The buttons remain touch-operable.
        if (ctx->toolbar != nullptr) {
            const uint32_t count = lv_obj_get_child_count(ctx->toolbar);
            for (uint32_t i = 0; i < count; i++) {
                lv_group_remove_obj(lv_obj_get_child(ctx->toolbar, i));
            }
        }
        lv_group_focus_obj(ctx->input);
        lv_group_set_editing(group, true);
    }
    if (!ctx->focused) {
        ctx->focused = true;
    }
    startCaret(ctx);
    lvgl_unlock();
}

void pushHistory(Context* ctx) {
    ctx->undoStack.push_back(Snapshot { ctx->document, ctx->activeIndex });
    if (ctx->undoStack.size() > HISTORY_LIMIT) {
        ctx->undoStack.erase(ctx->undoStack.begin());
    }
    ctx->redoStack.clear();
}

void restoreSnapshot(Context* ctx, const Snapshot& snapshot) {
    ctx->document = snapshot.document;
    ctx->dirty = true;
    clearSpellRanges(ctx);
    activate(ctx, snapshot.activeIndex);
    updateTitle(ctx);
    redraw(ctx);
}

void undo(Context* ctx) {
    if (ctx->undoStack.empty()) {
        return;
    }
    ctx->redoStack.push_back(Snapshot { ctx->document, ctx->activeIndex });
    const Snapshot previous = ctx->undoStack.back();
    ctx->undoStack.pop_back();
    restoreSnapshot(ctx, previous);
}

void redo(Context* ctx) {
    if (ctx->redoStack.empty()) {
        return;
    }
    ctx->undoStack.push_back(Snapshot { ctx->document, ctx->activeIndex });
    const Snapshot next = ctx->redoStack.back();
    ctx->redoStack.pop_back();
    restoreSnapshot(ctx, next);
}

bool readFile(const std::string& path, std::string& text) {
    FILE* file = fopen(path.c_str(), "rb");
    if (file == nullptr) {
        return false;
    }
    char buffer[512];
    size_t count = 0;
    text.clear();
    while ((count = fread(buffer, 1, sizeof(buffer), file)) > 0) {
        text.append(buffer, count);
    }
    const bool ok = ferror(file) == 0;
    fclose(file);
    return ok;
}

bool writeFile(const std::string& path, const std::string& text) {
    FILE* file = fopen(path.c_str(), "wb");
    if (file == nullptr) {
        return false;
    }
    const bool ok = fwrite(text.data(), 1, text.size(), file) == text.size();
    fclose(file);
    return ok;
}

bool ensureDirectory(const char* path) {
    return mkdir(path, 0777) == 0 || errno == EEXIST;
}

bool settingsPath(std::string& path) {
    char buffer[256] = {};
    if (app_paths_get_user_data_path("com.oneill.roseprocessor", "settings.txt", buffer, sizeof(buffer)) != ERROR_NONE) {
        return false;
    }
    path = buffer;
    return true;
}

void loadSettings(Context* ctx) {
    std::string path;
    if (!settingsPath(path)) {
        return;
    }
    FILE* file = fopen(path.c_str(), "r");
    if (file == nullptr) {
        return;
    }
    unsigned heading = ctx->headingColor;
    unsigned background = ctx->backgroundColor;
    int scale = ctx->fontScale;
    int words = ctx->wordNav ? 1 : 0;
    int numbers = ctx->lineNumbers ? 1 : 0;
    int spell = ctx->spellCheck ? 1 : 0;
    int autocorrect = ctx->autocorrect ? 1 : 0;
    char fontPath[256] = {};
    const int matched = fscanf(file, "%x %x %d %d %d %255s %d %d", &heading, &background,
                               &scale, &words, &numbers, fontPath, &spell, &autocorrect);
    if (matched >= 5) {
        ctx->headingColor = static_cast<uint16_t>(heading);
        ctx->backgroundColor = static_cast<uint16_t>(background);
        ctx->fontScale = std::max(1, std::min(scale, 3));
        ctx->wordNav = words != 0;
        ctx->lineNumbers = numbers != 0;
        if (fontPath[0] != '\0' && strcmp(fontPath, "-") != 0) {
            ctx->fontPath = fontPath;
        }
        if (matched >= 7) {
            ctx->spellCheck = spell != 0;
        }
        if (matched >= 8) {
            ctx->autocorrect = autocorrect != 0;
        }
    }
    fclose(file);
}

void saveSettings(Context* ctx) {
    std::string path;
    if (!settingsPath(path)) {
        return;
    }
    char directory[256] = {};
    if (app_paths_get_user_data_directory("com.oneill.roseprocessor", directory, sizeof(directory)) == ERROR_NONE) {
        ensureDirectory(directory);
    }
    FILE* file = fopen(path.c_str(), "w");
    if (file == nullptr) {
        return;
    }
    fprintf(file, "%04x %04x %d %d %d %s %d %d\n", ctx->headingColor, ctx->backgroundColor,
            ctx->fontScale, ctx->wordNav ? 1 : 0, ctx->lineNumbers ? 1 : 0,
            ctx->fontPath.empty() ? "-" : ctx->fontPath.c_str(),
            ctx->spellCheck ? 1 : 0, ctx->autocorrect ? 1 : 0);
    fclose(file);
}

void openPath(Context* ctx, const std::string& path) {
    std::string text;
    if (!readFile(path, text)) {
        LOG_E(TAG, "Failed to read %s", path.c_str());
        return;
    }
    ctx->document.parse(text);
    ctx->filePath = path;
    ctx->dirty = false;
    ctx->activeIndex = 0;
    clearSpellRanges(ctx);
    activate(ctx, 0);
    updateTitle(ctx);
    redraw(ctx);
}

void save(Context* ctx, const std::string& path) {
    if (!ensureDirectory(DOCUMENTS_DIR)) {
        LOG_E(TAG, "Cannot create %s", DOCUMENTS_DIR);
        return;
    }
    const std::string markdown = ctx->document.toMarkdown();
    if (writeFile(path, markdown)) {
        ctx->filePath = path;
        ctx->dirty = false;
        updateTitle(ctx);
        LOG_I(TAG, "Saved %s", path.c_str());
    } else {
        LOG_E(TAG, "Failed to save %s", path.c_str());
    }
}

void selectFile(Context* ctx, bool saving) {
    const WindowFileDialogOptions options = {
        .flags = saving ? WINDOW_FILE_DIALOG_NEW_FILE : 0U,
        .path = DOCUMENTS_DIR,
        .name = "Untitled.md",
        .extensions = nullptr,
        .extension_count = 0,
    };
    ctx->fileSaving = saving;
    ctx->modalOpen = true;
    if (window_manager_file_dialog(ctx->appInstanceId, &options, [](const char* const* paths, uint32_t count, void* data) {
            auto* context = static_cast<Context*>(data);
            context->modalOpen = false;
            context->pickedPath = count > 0 && paths[0] != nullptr ? paths[0] : "";
            task_event_group_signal(context->eventGroup, context->fileBit);
        }, ctx) != ERROR_NONE) {
        ctx->modalOpen = false;
        LOG_E(TAG, "Failed to show file dialog");
    }
}

void chooseFont(Context* ctx) {
    const char* extensions[] = { "bin" };
    const WindowFileDialogOptions options = {
        .flags = 0U,
        .path = "/sdcard/tactility/cache/fonts",
        .name = nullptr,
        .extensions = extensions,
        .extension_count = 1,
    };
    ctx->modalOpen = true;
    if (window_manager_file_dialog(ctx->appInstanceId, &options, [](const char* const* paths, uint32_t count, void* data) {
            auto* context = static_cast<Context*>(data);
            context->modalOpen = false;
            if (count > 0 && paths[0] != nullptr) {
                context->pickedPath = paths[0];
                task_event_group_signal(context->eventGroup, context->fontBit);
            }
        }, ctx) != ERROR_NONE) {
        ctx->modalOpen = false;
        LOG_E(TAG, "Failed to show font dialog");
    }
}

void confirmDiscard(Context* ctx, PendingAction action) {
    ctx->pendingAction = action;
    const char* buttons[] = { "Discard", "Cancel" };
    ctx->modalOpen = true;
    if (window_manager_alert_dialog(ctx->appInstanceId, "Unsaved changes", "Discard changes to this document?", buttons, 2,
            [](int32_t button, void* data) {
                auto* context = static_cast<Context*>(data);
                context->modalOpen = false;
                context->alertResult = button;
                task_event_group_signal(context->eventGroup, context->alertBit);
            }, ctx) != ERROR_NONE) {
        ctx->modalOpen = false;
        ctx->pendingAction = PendingAction::None;
    }
}

void requestNew(Context* ctx) {
    if (ctx->dirty) {
        confirmDiscard(ctx, PendingAction::New);
    } else {
        ctx->document.reset();
        ctx->filePath.clear();
        ctx->dirty = false;
        ctx->activeIndex = 0;
        clearSpellRanges(ctx);
        activate(ctx, 0);
        updateTitle(ctx);
        redraw(ctx);
    }
}

void requestOpen(Context* ctx) {
    if (ctx->dirty) {
        confirmDiscard(ctx, PendingAction::Open);
    } else {
        ctx->fileSaving = false;
        selectFile(ctx, false);
    }
}

void showMenu(Context* ctx) {
    const char* items[] = {
        "New", "Open", "Save", "Save as", "Heading", "List", "Quote", "Code", "Link",
        "Select word", "Select all", "Undo", "Redo", "Settings", "About",
    };
    const char* icons[] = {
        LVGL_ICON_SHARED_NOTE_ADD,
        LVGL_ICON_SHARED_FOLDER_OPEN,
        LVGL_ICON_SHARED_SAVE,
        LVGL_ICON_SHARED_SAVE_AS,
        LVGL_ICON_SHARED_EDIT_NOTE,
        LVGL_ICON_SHARED_LISTS,
        LVGL_ICON_SHARED_DESCRIPTION,
        LVGL_ICON_SHARED_DEPLOYED_CODE,
        LVGL_ICON_SHARED_LINK,
        LVGL_ICON_SHARED_SELECT_WINDOW_2,
        LVGL_ICON_SHARED_CONTENT_COPY,
        LVGL_ICON_SHARED_KEYBOARD_ARROW_LEFT,
        LVGL_ICON_SHARED_KEYBOARD_ARROW_RIGHT,
        LVGL_ICON_SHARED_SETTINGS,
        LVGL_ICON_SHARED_INFO,
    };
    ctx->modalOpen = true;
    if (window_manager_selection_dialog_with_icons(ctx->appInstanceId, "RoseProcessor", items, icons, 15,
            [](int32_t item, void* data) {
                auto* context = static_cast<Context*>(data);
                context->modalOpen = false;
                context->menuResult = item;
                task_event_group_signal(context->eventGroup, context->menuBit);
            }, ctx) != ERROR_NONE) {
        ctx->modalOpen = false;
        LOG_E(TAG, "Failed to show menu");
    }
}

void showAbout(Context* ctx) {
    constexpr const char* ABOUT =
        "Copyright \xC2\xA9 2026 LOELINVERSE\n\n"
        "RoseProcessor is a WYSIWYG Markdown editor for Tactility. Formatting is applied "
        "with the buttons in the title bar while the document stays as Markdown on disk. "
        "Text and colours are rendered with Gfx into an LVGL canvas. Open and save .md "
        "files from /sdcard/documents.";
    const char* buttons[] = { "OK" };
    ctx->modalOpen = true;
    if (window_manager_alert_dialog(ctx->appInstanceId, "About RoseProcessor", ABOUT, buttons, 1,
            [](int32_t, void* data) {
                static_cast<Context*>(data)->modalOpen = false;
            }, ctx) != ERROR_NONE) {
        ctx->modalOpen = false;
        LOG_E(TAG, "Failed to show About dialog");
    }
}

void applyFormat(Context* ctx, FormatAction action) {
    if (ctx->document.blocks.empty()) {
        return;
    }
    pushHistory(ctx);
    Block& block = ctx->document.blocks[ctx->activeIndex];
    auto toggle = [](BlockType& current, BlockType target) {
        current = current == target ? BlockType::Paragraph : target;
    };
    switch (action) {
        case FormatAction::HeadingCycle:
            switch (block.type) {
                case BlockType::Heading1:
                    block.type = BlockType::Heading2;
                    break;
                case BlockType::Heading2:
                    block.type = BlockType::Heading3;
                    break;
                case BlockType::Heading3:
                    block.type = BlockType::Paragraph;
                    break;
                default:
                    block.type = BlockType::Heading1;
                    break;
            }
            break;
        case FormatAction::Bold:
            block.bold = !block.bold;
            break;
        case FormatAction::Italic:
            block.italic = !block.italic;
            break;
        case FormatAction::ListCycle:
            switch (block.type) {
                case BlockType::Bullet:
                    block.type = BlockType::Numbered;
                    break;
                case BlockType::Numbered:
                    block.type = BlockType::Paragraph;
                    break;
                default:
                    block.type = BlockType::Bullet;
                    break;
            }
            break;
        case FormatAction::Quote:
            toggle(block.type, BlockType::Quote);
            break;
        case FormatAction::Code:
            toggle(block.type, BlockType::Code);
            break;
        case FormatAction::Link:
            ctx->modalOpen = true;
            if (window_manager_input_dialog(ctx->appInstanceId, "Link", "Destination URL", block.url.c_str(), "OK", "Cancel",
                    [](bool confirmed, const char* text, void* data) {
                        auto* context = static_cast<Context*>(data);
                        context->modalOpen = false;
                        if (confirmed && text != nullptr) {
                            context->linkUrl = text;
                            task_event_group_signal(context->eventGroup, context->linkBit);
                        }
                    }, ctx) == ERROR_NONE) {
                return;
            }
            ctx->modalOpen = false;
            break;
    }
    ctx->dirty = true;
    updateTitle(ctx);
    // Return focus to the document so the toolbar can't keep the caret from moving.
    activate(ctx, ctx->activeIndex);
}

uint32_t previousWordBoundary(const std::string& text, uint32_t position) {
    std::size_t i = std::min<std::size_t>(position, text.size());
    while (i > 0 && std::isspace(static_cast<unsigned char>(text[i - 1]))) {
        i--;
    }
    while (i > 0 && !std::isspace(static_cast<unsigned char>(text[i - 1]))) {
        i--;
    }
    return static_cast<uint32_t>(i);
}

uint32_t nextWordBoundary(const std::string& text, uint32_t position) {
    std::size_t i = std::min<std::size_t>(position, text.size());
    while (i < text.size() && !std::isspace(static_cast<unsigned char>(text[i]))) {
        i++;
    }
    while (i < text.size() && std::isspace(static_cast<unsigned char>(text[i]))) {
        i++;
    }
    return static_cast<uint32_t>(i);
}

void selectWord(Context* ctx) {
    if (ctx->input == nullptr || ctx->activeIndex >= ctx->document.blocks.size()) {
        return;
    }
    const std::string& text = ctx->document.blocks[ctx->activeIndex].text;
    const uint32_t cursor = lv_textarea_get_cursor_pos(ctx->input);
    uint32_t start = previousWordBoundary(text, cursor);
    if (start == cursor && cursor < text.size()) {
        start = cursor;
    }
    uint32_t end = nextWordBoundary(text, start);
    while (end > start && std::isspace(static_cast<unsigned char>(text[end - 1]))) {
        end--;
    }
    if (end == start && start < text.size()) {
        end = start + 1;
    }
    ctx->selectionStart = start;
    ctx->selectionEnd = end;
    lv_textarea_set_cursor_pos(ctx->input, static_cast<int32_t>(end));
    redraw(ctx);
}

void selectAll(Context* ctx) {
    if (ctx->input == nullptr || ctx->activeIndex >= ctx->document.blocks.size()) {
        return;
    }
    ctx->selectionStart = 0;
    ctx->selectionEnd = static_cast<uint32_t>(ctx->document.blocks[ctx->activeIndex].text.size());
    lv_textarea_set_cursor_pos(ctx->input, static_cast<int32_t>(ctx->selectionEnd));
    redraw(ctx);
}

void onInputChanged(lv_event_t* event) {
    auto* ctx = static_cast<Context*>(lv_event_get_user_data(event));
    if (ctx->suppressInputEvents || ctx->input == nullptr || ctx->activeIndex >= ctx->document.blocks.size()) {
        return;
    }
    pushHistory(ctx);
    std::string edited = lv_textarea_get_text(ctx->input);
    uint32_t cursor = lv_textarea_get_cursor_pos(ctx->input);
    if (ctx->selectionEnd > ctx->selectionStart) {
        // LVGL inserted the typed text first; rebuild the block with the selection
        // replaced by whatever was inserted at the caret.
        const std::string original = ctx->document.blocks[ctx->activeIndex].text;
        const std::size_t insertedLength = edited.size() > original.size() ? edited.size() - original.size() : 0;
        std::string inserted;
        if (insertedLength > 0 && cursor >= insertedLength) {
            inserted = edited.substr(cursor - insertedLength, insertedLength);
        }
        std::string text = original;
        const uint32_t start = std::min<uint32_t>(ctx->selectionStart, static_cast<uint32_t>(text.size()));
        const uint32_t end = std::min<uint32_t>(ctx->selectionEnd, static_cast<uint32_t>(text.size()));
        text.erase(start, end > start ? end - start : 0);
        text.insert(start, inserted);
        ctx->suppressInputEvents = true;
        lv_textarea_set_text(ctx->input, text.c_str());
        cursor = start + static_cast<uint32_t>(inserted.size());
        lv_textarea_set_cursor_pos(ctx->input, static_cast<int32_t>(cursor));
        ctx->suppressInputEvents = false;
        ctx->selectionStart = 0;
        ctx->selectionEnd = 0;
        edited = text;
    }
    ctx->document.blocks[ctx->activeIndex].text = edited;
    ctx->dirty = true;
    updateTitle(ctx);
    redraw(ctx);
}

/**
 * LVGL doesn't emit VALUE_CHANGED for caret-only keys, so redraw after every key.
 * Block edges behave like one continuous text area: Left/Right cross into the
 * neighbouring block and Backspace/Delete join blocks at their boundaries.
 */
void onInputKey(lv_event_t* event) {
    auto* ctx = static_cast<Context*>(lv_event_get_user_data(event));
    if (ctx == nullptr || ctx->suppressInputEvents || ctx->input == nullptr || ctx->document.blocks.empty()) {
        return;
    }
    const auto* keyParam = static_cast<const uint32_t*>(lv_event_get_param(event));
    const uint32_t key = keyParam != nullptr ? *keyParam : 0;
    if (ctx->settingsOpen) {
        if (key == LV_KEY_ESC) {
            task_event_group_signal(ctx->eventGroup, ctx->settingsBit);
        }
        return;
    }
    if (ctx->modalOpen) {
        return;
    }
    const uint32_t cursor = lv_textarea_get_cursor_pos(ctx->input);
    const std::string& text = ctx->document.blocks[ctx->activeIndex].text;
    const std::size_t length = text.size();

    if (ctx->selectionEnd > ctx->selectionStart && (key == LV_KEY_BACKSPACE || key == LV_KEY_DEL)) {
        pushHistory(ctx);
        Block& block = ctx->document.blocks[ctx->activeIndex];
        const uint32_t start = std::min<uint32_t>(ctx->selectionStart, static_cast<uint32_t>(block.text.size()));
        const uint32_t end = std::min<uint32_t>(ctx->selectionEnd, static_cast<uint32_t>(block.text.size()));
        block.text.erase(start, end > start ? end - start : 0);
        ctx->suppressInputEvents = true;
        lv_textarea_set_text(ctx->input, block.text.c_str());
        lv_textarea_set_cursor_pos(ctx->input, static_cast<int32_t>(start));
        ctx->suppressInputEvents = false;
        ctx->selectionStart = 0;
        ctx->selectionEnd = 0;
        ctx->dirty = true;
        updateTitle(ctx);
        redraw(ctx);
        return;
    }
    if (ctx->wordNav && (key == LV_KEY_LEFT || key == LV_KEY_RIGHT)) {
        const uint32_t target = key == LV_KEY_LEFT ? previousWordBoundary(text, cursor) : nextWordBoundary(text, cursor);
        if (key == LV_KEY_LEFT && target == cursor && cursor == 0 && ctx->activeIndex > 0) {
            activate(ctx, ctx->activeIndex - 1);
            lv_textarea_set_cursor_pos(ctx->input, LV_TEXTAREA_CURSOR_LAST);
        } else if (key == LV_KEY_RIGHT && target == cursor && cursor >= length &&
                   ctx->activeIndex + 1 < ctx->document.blocks.size()) {
            activate(ctx, ctx->activeIndex + 1);
            lv_textarea_set_cursor_pos(ctx->input, 0);
        } else {
            lv_textarea_set_cursor_pos(ctx->input, static_cast<int32_t>(target));
        }
        redraw(ctx);
        return;
    }

    if (key == LV_KEY_LEFT && cursor == 0 && ctx->activeIndex > 0) {
        activate(ctx, ctx->activeIndex - 1);
        lv_textarea_set_cursor_pos(ctx->input, LV_TEXTAREA_CURSOR_LAST);
        redraw(ctx);
        return;
    }
    if (key == LV_KEY_RIGHT && cursor >= length && ctx->activeIndex + 1 < ctx->document.blocks.size()) {
        activate(ctx, ctx->activeIndex + 1);
        lv_textarea_set_cursor_pos(ctx->input, 0);
        redraw(ctx);
        return;
    }
    if (key == LV_KEY_BACKSPACE && cursor == 0 && ctx->activeIndex > 0) {
        pushHistory(ctx);
        Block& previous = ctx->document.blocks[ctx->activeIndex - 1];
        const uint32_t joinAt = static_cast<uint32_t>(previous.text.size());
        previous.text += ctx->document.blocks[ctx->activeIndex].text;
        ctx->document.blocks.erase(ctx->document.blocks.begin() + static_cast<std::ptrdiff_t>(ctx->activeIndex));
        ctx->dirty = true;
        updateTitle(ctx);
        activate(ctx, ctx->activeIndex - 1);
        lv_textarea_set_cursor_pos(ctx->input, joinAt);
        redraw(ctx);
        return;
    }
    if (key == LV_KEY_DEL && cursor >= length && ctx->activeIndex + 1 < ctx->document.blocks.size()) {
        pushHistory(ctx);
        Block& current = ctx->document.blocks[ctx->activeIndex];
        current.text += ctx->document.blocks[ctx->activeIndex + 1].text;
        ctx->document.blocks.erase(ctx->document.blocks.begin() + static_cast<std::ptrdiff_t>(ctx->activeIndex + 1));
        ctx->dirty = true;
        updateTitle(ctx);
        activate(ctx, ctx->activeIndex);
        lv_textarea_set_cursor_pos(ctx->input, static_cast<int32_t>(length));
        redraw(ctx);
        return;
    }
    redraw(ctx);
}

void onInputReady(lv_event_t* event) {
    auto* ctx = static_cast<Context*>(lv_event_get_user_data(event));
    if (ctx->input == nullptr) {
        return;
    }
    pushHistory(ctx);
    Block block;
    ctx->document.blocks.insert(ctx->document.blocks.begin() + static_cast<std::ptrdiff_t>(ctx->activeIndex + 1), block);
    ctx->dirty = true;
    updateTitle(ctx);
    activate(ctx, ctx->activeIndex + 1);
}

uint32_t documentSignature(const Context* ctx) {
    uint32_t hash = 2166136261u;
    auto mix = [&hash](uint32_t value) {
        hash ^= value;
        hash *= 16777619u;
    };
    for (const Block& block : ctx->document.blocks) {
        for (char c : block.text) {
            mix(static_cast<unsigned char>(c));
        }
        mix('\n');
    }
    // Only text changes invalidate underlines; moving the caret must not clear them.
    return hash;
}

void clearSpellRanges(Context* ctx) {
    ctx->spellCheckedSignature = 0;
    if (ctx->view != nullptr) {
        ctx->view->setSpellRanges({});
    }
    redraw(ctx);
}

void replaceSpellWord(Context* ctx, uint32_t start, uint32_t end, const std::string& replacement) {
    if (ctx->activeIndex >= ctx->document.blocks.size() || ctx->input == nullptr) {
        return;
    }
    Block& block = ctx->document.blocks[ctx->activeIndex];
    const uint32_t from = std::min<uint32_t>(start, static_cast<uint32_t>(block.text.size()));
    const uint32_t to = std::min<uint32_t>(end, static_cast<uint32_t>(block.text.size()));
    if (from >= to || replacement.empty()) {
        return;
    }
    pushHistory(ctx);
    std::string corrected = replacement;
    if (std::isupper(static_cast<unsigned char>(block.text[from])) != 0) {
        corrected[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(corrected[0])));
    }
    block.text.replace(from, to - from, corrected);
    ctx->suppressInputEvents = true;
    lv_textarea_set_text(ctx->input, block.text.c_str());
    lv_textarea_set_cursor_pos(ctx->input, static_cast<int32_t>(from + corrected.size()));
    ctx->suppressInputEvents = false;
    ctx->selectionStart = 0;
    ctx->selectionEnd = 0;
    ctx->dirty = true;
    updateTitle(ctx);
    clearSpellRanges(ctx);
}

/** Checks the document after typing settles; mirrors Notes' delayed background check. */
void onSpellTimer(lv_timer_t* timer) {
    auto* ctx = static_cast<Context*>(lv_timer_get_user_data(timer));
    if (ctx == nullptr || !ctx->spellCheck || ctx->modalOpen || ctx->view == nullptr ||
        ctx->input == nullptr || ctx->document.blocks.empty()) {
        return;
    }
    const uint32_t signature = documentSignature(ctx);
    if (signature == ctx->spellCheckedSignature) {
        return;
    }
    if (signature != ctx->spellLastSignature) {
        ctx->spellLastSignature = signature;
        ctx->spellLastChangeTick = lv_tick_get();
        ctx->view->setSpellRanges({});
        return;
    }
    if (lv_tick_elaps(ctx->spellLastChangeTick) < 300) {
        return;
    }

    const uint32_t cursor = lv_textarea_get_cursor_pos(ctx->input);
    std::vector<std::vector<SpellRange>> ranges;
    ranges.resize(ctx->document.blocks.size());
    for (std::size_t i = 0; i < ctx->document.blocks.size(); i++) {
        const bool active = i == ctx->activeIndex;
        const bool checkAutocorrect = active && ctx->autocorrect;
        const CheckResult result = ctx->spell.checkText(ctx->document.blocks[i].text,
                                                    active ? cursor : 0, checkAutocorrect);
        if (checkAutocorrect && result.autocorrect.found) {
            replaceSpellWord(ctx, result.autocorrect.range.start, result.autocorrect.range.end,
                             result.autocorrect.word);
            ctx->spellLastSignature = 0;
            return;
        }
        ranges[i] = result.ranges;
    }
    ctx->spellCheckedSignature = signature;
    ctx->view->setSpellRanges(std::move(ranges));
    redraw(ctx);
}

void destroySpellPopup(Context* ctx) {
    lvgl_lock();
    if (ctx->spellPopupTimer != nullptr) {
        lv_timer_delete(ctx->spellPopupTimer);
        ctx->spellPopupTimer = nullptr;
    }
    if (ctx->spellPopup != nullptr) {
        lv_obj_delete(ctx->spellPopup);
        ctx->spellPopup = nullptr;
    }
    if (ctx->spellBackdrop != nullptr) {
        lv_obj_delete(ctx->spellBackdrop);
        ctx->spellBackdrop = nullptr;
    }
    lvgl_unlock();
    ctx->spellActions.clear();
    ctx->spellActionData.clear();
}

void closeSpellPopup(Context* ctx) {
    if (ctx == nullptr) {
        return;
    }
    destroySpellPopup(ctx);
    if (ctx->modalOpen) {
        ctx->modalOpen = false;
    }
    if (ctx->input != nullptr) {
        activate(ctx, ctx->activeIndex);
    }
}

void onSpellAction(lv_event_t* event) {
    auto* data = static_cast<SpellActionData*>(lv_event_get_user_data(event));
    if (data == nullptr || data->context == nullptr || data->index >= data->context->spellActions.size()) {
        return;
    }
    Context* ctx = data->context;
    const SpellPopupAction action = ctx->spellActions[data->index];
    if (action.kind == SpellPopupAction::Kind::Replace) {
        replaceSpellWord(ctx, action.start, action.end, action.word);
    } else if (action.kind == SpellPopupAction::Kind::Add) {
        // File writes belong on the app task, not the LVGL task.
        ctx->pendingSpellWord = action.word;
        task_event_group_signal(ctx->eventGroup, ctx->spellWordBit);
        ctx->spellLastSignature = 0;
        ctx->spellCheckedSignature = 0;
    } else {
        ctx->spell.ignore(action.word);
        clearSpellRanges(ctx);
    }
    destroySpellPopup(ctx);
    ctx->modalOpen = false;
    if (ctx->input != nullptr) {
        activate(ctx, ctx->activeIndex);
    }
}

void showSpellPopup(Context* ctx, uint32_t start, uint32_t end, int x, int y) {
    if (!ctx->spellCheck || ctx->modalOpen || ctx->spellPopup != nullptr ||
        ctx->activeIndex >= ctx->document.blocks.size()) {
        return;
    }
    const std::string& text = ctx->document.blocks[ctx->activeIndex].text;
    if (start >= end || end > text.size()) {
        return;
    }
    const std::string word = text.substr(start, end - start);
    const std::vector<std::string> options = ctx->spell.suggestions(word);
    destroySpellPopup(ctx);
    // Button callbacks keep pointers into these vectors, so reserve enough for
    // five suggestions plus Add/Ignore/Close before any callback is registered.
    ctx->spellActions.reserve(16);
    ctx->spellActionData.reserve(16);

    lvgl_lock();
    const lv_coord_t screenWidth = lv_obj_get_width(lv_layer_top());
    const lv_coord_t screenHeight = lv_obj_get_height(lv_layer_top());

    ctx->spellBackdrop = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(ctx->spellBackdrop);
    lv_obj_set_size(ctx->spellBackdrop, LV_PCT(100), LV_PCT(100));
    lv_obj_set_pos(ctx->spellBackdrop, 0, 0);
    lv_obj_set_style_bg_opa(ctx->spellBackdrop, LV_OPA_TRANSP, 0);
    lv_obj_add_flag(ctx->spellBackdrop, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(ctx->spellBackdrop, [](lv_event_t* event) {
        closeSpellPopup(static_cast<Context*>(lv_event_get_user_data(event)));
    }, LV_EVENT_CLICKED, ctx);

    ctx->spellPopup = lv_obj_create(lv_layer_top());
    lv_obj_set_size(ctx->spellPopup, std::min<lv_coord_t>(360, screenWidth - 16), LV_SIZE_CONTENT);
    lv_obj_set_style_max_height(ctx->spellPopup, screenHeight - 16, 0);
    lv_obj_set_scroll_dir(ctx->spellPopup, LV_DIR_VER);
    lv_obj_set_flex_flow(ctx->spellPopup, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(ctx->spellPopup, 8, 0);
    lv_obj_set_style_pad_row(ctx->spellPopup, 4, 0);
    lv_obj_set_style_radius(ctx->spellPopup, 8, 0);
    lv_obj_set_style_bg_color(ctx->spellPopup, lv_color_hex(0x2b2b2b), 0);
    lv_obj_set_style_bg_opa(ctx->spellPopup, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(ctx->spellPopup, 1, 0);
    lv_obj_set_style_border_color(ctx->spellPopup, lv_color_hex(0x777777), 0);

    lv_obj_t* title = lv_label_create(ctx->spellPopup);
    lv_label_set_text(title, "Spelling");
    lv_obj_set_width(title, LV_PCT(100));
    lv_obj_set_style_text_color(title, lv_color_hex(0xbbbbbb), 0);

    auto addAction = [&](const char* labelText, SpellPopupAction::Kind kind, const std::string& value) {
        ctx->spellActions.push_back(SpellPopupAction { kind, start, end, value });
        const std::size_t index = ctx->spellActions.size() - 1;
        ctx->spellActionData.push_back(SpellActionData { ctx, index });
        SpellActionData* data = &ctx->spellActionData.back();
        lv_obj_t* button = lv_button_create(ctx->spellPopup);
        lv_obj_set_width(button, LV_PCT(100));
        lv_obj_t* label = lv_label_create(button);
        lv_label_set_text(label, labelText);
        lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
        lv_obj_set_width(label, LV_PCT(100));
        lv_obj_add_event_cb(button, onSpellAction, LV_EVENT_CLICKED, data);
    };
    for (const std::string& option : options) {
        addAction(option.c_str(), SpellPopupAction::Kind::Replace, option);
    }
    addAction("Add to dictionary", SpellPopupAction::Kind::Add, word);
    addAction("Ignore", SpellPopupAction::Kind::Ignore, word);
    addAction("Close", SpellPopupAction::Kind::Close, "");

    lv_obj_update_layout(ctx->spellPopup);
    const lv_coord_t width = lv_obj_get_width(ctx->spellPopup);
    const lv_coord_t height = lv_obj_get_height(ctx->spellPopup);
    x = std::max<lv_coord_t>(8, std::min<lv_coord_t>(x, screenWidth - width - 8));
    y = std::max<lv_coord_t>(8, std::min<lv_coord_t>(y, screenHeight - height - 8));
    lv_obj_set_pos(ctx->spellPopup, x, y);

    ctx->spellPopupTimer = lv_timer_create([](lv_timer_t* timer) {
        auto* context = static_cast<Context*>(lv_timer_get_user_data(timer));
        context->spellPopupTimer = nullptr;
        closeSpellPopup(context);
    }, 8000, ctx);
    lv_timer_set_repeat_count(ctx->spellPopupTimer, 1);
    ctx->modalOpen = true;
    lvgl_unlock();
}

/** Mirrors lv_textarea's press/drag/release selection on the Gfx canvas. */
void onCanvasPointer(lv_event_t* event) {
    auto* ctx = static_cast<Context*>(lv_event_get_user_data(event));
    lv_indev_t* indev = lv_event_get_indev(event);
    if (ctx == nullptr || ctx->view == nullptr || ctx->input == nullptr || indev == nullptr) {
        return;
    }
    lv_point_t point;
    lv_indev_get_point(indev, &point);
    lv_area_t coords;
    lv_obj_get_coords(ctx->canvas, &coords);
    const int x = point.x - coords.x1;
    const int y = point.y - coords.y1;

    const lv_event_code_t code = lv_event_get_code(event);
    if (code == LV_EVENT_PRESSED) {
        ctx->spellTapDragged = false;
        ctx->spellTapX = point.x;
        ctx->spellTapY = point.y;
        const std::size_t index = ctx->view->blockAtY(y);
        const uint32_t charIndex = ctx->view->cursorAtPoint(index, x, y);
        ctx->spellTapCharacter = charIndex;
        activate(ctx, index);
        ctx->selecting = true;

        // A tap or hold selects the whole word under the touch; dragging from there
        // extends the range, just like dragging in lv_textarea.
        if (ctx->activeIndex < ctx->document.blocks.size()) {
            const std::string& text = ctx->document.blocks[ctx->activeIndex].text;
            if (!text.empty()) {
                const uint32_t clamped = std::min<uint32_t>(charIndex, static_cast<uint32_t>(text.size()));
                const uint32_t start = previousWordBoundary(text, clamped);
                uint32_t end = nextWordBoundary(text, start);
                while (end > start && std::isspace(static_cast<unsigned char>(text[end - 1]))) {
                    end--;
                }
                if (end == start) {
                    end = std::min<uint32_t>(static_cast<uint32_t>(text.size()), start + 1);
                }
                ctx->selectionStart = start;
                ctx->selectionEnd = end;
                ctx->selectAnchor = start;
                lv_textarea_set_cursor_pos(ctx->input, static_cast<int32_t>(end));
                redraw(ctx);
                return;
            }
        }
        ctx->selectAnchor = charIndex;
        ctx->selectionStart = charIndex;
        ctx->selectionEnd = charIndex;
        lv_textarea_set_cursor_pos(ctx->input, static_cast<int32_t>(charIndex));
        redraw(ctx);
    } else if (code == LV_EVENT_PRESSING && ctx->selecting) {
        const uint32_t charIndex = ctx->view->cursorAtPoint(ctx->activeIndex, x, y);
        // Allow normal touch jitter; only a deliberate drag should cancel the popup.
        if (std::abs(point.x - ctx->spellTapX) + std::abs(point.y - ctx->spellTapY) > 12) {
            ctx->spellTapDragged = true;
        }
        ctx->selectionStart = std::min(ctx->selectAnchor, charIndex);
        ctx->selectionEnd = std::max(ctx->selectAnchor, charIndex);
        lv_textarea_set_cursor_pos(ctx->input, static_cast<int32_t>(charIndex));
        redraw(ctx);
    } else if ((code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) && ctx->selecting) {
        ctx->selecting = false;
        if (ctx->selectionStart == ctx->selectionEnd) {
            ctx->selectionStart = 0;
            ctx->selectionEnd = 0;
        }
        uint32_t wordStart = 0;
        uint32_t wordEnd = 0;
        if (!ctx->spellTapDragged && ctx->spellCheck &&
            ctx->view->spellRangeAt(ctx->activeIndex, ctx->spellTapCharacter, wordStart, wordEnd)) {
            lv_point_t releasePoint;
            lv_indev_get_point(indev, &releasePoint);
            showSpellPopup(ctx, wordStart, wordEnd, releasePoint.x, releasePoint.y);
        }
        redraw(ctx);
    }
}

template <FormatAction Action>
void onFormatPressed(lv_event_t* event) {
    auto* ctx = static_cast<Context*>(lv_event_get_user_data(event));
    applyFormat(ctx, Action);
}

/** Formatting lives in the title bar: a compact glyph plus a callback per action. */
template <FormatAction Action>
void addFormatAction(lv_obj_t* toolbar, const char* glyph, void* userData) {
    lvgl_toolbar_add_text_button_action(toolbar, glyph, onFormatPressed<Action>, userData);
}

void createWidgets(lv_obj_t* parent, void* userData) {
    auto* ctx = static_cast<Context*>(userData);
    ctx->root = parent;

    // Rasterize the cached system mono face on the LVGL task, where the font cache and
    // draw buffers live. Failing that, Gfx's own face is used as a fallback.
    systemfont::load();

    lv_obj_set_flex_flow(parent, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scrollable(parent, false);
    lv_obj_set_style_pad_all(parent, 0, 0);
    lv_obj_set_style_pad_row(parent, 0, 0);
    lv_obj_set_style_border_width(parent, 0, 0);

    ctx->toolbar = lvgl_toolbar_create(parent, "RoseProcessor");
    lvgl_toolbar_set_nav_action(ctx->toolbar, LVGL_ICON_SHARED_CLOSE, [](lv_event_t* event) {
        auto* context = static_cast<Context*>(lv_event_get_user_data(event));
        app_event_emit_close(context->appInstanceId);
    }, ctx);
    // Five actions fit in the title bar. Undo/Redo take the first two slots; heading
    // and list formatting moved to the overflow menu, alongside Quote/Code/Link.
    auto addIconAction = [&](const char* glyph, lv_event_cb_t callback) {
        lv_obj_t* button = lvgl_toolbar_add_text_button_action(ctx->toolbar, glyph, callback, ctx);
        lv_obj_set_style_text_font(button, lvgl_get_shared_icon_default_font(), 0);
    };
    addIconAction(LVGL_ICON_SHARED_KEYBOARD_ARROW_LEFT, [](lv_event_t* event) {
        undo(static_cast<Context*>(lv_event_get_user_data(event)));
    });
    addIconAction(LVGL_ICON_SHARED_KEYBOARD_ARROW_RIGHT, [](lv_event_t* event) {
        redo(static_cast<Context*>(lv_event_get_user_data(event)));
    });
    addFormatAction<FormatAction::Bold>(ctx->toolbar, "B", ctx);
    addFormatAction<FormatAction::Italic>(ctx->toolbar, "/I", ctx);
    lv_obj_t* menuButton = lvgl_toolbar_add_text_button_action(ctx->toolbar, LVGL_ICON_SHARED_MORE_VERT, [](lv_event_t* event) {
        showMenu(static_cast<Context*>(lv_event_get_user_data(event)));
    }, ctx);
    lv_obj_set_style_text_font(menuButton, lvgl_get_shared_icon_default_font(), 0);

    ctx->container = lv_obj_create(parent);
    lv_obj_set_width(ctx->container, LV_PCT(100));
    lv_obj_set_flex_grow(ctx->container, 1);
    lv_obj_set_style_pad_all(ctx->container, 0, 0);
    lv_obj_set_style_border_width(ctx->container, 0, 0);
    lv_obj_set_style_bg_opa(ctx->container, LV_OPA_TRANSP, 0);
    lv_obj_set_scrollable(ctx->container, false);

    ctx->canvas = lv_canvas_create(ctx->container);
    lv_obj_set_size(ctx->canvas, LV_PCT(100), LV_PCT(100));
    lv_obj_set_clickable(ctx->canvas, true);
    lv_obj_set_scrollable(ctx->canvas, false);
    lv_obj_set_style_border_width(ctx->canvas, 2, LV_STATE_FOCUSED);
    lv_obj_set_style_border_color(ctx->canvas, lv_color_hex(0x2E7D32), LV_STATE_FOCUSED);
    lv_obj_set_style_border_opa(ctx->canvas, LV_OPA_COVER, LV_STATE_FOCUSED);
    lv_obj_add_event_cb(ctx->canvas, onCanvasPointer, LV_EVENT_PRESSED, ctx);
    lv_obj_add_event_cb(ctx->canvas, onCanvasPointer, LV_EVENT_PRESSING, ctx);
    lv_obj_add_event_cb(ctx->canvas, onCanvasPointer, LV_EVENT_RELEASED, ctx);
    lv_obj_add_event_cb(ctx->canvas, onCanvasPointer, LV_EVENT_PRESS_LOST, ctx);
    // The container can be the hit target if the canvas doesn't cover it exactly.
    lv_obj_add_event_cb(ctx->container, onCanvasPointer, LV_EVENT_PRESSED, ctx);
    lv_obj_add_event_cb(ctx->container, onCanvasPointer, LV_EVENT_PRESSING, ctx);
    lv_obj_add_event_cb(ctx->container, onCanvasPointer, LV_EVENT_RELEASED, ctx);
    lv_obj_add_event_cb(ctx->container, onCanvasPointer, LV_EVENT_PRESS_LOST, ctx);

    // Invisible, focusable input sink: LVGL handles typing and the keyboard, while Gfx draws
    // the result, so raw Markdown markers are never shown.
    ctx->input = lv_textarea_create(ctx->container);
    lv_obj_set_size(ctx->input, 1, 1);
    lv_obj_set_pos(ctx->input, -20, -20);
    lv_obj_set_style_bg_opa(ctx->input, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(ctx->input, 0, 0);
    lv_obj_set_style_text_opa(ctx->input, LV_OPA_TRANSP, 0);
    lv_textarea_set_one_line(ctx->input, true);
    lv_textarea_set_max_length(ctx->input, 8192);
    lv_obj_add_event_cb(ctx->input, onInputChanged, LV_EVENT_VALUE_CHANGED, ctx);
    lv_obj_add_event_cb(ctx->input, onInputKey, LV_EVENT_KEY, ctx);
    lv_obj_add_event_cb(ctx->input, onInputReady, LV_EVENT_READY, ctx);
    lv_obj_add_event_cb(ctx->input, onInputFocused, LV_EVENT_FOCUSED, ctx);
    lv_obj_add_event_cb(ctx->input, onInputDefocused, LV_EVENT_DEFOCUSED, ctx);

    ctx->positionLabel = lv_label_create(ctx->container);
    lv_obj_add_flag(ctx->positionLabel, LV_OBJ_FLAG_FLOATING);
    lv_obj_set_align(ctx->positionLabel, LV_ALIGN_BOTTOM_RIGHT);
    lv_obj_set_x(ctx->positionLabel, -12);
    lv_obj_set_y(ctx->positionLabel, -12);
    lv_obj_set_style_text_color(ctx->positionLabel, lv_color_hex(0x8410), 0);
    lv_label_set_text(ctx->positionLabel, "Ln 1, Col 1");

    lv_obj_update_layout(parent);
    ctx->view = new CanvasView(ctx->canvas, ctx->document);
    ctx->view->resize(lv_obj_get_width(ctx->canvas), lv_obj_get_height(ctx->canvas));
    ctx->view->setPalette(ctx->backgroundColor, ctx->headingColor);
    ctx->view->setFontScale(ctx->fontScale);
    ctx->view->setLineNumbers(ctx->lineNumbers);

    updateTitle(ctx);
    activate(ctx, ctx->activeIndex);
    ctx->spellLastSignature = 0;
    ctx->spellCheckedSignature = 0;
    ctx->spellTimer = lv_timer_create(onSpellTimer, 200, ctx);
}

void destroyWidgets(void* userData) {
    auto* ctx = static_cast<Context*>(userData);
    stopCaret(ctx);
    if (ctx->spellTimer != nullptr) {
        lv_timer_delete(ctx->spellTimer);
        ctx->spellTimer = nullptr;
    }
    if (ctx->spellPopupTimer != nullptr) {
        lv_timer_delete(ctx->spellPopupTimer);
        ctx->spellPopupTimer = nullptr;
    }
    if (ctx->spellPopup != nullptr) {
        lv_obj_delete(ctx->spellPopup);
        ctx->spellPopup = nullptr;
    }
    if (ctx->spellBackdrop != nullptr) {
        lv_obj_delete(ctx->spellBackdrop);
        ctx->spellBackdrop = nullptr;
    }
    ctx->spellActions.clear();
    ctx->spellActionData.clear();
    delete ctx->view;
    ctx->view = nullptr;
    ctx->root = nullptr;
    ctx->toolbar = nullptr;
    ctx->container = nullptr;
    ctx->canvas = nullptr;
    ctx->input = nullptr;
    ctx->positionLabel = nullptr;
}

void handleMenu(Context* ctx) {
    switch (static_cast<MenuAction>(ctx->menuResult)) {
        case MenuAction::New:
            requestNew(ctx);
            break;
        case MenuAction::Open:
            requestOpen(ctx);
            break;
        case MenuAction::Save:
            if (ctx->filePath.empty()) {
                ctx->fileSaving = true;
                selectFile(ctx, true);
            } else {
                save(ctx, ctx->filePath);
            }
            break;
        case MenuAction::SaveAs:
            ctx->fileSaving = true;
            selectFile(ctx, true);
            break;
        case MenuAction::HeadingCycle:
            applyFormat(ctx, FormatAction::HeadingCycle);
            break;
        case MenuAction::ListCycle:
            applyFormat(ctx, FormatAction::ListCycle);
            break;
        case MenuAction::Quote:
            applyFormat(ctx, FormatAction::Quote);
            break;
        case MenuAction::Code:
            applyFormat(ctx, FormatAction::Code);
            break;
        case MenuAction::Link:
            applyFormat(ctx, FormatAction::Link);
            break;
        case MenuAction::SelectWord:
            selectWord(ctx);
            break;
        case MenuAction::SelectAll:
            selectAll(ctx);
            break;
        case MenuAction::Undo:
            undo(ctx);
            break;
        case MenuAction::Redo:
            redo(ctx);
            break;
        case MenuAction::Settings:
            showSettings(ctx);
            break;
        case MenuAction::About:
            showAbout(ctx);
            break;
    }
    ctx->menuResult = -1;
}

void handleFile(Context* ctx) {
    const std::string path = ctx->pickedPath;
    ctx->pickedPath.clear();
    if (path.empty()) {
        return;
    }
    if (ctx->fileSaving) {
        save(ctx, path);
    } else {
        openPath(ctx, path);
    }
}

void handleAlert(Context* ctx) {
    const bool discard = ctx->alertResult == 0;
    ctx->alertResult = -1;
    const PendingAction action = ctx->pendingAction;
    ctx->pendingAction = PendingAction::None;
    if (!discard) {
        return;
    }
    switch (action) {
        case PendingAction::New:
            requestNew(ctx);
            break;
        case PendingAction::Open:
            ctx->fileSaving = false;
            selectFile(ctx, false);
            break;
        case PendingAction::Close:
            if (ctx->shouldClose != nullptr) {
                *ctx->shouldClose = true;
            }
            break;
        case PendingAction::None:
        default:
            break;
    }
}

} // namespace

extern "C" int main(int argc, char* argv[]) {
    Context context {};
    context.appInstanceId = app_scheduler_current_app_id();

    bool shouldClose = false;
    context.shouldClose = &shouldClose;

    if (argc > 0 && argv[0] != nullptr && argv[0][0] != '\0') {
        context.filePath = argv[0];
    }


    TaskEventGroup eventGroup {};
    task_event_group_construct(&eventGroup);
    context.eventGroup = &eventGroup;
    check(task_event_group_claim_bit(&eventGroup, &context.menuBit) == ERROR_NONE);
    check(task_event_group_claim_bit(&eventGroup, &context.fileBit) == ERROR_NONE);
    check(task_event_group_claim_bit(&eventGroup, &context.alertBit) == ERROR_NONE);
    check(task_event_group_claim_bit(&eventGroup, &context.linkBit) == ERROR_NONE);
    check(task_event_group_claim_bit(&eventGroup, &context.settingsBit) == ERROR_NONE);
    check(task_event_group_claim_bit(&eventGroup, &context.fontBit) == ERROR_NONE);
    check(task_event_group_claim_bit(&eventGroup, &context.spellWordBit) == ERROR_NONE);

    AppEventSubscription subscription {};
    check(app_event_subscribe(&subscription, &eventGroup) == ERROR_NONE);

    loadSettings(&context);
    // Read the word lists on the app task. The LVGL task only ever searches memory.
    context.spell.ensureLoaded();
    if (!context.fontPath.empty()) {
        systemfont::loadFile(context.fontPath.c_str());
    }
    context.document.reset();
    if (!context.filePath.empty()) {
        std::string text;
        if (readFile(context.filePath, text)) {
            context.document.parse(text);
        } else {
            context.filePath.clear();
        }
    }

    context.window = window_manager_create_ext(context.appInstanceId, createWidgets, destroyWidgets, &context);

    while (!shouldClose) {
        uint32_t flags = 0;
        task_event_group_wait_any(&eventGroup, &flags, portMAX_DELAY);

        // The spell timer reads the document on the LVGL task. Serialize every
        // app-task mutation with it while handling menu/file/alert results.
        lvgl_lock();
        if (flags & context.menuBit) {
            handleMenu(&context);
        }
        if (flags & context.fileBit) {
            handleFile(&context);
        }
        if (flags & context.alertBit) {
            handleAlert(&context);
        }
        if (flags & context.linkBit) {
            if (!context.document.blocks.empty()) {
                pushHistory(&context);
                Block& block = context.document.blocks[context.activeIndex];
                block.link = true;
                block.url = context.linkUrl;
                context.dirty = true;
                updateTitle(&context);
                activate(&context, context.activeIndex);
            }
        }
        if (flags & context.settingsBit) {
            closeSettings(&context);
        }
        if (flags & context.spellWordBit) {
            const std::string word = context.pendingSpellWord;
            context.pendingSpellWord.clear();
            if (!word.empty()) {
                context.spell.addWord(word);
            }
        }
        if (flags & context.fontBit) {
            const std::string path = context.pickedPath;
            context.pickedPath.clear();
            if (!path.empty()) {
                systemfont::loadFile(path.c_str());
                context.fontPath = path;
                saveSettings(&context);
                redraw(&context);
            }
        }
        lvgl_unlock();

        AppEvent event {};
        while (app_event_poll(&subscription, &event) == ERROR_NONE) {
            if (event.type == APP_EVENT_CLOSE) {
                if (context.dirty && context.pendingAction == PendingAction::None) {
                    confirmDiscard(&context, PendingAction::Close);
                } else {
                    shouldClose = true;
                }
                break;
            }
        }
    }

    saveSettings(&context);
    window_manager_remove(context.window);
    check(app_event_unsubscribe(&subscription) == ERROR_NONE);
    task_event_group_release_bit(&eventGroup, context.menuBit);
    task_event_group_release_bit(&eventGroup, context.fileBit);
    task_event_group_release_bit(&eventGroup, context.alertBit);
    task_event_group_release_bit(&eventGroup, context.settingsBit);
    task_event_group_release_bit(&eventGroup, context.fontBit);
    task_event_group_release_bit(&eventGroup, context.spellWordBit);
    task_event_group_release_bit(&eventGroup, context.linkBit);
    task_event_group_destruct(&eventGroup);
    return 0;
}

} // namespace wordprocessor
