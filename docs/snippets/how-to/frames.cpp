import aqr;
import std;

constexpr int frame_width = 320;
constexpr int frame_height = 180;

// --8<-- [start:decode]
// Stands in for a video decoder: fills a frame with a moving color gradient.
std::shared_ptr<std::vector<std::byte>> decode_frame(int number) {
    auto pixels = std::make_shared<std::vector<std::byte>>(frame_width * frame_height * 4);

    for (int y = 0; y < frame_height; ++y) {
        for (int x = 0; x < frame_width; ++x) {
            const auto at = static_cast<std::size_t>((y * frame_width + x) * 4);
            (*pixels)[at + 0] = static_cast<std::byte>((x + number * 4) % 256);
            (*pixels)[at + 1] = static_cast<std::byte>(y * 255 / frame_height);
            (*pixels)[at + 2] = static_cast<std::byte>(128);
            (*pixels)[at + 3] = static_cast<std::byte>(255);
        }
    }

    return pixels;
}
// --8<-- [end:decode]

int main(int, char**) {
    // --8<-- [start:update]
    const aqr::external_image video;
    const aqr::signal frame_number = 0;

    const auto show_next = [video, frame_number] {
        const int number = aqr::untracked(frame_number) + 1;
        auto pixels = decode_frame(number);
        const std::span<const std::byte> bytes(*pixels);

        video.update(aqr::shm_frame{
            .width = frame_width,
            .height = frame_height,
            .stride = 0,
            .format = aqr::pixel_format::bgrx8,
            .pixels = bytes,
            .damage = {},
            .release = [pixels] {},
        });

        frame_number.set(number);
    };
    // --8<-- [end:update]

    // --8<-- [start:draw]
    const auto paint = [video, frame_number](aqr::canvas& target, aqr::rect bounds, const aqr::theme&) {
        std::ignore = frame_number();
        target.draw_external(bounds, video);
    };

    const auto screen =
        aqr::draw(aqr::size{frame_width, frame_height}, paint)
            .with_timer(std::chrono::milliseconds(40), show_next);
    // --8<-- [end:draw]

    const auto content =
        aqr::column(
            screen
        )
            .padding(aqr::insets::uniform(16));

    const auto shown =
        aqr::window(content)
            .title("Frames")
            .size(aqr::size{360, 220});
    return aqr::run(shown);
}
