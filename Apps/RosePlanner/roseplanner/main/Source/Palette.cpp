#include "Palette.h"

#include <lvgl/theme.h>

#include <algorithm>

namespace {

lv_color_t toLvgl(const Rgb& rgb) {
    const auto channel = [](double value) -> uint8_t {
        return static_cast<uint8_t>(std::max(0.0, std::min(255.0, value + 0.5)));
    };
    return lv_color_make(channel(rgb.r), channel(rgb.g), channel(rgb.b));
}

Rgb fromLvgl(lv_color_t color) {
    return {static_cast<double>(color.red), static_cast<double>(color.green), static_cast<double>(color.blue)};
}

} // namespace

lv_color_t swatchColor(int index) {
    return toLvgl(swatchRgb(index));
}

lv_color_t inkOn(lv_color_t background) {
    return toLvgl(inkForBackground(fromLvgl(background)));
}

PlannerSurfaces makePlannerSurfaces(lv_obj_t* parent) {
    LvglThemeSettings settings {};
    lvgl_theme_get_settings(&settings);

    PlannerSurfaces surfaces;
    surfaces.dark = settings.is_dark;
    surfaces.mono = settings.is_mono;
    surfaces.ink = lv_obj_get_style_text_color(parent, LV_PART_MAIN);
    surfaces.primary = settings.is_mono ? surfaces.ink : lv_theme_get_color_primary(parent);

    // Start from the window's own surface so the board follows the user's
    // theme tint instead of introducing an unrelated hue.
    const Rgb base = fromLvgl(lv_obj_get_style_bg_color(parent, LV_PART_MAIN));
    Rgb weekday;
    Rgb weekend;

    if (settings.is_mono) {
        // No hue or saturation to work with: separate weekends by lightness.
        weekday = toneShift(base, 1.0, 0.0, settings.is_dark ? 0.05 : 0.035);
        weekend = toneShift(base, 1.0, 0.0, settings.is_dark ? 0.15 : -0.07);
    } else if (settings.is_dark) {
        // Weekdays: slightly lifted and a little richer.
        weekday = toneShift(base, 1.15, 0.02, 0.055);
        // Weekends: clearly lighter, but much quieter.
        weekend = toneShift(base, 0.35, 0.0, 0.115);
    } else {
        // Weekdays: near-white, keeping a hint of the base tint.
        weekday = toneShift(base, 0.80, 0.0, 0.03);
        // Weekends: deeper, and less saturated than the weekdays.
        weekend = toneShift(base, 0.45, 0.0, -0.035);
    }

    // Day view: the night-band hours are a quieter, deeper version of the
    // weekday tone; day-band hours simply use the normal cell surface.
    const Rgb night = toneShift(weekday, 0.55, 0.0, settings.is_dark ? -0.045 : -0.06);

    // Banded columns: quiet alternate-column tone between the base surface and
    // the normal weekday/weekend tones, so stripes read without competing with
    // today/selected highlights or item bars.
    const Rgb banded = toneShift(weekday, 0.92, 0.0, settings.is_dark ? -0.025 : -0.022);
    const Rgb bandedWeekend = toneShift(weekend, 0.92, 0.0, settings.is_dark ? -0.032 : -0.028);

    surfaces.weekdayCell = toLvgl(weekday);
    surfaces.weekendCell = toLvgl(weekend);
    surfaces.bandedCell = toLvgl(banded);
    surfaces.bandedWeekendCell = toLvgl(bandedWeekend);
    surfaces.nightCell = toLvgl(night);
    return surfaces;
}
