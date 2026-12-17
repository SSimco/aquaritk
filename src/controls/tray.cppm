export module aqr.controls:tray;

import std;
import aqr.core;
import aqr.image;
import aqr.platform;
import aqr.widgets;
import :menu;

namespace aqr {

namespace detail {
struct tray_access;
export class tray_host;
}

/**
    An icon in the desktop's system tray, with a menu. Pass it to `aqr::run`, which shows it for the
    whole run.
*/
export class tray_icon {
public:
    /** Creates a tray icon using a source for its image. */
    explicit tray_icon(value_source<image_content> auto source) : state_(std::make_shared<state>()) {
        state_->icon = as_value_factory<image_content>(std::move(source));
    }

    /**
        Names an icon from the desktop's icon theme, which the tray shows instead of the image when
        the theme has it.
    */
    tray_icon icon_name(value_source<std::string> auto source) const {
        state_->icon_name = as_value_factory<std::string>(std::move(source));
        return *this;
    }

    /** Identifies the application to the tray, which may use it to remember the icon's settings. */
    tray_icon id(std::string value) const {
        state_->id = std::move(value);
        return *this;
    }

    /** Sets the application's display title for the tray. */
    tray_icon title(value_source<std::string> auto source) const {
        state_->title = as_value_factory<std::string>(std::move(source));
        return *this;
    }

    /** Sets the tooltip shown by the tray host. */
    tray_icon tooltip(value_source<std::string> auto source) const {
        state_->tooltip = as_value_factory<std::string>(std::move(source));
        return *this;
    }

    /** Reports the icon's level of urgency to the tray host. */
    tray_icon status(value_source<tray_status> auto source) const {
        state_->status = as_value_factory<tray_status>(std::move(source));
        return *this;
    }

    /**
        The menu that the tray shows for the icon, usually on a right click. The tray draws it, so
        the menu's style doesn't apply.
    */
    tray_icon menu(aqr::menu items) const {
        state_->items = std::move(items);
        return *this;
    }

    /** Runs on the tray's primary action, usually a left click. */
    tray_icon on_activate(std::function<void()> handler) const {
        state_->on_activate = std::move(handler);
        return *this;
    }

    /** Runs on the tray's secondary action, usually a middle click. */
    tray_icon on_secondary_activate(std::function<void()> handler) const {
        state_->on_secondary_activate = std::move(handler);
        return *this;
    }

    /**
        Writes whether a tray shows the icon. Without one, as on GNOME without the AppIndicator
        extension, the icon is hidden, so the application should keep a window open.
    */
    tray_icon available(signal<bool> target) const {
        state_->available = std::move(target);
        return *this;
    }

private:
    friend struct detail::tray_access;
    friend class detail::tray_host;

    struct state {
        std::function<image_content()> icon;
        std::function<std::string()> icon_name = [] { return std::string(); };
        std::string id;
        std::function<std::string()> title = [] { return std::string(); };
        std::function<std::string()> tooltip = [] { return std::string(); };
        std::function<tray_status()> status = [] { return tray_status::active; };
        std::optional<aqr::menu> items;
        std::function<void()> on_activate;
        std::function<void()> on_secondary_activate;
        std::optional<signal<bool>> available;
    };

