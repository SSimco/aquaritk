import aqr;
import std;

#include "pages.hpp"

using namespace aqr;

namespace {

image gradient_image(int width, int height) {
    std::vector<std::uint8_t> pixels;
    pixels.reserve(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4);

    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            pixels.insert(pixels.end(), {static_cast<std::uint8_t>(255 * x / (width - 1)), static_cast<std::uint8_t>(255 * y / (height - 1)), 160, 255});
        }
    }

    return image::from_rgba(width, height, std::move(pixels));
}

std::string listed(std::span<const std::string> values) {
    std::string result;

    for (const auto& value : values) {
        result += result.empty() ? value : ", " + value;
    }

    return result;
}

std::string with_modifiers(const key_modifiers& held, std::string action) {
    std::string prefix;

    for (const auto& [down, name] : {std::pair{held.control, "Ctrl+"}, std::pair{held.shift, "Shift+"}, std::pair{held.alt, "Alt+"}, std::pair{held.super, "Super+"}}) {
        if (down) {
            prefix += name;
        }
    }

    return prefix + action;
}

element pointer_section() {
    constexpr int columns = 4;
    constexpr int count = 12;
    const signal selected = 0;
    const signal marked = std::vector<bool>(count, false);
    const signal<std::optional<int>> hovered(std::nullopt);
    const signal last = std::string("Nothing yet");
    const auto set_mark = [marked](int index, bool value) { marked.update([=](std::vector<bool>& values) { values.at(static_cast<std::size_t>(index)) = value; }); };
    const auto is_marked = [marked](int index) { return marked().at(static_cast<std::size_t>(index)); };

    const auto tile = [=](int index) {
        const auto paint = [=](canvas& target, rect bounds, const theme& theme) {
            const auto& colors = theme.colors;
            const color fill = is_marked(index) ? colors.accent : hovered() == index ? colors.control_hover
                                                                                     : colors.control;
            target.fill_rounded_rect(bounds, theme.corner_radius, fill);

            if (selected() == index) {
                target.stroke_rounded_rect(bounds, theme.corner_radius, 3, colors.text);
            }
        };
        return draw(size{64, 48}, paint)
            .focusable()
            .accessible_role(a11y::role::button)
            .accessible_name(std::format("Tile {}", index + 1))
            .on_hover([hovered, index](bool inside) {
                if (inside) {
                    hovered.set(index);
                } else if (untracked(hovered) == index) {
                    hovered.set(std::nullopt);
                }
            })
            .on_click([=](const mouse_event& event) {
                selected.set(index);
                last.set(with_modifiers(event.modifiers, std::format("click on tile {}", index + 1)));
            })
            .on_double_click([=](const mouse_event& event) {
                set_mark(index, !untracked([=] { return is_marked(index); }));
                last.set(with_modifiers(event.modifiers, std::format("double-click on tile {}", index + 1)));
            })
            .on_activate([=] {
                selected.set(index);
                set_mark(index, !untracked([=] { return is_marked(index); }));
                last.set(std::format("Enter or Space on tile {}", index + 1));
            })
            .on_mouse([=](const mouse_event& event, rect) {
                if (event.type != mouse_event_type::press || event.button != mouse_button::right) {
                    return false;
                }

                set_mark(index, false);
                last.set(with_modifiers(event.modifiers, std::format("right-click on tile {}", index + 1)));
                return true;
            });
    };

    std::vector<element> rows;

    for (int first = 0; first < count; first += columns) {
        std::vector<element> tiles;

        for (int index = first; index < first + columns; ++index) {
            tiles.push_back(tile(index));
        }

        rows.push_back(row(std::move(tiles)).spacing(8));
    }

    const auto board = column(std::move(rows)).spacing(8).alignment(main_alignment::start).on_key([=](const key_event& event) {
        if (event.type == key_event_type::release) {
            return false;
        }

        const int at = untracked(selected);
        int next = at;

        switch (event.key) {
        case key::left:
            next = at % columns == 0 ? at : at - 1;
            break;
        case key::right:
            next = at % columns == columns - 1 ? at : at + 1;
            break;
        case key::up:
            next = at < columns ? at : at - columns;
            break;
        case key::down:
            next = at + columns < count ? at + columns : at;
            break;
        default:
            return false;
        }

        selected.set(next);
        last.set(std::format("arrow key to tile {}", next + 1));
        return true;
    });
    return column(
        label("Click a tile to select it, double-click it to mark it, and right-click it to clear the mark. Tab moves focus into the board, where the arrow keys move the selection and Enter marks the tile.")
            .wrap(),
        board,
        label([=] {
            const auto over = hovered();
            return std::format("Last: {}. Pointing at {}.", last(), over ? std::format("tile {}", *over + 1) : std::string("no tile"));
        })
    )
        .spacing(12);
}

