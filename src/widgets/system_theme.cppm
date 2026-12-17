export module aqr.widgets:system_theme;

import std;
import aqr.core;
import aqr.platform;
import aqr.gui;
import :theme;

namespace aqr {

/** Applies the current desktop colors, font, and text scaling to a base theme. */
export theme with_system_preferences(theme base);

/** Builds a light or dark theme according to desktop preferences and applies their overrides. */
export theme preferred_theme() {
    return with_system_preferences(system_preferences().dark() ? dark_theme() : light_theme());
}

namespace {

// WCAG defines these coefficients for relative luminance.
float luminance(color value) {
    const auto linear = [](float c) { return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f); };
    return 0.2126f * linear(value.r) + 0.7152f * linear(value.g) + 0.0722f * linear(value.b);
}

float contrast(color a, color b) {
    const float first = luminance(a);
    const float second = luminance(b);
    const auto [dark, light] = std::minmax(first, second);
    return (light + 0.05f) / (dark + 0.05f);
}

color readable_on(color fill, const theme_colors& colors) {
    return contrast(fill, colors.text) >= contrast(fill, colors.background) ? colors.text : colors.background;
}

constexpr float hover_mix = 0.25f;
constexpr float selection_mix = 0.7f;
constexpr float control_hover_mix = 0.06f;
constexpr float control_pressed_mix = 0.14f;
constexpr float track_mix = 0.2f;
constexpr float border_mix = 0.3f;
constexpr float disabled_mix = 0.4f;

void apply_palette(theme_colors& colors, const palette_colors& palette) {
    colors.background = palette.window.value_or(colors.background);
    colors.surface = palette.view.value_or(colors.surface);
    colors.text = palette.text.value_or(colors.text);
    colors.muted_text = palette.muted_text.value_or(colors.muted_text);
    colors.error = palette.error.value_or(colors.error);
    colors.selection = palette.selection.value_or(colors.selection);

    if (palette.button || palette.text) {
        colors.control = palette.button.value_or(colors.control);
        colors.control_hover = colors.control.mix(colors.text, control_hover_mix);
        colors.control_pressed = colors.control.mix(colors.text, control_pressed_mix);
    }

    if (palette.window || palette.text) {
        colors.track = colors.background.mix(colors.text, track_mix);
        colors.border = colors.background.mix(colors.text, border_mix);
        colors.disabled = colors.background.mix(colors.text, disabled_mix);
    }

    colors.border = palette.border.value_or(colors.border);

    if (palette.link) {
        colors.link = *palette.link;
        colors.link_hover = palette.link->mix(colors.text, hover_mix);
    }

    if (palette.selected_text) {
        colors.selected_text = *palette.selected_text;
    } else if (palette.selection || palette.text || palette.window) {
        colors.selected_text = readable_on(colors.selection, colors);
    }
}

}

theme with_system_preferences(theme base) {
    const auto& current = system_preferences();
    const auto palette = current.palette();
    const palette_colors active = palette ? palette->active : palette_colors{};
    auto& colors = base.colors;
    apply_palette(colors, active);

    if (const auto accent = current.accent()) {
        colors.accent = *accent;
        colors.accent_hover = accent->mix(colors.text, hover_mix);
        colors.on_accent = readable_on(*accent, colors);

        if (!active.selection) {
            colors.selection = accent->mix(colors.background, selection_mix);

            if (!active.selected_text) {
                colors.selected_text = readable_on(colors.selection, colors);
            }
        }

        if (!active.link) {
            colors.link = colors.accent;
            colors.link_hover = colors.accent_hover;
        }
    }

    if (palette && palette->inactive != palette_colors{}) {
        base.inactive_colors = colors;
        apply_palette(*base.inactive_colors, palette->inactive);
    }

    if (const auto font = current.font()) {
        base.font_family = font->family;

        if (font->size > 0) {
            base.font_size = font->size;
        }
    }

    base.font_size *= current.text_scale();
    return base;
}

}
