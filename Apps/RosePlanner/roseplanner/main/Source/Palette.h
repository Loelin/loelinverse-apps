#pragma once

#include <lvgl.h>

#include "ColorMath.h"

/** Theme-derived colours used by the board. */
struct PlannerSurfaces {
    lv_color_t weekdayCell {};
    lv_color_t weekendCell {};
    /** Alternate-column tones used when banded columns are enabled. */
    lv_color_t bandedCell {};
    lv_color_t bandedWeekendCell {};
    /** Quieter, darker/lower-saturation tone for night rows in Day view. */
    lv_color_t nightCell {};
    lv_color_t ink {};
    lv_color_t primary {};
    bool dark = true;
    bool mono = false;
};

lv_color_t swatchColor(int index);
/** Near-black or white, whichever contrasts more with the background. */
lv_color_t inkOn(lv_color_t background);

/**
 * Weekend cells keep the weekday hue family but shift in lightness and
 * saturation: lighter and quieter in dark mode, deeper and quieter in light
 * mode. Monochrome uses lightness only.
 */
PlannerSurfaces makePlannerSurfaces(lv_obj_t* parent);