element gestures_section() {
    const signal zoom = 1.0f;
    const signal rotation = 0.0f;
    const signal offset = point{};
    const signal zoom_at_begin = 1.0f;
    const signal last_event = std::string("No events yet");
    const auto move_by = [offset](point delta) {
        const point at = untracked(offset);
        offset.set({at.x + delta.x, at.y + delta.y});
    };
    const auto area =
        draw(
            size{360, 220},
            [=](canvas& target, rect bounds, const theme& current) {
                target.push_clip(bounds);
                target.fill_rounded_rect(bounds, current.corner_radius, current.colors.control);
                target.push_transform(
                    transform{}
                        .translate(bounds.x + (bounds.width / 2) + offset().x, bounds.y + (bounds.height / 2) + offset().y)
                        .rotate(rotation() * std::numbers::pi_v<float> / 180)
                        .scale(zoom())
                );
                target.fill_rounded_rect({-50, -50, 100, 100}, 16, current.colors.accent);
                target.draw_line({0, 20}, {0, -30}, 4, current.colors.on_accent);
                target.draw_line({-14, -16}, {0, -30}, 4, current.colors.on_accent);
                target.draw_line({14, -16}, {0, -30}, 4, current.colors.on_accent);
                target.pop_transform();
                target.pop_clip();
            }
        )
            .on_mouse([=](const mouse_event& event, rect) {
                if (event.type != mouse_event_type::scroll) {
                    return false;
                }

                move_by({-event.scroll.x, -event.scroll.y});
                last_event.set("Scroll");
                return true;
            })
            .on_pan([=](const pan_event& event) {
                move_by(event.delta);
                last_event.set(std::format("Pan with {} fingers", event.fingers));
                return true;
            })
            .on_pinch([=](const pinch_event& event) {
                if (event.phase == gesture_phase::begin) {
                    zoom_at_begin.set(untracked(zoom));
                }

                if (event.phase == gesture_phase::update) {
                    zoom.set(std::clamp(untracked(zoom_at_begin) * event.scale, 0.1f, 10.0f));
                    rotation.set(std::remainder(untracked(rotation) + event.rotation, 360.0f));
                    move_by(event.delta);
                }

                last_event.set(std::format("Pinch with {} fingers", event.fingers));
                return true;
            })
            .accessible_name("Touchpad test area");
    return column(
        label("Scroll with two fingers to move the arrow, and pinch to zoom and turn it. The compositor keeps the swipes it uses itself.").wrap(),
        area,
        row(
            button("Reset").on_click([=] {
                zoom.set(1);
                rotation.set(0);
                offset.set({});
            }),
            label([=] { return std::format("{}. Zoom {:.0f}%, turned {:.0f}°", last_event(), zoom() * 100, rotation()); })
        )
            .spacing(8)
            .cross_alignment(cross_alignment::center)
    )
        .spacing(8);
}

std::string drag_outcome(drag_result result) {
    switch (result.action) {
    case drop_action::copy:
        return "copied";
    case drop_action::move:
        return "moved";
    case drop_action::link:
        return "linked";
    default:
        return result.dropped ? "refused" : "cancelled";
    }
}

