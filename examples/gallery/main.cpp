import aqr;
import aqr.inspect;
import std;

#include "pages.hpp"

namespace {

struct page {
    std::string_view name;
    std::function<aqr::element()> make;
};

aqr::element sidebar(const std::vector<page>& pages, aqr::signal<std::size_t> selected) {
    std::vector<aqr::element> items;

    for (std::size_t index = 0; index < pages.size(); ++index) {
        items.emplace_back(
            aqr::button(std::string(pages[index].name))
                .style([selected, index] {
                    const auto colors = aqr::current_theme().colors;
                    return selected() == index ? aqr::button_style{.text = {.fill = colors.on_accent}, .background = colors.accent, .hover_background = colors.accent_hover}
                                               : aqr::button_style{};
                })
                .on_click([selected, index] { selected.set(index); })
        );
    }

    return aqr::scroll_view(aqr::column(std::move(items)).spacing(4).padding(aqr::insets::uniform(8)));
}

}

int main(int, char**) {
    const aqr::signal preset = theme_preset::standard;
    const aqr::signal dark = false;
    const aqr::signal<std::size_t> selected = 0;
    const aqr::signal<float> sidebar_width = 200;
    const std::vector<page> pages = {
        {"State", state_page},
        {"Layout", layout_page},
        {"Collections", collections_page},
        {"Controls", controls_page},
        {"Text", text_page},
        {"Graphics and animation", graphics_page},
        {"Theming", [preset, dark] { return theming_page(preset, dark); }},
        {"Input and data", input_page},
    };

    std::vector<aqr::element> built;

    for (const auto& entry : pages) {
        built.push_back(entry.make());
    }

    const auto shown_page = aqr::column(aqr::layout_item(aqr::dynamic(selected, [built](std::size_t index) { return built.at(index); })).stretch(1));
    const auto content = aqr::split_row(sidebar(pages, selected), shown_page).position(sidebar_width);
    aqr::enable_inspector();
    return aqr::run(
        aqr::window(content)
            .title([pages, selected] { return std::format("Gallery: {}", pages[selected()].name); })
            .size(aqr::size{1100, 760})
            .app_id("org.aqr.gallery")
            .theme([preset, dark] { return preset_theme(preset(), dark()); })
    );
}
