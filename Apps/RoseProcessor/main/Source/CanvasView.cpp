// SPDX-License-Identifier: Apache-2.0
#include "CanvasView.h"
#include "SystemFont.h"

#include <gfx/Gfx.h>

#include <graphics/pixel_buffer.h>
#include <lvgl/lvgl.h>
#include <lvgl/fonts.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

namespace wordprocessor {

namespace {

constexpr uint16_t COLOR_BG = 0x0000;
constexpr uint16_t COLOR_TEXT = 0xFFFF;
constexpr uint16_t COLOR_MUTED = 0x8410;
constexpr uint16_t COLOR_ACCENT = 0x07FF;
constexpr uint16_t COLOR_HEADING = 0xFFE0;
constexpr uint16_t COLOR_LINK = 0x07E0;
constexpr uint16_t COLOR_BLOCK_BG = 0x8410;
constexpr uint16_t COLOR_GUTTER_BG = 0x294A;
constexpr uint16_t COLOR_GUTTER_TEXT = 0xAD55;
constexpr uint16_t COLOR_QUOTE_BAR = 0x6B6D;
constexpr uint16_t COLOR_SPELL = 0xF800;

struct Look {
    gfx::TextStyle style;
    const char* prefix = nullptr;
    bool quote = false;
    bool code = false;
    bool underline = false;
};

Look lookFor(const Block& block, int scale, int boldScale, uint16_t textColor, uint16_t headingColor) {
    Look look;
    look.style.foreground = textColor;
    look.style.scale = static_cast<uint8_t>(scale);
    look.style.font = systemfont::font();

    switch (block.type) {
        case BlockType::Heading1:
            // Every style uses the same selected face; headings differ only in size.
            look.style.foreground = headingColor;
            look.style.scale = static_cast<uint8_t>(std::min(boldScale + 2, 12));
            break;
        case BlockType::Heading2:
            look.style.foreground = COLOR_ACCENT;
            look.style.scale = static_cast<uint8_t>(std::min(boldScale + 1, 12));
            break;
        case BlockType::Heading3:
            look.style.foreground = headingColor;
            look.style.scale = static_cast<uint8_t>(std::min(boldScale, 12));
            break;
        case BlockType::Bullet:
            look.prefix = "- ";
            break;
        case BlockType::Numbered:
            look.prefix = "1. ";
            break;
        case BlockType::Quote:
            look.style.foreground = COLOR_MUTED;
            look.quote = true;
            break;
        case BlockType::Code:
            look.style.foreground = COLOR_ACCENT;
            look.code = true;
            break;
        case BlockType::Paragraph:
        default:
            break;
    }

    // Inline flags override the body face. Gfx's oblique style shears the glyphs,
    // giving a real italic look without a separate bitmap font.
    if (block.bold) {
        // No separate bold face: the chosen font is scaled up for emphasis.
        look.style.foreground = textColor;
        look.style.scale = static_cast<uint8_t>(std::min(boldScale, 12));
    }
    if (block.italic) {
        if (!block.bold) {
            look.style.foreground = headingColor;
        }
        look.style.oblique = true;
    }
    if (block.mono) {
        look.style.foreground = COLOR_ACCENT;
    }
    if (block.link) {
        look.style.foreground = COLOR_LINK;
        look.underline = true;
    }
    return look;
}

std::vector<std::string> wrapText(const std::string& text, const gfx::Font& font, uint8_t scale, int maxWidth) {
    std::vector<std::string> lines;
    if (maxWidth < 1) {
        maxWidth = 1;
    }
    if (text.empty()) {
        lines.push_back(std::string());
        return lines;
    }

    std::string current;
    std::size_t i = 0;
    while (i < text.size()) {
        if (text[i] == ' ') {
            i++;
            continue;
        }
        std::size_t end = text.find(' ', i);
        if (end == std::string::npos) {
            end = text.size();
        }
        std::string word = text.substr(i, end - i);
        i = end;

        const std::string candidate = current.empty() ? word : current + " " + word;
        if (gfx::measureText(candidate.c_str(), font, scale) <= maxWidth) {
            current = candidate;
            continue;
        }
        if (!current.empty()) {
            lines.push_back(current);
            current.clear();
        }
        while (gfx::measureText(word.c_str(), font, scale) > maxWidth && word.size() > 1) {
            std::size_t cut = word.size();
            while (cut > 1 && gfx::measureText(word.substr(0, cut).c_str(), font, scale) > maxWidth) {
                cut--;
            }
            lines.push_back(word.substr(0, cut));
            word = word.substr(cut);
        }
        current = word;
    }
    lines.push_back(current);
    return lines;
}

} // namespace

CanvasView::CanvasView(lv_obj_t* canvas, const Document& document) : canvas_(canvas), document_(document) {}

CanvasView::~CanvasView() {
    delete buffer_;
    pixel_buffer_free(canvasBuffer_);
}

bool CanvasView::resize(int width, int height) {
    if (width <= 0 || height <= 0) {
        return false;
    }
    if (width_ == width && height_ == height && buffer_ != nullptr) {
        return true;
    }
    delete buffer_;
    buffer_ = nullptr;
    pixel_buffer_free(canvasBuffer_);
    canvasBuffer_ = nullptr;
    width_ = width;
    height_ = height;
    // The body face is rasterized from the system font at its native pixel size, so it
    // needs scale 1. Only Gfx's bold display face is scaled up to match that height.
    systemFontHeight_ = static_cast<int>(lvgl_get_text_font_height(FONT_SIZE_DEFAULT));
    applyFontScale();
    const int unit = std::max(1, systemFontHeight_ / 14);
    margin_ = 16 * unit;
    blockGap_ = 8 * unit;
    buffer_ = new gfx::Canvas(width, height, DISPLAY_COLOR_FORMAT_RGB565);
    canvasBuffer_ = pixel_buffer_create(DISPLAY_COLOR_FORMAT_RGB565, width, height);
    if (!buffer_->valid() || canvasBuffer_ == nullptr) {
        delete buffer_;
        buffer_ = nullptr;
        pixel_buffer_free(canvasBuffer_);
        canvasBuffer_ = nullptr;
        return false;
    }
    // Like the Terminal renderer: draw off-screen, then blit into the canvas under the
    // LVGL lock so LVGL can never flush a half-drawn buffer.
    lvgl_lock();
    lv_canvas_set_buffer(canvas_, pixel_buffer_get_data(canvasBuffer_), width, height, LV_COLOR_FORMAT_RGB565);
    lv_obj_invalidate(canvas_);
    lvgl_unlock();
    return true;
}

void CanvasView::render(std::size_t activeIndex, uint32_t cursorPos, bool caretVisible,
                        uint32_t selectionStart, uint32_t selectionEnd) {
    if (buffer_ == nullptr) {
        return;
    }
    gfx::Surface& surface = buffer_->surface();
    surface.clear(backgroundColor_);
    // Keep body text and the caret legible over light backgrounds.
    const int luminance = (((backgroundColor_ >> 11) & 0x1F) * 299 +
                           ((backgroundColor_ >> 5) & 0x3F) * 587 +
                           (backgroundColor_ & 0x1F) * 114) / 1000;
    const uint16_t textColor = luminance > 12 ? 0x0000 : 0xFFFF;
    layouts_.clear();
    layouts_.reserve(document_.blocks.size());
    lineLayouts_.clear();
    lineLayouts_.reserve(document_.blocks.size());

    const int gutter = lineNumbersOn_ ? 40 * std::max(1, scale_) : 0;
    const int left = margin_ + gutter;
    const int right = width_ - margin_;
    if (lineNumbersOn_) {
        surface.fillRect(0, 0, margin_ + gutter, height_, COLOR_GUTTER_BG);
    }
    int lineNumber = 1;
    int y = margin_ - scrollY_;

    for (std::size_t i = 0; i < document_.blocks.size(); i++) {
        const Block& block = document_.blocks[i];
        const Look look = lookFor(block, scale_, boldScale_, textColor, headingColor_);
        const int prefixWidth = look.prefix != nullptr ? gfx::measureText(look.prefix, *look.style.font, look.style.scale) : 0;
        const int textWidth = std::max(1, right - left - prefixWidth);

        std::string text = block.text;
        if (block.link && !block.url.empty()) {
            text += " (" + block.url + ")";
        }
        const std::vector<std::string> lines = wrapText(text, *look.style.font, look.style.scale, textWidth);
        const int lineHeight = gfx::lineHeight(*look.style.font, look.style.scale);
        const int blockHeight = static_cast<int>(lines.size()) * lineHeight + blockGap_;

        Layout layout;
        layout.y = y;
        layout.height = blockHeight;
        layouts_.push_back(layout);
        std::vector<LineInfo> blockLines;

        if (y + blockHeight >= 0 && y < height_) {
            if (look.code || look.quote) {
                surface.fillRect(left - scale_, y - 1, right - left + 2 * scale_, blockHeight - blockGap_ + 2, COLOR_BLOCK_BG);
            }
            if (look.quote) {
                surface.fillRect(left - 2 * scale_, y, scale_, blockHeight - blockGap_, COLOR_QUOTE_BAR);
            }
            int lineY = y;
            std::size_t lineOffset = 0;
            for (std::size_t lineIndex = 0; lineIndex < lines.size(); lineIndex++) {
                if (lineY + lineHeight >= 0 && lineY < height_) {
                    if (lineNumbersOn_) {
                        char number[16];
                        snprintf(number, sizeof(number), "%d", lineNumber);
                        gfx::TextStyle numberStyle;
                        numberStyle.font = systemfont::font();
                        numberStyle.foreground = COLOR_GUTTER_TEXT;
                        numberStyle.scale = 1;
                        surface.drawText(margin_, lineY, number, numberStyle);
                    }
                    if (i == activeIndex && selectionStart < selectionEnd) {
                        const std::size_t lineEnd = lineOffset + lines[lineIndex].size();
                        const std::size_t from = std::max<std::size_t>(selectionStart, lineOffset);
                        const std::size_t to = std::min<std::size_t>(selectionEnd, lineEnd);
                        if (from < to) {
                            const std::string before = lines[lineIndex].substr(0, from - lineOffset);
                            const std::string inside = lines[lineIndex].substr(from - lineOffset, to - from);
                            const int x0 = left + prefixWidth + gfx::measureText(before.c_str(), *look.style.font, look.style.scale);
                            const int width = gfx::measureText(inside.c_str(), *look.style.font, look.style.scale);
                            const uint16_t highlight = textColor == 0xFFFF ? 0x001F : 0xFFE0;
                            surface.fillRect(x0 - 1, lineY, width + 2, lineHeight, highlight);
                        }
                    }
                    surface.drawText(left + prefixWidth, lineY, lines[lineIndex].c_str(), look.style);
                    if (look.underline) {
                        const int width = gfx::measureText(lines[lineIndex].c_str(), *look.style.font, look.style.scale);
                        surface.hline(left + prefixWidth, lineY + lineHeight - 1, width, COLOR_LINK);
                    }
                    if (i < spellRanges_.size()) {
                        const std::size_t lineStart = lineOffset;
                        const std::size_t lineEnd = lineStart + lines[lineIndex].size();
                        const int baseline = lineY + lineHeight - 1;
                        for (const SpellRange& range : spellRanges_[i]) {
                            const uint32_t from = std::max<uint32_t>(range.start, static_cast<uint32_t>(lineStart));
                            const uint32_t to = std::min<uint32_t>(range.end, static_cast<uint32_t>(lineEnd));
                            if (from >= to) {
                                continue;
                            }
                            const std::string before = lines[lineIndex].substr(0, from - lineStart);
                            const std::string inside = lines[lineIndex].substr(from - lineStart, to - from);
                            const int x0 = left + prefixWidth +
                                           gfx::measureText(before.c_str(), *look.style.font, look.style.scale);
                            const int x1 = x0 + gfx::measureText(inside.c_str(), *look.style.font, look.style.scale);
                            for (int x = x0; x < x1; x += 4) {
                                const int middle = std::min(x + 2, x1);
                                const int end = std::min(x + 4, x1);
                                surface.line(x, baseline, middle, baseline - 1, COLOR_SPELL);
                                surface.line(middle, baseline - 1, end, baseline, COLOR_SPELL);
                            }
                        }
                    }
                }
                LineInfo info;
                info.y = lineY;
                info.height = lineHeight;
                info.textX = left + prefixWidth;
                info.charStart = lineOffset;
                info.charEnd = lineOffset + lines[lineIndex].size();
                blockLines.push_back(info);
                lineNumber++;
                lineY += lineHeight;
                lineOffset += lines[lineIndex].size() + 1;
            }
            lineLayouts_.push_back(std::move(blockLines));
            if (look.prefix != nullptr) {
                surface.drawText(left, y, look.prefix, look.style);
            }

            if (i == activeIndex && caretVisible) {
                std::size_t consumed = 0;
                int caretY = y;
                for (std::size_t lineIndex = 0; lineIndex < lines.size(); lineIndex++) {
                    if (cursorPos <= consumed + lines[lineIndex].size()) {
                        const std::string before = lines[lineIndex].substr(0, cursorPos - consumed);
                        const int caretX = left + prefixWidth + gfx::measureText(before.c_str(), *look.style.font, look.style.scale);
                        surface.fillRect(caretX, caretY, std::max(2, scale_), lineHeight, textColor);
                        break;
                    }
                    consumed += lines[lineIndex].size() + 1;
                    caretY += lineHeight;
                }
            }
        }
        y += blockHeight;
    }
    contentHeight_ = std::max(height_, y + scrollY_ + margin_);

    if (canvasBuffer_ != nullptr) {
        lvgl_lock();
        pixel_buffer_blit(
            canvasBuffer_, 0, 0,
            buffer_->buffer(), 0, 0,
            width_, height_,
            PIXEL_BUFFER_CONVERSION_EXACT_BLACK
        );
        lv_obj_invalidate(canvas_);
        lvgl_unlock();
    }
}

uint32_t CanvasView::cursorAtPoint(std::size_t index, int x, int y) const {
    if (index >= lineLayouts_.size() || index >= document_.blocks.size() || lineLayouts_[index].empty()) {
        return 0;
    }
    const std::vector<LineInfo>& lines = lineLayouts_[index];
    std::size_t lineIndex = 0;
    for (; lineIndex + 1 < lines.size(); lineIndex++) {
        if (y < lines[lineIndex].y + lines[lineIndex].height) {
            break;
        }
    }
    const LineInfo& line = lines[lineIndex];
    const Block& block = document_.blocks[index];
    const Look look = lookFor(block, scale_, boldScale_, 0xFFFF, headingColor_);
    const std::string text = block.text;
    const std::size_t count = std::min<std::size_t>(line.charEnd, text.size()) - std::min<std::size_t>(line.charStart, text.size());
    uint32_t best = static_cast<uint32_t>(line.charStart);
    int bestDistance = std::abs(x - line.textX);
    for (std::size_t offset = 1; offset <= count; offset++) {
        const std::string prefix = text.substr(line.charStart, offset);
        const int px = line.textX + gfx::measureText(prefix.c_str(), *look.style.font, look.style.scale);
        const int distance = std::abs(x - px);
        if (distance < bestDistance) {
            bestDistance = distance;
            best = static_cast<uint32_t>(line.charStart + offset);
        }
    }
    return best;
}

bool CanvasView::lineColumn(std::size_t index, uint32_t cursor, int& line, int& column) const {
    if (index >= lineLayouts_.size() || lineLayouts_[index].empty()) {
        return false;
    }
    int before = 0;
    for (std::size_t b = 0; b < index; b++) {
        before += static_cast<int>(lineLayouts_[b].size());
    }
    const std::vector<LineInfo>& lines = lineLayouts_[index];
    std::size_t i = 0;
    for (; i + 1 < lines.size(); i++) {
        if (cursor < lines[i].charEnd) {
            break;
        }
    }
    line = before + static_cast<int>(i) + 1;
    column = static_cast<int>(cursor) - static_cast<int>(lines[i].charStart) + 1;
    if (column < 1) {
        column = 1;
    }
    return true;
}

std::size_t CanvasView::blockAtY(int y) const {
    if (layouts_.empty()) {
        return 0;
    }
    for (std::size_t i = 0; i < layouts_.size(); i++) {
        if (y >= layouts_[i].y && y < layouts_[i].y + layouts_[i].height) {
            return i;
        }
    }
    return y < layouts_[0].y ? 0 : layouts_.size() - 1;
}

void CanvasView::ensureVisible(std::size_t index) {
    if (index >= layouts_.size()) {
        return;
    }
    const Layout& layout = layouts_[index];
    int top = layout.y + scrollY_;
    int bottom = top + layout.height;
    if (top < margin_) {
        scrollY_ -= margin_ - top;
    } else if (bottom > height_ - margin_) {
        scrollY_ += bottom - (height_ - margin_);
    }
    if (scrollY_ < 0) {
        scrollY_ = 0;
    }
}

void CanvasView::setLineNumbers(bool enabled) {
    lineNumbersOn_ = enabled;
}

void CanvasView::setSpellRanges(std::vector<std::vector<SpellRange>> ranges) {
    spellRanges_ = std::move(ranges);
}

bool CanvasView::spellRangeAt(std::size_t index, uint32_t character, uint32_t& start, uint32_t& end) const {
    if (index >= spellRanges_.size()) {
        return false;
    }
    for (const SpellRange& range : spellRanges_[index]) {
        if (character >= range.start && character <= range.end) {
            start = range.start;
            end = range.end;
            return true;
        }
    }
    return false;
}

void CanvasView::scrollBy(int delta) {
    int next = scrollY_ + delta;
    const int maximum = std::max(0, contentHeight_ - height_);
    if (next < 0) {
        next = 0;
    }
    if (next > maximum) {
        next = maximum;
    }
    if (next != scrollY_) {
        scrollY_ = next;
    }
}

void CanvasView::setPalette(uint16_t background, uint16_t heading) {
    backgroundColor_ = background;
    headingColor_ = heading;
}

void CanvasView::applyFontScale() {
    // Match the system Appearance text size at scale 1. Bold and headings keep a
    // fixed ratio to the base so changing the text size scales the whole document.
    scale_ = std::max(1, std::min(fontScale_, 3));
    const int boldRatio = std::max(1, (systemFontHeight_ + 6) / 12);
    boldScale_ = std::max(1, std::min(12, scale_ * boldRatio));
}

void CanvasView::setFontScale(int scale) {
    fontScale_ = std::max(1, std::min(scale, 3));
    applyFontScale();
}

} // namespace wordprocessor
