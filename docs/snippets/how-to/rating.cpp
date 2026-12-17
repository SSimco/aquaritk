import aqr;
import std;

namespace ratings {

// --8<-- [start:style]
struct rating_style {
    float dot_size = 20;
    float spacing = 6;
    std::optional<aqr::color> filled;
    std::optional<aqr::color> empty{};

    bool operator==(const rating_style&) const = default;
};

rating_style resolve_style(rating_style style, const aqr::theme& source) {
    style.filled = style.filled.value_or(source.colors.accent);
    style.empty = style.empty.value_or(source.colors.track);
    return style;
}
// --8<-- [end:style]

// --8<-- [start:node-head]
class rating_node : public aqr::styled_widget_node<rating_style> {
public:
    rating_node(aqr::binding<int> value, int count) : value_(std::move(value)), count_(count) {
        add_effect([this] {
            value_();
            invalidate_paint();
            invalidate_accessibility();
        });
    }
    // --8<-- [end:node-head]

    // --8<-- [start:inspect]
    void inspect(aqr::diagnostics& into) const override {
        into.kind("rating").add("value", value_());
    }
    // --8<-- [end:inspect]

protected:
    // --8<-- [start:measure]
    aqr::axis_constraints measure_width(float) override {
        const float width = static_cast<float>(count_) * step() - style().spacing;
        return {.min = width, .preferred = width, .max = width};
    }

    aqr::axis_constraints measure_height(float, float) override {
        const float size = style().dot_size;
        return {.min = size, .preferred = size, .max = size};
    }
    // --8<-- [end:measure]

    // --8<-- [start:paint]
    void paint(aqr::canvas& target) const override {
        const auto area = content_bounds();
        const float radius = style().dot_size / 2;
        const int current = value_();

        for (int index = 0; index < count_; ++index) {
            const float x = area.x + static_cast<float>(index) * step();
            const aqr::color fill = index < current ? *style().filled : *style().empty;
            target.fill_circle({x + radius, area.y + radius}, radius, fill);
        }

        paint_focus_ring(target, area, radius);
    }
    // --8<-- [end:paint]

    // --8<-- [start:input]
    bool focusable() const override { return true; }
    aqr::cursor_shape cursor() const override {
        return disabled() ? aqr::cursor_shape::arrow : aqr::cursor_shape::pointer;
    }

    bool on_mouse(const aqr::mouse_event& event) override {
        const bool left_press =
            event.type == aqr::mouse_event_type::press &&
            event.button == aqr::mouse_button::left;

        if (disabled() || !left_press) {
            return false;
        }

        set(static_cast<int>((event.position.x - content_bounds().x) / step()) + 1);
        return true;
    }

    bool on_key(const aqr::key_event& event) override {
        if (disabled() || event.type == aqr::key_event_type::release) {
            return false;
        }

        switch (event.key) {
        case aqr::key::left:
            set(value_() - 1);
            return true;
        case aqr::key::right:
            set(value_() + 1);
            return true;
        case aqr::key::home:
            set(0);
            return true;
        case aqr::key::end:
            set(count_);
            return true;
        default:
            return false;
        }
    }
    // --8<-- [end:input]

    // --8<-- [start:accessibility]
    bool describe_accessibility(aqr::a11y::node& into) const override {
        const int current = value_();
        into.role = aqr::a11y::role::slider;
        into.value = aqr::a11y::range_value{
            .current = static_cast<double>(current),
            .min = 0,
            .max = static_cast<double>(count_),
            .step = 1,
        };
        into.value_text = std::format("{} of {}", current, count_);
        into.actions = {aqr::a11y::action::set_value, aqr::a11y::action::focus};
        return true;
    }

    bool accessibility_action(const aqr::a11y::action_request& request) override {
        if (disabled()) {
            return false;
        }

        if (request.action == aqr::a11y::action::focus) {
            focus();
            return true;
        }

        const bool set_value = request.action == aqr::a11y::action::set_value;

        if (set_value && std::isfinite(request.value)) {
            set(static_cast<int>(std::lround(request.value)));
            return true;
        }

        return false;
    }
    // --8<-- [end:accessibility]

    // --8<-- [start:set]
private:
    float step() const { return style().dot_size + style().spacing; }

    void set(int next) {
        const auto alive = keep_alive();
        value_.set(std::clamp(next, 0, count_));
    }

    aqr::binding<int> value_;
    int count_;
};
// --8<-- [end:set]

// --8<-- [start:handle]
class rating : public aqr::styled_widget<rating, rating_style> {
public:
    explicit rating(aqr::binding<int> value, int count = 5)
        : styled_widget(std::make_shared<rating_node>(std::move(value), count)) {}
};
// --8<-- [end:handle]

}

int main(int, char**) {
    // --8<-- [start:use]
    const aqr::signal stars = 3;

    const auto content =
        aqr::column(
            ratings::rating(stars).accessible_name("Rating"),
            ratings::rating(stars, 10)
                .style(ratings::rating_style{.dot_size = 12, .filled = aqr::rgb(0xe3b341)})
                .accessible_name("Rating out of 10"),
            aqr::label([stars] { return std::format("{} stars", stars()); })
        )
            .spacing(12)
            .padding(aqr::insets::uniform(16));
    // --8<-- [end:use]

    return aqr::run(aqr::window(content).title("Rating").size(aqr::size{320, 200}));
}
