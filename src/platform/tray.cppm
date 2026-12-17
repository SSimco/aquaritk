export module aqr.platform:tray;

import std;
import aqr.core;
import :wait;
import :input;

namespace aqr {

/**
    How much the tray icon asks for the user's attention. Tray hosts may hide a passive icon in an
    overflow area.
*/
export enum class tray_status : std::uint8_t {
    passive,
    active,
    needs_attention,
};

}

namespace aqr::detail {

// StatusNotifierItem uses straight-alpha ARGB32 pixels in network byte order.
export struct tray_pixmap {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> argb;

    bool operator==(const tray_pixmap&) const = default;
};

export struct tray_appearance {
    std::string id;
    std::string title;
    tray_status status = tray_status::active;
    // A tray host can prefer a matching theme icon to supplied pixmaps.
    std::string icon_name;
    std::vector<tray_pixmap> icon;
    std::string tooltip;

    bool operator==(const tray_appearance&) const = default;
};

export enum class tray_entry_kind : std::uint8_t {
    item,
    check,
    radio,
    separator,
    submenu,
};

// The tray host matches items across menu revisions by positive IDs.
export struct tray_menu_entry {
    std::int32_t id = 0;
    tray_entry_kind kind = tray_entry_kind::item;
    std::string label{};
    bool enabled = true;
    bool visible = true;
    bool checked = false;
    key shortcut = key::unknown;
    key_modifiers shortcut_modifiers{};
    std::string shortcut_text{};
    std::vector<std::byte> icon_png{};
    std::vector<tray_menu_entry> children{};

    bool operator==(const tray_menu_entry&) const = default;
};

export enum class tray_request_kind : std::uint8_t {
    activate,
    secondary_activate,
    scroll,
    menu_click,
    availability,
};

export struct tray_request {
    tray_request_kind kind = tray_request_kind::activate;
    std::int32_t entry = 0;
    int delta = 0;
    bool horizontal = false;

    bool operator==(const tray_request&) const = default;
};

export class tray_backend {
public:
    virtual ~tray_backend() = default;

    virtual void set_appearance(const tray_appearance& appearance) = 0;
    virtual void set_menu(std::vector<tray_menu_entry> entries) = 0;

    virtual bool available() const = 0;

    virtual std::optional<wait_source> source() const = 0;
    virtual std::optional<std::chrono::steady_clock::time_point> deadline() const = 0;
    virtual std::vector<tray_request> dispatch() = 0;
};

export std::expected<std::unique_ptr<tray_backend>, std::string> connect_tray(const tray_appearance& appearance, const std::string& bus_address = {});

}
