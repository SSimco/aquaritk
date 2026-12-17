import aqr;
import std;

#include "pages.hpp"

using namespace aqr;
using namespace std::chrono_literals;

namespace {

element buttons_section() {
    const signal clicks = 0;
    const signal agreed = false;
    const signal wifi = true;
    const signal bluetooth = false;
    const signal airplane = false;
    return column(
        row(
            button("Click me").on_click([clicks] { clicks += 1; }),
            button("Disabled").disabled(true),
            label([clicks] { return std::format("Clicked {} times", clicks()); })
        )
            .spacing(8)
            .cross_alignment(cross_alignment::center),
        checkbox(agreed).text("I agree"),
        toggle_switch(airplane).text("Airplane mode").on_change([=](bool on) {
            if (on) {
                wifi.set(false);
                bluetooth.set(false);
            }
        }),
        column(toggle_switch(wifi).text("Wi-Fi"), toggle_switch(bluetooth).text("Bluetooth")).spacing(8).disabled([airplane] { return airplane(); }),
        toggle_switch(true).text("Large, with a slow ease-in-out").style([] {
            return toggle_switch_style{.width = 56, .height = 32, .thumb_inset = 4, .motion = tween{.duration = 600ms, .curve = ease_in_out}};
        })
    )
        .spacing(12);
}

enum class shipping {
    standard,
    express,
    overnight,
};

std::string shipping_name(shipping value) {
    switch (value) {
    case shipping::express:
        return "Express, 2 days";
    case shipping::overnight:
        return "Overnight";
    default:
        return "Standard, 5 days";
    }
}

element radio_section() {
    const signal method = shipping::standard;
    const signal in_stock = true;
    const signal size = std::string("M");
    const signal delivery = std::string("Morning");
    return column(
        radio_group(
            method,
            radio_option(shipping::standard).text(shipping_name(shipping::standard)),
            radio_option(shipping::express).text(shipping_name(shipping::express)).tooltip("Ships the next working day"),
            radio_option(shipping::overnight).text(shipping_name(shipping::overnight)).disabled([in_stock] { return !in_stock(); })
        ),
        checkbox(in_stock).text("Overnight available"),
        radio_group(size, {std::string("S"), std::string("M"), std::string("L"), std::string("XL")}).horizontal().spacing(16),
        row(label("Deliver in the"), radio_option(delivery, std::string("Morning")), label("or the"), radio_option(delivery, std::string("Evening"))).spacing(8),
        menu_button(
            "Shipping",
            menu_radio(shipping_name(shipping::standard), method, shipping::standard),
            menu_radio(shipping_name(shipping::express), method, shipping::express),
            menu_radio(shipping_name(shipping::overnight), method, shipping::overnight).disabled([in_stock] { return !in_stock(); })
        ),
        label([=] { return std::format("{}, size {}, {} delivery", shipping_name(method()), size(), delivery()); })
    )
        .spacing(12);
}

element text_fields_section() {
    const signal name = std::string();
    const signal password = std::string();
    const signal show_password = false;
    const signal draft = std::string();
    const list_model<std::string> notes;
    return column(
        text_input(name).placeholder("Your name"),
        label([name] { return name().empty() ? std::string("Hello!") : std::format("Hello, {}!", name()); }),
        password_input(password).placeholder("Password").reveal(show_password),
        checkbox(show_password).text("Show password"),
        when([] { return keyboard_locks().caps_lock; }, [] { return label("Caps Lock is on"); }),
        text_input(draft).placeholder("Add a note and press Enter").on_submit([=](const std::string& text) {
            if (!text.empty()) {
                notes.push_back(text);
                draft.set({});
            }
        }),
        column(each(notes, [](signal<std::string> note) { return label([note] { return note(); }); })).spacing(4)
    )
        .spacing(8);
}

element text_area_section() {
    const signal text = std::string("Lines wrap to the area's width. Enter starts a new line, Tab types a tab, and Ctrl+Tab moves focus.");
    return column(
        text_area(text).placeholder("Write something").style(text_area_style{.width = 360, .min_rows = 3, .max_rows = 8}),
        text_area(text).wrap(false).placeholder("The same text, without wrapping"),
        label([text] { return std::format("{} characters", text().size()); })
    )
        .spacing(8);
}

element menus_section() {
    const signal chosen = std::string("Nothing");
    const signal autosave = true;
    const signal popover_open = false;
    const auto choose = [chosen](std::string name) { return menu_item(name).on_click([=] { chosen.set(name); }); };
    return column(
        row(
            menu_button(
                "File",
                choose("New"),
                choose("Open"),
                submenu("Open recent", choose("notes.txt"), choose("todo.txt"), submenu("Older", choose("2025.txt"))),
                menu_separator(),
                menu_check("Autosave", autosave),
                menu_item("Save").shortcut(shortcut{.key = key::s, .modifiers = {.control = true}}).on_click([chosen] { chosen.set("Save"); })
            ),
            menu_button("Edit", choose("Cut"), choose("Copy"), choose("Paste"), menu_separator(), choose("Undo").disabled(true)),
            button("Popover")
                .on_click([popover_open] { popover_open.set(!popover_open()); })
                .tooltip("Opens a popover", [popover_open] { return !popover_open(); })
                .popup(popover_open, column(label("Popups take any content."), button("Close").on_click([popover_open] { popover_open.set(false); })).spacing(6).padding(insets::uniform(10)))
        )
            .spacing(4),
        label([=] { return std::format("Chosen: {}, autosave {}", chosen(), autosave() ? "on" : "off"); })
            .padding(insets::uniform(12))
            .tooltip("Right-click for a context menu")
            .context_menu(menu(choose("Inspect"), choose("Copy text")))
    )
        .spacing(8);
}

element dialogs_section() {
    const list_model<std::string> files({"Budget.ods", "Holiday photos", "Notes.txt"});
    const signal<std::size_t> chosen = 0;
    const signal draft = std::string();
    const signal show_rename = false;
    const signal show_delete = false;
    const signal show_policy = false;
    const auto name_of = [files, chosen] { return chosen() < files.size() ? files.at(chosen())() : std::string(); };
    const auto rename = [=] {
        if (!untracked(draft).empty()) {
            files.update(untracked(chosen), [&](std::string& name) { name = untracked(draft); });
        }

        show_rename.set(false);
    };

    const auto rows = each(files, [=](signal<std::string> file) {
        const auto index_of = [files, file] {
            for (const auto& [index, entry] : std::views::enumerate(files.items())) {
                if (entry.same_source(file)) {
                    return static_cast<std::size_t>(index);
                }
            }

            return std::size_t{0};
        };
        return row(
            layout_item(label([file] { return file(); })).stretch(1),
            button("Rename…").on_click([=] {
                chosen.set(index_of());
                draft.set(untracked(file));
                show_rename.set(true);
            }),
            button("Delete…").on_click([=] {
                chosen.set(index_of());
                show_delete.set(true);
            })
        )
            .spacing(8)
            .cross_alignment(cross_alignment::center);
    });
    const auto rename_dialog = dialog(show_rename, [=] {
        return window(column(
                          label([name_of] { return std::format("Rename “{}” to:", name_of()); }),
                          text_input(draft).on_submit([rename](const std::string&) { rename(); }),
                          row(button("Cancel").on_click([show_rename] { show_rename.set(false); }), button("Rename").on_click(rename)).spacing(8).alignment(main_alignment::end)
                      )
                          .spacing(12))
            .title("Rename")
            .size(size{360, 150});
    });
    const auto delete_dialog = dialog(show_delete, [=] {
        return window(column(
                          label([name_of] { return std::format("Delete “{}”? This can't be undone.", name_of()); }).wrap(),
                          row(button("Cancel").on_click([show_delete] { show_delete.set(false); }), button("Delete").on_click([=] {
                              files.erase(untracked(chosen));
                              show_delete.set(false);
                          }))
                              .spacing(8)
                              .alignment(main_alignment::end)
                      )
                          .spacing(12))
            .title("Delete")
            .size(size{360, 120});
    });
    const auto policy_dialog = dialog(show_policy, [show_policy] {
        return window(column(label("Deleted files are gone at once. Renamed files keep their contents.").wrap(), button("Close").on_click([show_policy] { show_policy.set(false); }))
                          .spacing(12))
            .title("File policy")
            .size(size{360, 120});
    });
    return column(
        column(rows).spacing(4),
        label([files] { return files.empty() ? std::string("No files left.") : std::format("{} files", files.size()); }),
        label("Read the ", link("file policy", [show_policy] { show_policy.set(true); }), ", or the guide on ", link("example.com", "https://example.com"), "."),
        rename_dialog,
        delete_dialog,
        policy_dialog
    )
        .spacing(8);
}

element tabs_section() {
    const signal<std::size_t> page = 0;
    const signal locked = true;
    const signal name = std::string("Desktop");
    const signal volume = 60;
    const signal documents = std::vector<int>{1, 2, 3};
    const signal<std::optional<int>> open_document(1);
    const signal next_document = 4;
    const auto settings = tabs(
        page,
        tab("General", [name] { return column(label("Device name"), text_input(name)).spacing(8); }),
        tab("Sound", [volume] { return column(label("Volume"), slider(volume, 0, 100)).spacing(8); }),
        tab("Advanced", [] { return label("Nothing to change here."); }).disabled([locked] { return locked(); })
    );
    const auto editor = keyed_tabs(
        open_document, documents, [](int id) { return id; },
        [](signal<int> id) { return tab(std::format("Document {}", id()), [id] { return text_area(std::format("Notes for document {}", id())); }).closable(); }
    )
                            .on_close([documents](int id) { documents.update([&](std::vector<int>& values) { std::erase(values, id); }); });
    return column(
        checkbox(locked).text("Lock advanced settings").on_change([page](bool checked) {
            if (checked && page() == 2) {
                page.set(0);
            }
        }),
        column(settings).height(140),
        button("New document").on_click([=] {
            const int id = next_document();
            next_document.set(id + 1);
            documents.update([&](std::vector<int>& values) { values.push_back(id); });
            open_document.set(id);
        }),
        column(editor).height(160)
    )
        .spacing(12);
}

}

element controls_page() {
    return gallery_page({
        gallery_section("Buttons, check boxes and switches", buttons_section()),
        gallery_section("Radio buttons", radio_section()),
        gallery_section("Text fields", text_fields_section()),
        gallery_section("Text areas", text_area_section()),
        gallery_section("Menus and popups", menus_section()),
        gallery_section("Dialogs and links", dialogs_section()),
        gallery_section("Tabs", tabs_section()),
    });
}
