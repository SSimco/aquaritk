export module aqr.widgets:theme;

import std;
import aqr.core;
import aqr.layout;
import aqr.text;

namespace aqr {

/** The semantic colors used by controls, surfaces, and status indicators. */
export struct theme_colors {
    color text = rgb(0x1f2328);
    color control = rgb(0xf3f4f6);
    color control_hover = rgb(0xe5e7eb);
    color control_pressed = rgb(0xd1d5db);
    color border = rgb(0xc4c8ce);
    color surface = rgb(0xffffff);
    color accent = rgb(0x2f6fed);
    color on_accent = rgb(0xffffff);
    color track = rgb(0xd5d8dd);
    color background = rgb(0xffffff);
    color accent_hover = rgb(0x2458be);
    color muted_text = rgb(0x6e7781);
    color disabled = rgb(0xa0a7af);
    color selection = rgb(0xc3d7fb);
    color error = rgb(0xcf222e);
    color selected_text = rgb(0x1f2328);
    color link = rgb(0x2f6fed);
    color link_hover = rgb(0x2458be);

    bool operator==(const theme_colors&) const = default;
};

/** Appearance defaults inherited by widgets and their subtrees. */
export struct theme {
    theme_colors colors;
    std::optional<theme_colors> inactive_colors{};
    std::string font_family = "sans-serif";
    std::string monospace_family = "monospace";
    aqr::font_weight font_weight = aqr::font_weight::normal;
    float font_size = 14;
    float corner_radius = 6;
    float border_width = 1;
    float small_corner_radius = 4;
    float caret_width = 1;
    std::chrono::milliseconds undo_group_interval{1000};
    std::size_t undo_limit = 100;
    float focus_ring_width = 2;
    float focus_ring_offset = 2;
    float scroll_line_step = 40;
    float scroll_bar_width = 10;
    float scroll_min_thumb_length = 24;
    float scroll_idle_bar_width = 4;
    aqr::size scroll_view_size = {320, 240};
    float icon_size = 16;
    std::chrono::milliseconds tooltip_delay{500};
    float tooltip_offset = 8;
};

/** Returns the built-in light theme. */
export theme light_theme() {
    return {};
}

/** Returns the theme used when no other theme is provided. */
export const theme& default_theme() {
    static const theme defaults = light_theme();
    return defaults;
}

namespace detail {

std::optional<read_only_signal<theme>>& active_theme_source() {
    thread_local std::optional<read_only_signal<theme>> source;
    return source;
}

export class theme_scope {
public:
    explicit theme_scope(read_only_signal<theme> source)
        : previous_(std::exchange(active_theme_source(), std::optional{std::move(source)})) {}

    ~theme_scope() { active_theme_source() = std::move(previous_); }

    theme_scope(const theme_scope&) = delete;
    theme_scope& operator=(const theme_scope&) = delete;

private:
    std::optional<read_only_signal<theme>> previous_;
};

read_only_signal<theme> effective_theme_source(signal<theme> source, signal<bool> active) {
    return read_only_signal<theme>([source = std::move(source), active = std::move(active)] {
        theme current = source();

        if (current.inactive_colors && !active()) {
            current.colors = *current.inactive_colors;
        }

        return current;
    });
}
}

/**
    Returns a signal with the theme that applies where a style function runs. Keep it to read that
    theme after the style function returns. Outside style evaluation, it reads `default_theme()`.
*/
export read_only_signal<theme> current_theme_signal() {
    if (const auto& source = detail::active_theme_source()) {
        return *source;
    }

    thread_local const read_only_signal<theme> defaults([]() -> const theme& { return default_theme(); });
    return defaults;
}

/**
    Returns the theme that applies where a style function runs, or `default_theme()` outside style
    evaluation. A style that calls it updates when the theme changes.
*/
export theme current_theme() {
    return current_theme_signal()();
}

/** Returns the built-in dark theme. */
export theme dark_theme() {
    return {
        .colors = {
            .text = rgb(0xf0f3f6),
            .control = rgb(0x2d333d),
            .control_hover = rgb(0x373f4b),
            .control_pressed = rgb(0x444f5e),
            .border = rgb(0x66707f),
            .surface = rgb(0x20252f),
            .accent = rgb(0x80aaff),
            .on_accent = rgb(0x101620),
            .track = rgb(0x4c5564),
            .background = rgb(0x171a21),
            .accent_hover = rgb(0xa5c2ff),
            .muted_text = rgb(0x9198a1),
            .disabled = rgb(0x5f6772),
            .selection = rgb(0x2f4f86),
            .error = rgb(0xff7b72),
            .selected_text = rgb(0xf0f3f6),
            .link = rgb(0x80aaff),
            .link_hover = rgb(0xa5c2ff),
        },
    };
}

}
