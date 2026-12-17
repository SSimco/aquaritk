import aqr;
import std;

// --8<-- [start:app_id]
constexpr std::string_view app_id = "org.example.Notes";
// --8<-- [end:app_id]

// --8<-- [start:load]
std::string load_name() {
    const auto file = aqr::locate_file(aqr::standard_location::config, "settings.txt", app_id);

    if (!file) {
        return "Untitled";
    }

    std::ifstream input(*file);
    std::string name;
    std::getline(input, name);
    return name;
}
// --8<-- [end:load]

// --8<-- [start:save]
bool save_name(const std::string& name) {
    const auto directory = aqr::writable_location(aqr::standard_location::config, app_id);

    if (!directory) {
        return false;
    }

    std::error_code error;
    std::filesystem::create_directories(*directory, error);

    std::ofstream output(*directory / "settings.txt");
    output << name << '\n';
    return static_cast<bool>(output);
}
// --8<-- [end:save]

// --8<-- [start:search]
std::string template_list() {
    std::string text = "Templates found:";

    for (const auto& file : aqr::locate_files(aqr::standard_location::data, "templates/letter.txt", app_id)) {
        text += "\n" + file.string();
    }

    if (const auto beside = aqr::executable_directory()) {
        text += "\nBeside the program: " + (*beside / "templates").string();
    }

    return text;
}
// --8<-- [end:search]

int main(int, char**) {
    const aqr::signal name = load_name();
    const aqr::signal status = std::string();

    const auto save = [name, status] {
        status.set(save_name(name()) ? "Saved" : "Couldn't save the settings");
    };

    const auto content =
        aqr::column(
            aqr::text_input(name),
            aqr::button("Save").on_click(save),
            aqr::label(status),
            aqr::label(template_list()).wrap()
        )
            .spacing(8)
            .padding(aqr::insets::uniform(16));

    const auto shown =
        aqr::window(content)
            .title("Settings")
            .size(aqr::size{480, 320})
            .app_id(std::string(app_id));
    return aqr::run(shown);
}
