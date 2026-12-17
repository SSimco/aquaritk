import aqr;
import std;

// --8<-- [start:svg]
aqr::svg_document star_icon() {
    const auto parsed = aqr::svg_document::parse(R"(
        <svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24">
          <path d="M12 2 15 9 22 9.5 16.5 14 18.5 21 12 17 5.5 21 7.5 14 2 9.5 9 9Z"/>
        </svg>
    )");
    return parsed.value_or(aqr::svg_document{});
}
// --8<-- [end:svg]

// --8<-- [start:pixels]
aqr::image gradient(int width, int height) {
    std::vector<std::uint8_t> rgba;
    rgba.reserve(static_cast<std::size_t>(width * height * 4));

    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            rgba.push_back(static_cast<std::uint8_t>(255 * x / width));
            rgba.push_back(static_cast<std::uint8_t>(255 * y / height));
            rgba.push_back(200);
            rgba.push_back(255);
        }
    }

    return aqr::image::from_rgba(width, height, std::move(rgba));
}
// --8<-- [end:pixels]

int main(int, char**) {
    const aqr::signal status = std::string("Nothing starred yet.");

    // --8<-- [start:picture]
    const auto banner =
        aqr::picture(gradient(64, 40))
            .fit(aqr::image_fit::cover)
            .size(aqr::size{240, 80})
            .style(aqr::picture_style{.corner_radius = 8});
    // --8<-- [end:picture]

    // --8<-- [start:load]
    const auto photo =
        aqr::picture(aqr::load_image_async("photo.jpg", {.source_size = {240, 160}}))
            .fit(aqr::image_fit::contain)
            .size(aqr::size{240, 160})
            .style(aqr::picture_style{.placeholder = aqr::rgb(0xd0d0d0)});
    // --8<-- [end:load]

    // --8<-- [start:icons]
    const auto star = star_icon();

    const auto badge = aqr::icon(star);

    const auto star_button =
        aqr::button("Star")
            .icon(star)
            .on_click([status] { status.set("Starred with the text button."); });

    const auto star_only =
        aqr::icon_button(star, "Star")
            .on_click([status] { status.set("Starred with the icon button."); });
    // --8<-- [end:icons]

    const auto buttons =
        aqr::row(
            badge,
            star_button,
            star_only
        )
            .spacing(8)
            .cross_alignment(aqr::cross_alignment::center);

    const auto content =
        aqr::column(
            banner,
            photo,
            buttons,
            aqr::label([status] { return status(); })
        )
            .spacing(12)
            .padding(aqr::insets::uniform(16));

    const auto shown =
        aqr::window(content)
            .title("Images")
            .size(aqr::size{320, 420});
    return aqr::run(shown);
}
