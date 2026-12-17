import aqr;
import std;

#include "pages.hpp"

using namespace aqr;
using namespace std::chrono_literals;

namespace {

constexpr float pi = std::numbers::pi_v<float>;

svg_document stroked_icon(std::string_view shapes) {
    const std::string text = std::format(
        R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="#000" stroke-width="2" stroke-linecap="round" stroke-linejoin="round">{}</svg>)", shapes
    );
    return svg_document::parse(text).value_or(svg_document{});
}

element icons_section() {
    const auto file = stroked_icon(R"(<path d="M6 3h8l4 4v14H6z"/><polyline points="14 3 14 7 18 7"/>)");
    const auto folder = stroked_icon(R"(<path d="M3 6h6l2 2h10v11H3z"/>)");
    const auto save = stroked_icon(R"(<path d="M5 4h11l3 3v13H5z"/><rect x="8" y="13" width="8" height="7"/>)");
    const auto cut = stroked_icon(R"(<circle cx="6" cy="18" r="3"/><circle cx="18" cy="18" r="3"/><path d="M8 16 19 4M16 16 5 4"/>)");
    const auto trash = stroked_icon(R"(<path d="M4 7h16M9 7V4h6v3M6 7l1 13h10l1-13"/>)");
    const signal log = std::string("Nothing yet");
    const signal grid = false;
    const auto command = [log](const std::string& name) { return [=] { log.set(name); }; };
    return column(
        flow(
            icon_button(file, "New").disabled(true).on_click(command("New")),
            icon_button(folder, "Open").on_click(command("Open")),
            icon_button(save, "Save").on_click(command("Save")),
            icon_button(trash, "Delete").style(button_style{.icon = {.fill = rgb(0xc03030)}}).on_click(command("Delete")),
            button("Save").icon(save).on_click(command("Save")),
            menu_button(
                "Edit",
                menu_item("Cut").icon(cut).on_click(command("Cut")),
                menu_item("Paste").on_click(command("Paste")),
                menu_separator(),
                menu_check("Show grid", grid),
                submenu("Recent", menu_item("notes.txt").icon(file).on_click(command("notes.txt"))).icon(folder)
            )
        )
            .spacing(4),
        label([=] { return std::format("Last command: {}, grid {}", log(), grid() ? "on" : "off"); })
    )
        .spacing(8);
}

path pentagram(point center, float radius) {
    path shape;

    for (int corner = 0; corner < 5; ++corner) {
        const float angle = 2 * pi * static_cast<float>(corner * 2) / 5;
        const point at{center.x + (radius * std::sin(angle)), center.y - (radius * std::cos(angle))};

        if (corner == 0) {
            shape.move_to(at);
        } else {
            shape.line_to(at);
        }
    }

    return shape.close();
}

path rect_path(rect area) {
    return path{}.move_to({area.x, area.y}).line_to({area.x + area.width, area.y}).line_to({area.x + area.width, area.y + area.height}).line_to({area.x, area.y + area.height}).close();
}

element paths_section() {
    const signal width = 16;
    const signal join = line_join::miter;
    const signal cap = line_cap::butt;
    const signal dashed = false;
    const signal turn = 0;
    const auto strokes = draw(size{320, 240}, [=](canvas& target, rect bounds, const theme& theme) {
        const auto zigzag = path{}.move_to({40, 110}).line_to({100, 40}).line_to({160, 110}).line_to({190, 50}).line_to({280, 100});
        const auto wave = path{}.move_to({40, 190}).cubic_to({100, 120}, {160, 250}, {280, 170});
        const auto thickness = static_cast<float>(width());
        const stroke_style style{
            .width = thickness,
            .cap = cap(),
            .join = join(),
            .dashes = dashed() ? std::vector{2.0f * thickness, 1.5f * thickness} : std::vector<float>{},
        };
        target.push_transform(transform{}.translate(bounds.x + 160, bounds.y + 120).rotate(static_cast<float>(turn()) * pi / 180).translate(-160, -120));

        for (const path& line : {zigzag, wave}) {
            target.stroke_path(line, style, theme.colors.accent);
            target.stroke_path(line, {.width = 1}, theme.colors.on_accent);
        }

        target.pop_transform();
    });
    const auto fills = draw(size{260, 230}, [](canvas& target, rect bounds, const theme& theme) {
        const float x = bounds.x;
        const float y = bounds.y;
        target.fill_path(pentagram({x + 65, y + 60}, 55), theme.colors.accent, fill_rule::nonzero);
        target.fill_path(pentagram({x + 195, y + 60}, 55), theme.colors.accent, fill_rule::even_odd);
        target.fill_path(rect_path({x + 10, y + 130, 110, 90}), gradient::linear({x + 10, 0}, {x + 50, 0}, {{0, rgb(0xff5f6d)}, {1, rgb(0xffc371)}}, gradient_spread::reflect));
        const auto glow = gradient::radial({x + 195, y + 175}, 45, {{0, rgb(0xffffff)}, {0.5f, theme.colors.accent}, {1, theme.colors.accent.with_alpha(0)}});
        target.fill_path(path{}.arc({x + 195, y + 175}, 45, 0, 2 * pi).close(), glow);
    });
    return row(
        column(
            row(label("Width"), slider(width, 1, 40)).spacing(8),
            radio_group(join, radio_option(line_join::miter).text("Miter"), radio_option(line_join::round).text("Round"), radio_option(line_join::bevel).text("Bevel")).horizontal(),
            radio_group(cap, radio_option(line_cap::butt).text("Butt"), radio_option(line_cap::round).text("Round"), radio_option(line_cap::square).text("Square")).horizontal(),
            checkbox(dashed).text("Dashes"),
            row(label("Turn"), slider(turn, 0, 360)).spacing(8),
            strokes
        )
            .spacing(8),
        column(label("Nonzero and even-odd fills, and gradients"), fills).spacing(8)
    )
        .spacing(16);
}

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

