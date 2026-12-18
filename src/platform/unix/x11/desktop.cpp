module;

#include <xcb/randr.h>
#include <xcb/xcb.h>
#include <xcb/xinerama.h>

module aqr.platform;

import std;
import :x11;

namespace aqr::detail {

namespace {

constexpr log_category x11_log{"aqr.platform.x11"};
constexpr auto placement_save_delay = std::chrono::milliseconds(500);

std::string_view trim(std::string_view text) {
    const auto first = text.find_first_not_of(" \t\r\n");
    const auto last = text.find_last_not_of(" \t\r\n");
    return first == std::string_view::npos ? std::string_view() : text.substr(first, last - first + 1);
}

std::optional<float> resource_number(std::string_view text) {
    text = trim(text);
    float value = 0;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);

    if (result.ec != std::errc{} || result.ptr != text.data() + text.size() || !std::isfinite(value) || value <= 0) {
        return std::nullopt;
    }

    return value;
}

struct edid_name {
    std::string make;
    std::string model;
};

edid_name parse_edid(std::span<const std::uint8_t> edid) {
    edid_name result;

    if (edid.size() < 128) {
        return result;
    }

    // The manufacturer is a PNP ID of three letters, five bits each.
    const unsigned packed = static_cast<unsigned>(edid[8]) << 8 | edid[9];

    for (const unsigned shift : {10u, 5u, 0u}) {
        const unsigned letter = (packed >> shift) & 0x1f;

        if (letter >= 1 && letter <= 26) {
            result.make += static_cast<char>('A' + letter - 1);
        }
    }

    // Display descriptors hold the product name under tag 0xfc.
    for (std::size_t block = 54; block + 18 <= 126; block += 18) {
        if (edid[block] != 0 || edid[block + 1] != 0 || edid[block + 3] != 0xfc) {
            continue;
        }

        for (std::size_t index = block + 5; index < block + 18 && edid[index] != 0x0a; ++index) {
            result.model += static_cast<char>(edid[index]);
        }

        result.model = std::string(trim(result.model));
    }

    return result;
}

}

std::vector<monitor> x11_display::monitors() const {
    std::vector<monitor> listed;

    for (const auto& monitor : monitor_list) {
        listed.push_back(monitor.info);
    }

    return listed;
}

std::vector<rect> x11_display::monitor_rects() const {
    std::vector<rect> rects;

    for (const auto& monitor : monitor_list) {
        rects.push_back({static_cast<float>(monitor.x), static_cast<float>(monitor.y), static_cast<float>(monitor.width), static_cast<float>(monitor.height)});
    }

    return rects;
}

std::optional<std::size_t> x11_display::monitor_for(rect area, std::optional<std::size_t> previous) const {
    return overlapping_monitor(monitor_rects(), area, previous);
}

float x11_display::initial_scale() const {
    const auto primary = std::ranges::find_if(monitor_list, &x11_monitor::primary);

    if (primary != monitor_list.end()) {
        return primary->info.scale;
    }

    return monitor_list.empty() ? 1.0f : monitor_list.front().info.scale;
}

void x11_display::read_resources() {
    if (scales.monitors.empty() && !scales.all) {
        std::vector<std::string> diagnostics;

        if (const char* configured = std::getenv("AQR_X11_MONITOR_SCALES")) {
            scales.monitors = parse_monitor_scales(configured, diagnostics);
        }

        for (const auto& entry : diagnostics) {
            log_warning(x11_log, "Ignoring the malformed AQR_X11_MONITOR_SCALES entry \"{}\"", entry);
        }

        if (const char* configured = std::getenv("AQR_X11_SCALE")) {
            scales.all = parse_scale(configured);

            if (!scales.all) {
                log_warning(x11_log, "Ignoring the malformed AQR_X11_SCALE value \"{}\"", configured);
            }
        }
    }

    const auto cookie = xcb_get_property(connection, 0, root, XCB_ATOM_RESOURCE_MANAGER, XCB_ATOM_STRING, 0, 65536);
    auto* reply = xcb_get_property_reply(connection, cookie, nullptr);
    scales.desktop_dpi.reset();

    if (reply && reply->type == XCB_ATOM_STRING) {
        const std::string_view resources(static_cast<const char*>(xcb_get_property_value(reply)), static_cast<std::size_t>(xcb_get_property_value_length(reply)));

        for (const auto part : std::views::split(resources, '\n')) {
            const std::string_view line(part.begin(), part.end());

            if (line.starts_with("Xft.dpi:")) {
                if (const auto dpi = resource_number(line.substr(8))) {
                    scales.desktop_dpi = dpi;
                }
            }
        }
    }

    std::free(reply);
}

