import aqr;
import std;

aqr::element settings_tabs() {
    // --8<-- [start:tabs]
    const aqr::signal<std::size_t> page = 0;
    const aqr::signal name = std::string("Desktop");
    const aqr::signal volume = 60;

    const auto general = aqr::tab("General", [name] {
        return aqr::column(
                   aqr::label("Device name"),
                   aqr::text_input(name)
        )
            .spacing(8);
    });

    const auto sound = aqr::tab("Sound", [volume] {
        return aqr::column(
                   aqr::label("Volume"),
                   aqr::slider(volume, 0, 100)
        )
            .spacing(8);
    });

    const auto settings = aqr::tabs(page, general, sound);
    // --8<-- [end:tabs]
    return settings;
}

aqr::element document_tabs() {
    // --8<-- [start:keyed]
    const aqr::signal documents = std::vector<int>{1, 2, 3};
    const aqr::signal<std::optional<int>> open(1);

    const auto document = [](aqr::signal<int> id) {
        const auto title = std::format("Document {}", id());
        const auto notes = [id] {
            return aqr::text_area(std::format("Notes for document {}", id()));
        };
        return aqr::tab(title, notes).closable();
    };

    const auto close = [documents](int id) {
        documents.update([id](std::vector<int>& ids) {
            std::erase(ids, id);
        });
    };

    const auto editor =
        aqr::keyed_tabs(
            open,
            documents,
            [](int id) { return id; },
            document
        )
            .on_close(close);
    // --8<-- [end:keyed]
    return editor;
}

int main(int, char**) {
    // --8<-- [start:panels]
    const auto files = aqr::dock_panel("files", "Files", [](bool) {
        return aqr::element(aqr::label("project/"));
    });

    const auto output = aqr::dock_panel("output", "Output", [](bool floating) {
        const auto text = floating ? "Output in its own window" : "Output";
        return aqr::element(aqr::label(text));
    });
    // --8<-- [end:panels]

    // --8<-- [start:dock]
    aqr::dock_layout initial;
    initial.start.groups.push_back({.panels = {"files"}});
    initial.bottom.groups.push_back({.panels = {"output"}});
    const aqr::signal layout = initial;

    const auto center =
        aqr::column(
            settings_tabs(),
            document_tabs()
        )
            .spacing(12);

    const auto workspace =
        aqr::dock(center, {files, output})
            .layout(layout);
    // --8<-- [end:dock]

    // --8<-- [start:save]
    const aqr::signal saved = aqr::format_dock_layout(layout());

    const auto save = aqr::button("Save layout").on_click([layout, saved] {
        saved.set(aqr::format_dock_layout(layout()));
    });

    const auto restore = aqr::button("Restore layout").on_click([layout, saved] {
        if (const auto parsed = aqr::parse_dock_layout(saved())) {
            layout.set(*parsed);
        }
    });
    // --8<-- [end:save]

    const auto content =
        aqr::column(
            aqr::row(save, restore).spacing(8),
            workspace
        )
            .spacing(8)
            .padding(aqr::insets::uniform(12));

    const auto shown =
        aqr::window(content)
            .title("Tabs and docks")
            .size(aqr::size{800, 560});
    return aqr::run(shown);
}