    std::shared_ptr<state> state_;
};

namespace detail {

constexpr log_category tray_log{"aqr.controls.tray"};

export constexpr std::array<int, 6> tray_icon_sizes = {16, 22, 24, 32, 48, 64};
constexpr int tray_menu_icon_size = 16;
constexpr int largest_tray_image = 256;

export tray_pixmap tray_pixmap_of(const image& source) {
    tray_pixmap pixmap{.width = source.width(), .height = source.height(), .argb = {}};
    const auto rgba = source.rgba();
    pixmap.argb.resize(rgba.size());

    for (std::size_t index = 0; index < rgba.size(); index += 4) {
        const unsigned alpha = rgba[index + 3];
        const auto straight = [&](std::size_t channel) {
            return alpha == 0 ? std::uint8_t{0} : static_cast<std::uint8_t>(std::min(255u, (rgba[index + channel] * 255u + alpha / 2) / alpha));
        };
        pixmap.argb[index] = static_cast<std::uint8_t>(alpha);
        pixmap.argb[index + 1] = straight(0);
        pixmap.argb[index + 2] = straight(1);
        pixmap.argb[index + 3] = straight(2);
    }

    return pixmap;
}

std::optional<image> tray_image(const svg_document& document, int size) {
    const aqr::size natural = document.size();
    const float longest = std::max(natural.width, natural.height);

    if (!(longest > 0)) {
        return std::nullopt;
    }

    const int width = std::max(1, static_cast<int>(std::lround(natural.width * static_cast<float>(size) / longest)));
    const int height = std::max(1, static_cast<int>(std::lround(natural.height * static_cast<float>(size) / longest)));
    auto rasterized = document.rasterize(width, height);
    return rasterized ? std::optional(*std::move(rasterized)) : std::nullopt;
}

export std::vector<tray_pixmap> tray_pixmaps(const image_content& content) {
    std::vector<tray_pixmap> pixmaps;

    if (const auto* document = std::get_if<svg_document>(&content)) {
        if (document->empty()) {
            return pixmaps;
        }

        for (const int size : tray_icon_sizes) {
            if (const auto rasterized = tray_image(*document, size)) {
                pixmaps.push_back(tray_pixmap_of(*rasterized));
            }
        }

        return pixmaps;
    }

    const auto& picture = std::get<image>(content);

    if (picture.empty()) {
        return pixmaps;
    }

    const int longest = std::max(picture.width(), picture.height());

    if (longest <= largest_tray_image) {
        pixmaps.push_back(tray_pixmap_of(picture));
        return pixmaps;
    }

    const int size = tray_icon_sizes.back();
    const pixel_size reduced{
        .width = std::max(1, picture.width() * size / longest),
        .height = std::max(1, picture.height() * size / longest),
    };
    pixmaps.push_back(tray_pixmap_of(reduce_image(picture, reduced)));
    return pixmaps;
}

std::vector<std::byte> menu_icon_png(const image_content& content) {
    std::optional<image> picture;

    if (const auto* document = std::get_if<svg_document>(&content)) {
        if (!document->empty()) {
            picture = tray_image(*document, tray_menu_icon_size);
        }
    } else if (const auto& pixels = std::get<image>(content); !pixels.empty()) {
        picture = pixels;
    }

    if (!picture) {
        return {};
    }

    auto encoded = encode_png(*picture);
    return encoded ? *std::move(encoded) : std::vector<std::byte>{};
}

export class tray_host final : public app_service {
public:
    tray_host(const tray_icon& icon, std::unique_ptr<tray_backend> backend, const signal<aqr::theme>& theme);
    ~tray_host() override;

    tray_host(const tray_host&) = delete;
    tray_host& operator=(const tray_host&) = delete;

    void sync() override;

    std::optional<wait_source> source() const override { return backend_->source(); }
    std::optional<std::chrono::steady_clock::time_point> deadline() const override { return backend_->deadline(); }

    void dispatch() override;

    bool shortcut(const key_event& event) override;

    std::string name() override { return appearance().title; }
    std::string app_id() override { return icon_->id; }

    tray_appearance appearance();
    std::vector<tray_menu_entry> menu_entries();

private:
    struct known_node {
        std::weak_ptr<node> target;
        std::int32_t id = 0;
    };

    struct menu_icon {
        image_content content;
        std::vector<std::byte> png;
    };

    std::int32_t id_of(const std::shared_ptr<node>& target);
    void collect(const element& item, std::vector<tray_menu_entry>& into);
    tray_menu_entry describe(const std::shared_ptr<node>& found, menu_item_node& item);
    void mount_submenus(const element& item);

