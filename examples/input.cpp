import aqr;
import std;

int main(int, char**) {
    using namespace aqr;
    const signal marker = point{60, 60};
    const signal grabbed = false;
    const signal<std::string> last = std::string("Move the pointer over the canvas");
    const signal hide_pointer = false;
    const signal show_tools = false;
    const signal jump = physical_key::space;
    const signal binding = false;
    const signal jumps = 0;

    auto canvas =
        draw(
            size{360, 200},
            [=](aqr::canvas& target, rect area, const theme& current) {
                target.fill_rounded_rect(area, 6, current.colors.control);
                const point at = marker();
                const color fill = grabbed() ? current.colors.accent_hover : current.colors.accent;
                target.fill_rounded_rect({area.x + at.x - 20, area.y + at.y - 20, 40, 40}, 4, fill);
            }
        )
            .on_mouse([=](const mouse_event& event, rect area) {
                const point local{event.position.x - area.x, event.position.y - area.y};
                switch (event.type) {
                case mouse_event_type::press:
                    if (event.button != mouse_button::left) {
                        return false;
                    }

                    grabbed.set(true);
                    marker.set(local);
                    last.set(std::format("Pressed at {:.0f}, {:.0f}{}", local.x, local.y, event.from_touch ? " by touch" : ""));
                    return true;
                case mouse_event_type::move:
                    if (untracked(grabbed)) {
                        marker.set(local);
                    }

                    last.set(std::format("Pointer at {:.0f}, {:.0f}", local.x, local.y));
                    return true;
                case mouse_event_type::release:
                case mouse_event_type::cancel:
                    grabbed.set(false);
                    return true;
                case mouse_event_type::leave:
                    last.set("The pointer left the canvas");
                    return false;
                default:
                    return false;
                }
            })
            .on_shortcut({.key = key::r, .modifiers = {.control = true}}, [=] { marker.set({60, 60}); })
            .tooltip("Drag the square. Ctrl+R puts it back.");

    auto arrows =
        row(button("Focus me, then use the arrows"))
            .on_key([=](const key_event& event) {
                if (event.type == key_event_type::release) {
                    return false;
                }

                const point at = untracked(marker);
                switch (event.key) {
                case key::left:
                    marker.set({at.x - 10, at.y});
                    return true;
                case key::right:
                    marker.set({at.x + 10, at.y});
                    return true;
                case key::up:
                    marker.set({at.x, at.y - 10});
                    return true;
                case key::down:
                    marker.set({at.x, at.y + 10});
                    return true;
                default:
                    return false;
                }
            });

    const auto content =
        column()
            .spacing(12)
            .children({
                canvas,
                label([=] { return last(); }),
                arrows,
                row()
                    .spacing(8)
                    .children({
                        label([=] { return std::format("Jump: {}", key_label(jump())); }),
                        button([=] { return binding() ? std::string("Press a key\u2026") : std::string("Bind"); }).on_click([=] { binding.set(true); }),
                        label([=] { return std::format("Jumped {} times", jumps()); }),
                    }),
                checkbox(hide_pointer).text("Hide the pointer over the window"),
                label("F2 opens or closes the tools window, from either window."),
                window_when(show_tools, [] {
                    return window(label("Tools. F2 closes this window too."))
                        .title("Tools")
                        .size(size{260, 80});
                }),
            })
            .on_shortcut({.key = key::f2}, [=] { show_tools.set(!untracked(show_tools)); }, shortcut_scope::application);

    const auto shown =
        window(content)
            .title("Input")
            .hide_cursor(hide_pointer)
            .on_key([=](const key_event& event) {
                if (event.type != key_event_type::press || event.code == physical_key::unidentified) {
                    return false;
                }

                if (untracked(binding)) {
                    jump.set(event.code);
                    binding.set(false);
                    return true;
                }

                if (event.code == untracked(jump)) {
                    jumps.set(untracked(jumps) + 1);
                }

                return false;
            });
    return run(shown);
}