element drag_section() {
    constexpr std::string_view note_type = "application/x-aqr-example-note";
    const image gradient = gradient_image(160, 80);
    const image icon = gradient_image(64, 32);
    const signal note = std::string("A note to drag");
    const signal status = std::string("Drag the gradient or the note to another application, or drop something on the right.");
    const signal hovering = std::string();
    const signal dropped_text = std::string();
    const signal dropped_image = image{};
    const auto finished = [status](std::string what) {
        return [status, what = std::move(what)](drag_result result) { status.set(std::format("The {} was {}.", what, drag_outcome(result))); };
    };
    const auto sources = column(
        picture(gradient).size(size{160, 80}).on_drag_start([=](point) -> std::optional<drag_request> {
            return drag_request{
                .formats = {png_clipboard_format(gradient), text_clipboard_format("A gradient")},
                .icon = icon,
                .hotspot = {32, 16},
                .on_finished = finished("gradient"),
            };
        }),
        label([note] { return note(); }).padding(insets{8}).on_drag_start([=](point) -> std::optional<drag_request> {
            const auto text = note();
            const auto bytes = std::as_bytes(std::span(text));
            return drag_request{
                .formats = {text_clipboard_format(text), {.mime_type = std::string(note_type), .data = [data = std::vector(bytes.begin(), bytes.end())] { return data; }}},
                .actions = drop_action::copy | drop_action::move,
                .on_finished = finished("note"),
            };
        })
    )
                             .spacing(12);
    const auto target =
        column(
            label([hovering] { return hovering().empty() ? std::string("Drop here") : hovering(); }).wrap(),
            label([dropped_text] { return dropped_text(); }).wrap(),
            picture(dropped_image).size(size{160, 80}).style(picture_style{.placeholder = rgb(0xd0d0d0)})
        )
            .spacing(8)
            .padding(insets{12})
            .on_drop([=](const drop_event& event) -> std::optional<drop_answer> {
                const bool text = std::ranges::contains(event.mime_types, text_mime_type) || std::ranges::contains(event.mime_types, "text/plain");
                const bool png = std::ranges::contains(event.mime_types, "image/png");

                if (event.phase == drop_phase::leave) {
                    hovering.set({});
                    return std::nullopt;
                }

                if (!text && !png) {
                    hovering.set(std::format("Can't take {}", listed(event.mime_types)));
                    return std::nullopt;
                }

                if (event.phase != drop_phase::drop) {
                    hovering.set(std::format("Offers {}", listed(event.mime_types)));
                    return drop_answer{.actions = drop_action::copy | drop_action::move};
                }

                hovering.set({});

                if (png) {
                    event.request("image/png", [dropped_image](std::optional<std::vector<std::byte>> bytes) {
                        if (auto decoded = bytes ? decode_image(*bytes) : std::unexpected(std::string())) {
                            dropped_image.set(*std::move(decoded));
                        }
                    });
                } else {
                    event.request(text_mime_type, [dropped_text](std::optional<std::vector<std::byte>> bytes) {
                        if (bytes) {
                            dropped_text.set(std::string(reinterpret_cast<const char*>(bytes->data()), bytes->size()));
                        }
                    });
                }

                return drop_answer{};
            });
    return column(label([status] { return status(); }).wrap(), row(sources, target).spacing(24)).spacing(12);
}

element clipboard_section() {
    const image copied = gradient_image(240, 120);
    const signal pasted = image{};
    const signal status = std::string("Copy the gradient, or paste a screenshot or an image from a browser.");
    const signal types = std::string();
    return column(
        label([status] { return status(); }).wrap(),
        row(picture(copied).size(size{240, 120}), picture(pasted).size(size{240, 120}).style(picture_style{.placeholder = rgb(0xd0d0d0)})).spacing(12),
        flow(
            button("Copy image").on_click([copied, status] {
                set_clipboard_image(copied);
                status.set("Copied the gradient as PNG.");
            }),
            button("Copy image and text").on_click([copied, status] {
                set_clipboard({png_clipboard_format(copied), text_clipboard_format("A gradient")});
                status.set("Copied the gradient as PNG and as text.");
            }),
            button("Paste image").on_click([pasted, status] {
                request_clipboard_image([pasted, status](clipboard_result<image> result) {
                    if (!result) {
                        constexpr std::array reasons = {"The clipboard is unavailable.", "The clipboard holds no image.", "The clipboard's image couldn't be decoded."};
                        status.set(reasons.at(std::to_underlying(result.error())));
                        return;
                    }

                    status.set(std::format("Pasted a {}x{} image.", result->width(), result->height()));
                    pasted.set(*std::move(result));
                });
            }),
            button("List types").on_click([types] {
                const auto offered = clipboard_mime_types();
                types.set(offered.empty() ? std::string("The clipboard is empty.") : listed(offered));
            })
        )
            .spacing(8),
        label([types] { return types(); }).wrap()
    )
        .spacing(12);
}

const std::vector<file_choice> open_choices = {
    {.id = "encoding", .label = "Encoding", .options = {{"utf-8", "UTF-8"}, {"latin-1", "Latin-1"}}, .selected = "utf-8"},
    {.id = "read_only", .label = "Open read-only", .options = {}, .selected = "false"},
};