    std::shared_ptr<tray_icon::state> icon_;
    std::unique_ptr<tray_backend> backend_;
    signal<aqr::theme> theme_;
    std::vector<element> mounted_;
    std::unordered_map<const node*, known_node> ids_;
    std::unordered_map<std::int32_t, std::weak_ptr<menu_item_node>> items_;
    std::unordered_map<std::int32_t, menu_icon> menu_icons_;
    std::int32_t next_id_ = 1;
    image_content shown_icon_;
    std::vector<tray_pixmap> pixmaps_;
    bool first_icon_ = true;
};

struct tray_access {
    static const std::shared_ptr<tray_icon::state>& state(const tray_icon& icon) { return icon.state_; }
};
}

}

namespace aqr::detail {

tray_host::tray_host(const tray_icon& icon, std::unique_ptr<tray_backend> backend, const signal<aqr::theme>& theme)
    : icon_(tray_access::state(icon)), backend_(std::move(backend)), theme_(theme) {
    if (icon_->items) {
        mounted_.push_back(*icon_->items);
        element_access::mount(*icon_->items, theme);
        mount_submenus(*icon_->items);
    }

    if (icon_->available) {
        icon_->available->set(backend_->available());
    }

    flush_updates();
    sync();
}

tray_host::~tray_host() {
    for (auto& tree : std::views::reverse(mounted_)) {
        element_access::unmount(tree);
    }
}

void tray_host::mount_submenus(const element& item) {
    const auto found = element_access::node_of(item);

    if (!found) {
        return;
    }

    if (const auto* entry = item.widget_node_as<menu_item_node>(); entry && entry->submenu_content) {
        const auto content = *entry->submenu_content;
        mounted_.push_back(content);
        element_access::mount(content, theme_);
        mount_submenus(content);
    }

    found->for_each_child([this](const element& child) { mount_submenus(child); });
}

tray_appearance tray_host::appearance() {
    auto next = untracked([this] { return icon_->icon(); });

    if (first_icon_ || !same_content(next, shown_icon_)) {
        first_icon_ = false;
        pixmaps_ = tray_pixmaps(next);
        shown_icon_ = std::move(next);
    }

    tray_appearance result{
        .id = icon_->id,
        .title = untracked([this] { return icon_->title(); }),
        .status = untracked([this] { return icon_->status(); }),
        .icon_name = untracked([this] { return icon_->icon_name(); }),
        .icon = pixmaps_,
        .tooltip = untracked([this] { return icon_->tooltip(); }),
    };

    if (result.id.empty()) {
        result.id = result.title.empty() ? "aquaritk" : result.title;
    }

    return result;
}

std::vector<tray_menu_entry> tray_host::menu_entries() {
    std::vector<tray_menu_entry> entries;

    if (icon_->items) {
        collect(*icon_->items, entries);
    }

    return entries;
}

void tray_host::sync() {
    backend_->set_appearance(appearance());
    backend_->set_menu(menu_entries());
}

std::int32_t tray_host::id_of(const std::shared_ptr<node>& target) {
    auto& known = ids_[target.get()];

    if (known.id == 0 || known.target.lock() != target) {
        known = {.target = target, .id = next_id_++};
    }

    return known.id;
}

void tray_host::collect(const element& item, std::vector<tray_menu_entry>& into) {
    const auto found = element_access::node_of(item);

    if (!found) {
        return;
    }

    if (auto* entry = item.widget_node_as<menu_item_node>()) {
        into.push_back(describe(found, *entry));
        return;
    }

    if (item.widget_node_as<menu_separator_node>()) {
        into.push_back({.id = id_of(found), .kind = tray_entry_kind::separator, .visible = !found->hidden()});
        return;
    }

    found->for_each_child([&](const element& child) { collect(child, into); });
}

tray_menu_entry tray_host::describe(const std::shared_ptr<node>& found, menu_item_node& item) {
    const std::shared_ptr<menu_item_node> shared(found, &item);
    tray_menu_entry entry{
        .id = id_of(found),
        .label = item.text(),
        .enabled = !item.disabled(),
        .visible = !item.hidden(),
    };
    items_[entry.id] = shared;

    if (item.submenu_open) {
        entry.kind = tray_entry_kind::submenu;

        if (item.submenu_content) {
            collect(*item.submenu_content, entry.children);
        }
    } else if (item.checked) {
        entry.kind = item.radio ? tray_entry_kind::radio : tray_entry_kind::check;
        entry.checked = untracked(item.checked);
    }

    if (item.shortcut) {
        entry.shortcut = item.shortcut->key;
        entry.shortcut_modifiers = item.shortcut->modifiers;
        entry.shortcut_text = item.shortcut_label();
    }

    if (item.has_icon) {
        auto& cached = menu_icons_[entry.id];

        if (!same_content(cached.content, item.icon()) || cached.png.empty()) {
            cached = {.content = item.icon(), .png = menu_icon_png(item.icon())};
        }

        entry.icon_png = cached.png;
    }

    return entry;
}

bool tray_host::shortcut(const key_event& event) { return icon_->items && find_menu_shortcut(*icon_->items, event); }

void tray_host::dispatch() {
    const auto requests = backend_->dispatch();

    for (const auto& request : requests) {
        switch (request.kind) {
        case tray_request_kind::activate:
            if (icon_->on_activate) {
                invoke_callback(icon_->on_activate);
            }

            break;
        case tray_request_kind::secondary_activate:
            if (icon_->on_secondary_activate) {
                icon_->on_secondary_activate();
            }

            break;
        case tray_request_kind::menu_click:
            if (const auto found = items_.find(request.entry); found != items_.end()) {
                if (const auto item = found->second.lock()) {
                    item->activate();
                }
            }

            break;
        case tray_request_kind::availability:
            if (icon_->available && untracked(*icon_->available) != backend_->available()) {
                icon_->available->set(backend_->available());
            }

            break;
        case tray_request_kind::scroll:
            break;
        }

        flush_updates();
    }
}

}

