import aqr;
import std;

using namespace std::chrono_literals;

constexpr float pi = std::numbers::pi_v<float>;

int main(int, char**) {
    // --8<-- [start:shapes]
    const auto paint_shapes = [](aqr::canvas& target, aqr::rect bounds, const aqr::theme& theme) {
        const float x = bounds.x;
        const float y = bounds.y;

        target.fill_rounded_rect({x, y, 80, 80}, 8, theme.colors.accent);
        target.fill_circle({x + 140, y + 40}, 40, theme.colors.track);

        const auto triangle =
            aqr::path{}
                .move_to({x + 200, y + 80})
                .line_to({x + 240, y})
                .line_to({x + 280, y + 80})
                .close();
        const auto fade = aqr::gradient::linear(
            {x + 200, y},
            {x + 200, y + 80},
            {{0, aqr::rgb(0xff5f6d)}, {1, aqr::rgb(0xffc371)}}
        );
        target.fill_path(triangle, fade);
    };

    const auto shapes = aqr::draw(aqr::size{300, 100}, paint_shapes);
    // --8<-- [end:shapes]

    // --8<-- [start:reactive]
    const aqr::signal width = 8.0f;
    const aqr::signal turn = 0.0f;

    const auto paint_wave = [=](aqr::canvas& target, aqr::rect bounds, const aqr::theme& theme) {
        const float x = bounds.x;
        const float y = bounds.y;
        const aqr::point center{x + 150, y + 60};

        const auto rotation =
            aqr::transform{}
                .translate(center.x, center.y)
                .rotate(turn() * pi / 180)
                .translate(-center.x, -center.y);
        target.push_transform(rotation);

        const auto line =
            aqr::path{}
                .move_to({x + 20, y + 60})
                .cubic_to({x + 100, y}, {x + 200, y + 120}, {x + 280, y + 60});
        const aqr::stroke_style style{.width = width(), .cap = aqr::line_cap::round};
        target.stroke_path(line, style, theme.colors.accent);

        target.pop_transform();
    };

    const auto wave = aqr::draw(aqr::size{300, 120}, paint_wave);

    const auto controls =
        aqr::column(
            aqr::row(aqr::label("Width"), aqr::slider(width, 1.0f, 30.0f)).spacing(8),
            aqr::row(aqr::label("Turn"), aqr::slider(turn, 0.0f, 360.0f)).spacing(8)
        )
            .spacing(8);
    // --8<-- [end:reactive]

    // --8<-- [start:animated]
    const aqr::animated<float> fraction = 0.f;

    const auto paint_fill = [fraction](aqr::canvas& target, aqr::rect bounds, const aqr::theme& theme) {
        const aqr::color tint = theme.colors.accent.with_alpha(0.4f);
        target.push_clip({bounds.x, bounds.y, bounds.width * fraction(), bounds.height});
        target.fill_rounded_rect(bounds, theme.corner_radius, tint);
        target.pop_clip();
    };

    const auto fill = aqr::draw(aqr::size{160, 36}, paint_fill);

    const auto toggle_fill = [fraction] {
        const float next = fraction.target() == 0.f ? 1.f : 0.f;
        fraction.animate_to(next, aqr::tween{.duration = 450ms});
    };

    const auto face =
        aqr::stack(
            aqr::at(fill).alignment(aqr::cross_alignment::stretch),
            aqr::label("Toggle fill")
        );

    const auto toggle = aqr::button(face).on_click(toggle_fill);
    // --8<-- [end:animated]

    // --8<-- [start:mouse]
    const aqr::signal dot = aqr::point{40, 40};

    const auto paint_pad = [dot](aqr::canvas& target, aqr::rect bounds, const aqr::theme& theme) {
        const aqr::point center{bounds.x + dot().x, bounds.y + dot().y};
        target.fill_rounded_rect(bounds, 6, theme.colors.control);
        target.fill_circle(center, 12, theme.colors.accent);
    };

    const auto move_dot = [dot](const aqr::mouse_event& event, aqr::rect bounds) {
        const bool left_press =
            event.type == aqr::mouse_event_type::press &&
            event.button == aqr::mouse_button::left;

        if (!left_press) {
            return false;
        }

        dot.set({event.position.x - bounds.x, event.position.y - bounds.y});
        return true;
    };

    const auto pad = aqr::draw(aqr::size{300, 100}, paint_pad).on_mouse(move_dot);
    // --8<-- [end:mouse]

    const auto content =
        aqr::column(
            shapes,
            wave,
            controls,
            toggle,
            pad
        )
            .spacing(12)
            .padding(aqr::insets::uniform(16));

    const auto shown =
        aqr::window(content)
            .title("Graphics")
            .size(aqr::size{340, 560});
    return aqr::run(shown);
}
