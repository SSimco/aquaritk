import aqr;
import std;

int main(int, char**) {
    const aqr::signal show_panel = false;
    const aqr::signal at_bottom = false;
    const aqr::signal show_overlay = false;
    const aqr::signal offset = 100.0f;
    const aqr::signal error = std::string();

    const auto report = [error](const std::string& message) {
        error.set(message);
    };

    // --8<-- [start:panel]
    const auto panel = aqr::layer_surface_when(show_panel, [=] {
        const auto bar =
            aqr::row(
                aqr::label("My panel"),
                aqr::button("Close").on_click([=] { show_panel.set(false); })
            )
                .spacing(12);

        const auto edges = [at_bottom] {
            return aqr::layer_anchors{
                .top = !at_bottom(),
                .bottom = at_bottom(),
                .left = true,
                .right = true,
            };
        };

        return aqr::layer_surface(bar)
            .anchors(edges)
            .auto_exclusive_zone()
            .keyboard(aqr::layer_keyboard::on_demand)
            .layer_namespace("panel")
            .padding(aqr::insets::horizontal_vertical(12, 4))
            .on_error(report);
    });
    // --8<-- [end:panel]

    // --8<-- [start:overlay]
    const auto overlay = aqr::layer_surface_when(show_overlay, [=] {
        const auto margins = [offset] {
            return aqr::layer_margins{
                .top = offset(),
                .left = offset(),
            };
        };

        return aqr::layer_surface(aqr::label("Volume 60%"))
            .layer(aqr::shell_layer::overlay)
            .anchors(aqr::layer_anchors{.top = true, .left = true})
            .margins(margins)
            .click_through(true)
            .layer_namespace("osd")
            .padding(aqr::insets::uniform(8))
            .on_error(report);
    });
    // --8<-- [end:overlay]

    const auto position =
        aqr::row(
            aqr::label("Overlay position"),
            aqr::slider(offset, 0.0f, 400.0f)
        )
            .spacing(8);

    const auto content =
        aqr::column(
            aqr::checkbox(show_panel).text("Show the panel"),
            aqr::checkbox(at_bottom).text("Put the panel at the bottom"),
            aqr::checkbox(show_overlay).text("Show the overlay"),
            position,
            aqr::label([error] { return error(); }),
            panel,
            overlay
        )
            .spacing(12)
            .padding(aqr::insets::uniform(16));

    return aqr::run(aqr::window(content).title("Layer surfaces"));
}
