// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "Document.h"
#include "SpellCheck.h"

#include <gfx/Canvas.h>

#include <lvgl.h>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace wordprocessor {

/**
 * Draws the document into an off-screen Gfx canvas, which is also the buffer of an LVGL
 * lv_canvas widget. LVGL still owns focus, the keyboard and all dialogs; Gfx owns the look.
 */
class CanvasView {
public:
    CanvasView(lv_obj_t* canvas, const Document& document);
    ~CanvasView();

    CanvasView(const CanvasView&) = delete;
    CanvasView& operator=(const CanvasView&) = delete;

    bool resize(int width, int height);
    /** caretVisible mirrors LVGL's blinking cursor: hidden while unfocused or mid-blink. */
    void render(std::size_t activeIndex, uint32_t cursorPos, bool caretVisible = true,
                uint32_t selectionStart = 0, uint32_t selectionEnd = 0);

    /** Maps a y coordinate inside the LVGL canvas to a block index. */
    std::size_t blockAtY(int y) const;
    /** Maps a point inside the canvas to a character index within the given block. */
    uint32_t cursorAtPoint(std::size_t index, int x, int y) const;
    /** Converts a block and character offset into a 1-based visual line and column. */
    bool lineColumn(std::size_t index, uint32_t cursor, int& line, int& column) const;
    /** Scrolls just enough to make the block fully visible. */
    void ensureVisible(std::size_t index);
    /** Scrolls the rendered document by a relative number of pixels. */
    void scrollBy(int delta);
    /** Applies colours chosen in the LVGL settings window. */
    void setPalette(uint16_t background, uint16_t heading);
    /** Sets the base text scale; bold and headings scale relative to it. */
    void setFontScale(int scale);
    /** Shows a line-number gutter on the left of the document. */
    void setLineNumbers(bool enabled);
    /** Misspelled character ranges, one list per document block. */
    void setSpellRanges(std::vector<std::vector<SpellRange>> ranges);
    /** Finds a flagged range containing the character; returns false if none. */
    bool spellRangeAt(std::size_t index, uint32_t character, uint32_t& start, uint32_t& end) const;

    int height() const { return height_; }

private:
    struct Layout {
        int y = 0;
        int height = 0;
    };
    struct LineInfo {
        int y = 0;
        int height = 0;
        int textX = 0;
        std::size_t charStart = 0;
        std::size_t charEnd = 0;
    };

    lv_obj_t* canvas_ = nullptr;
    const Document& document_;
    gfx::Canvas* buffer_ = nullptr;
    struct PixelBuffer* canvasBuffer_ = nullptr;
    int width_ = 0;
    int height_ = 0;
    int scale_ = 1;
    int boldScale_ = 2;
    int fontScale_ = 1;
    int systemFontHeight_ = 30;
    int margin_ = 8;
    int blockGap_ = 4;
    int scrollY_ = 0;
    int contentHeight_ = 0;
    bool lineNumbersOn_ = false;
    uint16_t backgroundColor_ = 0x0000;
    uint16_t headingColor_ = 0xFFE0;
    std::vector<Layout> layouts_;
    std::vector<std::vector<LineInfo>> lineLayouts_;
    std::vector<std::vector<SpellRange>> spellRanges_;

    void drawBlock(gfx::Surface& surface, std::size_t index, std::size_t activeIndex, uint32_t cursorPos, int y);
    void applyFontScale();
};

} // namespace wordprocessor
