import aqr;
import std;

using namespace std::chrono_literals;

int main(int, char**) {
    const aqr::signal open = false;

    // --8<-- [start:animated]
    const aqr::animated<float> offset = 0.0f;

    const auto toggle = aqr::button("Toggle").on_click([open, offset] {
        open.set(!open());

        const float target = open() ? 120.0f : 0.0f;
        offset.animate_to(target, aqr::spring{.damping_ratio = 0.6f});
    });

    const auto ball =
        aqr::layer(aqr::label("●"))
            .translate([offset] { return aqr::point{offset(), 0}; });
    // --8<-- [end:animated]

    // --8<-- [start:follow]
    const auto target_color = [open] {
        return open() ? aqr::rgb(0xd53a7b) : aqr::rgb(0x3a7bd5);
    };

    const auto tint = aqr::animate(target_color, aqr::tween{.duration = 400ms, .curve = aqr::ease_out});

    const auto status =
        aqr::label([open] { return open() ? "Open" : "Closed"; })
            .style([tint] { return aqr::label_style{.text = {.fill = tint()}}; });
    // --8<-- [end:follow]

    // --8<-- [start:when]
    const auto details = [](aqr::animated<float> shown) {
        return aqr::layer(aqr::label("More details slide in and fade."))
            .opacity(shown)
            .height_factor(shown);
    };

    const auto more =
        aqr::when([open] { return open(); }, details)
            .transition(aqr::tween{.duration = 200ms});
    // --8<-- [end:when]

    // --8<-- [start:style]
    const aqr::signal smooth = aqr::style_transition{.how = aqr::tween{.duration = 300ms}};

    const auto smooth_toggle = aqr::provide(smooth, toggle);
    // --8<-- [end:style]

    const auto content =
        aqr::column(
            smooth_toggle,
            ball,
            status,
            more
        )
            .spacing(12)
            .padding(aqr::insets::uniform(16));

    const auto shown =
        aqr::window(content)
            .title("Animation")
            .size(aqr::size{320, 240});
    return aqr::run(shown);
}
