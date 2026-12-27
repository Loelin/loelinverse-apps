#pragma once

#include <cstdint>

// Pure colour helpers for the event palette, readable ink and the tonal
// weekend surface. Kept free of LVGL so they can be tested on the host.

struct Rgb {
    double r = 0.0;
    double g = 0.0;
    double b = 0.0;
};

/** h in degrees [0, 360), s and l in [0, 1]. */
struct Hsl {
    double h = 0.0;
    double s = 0.0;
    double l = 0.0;
};

struct SwatchDefinition {
    const char* name;
    uint32_t hex;
};

constexpr int ROSE_SWATCH_COUNT = 8;
extern const SwatchDefinition ROSE_SWATCHES[ROSE_SWATCH_COUNT];

Rgb rgbFromHex(uint32_t hex);
uint32_t hexFromRgb(const Rgb& rgb);
Hsl rgbToHsl(const Rgb& rgb);
Rgb hslToRgb(const Hsl& hsl);

/** Shifts lightness and scales/adds saturation while keeping the hue. */
Rgb toneShift(const Rgb& base, double saturationScale, double saturationAdd, double lightnessDelta);

double relativeLuminance(const Rgb& rgb);
double contrastRatio(const Rgb& first, const Rgb& second);

Rgb inkForBackground(const Rgb& background);
Rgb swatchRgb(int index);
Rgb inkForSwatch(int index);