void x11_display::read_work_area() {
    const auto cookie = xcb_get_property(connection, 0, root, atom(x11_atom::net_workarea), XCB_ATOM_CARDINAL, 0, 4);
    expect(cookie.sequence, [this](void* data, xcb_generic_error_t*) {
        auto* reply = static_cast<xcb_get_property_reply_t*>(data);
        work_area.reset();

        if (reply && reply->type == XCB_ATOM_CARDINAL && xcb_get_property_value_length(reply) >= 16) {
            const auto* values = static_cast<const std::uint32_t*>(xcb_get_property_value(reply));
            work_area = rect{static_cast<float>(values[0]), static_cast<float>(values[1]), static_cast<float>(values[2]), static_cast<float>(values[3])};
        }
    });
}

void x11_display::refresh_monitors(bool root_resized) {
    std::vector<x11_monitor> found;
    std::vector<std::array<int, 4>> areas;

    if (randr.present) {
        auto* resources = xcb_randr_get_screen_resources_current_reply(connection, xcb_randr_get_screen_resources_current(connection, root), nullptr);
        auto* primary = xcb_randr_get_output_primary_reply(connection, xcb_randr_get_output_primary(connection, root), nullptr);

        if (resources) {
            const xcb_timestamp_t stamp = resources->config_timestamp;
            const std::span outputs(xcb_randr_get_screen_resources_current_outputs(resources), static_cast<std::size_t>(xcb_randr_get_screen_resources_current_outputs_length(resources)));
            const std::span modes(xcb_randr_get_screen_resources_current_modes(resources), static_cast<std::size_t>(xcb_randr_get_screen_resources_current_modes_length(resources)));
            std::vector<xcb_randr_get_output_info_cookie_t> infos;
            std::vector<xcb_randr_get_output_property_cookie_t> edids;

            for (const auto output : outputs) {
                infos.push_back(xcb_randr_get_output_info(connection, output, stamp));
                edids.push_back(xcb_randr_get_output_property(connection, output, atom(x11_atom::edid), XCB_ATOM_ANY, 0, 64, 0, 0));
            }

            for (std::size_t index = 0; index < outputs.size(); ++index) {
                auto* info = xcb_randr_get_output_info_reply(connection, infos[index], nullptr);
                auto* edid = xcb_randr_get_output_property_reply(connection, edids[index], nullptr);
                struct free_on_exit {
                    void* info;
                    void* edid;
                    ~free_on_exit() {
                        std::free(info);
                        std::free(edid);
                    }
                } owned{info, edid};

                if (!info || info->connection != XCB_RANDR_CONNECTION_CONNECTED || info->crtc == XCB_NONE) {
                    continue;
                }

                auto* crtc = xcb_randr_get_crtc_info_reply(connection, xcb_randr_get_crtc_info(connection, info->crtc, stamp), nullptr);

                if (!crtc || crtc->mode == XCB_NONE || crtc->width == 0 || crtc->height == 0) {
                    std::free(crtc);
                    continue;
                }

                const int left = std::max<int>(crtc->x, 0);
                const int top = std::max<int>(crtc->y, 0);
                const int right = std::min(crtc->x + crtc->width, root_width);
                const int bottom = std::min(crtc->y + crtc->height, root_height);

                if (right <= left || bottom <= top) {
                    std::free(crtc);
                    continue;
                }

                x11_monitor monitor;
                monitor.x = left;
                monitor.y = top;
                monitor.width = right - left;
                monitor.height = bottom - top;
                monitor.primary = primary && primary->output == outputs[index];
                const std::array<int, 4> area{crtc->x, crtc->y, crtc->width, crtc->height};
                const float shown_width = static_cast<float>(monitor.width) / static_cast<float>(crtc->width);
                const float shown_height = static_cast<float>(monitor.height) / static_cast<float>(crtc->height);
                const bool turned = (crtc->rotation & (XCB_RANDR_ROTATION_ROTATE_90 | XCB_RANDR_ROTATION_ROTATE_270)) != 0;
                const auto mode = std::ranges::find(modes, crtc->mode, &xcb_randr_mode_info_t::id);
                std::free(crtc);

                if (mode != modes.end() && mode->htotal != 0 && mode->vtotal != 0) {
                    double lines = mode->vtotal;

                    if ((mode->mode_flags & XCB_RANDR_MODE_FLAG_DOUBLE_SCAN) != 0) {
                        lines *= 2;
                    }

                    if ((mode->mode_flags & XCB_RANDR_MODE_FLAG_INTERLACE) != 0) {
                        lines /= 2;
                    }

                    monitor.info.refresh_rate = static_cast<float>(mode->dot_clock / (mode->htotal * lines));
                }

                monitor.info.name = std::string(reinterpret_cast<const char*>(xcb_randr_get_output_info_name(info)), static_cast<std::size_t>(xcb_randr_get_output_info_name_length(info)));
                const auto wide = static_cast<float>(turned ? info->mm_height : info->mm_width);
                const auto high = static_cast<float>(turned ? info->mm_width : info->mm_height);
                monitor.info.physical_size = {wide * shown_width, high * shown_height};

                if (edid && edid->format == 8) {
                    const auto names = parse_edid({xcb_randr_get_output_property_data(edid), static_cast<std::size_t>(edid->num_items)});
                    monitor.info.make = names.make;
                    monitor.info.model = names.model;
                }

                const std::string product = monitor.info.make.empty() || monitor.info.model.empty() ? monitor.info.make + monitor.info.model
                                                                                                    : monitor.info.make + " " + monitor.info.model;
                monitor.info.description = product.empty() ? monitor.info.name : std::format("{} ({})", product, monitor.info.name);
                found.push_back(std::move(monitor));
                areas.push_back(area);
            }
        }

        std::free(resources);
        std::free(primary);
    }

    if (found.empty()) {
        x11_monitor whole;
        whole.width = root_width;
        whole.height = root_height;
        whole.primary = true;
        whole.info.name = "screen";
        whole.info.description = "X screen";
        whole.info.physical_size = root_physical_size;
        found.push_back(std::move(whole));
        areas.push_back({0, 0, root_width, root_height});
    }

    if (const auto* data = xcb_get_extension_data(connection, &xcb_xinerama_id); data && data->present) {
        auto* active = xcb_xinerama_is_active_reply(connection, xcb_xinerama_is_active(connection), nullptr);
        auto* screens = active && active->state ? xcb_xinerama_query_screens_reply(connection, xcb_xinerama_query_screens(connection), nullptr) : nullptr;

        if (screens) {
            const std::span infos(xcb_xinerama_query_screens_screen_info(screens), static_cast<std::size_t>(xcb_xinerama_query_screens_screen_info_length(screens)));

            for (std::size_t shown = 0; shown < found.size(); ++shown) {
                const auto& area = areas[shown];

                for (std::size_t index = 0; index < infos.size(); ++index) {
                    if (infos[index].x_org == area[0] && infos[index].y_org == area[1] && infos[index].width == area[2] && infos[index].height == area[3]) {
                        found[shown].xinerama = static_cast<std::uint32_t>(index);
                        break;
                    }
                }
            }
        }

        std::free(screens);
        std::free(active);
    }

    for (auto& monitor : found) {
        const float scale = monitor_scale(scales, monitor.info.name, monitor.width, monitor.height, monitor.info.physical_size);
        monitor.info.scale = scale;
        monitor.info.position = point{static_cast<float>(monitor.x), static_cast<float>(monitor.y)};
        monitor.info.pixel_width = monitor.width;
        monitor.info.pixel_height = monitor.height;
        monitor.info.size = {static_cast<float>(monitor.width) / scale, static_cast<float>(monitor.height) / scale};
    }

    const bool changed = found.size() != monitor_list.size() ||
                         !std::ranges::equal(found, monitor_list, [](const x11_monitor& left, const x11_monitor& right) {
                             return left.info == right.info && left.x == right.x && left.y == right.y && left.primary == right.primary &&
                                    left.xinerama == right.xinerama;
                         });

    if (!changed) {
        if (root_resized) {
            place_layer_surfaces();
        }

        return;
    }

    monitor_list = std::move(found);
    update_window_scales();

    if (on_monitors) {
        invoke_callback(on_monitors);
    }
}

