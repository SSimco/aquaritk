#pragma once

import aqr.widgets;

void mouse(aqr::detail::mouse_dispatcher& input, const aqr::element& root, aqr::mouse_event_type type, aqr::point position, aqr::mouse_button button = aqr::mouse_button::none);
void click_at(aqr::detail::mouse_dispatcher& input, const aqr::element& root, aqr::point position, aqr::mouse_button button = aqr::mouse_button::left);
void expect_background(const aqr::text_button& button, aqr::glyph_atlas& atlas, aqr::color expected);
void expect_widget_color(const aqr::element& widget, aqr::glyph_atlas& atlas, std::size_t index, aqr::color expected);
bool same_color(aqr::color left, aqr::color right);
void paint_isolated_widget(const aqr::element& widget, const aqr::signal<aqr::theme>& source, aqr::glyph_atlas& atlas);

/** Sets the application's locale for one test, and restores the previous one when destroyed. */
class scoped_locale {
public:
    explicit scoped_locale(aqr::locale conventions) : previous_(aqr::untracked(aqr::current_locale)) { aqr::set_locale(std::move(conventions)); }
    scoped_locale(const scoped_locale&) = delete;
    scoped_locale& operator=(const scoped_locale&) = delete;
    ~scoped_locale() { aqr::set_locale(previous_); }

private:
    aqr::locale previous_;
};

struct measured_node : aqr::detail::node {
    int measures = 0;
    float last_scale = 0;

    void inspect(aqr::diagnostics& into) const override { into.kind("measured"); }
    aqr::size natural_size(float scale) override {
        ++measures;
        last_scale = scale;
        return {10, 10};
    }
    void paint(aqr::canvas&) const override {}
};

inline std::shared_ptr<aqr::detail::node> node_of(const aqr::element& value) {
    return aqr::detail::element_access::node_of(value);
}

inline std::shared_ptr<aqr::detail::node> focused_in(const aqr::element& root) {
    return aqr::detail::element_access::updates(root)->focused.lock();
}

inline bool press(const aqr::element& root, aqr::key value, aqr::key_modifiers modifiers = {}) {
    return aqr::detail::dispatch_key(root, {.type = aqr::key_event_type::press, .key = value, .modifiers = modifiers, .text = {}});
}

inline std::vector<int> numbers(int count) {
    return std::views::iota(0, count) | std::ranges::to<std::vector>();
}

inline bool same_rect(aqr::rect left, aqr::rect right) {
    return left.x == right.x && left.y == right.y && left.width == right.width && left.height == right.height;
}