namespace aqr {

/**
    Shows the tray icon and runs until `aqr::quit`, whether or not any windows are open. The content
    takes no space and opens its windows with `window_when` and `dialog`, as top-level windows.
*/
export int run(const tray_icon& tray, element content = {}, graphics_options options = {}) {
    struct close_queue {
        ~close_queue() { detail::close_ui_queue(); }
    } closing;
    detail::quit_requested() = false;
    const detail::settings_scope settings;
    const signal<theme> shown_theme = preferred_theme();
    const effect follow_theme([shown_theme] { shown_theme.set(preferred_theme()); });

    if (detail::element_access::node_of(content)) {
        detail::element_access::mount(content, shown_theme);
    }

    flush_updates();

    const auto display = native_display::connect();

    if (!display) {
        return detail::show_failure(display.error());
    }

    const detail::monitor_scope listed_monitors(*display);
    const detail::key_locks_scope tracked_locks(*display);

    const auto device = graphics_device::create(options);

    if (!device) {
        return detail::show_failure(device.error());
    }

    if (const auto face = font::find(default_theme().font_family); !face) {
        return detail::show_failure(face.error());
    }

    auto backend = detail::connect_tray({});

    if (!backend) {
        log_error(detail::tray_log, "Can't show the tray icon: {}", backend.error());
        return 1;
    }

    const auto runner = detail::window_runner::create(content, *display, *device);

    if (!runner) {
        return detail::show_failure(runner.error());
    }

    (*runner)->serve(std::make_unique<detail::tray_host>(tray, *std::move(backend), shown_theme));
    const int code = detail::run_until_closed(**runner, *display);

    if (detail::element_access::node_of(content)) {
        detail::element_access::unmount(content);
    }

    return code;
}

}