image checkerboard() {
    std::vector<std::uint8_t> pixels;

    for (int i = 0; i < 64; ++i) {
        const std::uint8_t value = (i % 8 + i / 8) % 2 == 0 ? 40 : 220;
        pixels.insert(pixels.end(), {value, value, value, 255});
    }

    return image::from_rgba(8, 8, std::move(pixels));
}

animated_image spinner() {
    constexpr int pixels_across = 64;
    constexpr int frame_count = 12;
    std::vector<animation_frame> frames;

    for (int frame = 0; frame < frame_count; ++frame) {
        std::vector<std::uint8_t> pixels(static_cast<std::size_t>(pixels_across) * pixels_across * 4);

        for (int dot = 0; dot < frame_count; ++dot) {
            const float angle = 2 * pi * static_cast<float>(dot) / frame_count;
            const float center_x = (pixels_across / 2.0f) + (std::cos(angle) * 22);
            const float center_y = (pixels_across / 2.0f) + (std::sin(angle) * 22);
            const auto alpha = static_cast<std::uint8_t>(255 - (((frame - dot + frame_count) % frame_count) * 18));

            for (int y = 0; y < pixels_across; ++y) {
                for (int x = 0; x < pixels_across; ++x) {
                    if (std::hypot(static_cast<float>(x) + 0.5f - center_x, static_cast<float>(y) + 0.5f - center_y) <= 5) {
                        const auto at = ((static_cast<std::size_t>(y) * pixels_across) + static_cast<std::size_t>(x)) * 4;
                        pixels[at] = 58;
                        pixels[at + 1] = 123;
                        pixels[at + 2] = 213;
                        pixels[at + 3] = alpha;
                    }
                }
            }
        }

        frames.push_back({image::from_rgba(pixels_across, pixels_across, std::move(pixels)), 80ms});
    }

    return animated_image::from_frames(std::move(frames));
}

element pictures_section() {
    constexpr std::array fits = {image_fit::contain, image_fit::cover, image_fit::fill, image_fit::none, image_fit::scale_down};
    constexpr std::array names = {"contain", "cover", "fill", "none", "scale_down"};
    const signal<std::size_t> fit = 0;
    const signal<float> frame_width = 0;
    const signal playing = true;
    const auto framed_style = [frame_width] {
        return decoration_style{.corner_radius = 12, .border_width = frame_width() == 0 ? border_width::hairline() : border_width(frame_width())};
    };
    return column(
        row(
            decorated(picture(gradient_image(320, 180)).fit([fit, fits] { return fits.at(fit()); })).size(size{240, 160}).style(framed_style),
            picture(checkerboard()).size(size{160, 160}).style(picture_style{.sampling = image_sampling::nearest}),
            picture(spinner()).playing(playing).size(size{64, 64})
        )
            .spacing(12)
            .cross_alignment(cross_alignment::center),
        row(
            button([fit, names] { return std::format("Fit: {}", names.at(fit())); })
                .icon(stroked_icon(R"(<polyline points="9 6 15 12 9 18"/>)"))
                .on_click([fit, fits] { fit.set((fit() + 1) % fits.size()); }),
            label("Border"),
            slider(frame_width, 0.0f, 6.0f).width(120),
            button([playing] { return std::string(playing() ? "Pause the spinner" : "Play the spinner"); }).on_click([playing] { playing.set(!untracked(playing)); })
        )
            .spacing(8)
            .cross_alignment(cross_alignment::center)
    )
        .spacing(12);
}

