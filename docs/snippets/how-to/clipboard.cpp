import aqr;
import std;

aqr::image swatch() {
    constexpr int width = 120;
    constexpr int height = 60;
    std::vector<std::uint8_t> pixels;

    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const auto red = static_cast<std::uint8_t>(255 * x / (width - 1));
            pixels.insert(pixels.end(), {red, 120, 200, 255});
        }
    }

    return aqr::image::from_rgba(width, height, std::move(pixels));
}

int main(int, char**) {
    // --8<-- [start:text]
    const aqr::signal text = std::string("Copy me");
    const aqr::signal pasted = std::string();

    const auto copy = aqr::button("Copy").on_click([text] {
        aqr::set_clipboard_text(text());
    });

    const auto paste = aqr::button("Paste").on_click([pasted] {
        aqr::request_clipboard_text([pasted](std::string value) {
            pasted.set(std::move(value));
        });
    });

    const auto result = aqr::label([pasted] {
        if (pasted().empty()) {
            return std::string("Nothing pasted yet");
        }

        return "Pasted: " + pasted();
    });
    // --8<-- [end:text]

    // --8<-- [start:image]
    const aqr::image copied = swatch();
    const aqr::signal pasted_image = aqr::image{};
    const aqr::signal status = std::string();

    const auto copy_image = aqr::button("Copy image").on_click([copied] {
        aqr::set_clipboard_image(copied);
    });

    const auto show_pasted = [pasted_image, status](aqr::clipboard_result<aqr::image> image) {
        if (!image) {
            const bool none = image.error() == aqr::clipboard_error::not_offered;
            status.set(none ? "The clipboard holds no image." : "Couldn't paste the image.");
            return;
        }

        status.set(std::format("Pasted a {}x{} image.", image->width(), image->height()));
        pasted_image.set(*std::move(image));
    };

    const auto paste_image = aqr::button("Paste image").on_click([show_pasted] {
        aqr::request_clipboard_image(show_pasted);
    });
    // --8<-- [end:image]

    // --8<-- [start:formats]
    const auto copy_both = aqr::button("Copy image and text").on_click([copied] {
        aqr::set_clipboard({
            aqr::png_clipboard_format(copied),
            aqr::text_clipboard_format("A blue gradient"),
        });
    });
    // --8<-- [end:formats]

    const auto text_buttons = aqr::row(copy, paste).spacing(8);
    const auto pictures =
        aqr::row(
            aqr::picture(copied),
            aqr::picture(pasted_image).size(aqr::size{120, 60})
        )
            .spacing(8);
    const auto image_buttons =
        aqr::row(
            copy_image,
            paste_image,
            copy_both
        )
            .spacing(8);

    const auto content =
        aqr::column(
            aqr::text_input(text),
            text_buttons,
            result,
            pictures,
            image_buttons,
            aqr::label([status] { return status(); })
        )
            .spacing(12)
            .padding(aqr::insets::uniform(16));

    const auto shown =
        aqr::window(content)
            .title("Clipboard")
            .size(aqr::size{420, 320});
    return aqr::run(shown);
}
