// SPDX-License-Identifier: Apache-2.0
#include "SystemFont.h"

#include <binfont/binfont.h>
#include <lvgl/binfont.h>
#include <lvgl/fonts.h>
#include <tactility/log.h>
#include <tactility/paths.h>

#include <dirent.h>

#include <cstdio>
#include <cstring>
#include <string>

namespace systemfont {

namespace {

constexpr auto* TAG = "WordProcessorFont";
constexpr int FIRST_CHAR = 32;
constexpr int LAST_CHAR = 126;

gfx::Font gFont;
uint8_t* gAtlas = nullptr;
bool gLoaded = false;

bool findCachedMonoFont(std::string& path) {
    char dataPath[256] = {};
    if (paths_get_data_path(dataPath, sizeof(dataPath)) != ERROR_NONE) {
        LOG_W(TAG, "No data path for the font cache");
        return false;
    }
    const std::string directory = std::string(dataPath) + "/cache/fonts";
    DIR* dir = opendir(directory.c_str());
    if (dir == nullptr) {
        LOG_W(TAG, "Font cache not found");
        return false;
    }
    dirent* entry = nullptr;
    while ((entry = readdir(dir)) != nullptr) {
        const std::string name = entry->d_name;
        if (name.rfind("mono_mono_", 0) == 0 && name.size() > 4 && name.compare(name.size() - 4, 4, ".bin") == 0) {
            path = directory + "/" + name;
            closedir(dir);
            return true;
        }
    }
    closedir(dir);
    return false;
}

uint8_t* rasterize(const std::string& path, gfx::Font& out) {
    struct BinFont* bin = nullptr;
    if (binfont_open_file(path.c_str(), &bin) != ERROR_NONE || bin == nullptr) {
        LOG_W(TAG, "Can't open %s", path.c_str());
        return nullptr;
    }
    binfont_begin(bin);
    lv_font_t* lvFont = lvgl_binfont_create(bin);
    if (lvFont == nullptr) {
        LOG_W(TAG, "lvgl_binfont_create failed");
        binfont_end(bin);
        binfont_close(bin);
        return nullptr;
    }

    int cellWidth = 1;
    int advance = 1;
    for (int c = FIRST_CHAR; c <= LAST_CHAR; c++) {
        lv_font_glyph_dsc_t dsc;
        if (lv_font_get_glyph_dsc(lvFont, &dsc, c, 0)) {
            if (dsc.box_w > static_cast<uint16_t>(cellWidth)) {
                cellWidth = dsc.box_w;
            }
            const int glyphAdvance = dsc.adv_w;
            if (glyphAdvance > advance) {
                advance = glyphAdvance;
            }
        }
    }
    const int cellHeight = lvFont->line_height > 0 ? static_cast<int>(lvFont->line_height) : 16;
    const int baseLine = cellHeight - lvFont->base_line;
    const int bytesPerRow = (cellWidth + 7) / 8;
    const int glyphCount = LAST_CHAR - FIRST_CHAR + 1;

    uint8_t* atlas = new uint8_t[static_cast<size_t>(bytesPerRow) * cellHeight * glyphCount]();
    lv_draw_buf_t* drawBuffer = lv_draw_buf_create(64, 64, LV_COLOR_FORMAT_A8, 64);
    if (drawBuffer == nullptr) {
        LOG_W(TAG, "No draw buffer for glyph rasterization");
        delete[] atlas;
        lvgl_binfont_destroy(lvFont);
        binfont_end(bin);
        binfont_close(bin);
        return nullptr;
    }

    for (int c = FIRST_CHAR; c <= LAST_CHAR; c++) {
        lv_font_glyph_dsc_t dsc;
        if (!lv_font_get_glyph_dsc(lvFont, &dsc, c, 0) || dsc.box_w == 0 || dsc.box_h == 0) {
            continue;
        }
        if (lv_font_get_glyph_bitmap(&dsc, drawBuffer) == nullptr) {
            continue;
        }
        const uint8_t* bitmap = drawBuffer->data;
        const size_t stride = drawBuffer->header.stride;
        const int top = baseLine - static_cast<int>(dsc.box_h) - dsc.ofs_y;
        uint8_t* glyph = atlas + static_cast<size_t>(c - FIRST_CHAR) * bytesPerRow * cellHeight;
        for (int row = 0; row < static_cast<int>(dsc.box_h); row++) {
            const int cellRow = top + row;
            if (cellRow < 0 || cellRow >= cellHeight) {
                continue;
            }
            for (int col = 0; col < static_cast<int>(dsc.box_w); col++) {
                const int cellCol = col + dsc.ofs_x;
                if (cellCol < 0 || cellCol >= cellWidth) {
                    continue;
                }
                if (bitmap[row * stride + col] >= 128) {
                    glyph[cellRow * bytesPerRow + cellCol / 8] |= static_cast<uint8_t>(0x80U >> (cellCol & 7));
                }
            }
        }
    }

    lv_draw_buf_destroy(drawBuffer);
    lvgl_binfont_destroy(lvFont);
    binfont_end(bin);
    binfont_close(bin);

    out.glyphWidth = static_cast<uint8_t>(cellWidth);
    out.glyphHeight = static_cast<uint8_t>(cellHeight);
    out.advance = static_cast<uint8_t>(advance);
    out.lineHeight = static_cast<uint8_t>(cellHeight);
    out.firstChar = FIRST_CHAR;
    out.lastChar = LAST_CHAR;
    out.layout = gfx::FontLayout::Rows;
    out.data = atlas;
    out.glyphWidths = nullptr;
    out.advances = nullptr;
    LOG_I(TAG, "Loaded font %s: %dx%d, advance %d", path.c_str(), cellWidth, cellHeight, advance);
    return atlas;
}

} // namespace

const gfx::Font* font() {
    return gLoaded ? &gFont : &gfx::FONT_8X16;
}

const gfx::Font* load() {
    if (gLoaded) {
        return &gFont;
    }
    std::string path;
    if (!findCachedMonoFont(path)) {
        LOG_W(TAG, "Mono font not in cache, using Gfx fallback");
        return font();
    }
    return loadFile(path.c_str());
}

const gfx::Font* loadFile(const char* path) {
    if (path == nullptr || *path == '\0') {
        return font();
    }
    gfx::Font replacement {};
    uint8_t* atlas = rasterize(path, replacement);
    if (atlas == nullptr) {
        return font();
    }
    delete[] gAtlas;
    gAtlas = atlas;
    gFont = replacement;
    gLoaded = true;
    return &gFont;
}

} // namespace systemfont