std::vector<std::filesystem::path> images_in(const std::filesystem::path& folder) {
    std::vector<std::filesystem::path> found;
    std::error_code error;

    for (const auto& entry : std::filesystem::directory_iterator(folder, error)) {
        const auto extension = entry.path().extension();

        if (extension == ".png" || extension == ".jpg" || extension == ".jpeg" || extension == ".webp" || extension == ".gif" || extension == ".svg") {
            found.push_back(entry.path());
        }
    }

    std::ranges::sort(found);
    return found;
}

template <class T>
element thumbnail(const std::filesystem::path& path, loading<T> load) {
    const auto status = [load, name = path.filename().string()] {
        const auto& result = load();

        if (!result) {
            return std::string("Loading…");
        }

        return *result ? name : result->error();
    };
    return column(
        picture(load).size(size{128, 128}).fit(image_fit::cover).style(picture_style{.corner_radius = 8, .placeholder = rgb(0xd0d0d0)}),
        label(status).overflow(text_overflow::middle_ellipsis).width(128)
    )
        .spacing(4);
}

element thumbnails_section() {
    constexpr size thumbnail_pixels{256, 256};
    const signal folder = std::filesystem::current_path();
    const signal paths = images_in(folder());
    const auto pending = std::make_shared<file_dialog>();
    const auto thumbnails = each(
        paths, [](const std::filesystem::path& path) { return path.string(); },
        [thumbnail_pixels](signal<std::filesystem::path> item) -> element {
            const auto path = untracked(item);

            if (path.extension() == ".svg") {
                return thumbnail(path, load_svg_async(path));
            }

            if (path.extension() == ".gif" || path.extension() == ".webp") {
                return thumbnail(path, load_animation_async(path, {.source_size = thumbnail_pixels}));
            }

            return thumbnail(path, load_image_async(path, {.source_size = thumbnail_pixels}));
        }
    );
    return column(
        row(
            button("Open folder").on_click([=] {
                *pending = open_folder({.folder = folder()}, [=](file_dialog_result result) {
                    if (result && !result->empty()) {
                        folder.set(result->front());
                        paths.set(images_in(result->front()));
                    }
                });
            }),
            label([folder, paths] { return std::format("{} images in {}", paths().size(), folder().string()); })
        )
            .spacing(12)
            .cross_alignment(cross_alignment::center),
        scroll_view(flow(thumbnails).spacing(12)).direction(scroll_direction::vertical).height(200)
    )
        .spacing(12);
}

element animated_values_section() {
    const signal on = false;
    const animated<color> fill = rgb(0x3a7bd5);
    const animated<float> grow = 0.f;
    const animated<size> star_size = size{48, 48};
    const auto star = svg_document::parse(
        R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24"><path d="M12 2 15 9 22 9.5 16.5 14 18.5 21 12 17 5.5 21 7.5 14 2 9.5 9 9Z" fill="#f2b230" stroke="#a06a00" stroke-width="0.6"/></svg>)"
    )
                          .value_or(svg_document{});
    return row(
        button("Toggle")
            .on_click([=] {
                on.set(!untracked(on));
                fill.animate_to(untracked(on) ? rgb(0xd53a7b) : rgb(0x3a7bd5), tween{.duration = 400ms});
                grow.animate_to(untracked(on) ? 24.f : 0.f, spring{.damping_ratio = 0.5f});
                star_size.animate_to(untracked(on) ? size{120, 120} : size{48, 48}, spring{.damping_ratio = 0.6f});
            })
            .style([=] {
                const float extra = grow();
                return button_style{
                    .padding = insets{12 + extra, 8 + (extra / 2), 12 + extra, 8 + (extra / 2)},
                    .background = fill(),
                    .hover_background = fill().brighter(0.1f),
                    .pressed_background = fill().darker(0.1f),
                };
            }),
        stack(picture(star).size([star_size] { return star_size(); })).alignment(cross_alignment::start).size(size{130, 130})
    )
        .spacing(24)
        .cross_alignment(cross_alignment::center);
}

element animated_fill_button_section() {
    const animated<float> fraction = 0.f;
    const auto fill = draw(size{160, 36}, [fraction](canvas& target, rect bounds, const theme& theme) {
        target.push_clip({bounds.x, bounds.y, bounds.width * fraction(), bounds.height});
        const float radius = std::max(0.f, theme.corner_radius - theme.border_width);
        target.fill_rounded_rect(bounds, radius, theme.colors.accent.with_alpha(0.4f));
        target.pop_clip();
    });
    const auto sample =
        button(stack(at(fill).alignment(cross_alignment::stretch), label("Toggle fill")))
            .style([] { return button_style{.padding = insets::uniform(current_theme().border_width)}; })
            .on_click([fraction] { fraction.animate_to(fraction.target() == 0.f ? 1.f : 0.f, tween{.duration = 450ms}); });
    return row(sample);
}

