#include "ColorMath.h"

#include <algorithm>
#include <cmath>

const SwatchDefinition ROSE_SWATCHES[ROSE_SWATCH_COUNT] = {
    {"Blue", 0x5B9BF8},
    {"Teal", 0x2CC5B4},
    {"Green", 0x4CCB7B},
    {"Amber", 0xF2B93B},
    {"Orange", 0xF38E4A},
    {"Rose", 0xF17C93},
    {"Violet", 0x9D8AF2},
    {"Slate", 0x8FA1B8},
};

namespace {

constexpr Rgb INK_DARK {16.0, 20.0, 24.0};       // #101418
constexpr Rgb INK_LIGHT {255.0, 255.0, 255.0};   // #FFFFFF

double clamp01(double value) {
    return std::max(0.0, std::min(1.0, value));
}

double hueToRgb(double p, double q, double t) {
    if (t < 0.0) t += 1.0;
    if (t > 1.0) t -= 1.0;
    if (t < 1.0 / 6.0) return p + (q - p) * 6.0 * t;
    if (t < 1.0 / 2.0) return q;
    if (t < 2.0 / 3.0) return p + (q - p) * (2.0 / 3.0 - t) * 6.0;
    return p;
}

} // namespace

Rgb rgbFromHex(uint32_t hex) {
    return {
        static_cast<double>((hex >> 16) & 0xFF),
        static_cast<double>((hex >> 8) & 0xFF),
        static_cast<double>(hex & 0xFF),
    };
}

uint32_t hexFromRgb(const Rgb& rgb) {
    const auto channel = [](double value) -> uint32_t {
        return static_cast<uint32_t>(std::lround(std::max(0.0, std::min(255.0, value))));
    };
    return (channel(rgb.r) << 16) | (channel(rgb.g) << 8) | channel(rgb.b);
}

Hsl rgbToHsl(const Rgb& rgb) {
    const double r = clamp01(rgb.r / 255.0);
    const double g = clamp01(rgb.g / 255.0);
    const double b = clamp01(rgb.b / 255.0);
    const double maximum = std::max({r, g, b});
    const double minimum = std::min({r, g, b});
    const double delta = maximum - minimum;

    Hsl hsl;
    hsl.l = (maximum + minimum) / 2.0;
    if (delta <= 1e-9) {
        hsl.h = 0.0;
        hsl.s = 0.0;
        return hsl;
    }

    hsl.s = delta / (1.0 - std::fabs(2.0 * hsl.l - 1.0));
    if (maximum == r) {
        hsl.h = 60.0 * std::fmod((g - b) / delta, 6.0);
    } else if (maximum == g) {
        hsl.h = 60.0 * (((b - r) / delta) + 2.0);
    } else {
        hsl.h = 60.0 * (((r - g) / delta) + 4.0);
    }
    if (hsl.h < 0.0) hsl.h += 360.0;
    return hsl;
}

Rgb hslToRgb(const Hsl& hsl) {
    const double h = std::fmod(std::fmod(hsl.h, 360.0) + 360.0, 360.0) / 360.0;
    const double s = clamp01(hsl.s);
    const double l = clamp01(hsl.l);
    if (s <= 1e-9) {
        const double grey = l * 255.0;
        return {grey, grey, grey};
    }
    const double q = l < 0.5 ? l * (1.0 + s) : l + s - l * s;
    const double p = 2.0 * l - q;
    return {
        hueToRgb(p, q, h + 1.0 / 3.0) * 255.0,
        hueToRgb(p, q, h) * 255.0,
        hueToRgb(p, q, h - 1.0 / 3.0) * 255.0,
    };
}

Rgb toneShift(const Rgb& base, double saturationScale, double saturationAdd, double lightnessDelta) {
    Hsl hsl = rgbToHsl(base);
    hsl.s = clamp01(hsl.s * saturationScale + saturationAdd);
    hsl.l = clamp01(hsl.l + lightnessDelta);
    return hslToRgb(hsl);
}

double relativeLuminance(const Rgb& rgb) {
    const auto linear = [](double channel) {
        const double value = clamp01(channel / 255.0);
        return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * linear(rgb.r) + 0.7152 * linear(rgb.g) + 0.0722 * linear(rgb.b);
}

double contrastRatio(const Rgb& first, const Rgb& second) {
    const double a = relativeLuminance(first);
    const double b = relativeLuminance(second);
    return (std::max(a, b) + 0.05) / (std::min(a, b) + 0.05);
}

Rgb inkForBackground(const Rgb& background) {
    return contrastRatio(background, INK_DARK) >= contrastRatio(background, INK_LIGHT) ? INK_DARK : INK_LIGHT;
}

Rgb swatchRgb(int index) {
    if (index < 0 || index >= ROSE_SWATCH_COUNT) return rgbFromHex(ROSE_SWATCHES[7].hex);
    return rgbFromHex(ROSE_SWATCHES[index].hex);
}

Rgb inkForSwatch(int index) {
    return inkForBackground(swatchRgb(index));
}