void x11_display::update_window_scales() {
    for (auto& monitor : monitor_list) {
        monitor.info.scale = monitor_scale(scales, monitor.info.name, monitor.width, monitor.height, monitor.info.physical_size);
        monitor.info.size = {static_cast<float>(monitor.width) / monitor.info.scale, static_cast<float>(monitor.height) / monitor.info.scale};
    }

    std::vector<xcb_window_t> windows;

    for (const auto& [id, surface] : surfaces) {
        if (dynamic_cast<x11_window*>(surface)) {
            windows.push_back(id);
        }
    }

    for (const auto id : windows) {
        if (auto* window = find_window(id)) {
            window->monitor.reset();
            window->moved(window->root_x, window->root_y);
        }
    }

    place_layer_surfaces();
}

void x11_display::place_layer_surfaces() {
    std::vector<xcb_window_t> layers;

    for (const auto& [id, surface] : surfaces) {
        if (dynamic_cast<x11_layer_surface*>(surface)) {
            layers.push_back(id);
        }
    }

    for (const auto id : layers) {
        if (auto* layer = dynamic_cast<x11_layer_surface*>(find(id))) {
            layer->monitors_changed();
        }
    }
}

x11_placement_store* x11_display::placement_store(std::string_view app_id) {
    if (const auto found = placement_stores.find(std::string(app_id)); found != placement_stores.end()) {
        return &found->second;
    }

    const auto file = placement_file(app_id);

    if (!file) {
        return nullptr;
    }

    auto& store = placement_stores[std::string(app_id)];
    store.file = *file;
    std::ifstream input(*file, std::ios::binary);
    const std::string text{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
    store.placements = parse_placements(text);
    return &store;
}

void x11_display::save_placements() {
    for (auto& [app_id, store] : placement_stores) {
        if (!store.save_at) {
            continue;
        }

        store.save_at.reset();
        std::error_code error;
        std::filesystem::create_directories(store.file.parent_path(), error);

        if (error) {
            continue;
        }

        auto partial = store.file;
        partial += ".partial";

        {
            std::ofstream output(partial, std::ios::binary | std::ios::trunc);
            output << format_placements(store.placements);

            if (!output.flush()) {
                continue;
            }
        }

        std::filesystem::rename(partial, store.file, error);
    }
}

void x11_window::remember_placement() {
    if (!placements || !is_configured) {
        return;
    }

    window_placement placement{
        .monitor = monitor && *monitor < display->monitor_list.size() ? display->monitor_list[*monitor].info.name : std::string(),
        .x = normal_x,
        .y = normal_y,
        .size = normal_size,
        .maximized = current_state.maximized,
        .fullscreen = current_state.fullscreen,
        .relative = false,
    };

    if (const auto* parent = display->find_window(parent_window)) {
        placement.x -= parent->root_x;
        placement.y -= parent->root_y;
        placement.relative = true;
    }

    auto& stored = placements->placements[options.session_name];

    if (stored == placement) {
        return;
    }

    stored = placement;
    placements->save_at = std::chrono::steady_clock::now() + placement_save_delay;
}

void x11_window::restore_placement(window_placement placement, const x11_window* parent) {
    point position{static_cast<float>(placement.x), static_cast<float>(placement.y)};

    if (placement.relative) {
        if (!parent) {
            return;
        }

        position.x += static_cast<float>(parent->root_x);
        position.y += static_cast<float>(parent->root_y);
    }

    std::optional<std::size_t> target;

    for (std::size_t index = 0; index < display->monitor_list.size(); ++index) {
        if (display->monitor_list[index].info.name == placement.monitor) {
            target = index;
        }
    }

    const float scale = target ? display->monitor_list[*target].info.scale : display->initial_scale();
    rect area{position.x, position.y, placement.size.width * scale, placement.size.height * scale};
    std::vector<rect> areas = display->monitor_rects();

    if (display->work_area) {
        for (auto& candidate : areas) {
            const float left = std::max(candidate.x, display->work_area->x);
            const float top = std::max(candidate.y, display->work_area->y);
            const float right = std::min(candidate.x + candidate.width, display->work_area->x + display->work_area->width);
            const float bottom = std::min(candidate.y + candidate.height, display->work_area->y + display->work_area->height);

            if (right > left && bottom > top) {
                candidate = {left, top, right - left, bottom - top};
            }
        }
    }

    area = clamp_to_areas(area, areas);
    monitor = display->monitor_for(area, target);
    current_scale = monitor ? display->monitor_list[*monitor].info.scale : scale;
    root_x = static_cast<int>(std::lround(area.x));
    root_y = static_cast<int>(std::lround(area.y));
    normal_size = {area.width / current_scale, area.height / current_scale};
    user_position = true;
    start_maximized = placement.maximized;
    start_fullscreen = placement.fullscreen;
}

file_dialog_backend* x11_display::transfers() {
    if (!file_transfers && !file_transfers_failed) {
        auto connected = connect_file_dialogs();
        file_transfers_failed = !connected;

        if (connected) {
            file_transfers = *std::move(connected);
        }
    }

    return file_transfers.get();
}

}
