import aqr;
import std;

using namespace std::chrono_literals;

aqr::element clock_label() {
    const aqr::signal now = std::chrono::system_clock::now();
    return aqr::label([now] {
        return std::format("{:%H:%M:%S}", aqr::to_local(now()));
    })
        .with_timer(1s, [now] { now.set(std::chrono::system_clock::now()); });
}

int main(int, char**) {
    const aqr::signal show_panel = false;
    const aqr::signal at_bottom = false;
    const aqr::signal show_display = false;
    const aqr::signal error = std::string();

    const auto report = [error](const std::string& message) { error.set(message); };

    // --8<-- [start:panel]
    const auto panel = aqr::layer_surface_when(show_panel, [=] {
        const auto bar =
            aqr::row(
                aqr::label("AquariTK panel"),
                clock_label(),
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

    const aqr::signal position = aqr::point{100, 100};

    const auto on_screen_display = aqr::layer_surface_when(show_display, [=] {
        const aqr::signal grabbed = std::optional<aqr::point>();
        const auto handle =
            aqr::label("\u283f")
                .cursor([grabbed] { return grabbed() ? aqr::cursor_shape::grabbing : aqr::cursor_shape::grab; })
                .on_mouse([=](const aqr::mouse_event& event) {
                    switch (event.type) {
                    case aqr::mouse_event_type::press:
                        if (event.button != aqr::mouse_button::left) {
                            return false;
                        }

                        grabbed.set(event.position);
                        return true;
                    case aqr::mouse_event_type::move:
                        if (const auto from = aqr::untracked(grabbed)) {
                            const aqr::point at = aqr::untracked(position);
                            position.set({at.x + event.position.x - from->x, at.y + event.position.y - from->y});
                            return true;
                        }

                        return false;
                    case aqr::mouse_event_type::release:
                    case aqr::mouse_event_type::cancel:
                        grabbed.set(std::nullopt);
                        return true;
                    default:
                        return false;
                    }
                });

        // --8<-- [start:osd-surface]
        return aqr::layer_surface(aqr::row(handle, aqr::label("Volume 60%")).spacing(8))
            .layer(aqr::shell_layer::overlay)
            .anchors(aqr::layer_anchors{.top = true, .left = true})
            .margins([position] {
                return aqr::layer_margins{.top = position().y, .left = position().x};
            })
            .layer_namespace("osd")
            .on_error(report);
        // --8<-- [end:osd-surface]
    });

    const auto content =
        aqr::column()
            .spacing(12)
            .children({
                aqr::checkbox(show_panel).text("Show a panel"),
                aqr::checkbox(at_bottom).text("Put the panel at the bottom"),
                aqr::checkbox(show_display).text("Show an on-screen display, which its handle drags"),
                aqr::label([error] { return error(); }),
                panel,
                on_screen_display,
            });
    return aqr::run(aqr::window(content).title("Layer shell").size(aqr::size{480, 220}));
}