element layers_section() {
    const signal opacity = 1.0f;
    const signal x = 0.0f;
    const signal degrees = 0.0f;
    const signal zoom = 1.0f;
    const signal clicks = 0;
    const auto setting = [](std::string name, signal<float> value, float low, float high) {
        return row(label(std::move(name)).width(80), slider(value, low, high).width(220), label([value] { return std::format("{:.2f}", value()); }))
            .spacing(8)
            .cross_alignment(cross_alignment::center);
    };
    const auto card =
        layer(group_box("Layer", button([clicks] { return std::format("Clicked {} times", clicks()); }).on_click([clicks] { clicks += 1; })).width(200).margin(insets{.top = 40, .bottom = 40}))
            .opacity(opacity)
            .translate([x] { return point{x(), 0}; })
            .transform([degrees, zoom] { return transform{}.rotate(degrees() * pi / 180).scale(zoom()); });
    return column(
        setting("Opacity", opacity, 0, 1),
        setting("Across", x, -150, 150),
        setting("Turn", degrees, -180, 180),
        setting("Scale", zoom, 0.25f, 2),
        layout_item(card).alignment(cross_alignment::center)
    )
        .spacing(8);
}

element effects_section() {
    const signal<std::optional<int>> chosen(std::nullopt);
    const auto card = [chosen](int index) {
        const animated<float> lift = 0.f;
        const animated<float> faded = 1.f;
        return layer(group_box(std::format("Card {}", index + 1), label([chosen, index] { return chosen() == index ? "Chosen" : "Click to choose"; }))
                         .width(140)
                         .on_click([chosen, index](const mouse_event&) { chosen.set(untracked(chosen) == index ? std::nullopt : std::optional(index)); }))
            .translate([lift] { return point{0, -16 * lift()}; })
            .transform([lift] { return transform{}.scale(1 + (0.08f * lift())); })
            .opacity(faded)
            .with_effect([=] {
                const auto current = chosen();
                lift.animate_to(current == index ? 1.f : 0.f, spring{.response = 350ms, .damping_ratio = 0.7f});
                faded.animate_to(current && current != index ? 0.5f : 1.f, tween{.duration = 200ms});
            });
    };

    return row(card(0), card(1), card(2)).spacing(24).padding(insets::uniform(16));
}

element style_transitions_section() {
    const signal transition = style_transition{.how = tween{.duration = 800ms, .curve = ease_out}};
    const signal dark = false;
    const signal accent = rgb(0x2f6fed);
    const signal armed = false;
    const signal volume = 40;
    const auto motions = radio_group(
        transition,
        radio_option(style_transition{}).text("Off"),
        radio_option(style_transition{.how = tween{.duration = 150ms}}).text("Quick tween"),
        radio_option(style_transition{.how = tween{.duration = 800ms, .curve = ease_out}}).text("Slow tween"),
        radio_option(style_transition{.how = spring{}}).text("Spring")
    )
                             .horizontal();
    const auto accents = radio_group(
        accent,
        radio_option(rgb(0x2f6fed)).text("Blue"),
        radio_option(rgb(0x1a7f37)).text("Green"),
        radio_option(rgb(0x8250df)).text("Purple"),
        radio_option(rgb(0xd1580f)).text("Orange")
    )
                             .horizontal();
    const auto arm =
        button([armed] { return armed() ? std::string("Armed") : std::string("Disarmed"); })
            .style([armed] {
                const auto colors = current_theme().colors;
                return armed() ? button_style{.text = {.fill = colors.on_accent}, .background = colors.accent, .hover_background = colors.accent_hover} : button_style{};
            })
            .on_click([armed] { armed.set(!armed()); });
    const auto sample_theme = [dark, accent] {
        auto chosen = dark() ? dark_theme() : light_theme();
        chosen.colors.accent = accent();
        chosen.colors.accent_hover = accent().brighter(0.1f);
        return chosen;
    };
    const auto sample = themed(
        sample_theme,
        gallery_surface(
            column(
                label("Switch the theme or the accent color, and the controls below move to their new styles."),
                flow(arm, button("Never animates").transition(std::nullopt), checkbox(true).text("Checked"), toggle_switch(true).text("On"), slider(volume, 0, 100))
                    .spacing(12)
            )
                .spacing(12)
        )
    );
    return column(motions, flow(toggle_switch(dark).text("Dark theme"), accents).spacing(16), provide(transition, sample)).spacing(12);
}

}

element graphics_page() {
    return gallery_page({
        gallery_section("Icons", icons_section()),
        gallery_section("Paths and gradients", paths_section()),
        gallery_section("Pictures and animated images", pictures_section()),
        gallery_section("Thumbnails that load in the background", thumbnails_section()),
        gallery_section("Animated values", animated_values_section()),
        gallery_section("Animated fill button", animated_fill_button_section()),
        gallery_section("Layers and transforms", layers_section()),
        gallery_section("Effects that animate", effects_section()),
        gallery_section("Style transitions", style_transitions_section()),
    });
}