const std::vector<file_filter> text_files = {
    {.name = "Text files", .patterns = {"*.txt", "*.md"}, .mime_types = {}},
    {.name = "All files", .patterns = {"*"}, .mime_types = {}},
};

std::string describe(const file_dialog_result& result) {
    if (!result) {
        return result.error() == file_dialog_error::unavailable ? "No file dialog service" : "The dialog failed";
    }

    if (result->empty()) {
        return "Cancelled";
    }

    std::string paths;

    for (const auto& path : *result) {
        paths += (paths.empty() ? "" : ", ") + path.string();
    }

    if (result.filter) {
        paths += std::format(" ({})", text_files.at(*result.filter).name);
    }

    if (result.choices.size() == open_choices.size()) {
        paths += std::format(", encoding {}, read-only {}", result.choices[0], result.choices[1]);
    }

    return paths;
}

element files_section() {
    const signal status = std::string("Nothing chosen yet");
    const signal text = std::string("Some text to save");
    const signal hint = std::string("Drop files here");
    const signal saved = std::filesystem::path();
    const auto pending = std::make_shared<file_dialog>();
    const auto show = [status](file_dialog_result result) { status.set(describe(result)); };
    const auto save = [=](file_dialog_result result) {
        if (!result || result->empty()) {
            show(std::move(result));
            return;
        }

        std::ofstream file(result->front());
        file << text();

        if (file) {
            saved.set(result->front());
        }

        status.set(file ? "Saved to " + describe(result) : "Couldn't write the file");
    };
    const auto drop_zone = group_box("Drop", label([hint] { return hint(); })).on_file_drop([=](const file_drop_event& event) {
        switch (event.phase) {
        case drop_phase::enter:
        case drop_phase::move:
            hint.set(event.paths.empty() ? std::string("Release to drop") : std::format("Release to drop {} files", event.paths.size()));
            return true;
        case drop_phase::drop:
            status.set(event.paths.empty() ? std::string("Dropped nothing") : std::format("Dropped {}", event.paths.front().string()));
            break;
        case drop_phase::leave:
            break;
        }

        hint.set("Drop files here");
        return true;
    });
    return column(
        flow(
            button("Open files").on_click([=] { *pending = open_file({.filters = text_files, .choices = open_choices, .multiple = true}, show); }),
            button("Open folder").on_click([=] { *pending = open_folder({}, show); }),
            button("Save as").on_click([=] { *pending = save_file({.filters = text_files, .name = "notes.txt", .file = saved()}, save); })
        )
            .spacing(8),
        text_input(text),
        drop_zone,
        label([status] { return status(); }).wrap()
    )
        .spacing(8);
}

element notifications_section() {
    const signal status = std::string("No notification sent");
    const auto sent = std::make_shared<notification_handle>();
    const auto count = std::make_shared<int>(0);
    const auto message = [](int number) {
        const auto id = std::to_string(number);
        return notification(std::format("Message {}", number))
            .body("Sent from the AquariTK gallery.")
            .icon_name("mail-unread")
            .on_activate({.name = "gallery.read", .parameter = id})
            .action("Reply", {.name = "gallery.reply", .parameter = id})
            .action("Archive", {.name = "gallery.archive", .parameter = id});
    };

    handle_app_action("gallery.read", [status](const std::string& id) { status.set(std::format("Clicked message {}", id)); });
    handle_app_action("gallery.reply", [status](const std::string& id) { status.set(std::format("Reply to message {}", id)); });
    handle_app_action("gallery.archive", [status](const std::string& id) { status.set(std::format("Archived message {}", id)); });

    return column(
        flow(
            button("Notify").on_click([=] {
                if (auto shown = notify(message(++*count))) {
                    *sent = *shown;
                    status.set("Sent");
                } else {
                    status.set("Notifications are unavailable");
                }
            }),
            button("Update").on_click([=] { sent->update(message(*count).body("Updated in place.")); }),
            button("Close").on_click([=] { sent->close(); })
        )
            .spacing(8),
        label([status] { return status(); }).wrap()
    )
        .spacing(8);
}

}

element input_page() {
    return gallery_page({
        gallery_section("Pointer, keys and focus", pointer_section()),
        gallery_section("Touchpad gestures", gestures_section()),
        gallery_section("Drag and drop", drag_section()),
        gallery_section("Clipboard", clipboard_section()),
        gallery_section("File dialogs and dropped files", files_section()),
        gallery_section("Desktop notifications", notifications_section()),
    });
}
