export module aqr.gui:window_services;

import std;
import aqr.core;
import aqr.platform;
import aqr.gfx;

namespace aqr::detail {

export struct window_services {
    std::function<void(std::string)> set_clipboard_text{};
    std::function<void(std::function<void(std::string)>)> request_clipboard_text{};
    std::function<void(std::vector<clipboard_format>)> set_clipboard{};
    std::function<std::vector<std::string>()> clipboard_mime_types{};
    std::function<void(std::string, std::function<void(std::optional<std::vector<std::byte>>)>)> request_clipboard{};
    std::function<void(std::string)> set_primary_selection_text{};
    std::function<void(std::function<void(std::string)>)> request_primary_selection_text{};
    std::function<bool(native_drag)> start_drag{};
    std::function<bool()> carries_windows{};
    std::function<void()> begin_move{};
    std::function<void(point)> show_window_menu{};
    std::function<bool(point, std::vector<edit_menu_item>)> show_edit_menu{};
    std::function<void()> minimize{};
    std::function<void()> toggle_maximized{};
    std::function<void()> close{};
    std::function<std::expected<native_child_surface, std::string>()> create_child_surface{};
    std::function<std::vector<dmabuf_format>()> dmabuf_formats{};
    std::function<std::optional<aqr::drm_nodes>()> drm_nodes{};
};

export std::shared_ptr<window_services>& input_window() {
    thread_local std::shared_ptr<window_services> current;
    return current;
}

export std::weak_ptr<window_services>& main_window_services() {
    thread_local std::weak_ptr<window_services> main;
    return main;
}

std::shared_ptr<window_services> input_or_main_window() {
    if (const auto& input = input_window()) {
        return input;
    }

    return main_window_services().lock();
}

export class input_window_scope {
public:
    explicit input_window_scope(std::shared_ptr<window_services> services)
        : previous_(std::exchange(input_window(), std::move(services))) {}
    ~input_window_scope() { input_window() = std::move(previous_); }
    input_window_scope(const input_window_scope&) = delete;
    input_window_scope& operator=(const input_window_scope&) = delete;

private:
    std::shared_ptr<window_services> previous_;
};

}
