export module aqr.widgets:app;

import std;
import aqr.core;
import aqr.i18n;
import aqr.a11y;
import aqr.platform;
import aqr.gfx;
import aqr.layout;
import aqr.gui;
import :accessibility;
import :drop;
import :native_view;
import :system_theme;
import :theme;
import :tooltip;
import :touch;
import :widget;
import :window;

namespace aqr::detail {

export class inspector_hook {
public:
    virtual ~inspector_hook() = default;

    virtual element root() = 0;

    virtual bool shortcut(const key_event& event) = 0;

    virtual void paint_over(const window& target, canvas& onto) = 0;

    virtual bool mouse(const window& target, const mouse_event& event) = 0;
};

export std::shared_ptr<inspector_hook>& installed_inspector() {
    static std::shared_ptr<inspector_hook> hook;
    return hook;
}

export std::vector<window> shown_windows();

constexpr int relayout_passes = 2;

export void lay_out(const element& root, rect bounds, float scale) {
    for (int pass = 0;; ++pass) {
        element_access::prepare(root);
        root.measure(scale);
        root.arrange(bounds);
        const auto updates = element_access::updates(root);

        if (!updates || !std::exchange(updates->needs_relayout, false) || pass == relayout_passes) {
            return;
        }

        flush_updates();
    }
}

}

namespace aqr {

color window_background(const window& target) {
    return target.style().background ? *target.style().background : target.theme()().colors.background;
}

/** Lays out and paints a window's contents into a canvas at the given logical size. */
export void paint_window(const window& target, aqr::size size, canvas& onto) {
    detail::element_access::mount(target.root(), target.theme());
    flush_updates();
    detail::element_access::prepare(target.root());
    onto.clear(window_background(target));
    const auto updates = detail::element_access::updates(target.root());

    for (int pass = 0;; ++pass) {
        if (updates && (pass > 0 || updates->needs_layout || !updates->layout_size || updates->layout_size->width != size.width ||
                        updates->layout_size->height != size.height || updates->layout_scale != onto.scale() ||
                        updates->layout_padding != target.style().padding)) {
            target.root().measure(onto.scale());
            detail::element_access::arrange(target.root(), {0, 0, size.width, size.height});
            updates->layout_size = size;
            updates->layout_scale = onto.scale();
            updates->layout_padding = target.style().padding;
            updates->needs_layout = false;
            updates->needs_arrange = false;
        }

        detail::element_access::arrange_pending(target.root());

        if (!updates || !std::exchange(updates->needs_relayout, false) || pass == detail::relayout_passes) {
            break;
        }

        flush_updates();
        detail::element_access::prepare(target.root());
    }

    if (updates) {
        detail::begin_child_surfaces(*updates);
        detail::begin_paint(*updates);
    }

    target.root().paint(onto);

    if (const auto& inspector = detail::installed_inspector()) {
        inspector->paint_over(target, onto);
    }

    if (updates) {
        detail::end_child_surfaces(*updates);
        detail::end_paint(*updates);
    }
}

}

namespace aqr::detail {

constexpr log_category app_log{"aqr.widgets.app"};

struct kept_frame {
    canvas drawing;
    aqr::size size;
};

bool composite_kept(std::optional<kept_frame>& kept, update_state& updates, aqr::size size, float scale) {
    return kept && kept->size == size && kept->drawing.scale() == scale && !updates.needs_paint && composite_layers(updates, kept->drawing);
}

export class presentation_schedule {
public:
    presentation_schedule() = default;
    presentation_schedule(const presentation_schedule&) = delete;
    presentation_schedule& operator=(const presentation_schedule&) = delete;

    bool blocked() const { return blocked_; }

    void resume() {
        retry_.cancel();
        blocked_ = false;
    }

    void defer(presentation_result result) {
        resume();
        blocked_ = result != presentation_result::presented;

        if (result == presentation_result::retry) {
            retry_ = detail::timer(detail::timer_now() + std::chrono::milliseconds(16), [this] { blocked_ = false; });
        }
    }

private:
    bool blocked_ = false;
    detail::timer retry_;
};

struct window_limits {
    aqr::size min;
    aqr::size max;

    bool operator==(const window_limits& other) const {
        return min.width == other.min.width && min.height == other.min.height && max.width == other.max.width && max.height == other.max.height;
    }
};

// Wayland needs a fixed minimum height at the preferred width so a narrow window can still shrink.
export window_limits window_size_limits(const window& target, float scale) {
    const auto positive = [](aqr::size value) { return aqr::size{std::max(value.width, 0.0f), std::max(value.height, 0.0f)}; };
    aqr::size min = positive(target.min_size().value_or(aqr::size{}));

    if (target.fit_content()) {
        const auto width = target.root().measure_width(scale);
        min.width = std::max(min.width, width.min);
        min.height = std::max(min.height, target.root().measure_height(bounded_preferred(width), scale).min);
    }

    window_limits limits{.min = min, .max = positive(target.max_size().value_or(aqr::size{}))};

    if (limits.max.width > 0) {
        limits.min.width = std::min(limits.min.width, limits.max.width);
    }

    if (limits.max.height > 0) {
        limits.min.height = std::min(limits.min.height, limits.max.height);
    }

    return limits;
}

export aqr::size opening_size(const window& target, bool dialog, float scale) {
    element_access::prepare(target.root());
    aqr::size size = target.size();

    if (dialog && !window_access::size_set(target)) {
        const float width = bounded_preferred(target.root().measure_width(scale));
        size = {std::ceil(width), std::ceil(bounded_preferred(target.root().measure_height(width, scale)))};
    }

    const auto limits = window_size_limits(target, scale);
    const auto limit = [](float value, float low, float high) { return std::max(high > 0 ? std::min(value, high) : value, low); };
    return {
        limit(size.width, std::ceil(limits.min.width), limits.max.width),
        limit(size.height, std::ceil(limits.min.height), limits.max.height),
    };
}

export class dismissing_click {
public:
    bool drops(const mouse_event& event, const std::function<bool()>& closes) {
        if (event.type == mouse_event_type::release && button_ == event.button) {
            button_.reset();
            return true;
        }

        if (event.type == mouse_event_type::cancel) {
            button_.reset();
        }

        if (event.type != mouse_event_type::press) {
            return false;
        }

        button_ = closes() ? std::optional(event.button) : std::nullopt;
        return button_.has_value();
    }

private:
    std::optional<mouse_button> button_;
};

}

namespace aqr {

class tooltip_popup {
public:
    tooltip_popup() = default;
    tooltip_popup(const tooltip_popup&) = delete;
    tooltip_popup& operator=(const tooltip_popup&) = delete;
    ~tooltip_popup() { hide(); }

    std::expected<void, std::string> update(
        const graphics_device& device, const native_surface& parent,
        const std::optional<detail::mouse_dispatcher::tooltip_request>& wanted
    ) {
        if (std::exchange(closed_, false) && shown_) {
            dismissed_ = shown_->owner;
            hide();
        }

        if (!wanted) {
            dismissed_.reset();
        }

        if (shown_ && (!wanted || shown_->owner != wanted->owner)) {
            hide();
        }

        if (!wanted || dismissed_.lock() == wanted->owner) {
            return {};
        }

        dismissed_.reset();

        const auto* source = wanted->owner->theme_source();
        const float offset = untracked([&] { return source ? (*source)().tooltip_offset : default_theme().tooltip_offset; });
        const rect anchor{wanted->position.x, wanted->position.y, 0, offset};

        if (!shown_) {
            auto content = detail::tooltip_content(*wanted->owner->tooltip());
            detail::element_access::mount(content, detail::inherited_from(*wanted->owner));
            flush_updates();
            const aqr::size size = measure(content, parent.scale());
            auto popup = native_popup::create(parent, {
                                                          .anchor = anchor,
                                                          .side = popup_side::below,
                                                          .direction = wanted->owner->layout_direction(),
                                                          .size = size,
                                                          .grab = false,
                                                          .pointer = false,
                                                          .on_resize = [this](aqr::size) {
                                                              presentation_.resume();
                                                              needs_paint_ = true; },
                                                          .on_scale = [this](float) {
                                                              presentation_.resume();
                                                              needs_paint_ = true; },
                                                          .on_close = [this] { closed_ = true; },
                                                          .on_frame = {},
                                                          .on_mouse = {},
                                                          .on_key = {},
                                                          .on_focus = {},
                                                      });

            if (!popup) {
                detail::element_access::unmount(content);
                return std::unexpected(std::move(popup).error());
            }

            auto surface = window_surface::create(device, *popup, surface_alpha::transparent);

            if (!surface) {
                detail::element_access::unmount(content);
                return std::unexpected(std::move(surface).error());
            }

            shown_.emplace(wanted->owner, content, anchor, size, *std::move(popup), *std::move(surface));
            shown_->surface.on_ready([this] { presentation_.resume(); });
            needs_paint_ = true;
            accessibility_changed_ = true;
            return {};
        }

        aqr::size size = shown_->size;
        const auto updates = detail::element_access::updates(shown_->content);

        if (updates && updates->needs_layout) {
            size = measure(shown_->content, shown_->popup.scale());
        }

        if (anchor.x != shown_->anchor.x || anchor.y != shown_->anchor.y || anchor.height != shown_->anchor.height ||
            size.width != shown_->size.width || size.height != shown_->size.height) {
            shown_->anchor = anchor;
            shown_->size = size;
            shown_->popup.reposition(anchor, size);
        }

        return {};
    }

    std::expected<void, std::string> paint(const graphics_device& device) {
        if (!shown_ || presentation_.blocked() || !shown_->popup.configured()) {
            return {};
        }

        const auto updates = detail::element_access::updates(shown_->content);

        if (!needs_paint_ && !(updates && (updates->needs_paint || updates->needs_composite))) {
            return {};
        }

        const aqr::size size = shown_->popup.size();

        if (size.width <= 0 || size.height <= 0) {
            presentation_.defer(presentation_result::deferred);
            return {};
        }

        needs_paint_ = false;
        canvas frame(device.atlas(), shown_->popup.scale());
        frame.clear(color{}.with_alpha(0));
        detail::lay_out(shown_->content, {0, 0, size.width, size.height}, frame.scale());

        if (updates) {
            detail::begin_paint(*updates);
        }

        shown_->content.paint(frame);

        if (updates) {
            detail::end_paint(*updates);
        }

        const auto presented = shown_->surface.present(shown_->popup, frame);

        if (!presented) {
            return std::unexpected(presented.error());
        }

        presentation_.defer(*presented);
        needs_paint_ = *presented != presentation_result::presented;
        return {};
    }

private:
    struct shown {
        std::shared_ptr<detail::node> owner;
        element content;
        rect anchor;
        aqr::size size;
        native_popup popup;
        window_surface surface;
        a11y::node_id accessibility_id = a11y::new_node_id();
    };

    static aqr::size measure(const element& content, float scale) {
        const aqr::size size = content.measure(scale);
        content.arrange({0, 0, size.width, size.height});
        return size;
    }

    void hide() {
        if (!shown_) {
            return;
        }

        const auto content = shown_->content;
        shown_.reset();
        detail::element_access::unmount(content);
        needs_paint_ = false;
        presentation_.resume();
        accessibility_changed_ = true;
    }

public:
    bool accessibility_changed() const {
        if (accessibility_changed_) {
            return true;
        }

        if (!shown_) {
            return false;
        }

        const point placed = shown_->popup.position();
        const auto updates = detail::element_access::updates(shown_->content);
        return placed.x != described_position_.x || placed.y != described_position_.y || (updates && updates->needs_accessibility);
    }

    void describe_accessibility(a11y::tree_update& into, a11y::node& window_node) {
        accessibility_changed_ = false;

        if (!shown_) {
            return;
        }

        described_position_ = shown_->popup.position();

        if (const auto updates = detail::element_access::updates(shown_->content)) {
            updates->needs_accessibility = false;
        }

        const rect bounds{described_position_.x, described_position_.y, shown_->size.width, shown_->size.height};
        detail::describe_tooltip(*shown_->owner, shown_->content, shown_->accessibility_id, bounds, into, window_node.children);
    }

private:
    std::optional<shown> shown_;
    bool accessibility_changed_ = false;
    point described_position_;
    std::weak_ptr<detail::node> dismissed_;
    bool needs_paint_ = false;
    detail::presentation_schedule presentation_;
    bool closed_ = false;
};

class popup_stack {
public:
    popup_stack(std::function<native_window_token()> dialog_parent, std::function<std::shared_ptr<detail::window_services>()> services)
        : dialog_parent_(std::move(dialog_parent)), services_(std::move(services)) {}
    popup_stack(const popup_stack&) = delete;
    popup_stack& operator=(const popup_stack&) = delete;
    ~popup_stack() { close(); }

    void close() { close_from(0); }

    bool empty() const { return entries_.empty(); }

    bool focused() const {
        return std::ranges::any_of(entries_, [](const auto& entry) { return entry->focused; });
    }

    bool pressed(std::size_t level, const element& tree, const mouse_event& event) {
        if (level >= entries_.size()) {
            return false;
        }

        const auto& entry = *entries_[level];
        std::vector<std::shared_ptr<detail::node>> path;
        tree.hit_path(event.position, path);
        const bool on_owner = std::ranges::contains(path, entry.owner);
        const bool context_menu = entry.source == entry.owner->context_menu() || entry.source == entry.owner->part_menu();

        if (on_owner && (context_menu ? event.button == mouse_button::right : true)) {
            return false;
        }

        close_level_ = std::min(close_level_.value_or(level), level);
        return std::ranges::any_of(entries_ | std::views::drop(level), [](const auto& above) { return above->source->click == outside_click::closes; });
    }

    void set_window_focused(bool focused) {
        if (window_focused_ && !focused) {
            focus_lost_ = true;
        }

        window_focused_ = focused;
    }

    bool route_key(const key_event& event) {
        if (!routes_keys()) {
            return false;
        }

        key(*entries_.back(), event);
        return true;
    }

    std::expected<void, std::string> update(const graphics_device& device, const native_surface& window, const element& root) {
        if (std::exchange(focus_lost_, false) && !window_focused_ && !focused()) {
            close_from(0);
        }

        if (const auto level = std::exchange(close_level_, std::nullopt)) {
            close_from(*level);
        }

        for (std::size_t index = 0; index < entries_.size(); ++index) {
            const auto& entry = *entries_[index];
            const auto updates = detail::element_access::updates(tree(root, index));

            if (close_all_ || entry.dismissed || !updates || !entry.owner->mounted_in(*updates) || !entry.owner->owns_popup(entry.source) ||
                !untracked([&] { return entry.source->open(); })) {
                close_from(index);
                break;
            }
        }

        close_all_ = false;

        for (std::size_t level = 0; level <= entries_.size(); ++level) {
            auto wanted = detail::open_popups(tree(root, level));

            if (level < entries_.size()) {
                std::erase(wanted, detail::open_popup{entries_[level]->owner, entries_[level]->source});
            }

            if (wanted.empty()) {
                continue;
            }

            close_from(level);

            for (const auto& other : wanted | std::views::take(wanted.size() - 1)) {
                other.source->open.set(false);
            }

            if (auto opened = open(device, window, wanted.back()); !opened) {
                return opened;
            }
        }

        flush_updates();

        for (auto& entry : entries_) {
            aqr::size size = entry->size;
            const auto updates = detail::element_access::updates(entry->content);

            if (updates && updates->needs_layout) {
                size = measure(entry->content, entry->popup->scale());
            }

            const auto [anchor, offset] = placement(*entry);

            if (anchor.x != entry->anchor.x || anchor.y != entry->anchor.y || anchor.width != entry->anchor.width ||
                anchor.height != entry->anchor.height || offset.x != entry->offset.x || offset.y != entry->offset.y ||
                size.width != entry->size.width || size.height != entry->size.height) {
                entry->anchor = anchor;
                entry->offset = offset;
                entry->size = size;
                entry->popup->reposition(anchor, size, offset);
            }

            detail::set_window_focus(entry->content, entry->focused || (entry == entries_.back() && routes_keys()));
            detail::set_window_active(entry->content, window_focused_ || focused());
            entry->needs_paint = entry->mouse.refresh(entry->content) || entry->needs_paint;
            entry->popup->set_cursor(entry->mouse.cursor());
        }

        return {};
    }

    struct accessible_popup {
        std::shared_ptr<detail::node> owner;
        element content;
        point origin;
    };

    std::vector<accessible_popup> accessible_popups() const {
        std::vector<accessible_popup> result;
        point origin;

        for (const auto& entry : entries_) {
            const point placed = entry->popup->position();
            origin = {origin.x + placed.x, origin.y + placed.y};
            result.push_back({entry->owner, entry->content, origin});
        }

        return result;
    }

    bool accessibility_changed() const {
        return accessibility_changed_ || std::ranges::any_of(entries_, [](const auto& entry) {
                   const point placed = entry->popup->position();
                   const auto updates = detail::element_access::updates(entry->content);
                   return placed.x != entry->described_position.x || placed.y != entry->described_position.y || (updates && updates->needs_accessibility);
               });
    }

    void accessibility_described() {
        accessibility_changed_ = false;

        for (auto& entry : entries_) {
            entry->described_position = entry->popup->position();

            if (const auto updates = detail::element_access::updates(entry->content)) {
                updates->needs_accessibility = false;
            }
        }
    }

    std::expected<void, std::string> paint(const graphics_device& device) {
        for (auto& shown : entries_) {
            if (!shown->popup->configured()) {
                continue;
            }

            if (auto painted = paint_one(device, *shown); !painted) {
                return painted;
            }

            shown->popup->set_text_input(detail::input_method_state(shown->content));
        }

        return {};
    }

private:
    struct entry {
        std::shared_ptr<detail::node> owner;
        std::shared_ptr<detail::popup_source> source;
        element content;
        rect anchor;
        point offset;
        aqr::size size;
        detail::mouse_dispatcher mouse;
        detail::touch_dispatcher touch;
        detail::dismissing_click dismissing;
        bool focused = false;
        bool dismissed = false;
        std::size_t level = 0;
        bool needs_paint = true;
        detail::presentation_schedule presentation;
        point described_position;
        std::optional<detail::kept_frame> kept;
        std::optional<native_popup> popup;
        std::optional<window_surface> surface;
    };

    static popup_placement placement(const entry& target) {
        const auto& source = *target.source;
        auto result = source.placement ? source.placement() : popup_placement{.anchor = source.anchor.value_or(target.owner->bounds()), .offset = {}};
        result.anchor = target.owner->to_window(result.anchor);
        return result;
    }

    std::expected<void, std::string> paint_one(const graphics_device& device, entry& target) {
        const auto updates = detail::element_access::updates(target.content);

        if (target.presentation.blocked() || (!target.needs_paint && !(updates && (updates->needs_paint || updates->needs_composite)))) {
            return {};
        }

        const aqr::size size = target.popup->size();

        if (size.width <= 0 || size.height <= 0) {
            target.presentation.defer(presentation_result::deferred);
            return {};
        }

        const bool composited = !target.needs_paint && updates && detail::composite_kept(target.kept, *updates, size, target.popup->scale());

        if (!composited) {
            target.needs_paint = false;
            canvas frame(device.atlas(), target.popup->scale());
            frame.clear(color{}.with_alpha(0));
            detail::lay_out(target.content, {0, 0, size.width, size.height}, frame.scale());

            if (updates) {
                detail::begin_child_surfaces(*updates);
                detail::begin_paint(*updates);
            }

            target.content.paint(frame);

            if (updates) {
                detail::end_child_surfaces(*updates);
                detail::end_paint(*updates);
            }

            target.kept = detail::kept_frame{.drawing = std::move(frame), .size = size};
        }

        const auto presented = target.surface->present(*target.popup, target.kept->drawing);

        if (!presented) {
            return std::unexpected(presented.error());
        }

        if (*presented != presentation_result::presented) {
            target.needs_paint = true;
            target.presentation.defer(*presented);
            return {};
        }

        if (updates && !composited) {
            detail::presented_child_surfaces(*updates);
        }

        return {};
    }

    bool routes_keys() const {
        return !entries_.empty() && entries_.back()->source->grab && window_focused_ && !focused();
    }

    void pointer(entry& target, const mouse_event& event) {
        const detail::file_dialog_parent_scope parent(dialog_parent_);
        const detail::input_window_scope window(services_());

        if (event.type == mouse_event_type::press) {
            target.needs_paint |= target.mouse.flush_scroll_layout(target.content);
        }

        if (target.dismissing.drops(event, [&] { return pressed(target.level + 1, target.content, event); })) {
            return;
        }

        target.needs_paint = target.mouse.dispatch(target.content, event, true) || target.needs_paint;
    }

    static void key(entry& target, const key_event& event) {
        target.needs_paint |= target.mouse.flush_scroll_layout(target.content);
        const bool used = detail::dispatch_key(target.content, event);
        target.needs_paint = used || target.needs_paint;

        if (!used && event.type == key_event_type::press && event.key == key::escape) {
            target.dismissed = true;
        }
    }

    const element& tree(const element& root, std::size_t level) const {
        return level == 0 ? root : entries_[level - 1]->content;
    }

    std::expected<void, std::string> open(const graphics_device& device, const native_surface& window, const detail::open_popup& wanted) {
        auto opened = std::make_unique<entry>();
        entry& target = *opened;
        target.owner = wanted.owner;
        target.source = wanted.source;
        target.level = entries_.size();
        target.touch = detail::touch_dispatcher([this, &target](const mouse_event& event) { pointer(target, event); });
        target.content = detail::popup_content(*target.source);
        detail::element_access::mount(target.content, detail::inherited_from(*target.owner));
        const auto updates = detail::element_access::updates(target.content);
        updates->close_popups = [this] { close_all_ = true; };
        updates->services = std::make_shared<detail::window_services>();

        if (const auto owning_window = services_()) {
            updates->services->set_clipboard_text = owning_window->set_clipboard_text;
            updates->services->request_clipboard_text = owning_window->request_clipboard_text;
            updates->services->set_primary_selection_text = owning_window->set_primary_selection_text;
            updates->services->request_primary_selection_text = owning_window->request_primary_selection_text;
        }

        updates->services->create_child_surface = [&target]() -> std::expected<native_child_surface, std::string> {
            if (!target.popup) {
                return std::unexpected("The popup isn't open");
            }

            return native_child_surface::create(*target.popup);
        };
        updates->services->show_edit_menu = [&target](point position, std::vector<edit_menu_item> items) {
            return target.popup && target.popup->show_edit_menu(position, std::move(items));
        };
        updates->services->dmabuf_formats = [&device] { return device.dmabuf_formats(); };
        updates->services->drm_nodes = [&device] { return device.drm_nodes(); };
        detail::focus_first(target.content);

        if (target.source->show_focus && target.source->show_focus()) {
            detail::set_focus_visible(*detail::element_access::updates(target.content), true);
        }

        flush_updates();

        const native_surface& parent = entries_.empty() ? window : *entries_.back()->popup;
        const auto [anchor, offset] = placement(target);
        target.anchor = anchor;
        target.offset = offset;
        target.size = measure(target.content, parent.scale());
        const auto pan = [this, &target](const pan_event& event) {
            const detail::file_dialog_parent_scope parent(dialog_parent_);
            const detail::input_window_scope window(services_());
            target.needs_paint |= target.mouse.flush_scroll_layout(target.content);
            const bool handled = target.touch.dispatch(target.content, event);
            target.needs_paint = handled || target.needs_paint;
            return handled;
        };
        auto popup = native_popup::create(parent, {
                                                      .anchor = target.anchor,
                                                      .side = target.source->side,
                                                      .direction = target.owner->layout_direction(),
                                                      .offset = target.offset,
                                                      .size = target.size,
                                                      .grab = target.source->grab,
                                                      .pointer = true,
                                                      .on_resize = [&target](aqr::size) {
                                                          target.presentation.resume();
                                                          target.needs_paint = true; },
                                                      .on_scale = [&target](float) {
                                                          target.presentation.resume();
                                                          target.needs_paint = true; },
                                                      .on_close = [&target] { target.dismissed = true; },
                                                      .on_frame = {},
                                                      .on_mouse = [this, &target](const mouse_event& event) { pointer(target, event); },
                                                      .on_touch = [this, &target](const touch_event& event) {
                                                          const detail::file_dialog_parent_scope parent(dialog_parent_);
                                                          const detail::input_window_scope window(services_());
                                                          target.needs_paint |= target.mouse.flush_scroll_layout(target.content);
                                                          target.needs_paint = target.touch.dispatch(target.content, event) || target.needs_paint; },
                                                      .on_pan = pan,
                                                      .on_pinch = [this, &target](const pinch_event& event) {
                                                          const detail::file_dialog_parent_scope parent(dialog_parent_);
                                                          const detail::input_window_scope window(services_());
                                                          target.needs_paint |= target.mouse.flush_scroll_layout(target.content);
                                                          target.needs_paint = target.touch.dispatch(target.content, event) || target.needs_paint; },
                                                      .on_key = [this, &target](const key_event& event) {
                                                          const detail::file_dialog_parent_scope parent(dialog_parent_);
                                                          const detail::input_window_scope window(services_());
                                                          key(target, event); },
                                                      .on_focus = [&target](bool focused) { target.focused = focused; },
                                                      .on_text_input = [this, &target](const text_input_event& event) {
                                                          const detail::file_dialog_parent_scope parent(dialog_parent_);
                                                          const detail::input_window_scope window(services_());
                                                          target.needs_paint |= target.mouse.flush_scroll_layout(target.content);
                                                          target.needs_paint = detail::dispatch_text_input(target.content, event) || target.needs_paint; },
                                                      .on_pan_or_scroll = pan,
                                                  });

        if (!popup) {
            close(target);
            return std::unexpected(std::move(popup).error());
        }

        target.popup.emplace(*std::move(popup));
        auto surface = window_surface::create(device, *target.popup, surface_alpha::transparent);

        if (!surface) {
            close(target);
            return std::unexpected(std::move(surface).error());
        }

        target.surface.emplace(*std::move(surface));
        target.surface->on_ready([&target] { target.presentation.resume(); });
        entries_.push_back(std::move(opened));
        accessibility_changed_ = true;
        return {};
    }

    // The compositor requires popups to close from the top of the chain.
    void close_from(std::size_t index) {
        if (entries_.size() > index) {
            accessibility_changed_ = true;
        }

        while (entries_.size() > index) {
            close(*entries_.back());
            entries_.pop_back();
        }
    }

    static void close(entry& target) {
        if (const auto updates = detail::element_access::updates(target.content)) {
            detail::release_child_surfaces(*updates);
        }

        target.surface.reset();
        target.popup.reset();
        detail::element_access::unmount(target.content);

        if (target.owner->owns_popup(target.source) && untracked([&] { return target.source->open(); })) {
            target.source->open.set(false);
        }
    }

    static aqr::size measure(const element& content, float scale) {
        const aqr::size size = content.measure(scale);
        content.arrange({0, 0, size.width, size.height});
        return size;
    }

    std::function<native_window_token()> dialog_parent_;
    std::function<std::shared_ptr<detail::window_services>()> services_;
    std::vector<std::unique_ptr<entry>> entries_;
    bool accessibility_changed_ = false;
    bool close_all_ = false;
    std::optional<std::size_t> close_level_;
    bool window_focused_ = false;
    bool focus_lost_ = false;
};

namespace detail {

export std::optional<window_edge> edge_at(point position, aqr::size size, float border) {
    const bool top = position.y < border;
    const bool bottom = position.y >= size.height - border;
    const bool left = position.x < border;
    const bool right = position.x >= size.width - border;

    if (top && left) {
        return window_edge::top_left;
    }

    if (top && right) {
        return window_edge::top_right;
    }

    if (bottom && left) {
        return window_edge::bottom_left;
    }

    if (bottom && right) {
        return window_edge::bottom_right;
    }

    if (top) {
        return window_edge::top;
    }

    if (bottom) {
        return window_edge::bottom;
    }

    if (left) {
        return window_edge::left;
    }

    if (right) {
        return window_edge::right;
    }

    return std::nullopt;
}

export cursor_shape resize_cursor(window_edge edge) {
    switch (edge) {
    case window_edge::top:
        return cursor_shape::resize_top;
    case window_edge::bottom:
        return cursor_shape::resize_bottom;
    case window_edge::left:
        return cursor_shape::resize_left;
    case window_edge::right:
        return cursor_shape::resize_right;
    case window_edge::top_left:
        return cursor_shape::resize_top_left;
    case window_edge::top_right:
        return cursor_shape::resize_top_right;
    case window_edge::bottom_left:
        return cursor_shape::resize_bottom_left;
    case window_edge::bottom_right:
        return cursor_shape::resize_bottom_right;
    }
    return cursor_shape::arrow;
}

}

class window_host {
public:
    window_host(const window& target, const graphics_device& device)
        : target_(target), device_(device), popups_([this] { return dialog_parent(); }, [this] { return services_; }) {}

    std::expected<void, std::string> show(const native_display& display, const native_window* parent = nullptr, bool modal = false, std::optional<point> follow_drag = std::nullopt) {
        modal_ = modal;
        auto shown = detail::window_access::layer(target_) ? show_layer(display) : show_window(display, parent, modal, follow_drag);

        if (!shown) {
            return shown;
        }

        native_top_level& top = top_level();
        *services_ = {
            .set_clipboard_text = [&top](std::string text) { top.set_clipboard_text(std::move(text)); },
            .request_clipboard_text = [&top](std::function<void(std::string)> on_text) { top.request_clipboard_text(std::move(on_text)); },
            .set_clipboard = [&top](std::vector<clipboard_format> formats) { top.set_clipboard(std::move(formats)); },
            .clipboard_mime_types = [&top] { return top.clipboard_mime_types(); },
            .request_clipboard = [&top](std::string mime_type, std::function<void(std::optional<std::vector<std::byte>>)> on_data) { top.request_clipboard(mime_type, std::move(on_data)); },
            .set_primary_selection_text = [&top](std::string text) { top.set_primary_selection_text(std::move(text)); },
            .request_primary_selection_text = [&top](std::function<void(std::string)> on_text) { top.request_primary_selection_text(std::move(on_text)); },
            .start_drag = [&top](native_drag drag) { return top.start_drag(std::move(drag)); },
            .carries_windows = [&top] { return top.carries_windows(); },
            .show_edit_menu = [&top](point position, std::vector<edit_menu_item> items) { return top.show_edit_menu(position, std::move(items)); },
            .close = [this] { request_close(); },
            .create_child_surface = [&top] { return native_child_surface::create(top); },
            .dmabuf_formats = [this] { return device_.dmabuf_formats(); },
            .drm_nodes = [this] { return device_.drm_nodes(); },
        };

        if (window_) {
            native_window& shown_window = *window_;
            services_->begin_move = [&shown_window] { shown_window.begin_move(); };
            services_->show_window_menu = [&shown_window](point position) { shown_window.show_window_menu(position); };
            services_->minimize = [&shown_window] { shown_window.minimize(); };
            services_->toggle_maximized = [&shown_window] { shown_window.set_maximized(!shown_window.state().maximized); };
        }

        if (const auto updates = detail::element_access::updates(target_.root())) {
            updates->services = services_;
        }

        auto surface = window_surface::create(device_, top, target_.transparent() ? surface_alpha::transparent : surface_alpha::opaque);

        if (!surface) {
            return std::unexpected(std::move(surface).error());
        }

        surface_.emplace(*std::move(surface));
        surface_->on_ready([this] { presentation_.resume(); });
        return {};
    }

    window_host(const window_host&) = delete;
    window_host& operator=(const window_host&) = delete;

    ~window_host() {
        popups_.close();

        if (const auto updates = detail::element_access::updates(target_.root())) {
            detail::release_child_surfaces(*updates);
        }

        *services_ = {};
    }

    const window& target() const { return target_; }

    void on_unused_key(std::function<bool(const key_event&)> handler) { unused_key_ = std::move(handler); }

    bool open() const { return !*closing_; }

    void request_close() {
        if (*closing_ || !pending_close_.expired()) {
            return;
        }

        const auto handler = target_.on_close_request();

        if (!handler) {
            *closing_ = true;
            return;
        }

        detail::invoke_callback(handler, detail::window_access::make_close_request(closing_, pending_close_));
    }

    native_window_token dialog_parent() const { return has_window() ? top_level().token() : native_window_token(); }

    const std::shared_ptr<detail::window_services>& services() const { return services_; }

    bool has_window() const { return window_ || layer_; }

    a11y::node_id accessibility_id() const { return accessibility_id_; }

    const native_top_level& native() const { return top_level(); }

    const native_window* native_window_of() const { return window_ ? &*window_ : nullptr; }

    bool mapped() const { return painted_background_.has_value(); }

    void set_blocker(window_host* dialog, bool file_dialog) {
        if ((dialog || file_dialog) && !blocker_ && !file_dialog_blocks_) {
            popups_.close();
            edge_.reset();
            needs_paint_ = mouse_.dispatch(target_.root(), {.type = mouse_event_type::leave}) || needs_paint_;
        }

        if (blocker_ != dialog || file_dialog_blocks_ != file_dialog) {
            accessibility_changed_ = true;
            needs_paint_ = true;
        }

        blocker_ = dialog;
        file_dialog_blocks_ = file_dialog;
    }

    bool blocked() const { return blocker_ || file_dialog_blocks_ || (has_window() && detail::modal_file_dialog_over(top_level().token())); }

    bool frame_due() const { return !presentation_.blocked() && !frame_requested_ && top_level().configured(); }

    bool ready() const { return needs_paint_ && !presentation_.blocked() && top_level().configured(); }

    std::string accessibility_language() const {
        auto tag = current_locale().language;
        return tag.empty() ? aqr::language() : tag;
    }

    bool accessibility_changed() const {
        const auto updates = detail::element_access::updates(target_.root());
        return accessibility_changed_ || (updates && updates->needs_accessibility) || popups_.accessibility_changed() || tooltip_.accessibility_changed() ||
               described_locale_ != untracked([this] { return accessibility_language(); });
    }

    a11y::node_id describe_accessibility(a11y::tree_update& into) {
        accessibility_changed_ = false;

        if (const auto updates = detail::element_access::updates(target_.root())) {
            updates->needs_accessibility = false;
        }

        accessibility_targets_.clear();
        a11y::node described;
        described.role = modal_ ? a11y::role::dialog : a11y::role::window;
        described.name = untracked([this] { return target_.title(); });
        described_locale_ = untracked([this] { return accessibility_language(); });
        described.locale = described_locale_;
        described.active = (focused_ || popups_.focused() || keyboard_returning_) && !blocked();
        described.modal = modal_;
        const aqr::size size = has_window() ? top_level().size() : aqr::size{};
        described.bounds = {0, 0, size.width, size.height};
        described.children = detail::collect_accessibility(target_.root(), into, accessibility_targets_);
        describe_popups(into, described);
        tooltip_.describe_accessibility(into, described);
        into.nodes.emplace_back(accessibility_id_, std::move(described));
        return accessibility_id_;
    }

    bool perform_accessibility_action(const a11y::action_request& request) {
        if (blocked()) {
            return false;
        }

        const auto scope = input_scope();
        flush_scroll_layout();
        bool performed = false;

        if (accessibility_targets_.contains(request.target)) {
            performed = detail::perform_accessibility_action(target_.root(), accessibility_targets_, request);
        } else {
            const auto popups = popup_targets_;

            for (const auto& [content, targets] : popups) {
                if (targets.contains(request.target)) {
                    performed = detail::perform_accessibility_action(content, targets, request);
                }
            }
        }

        if (performed) {
            needs_paint_ = true;
        }

        return performed;
    }

    std::expected<void, std::string> prepare() {
        if (const auto updates = detail::element_access::updates(target_.root())) {
            updates->services = services_;
        }

        // Initial decoration state is unavailable until the compositor sends the first configure event.
        if (window_ && !decorations_known_ && window_->configured()) {
            decorations_known_ = true;
            detail::window_access::follow_decorations(target_, window_->server_decorated());
            flush_updates();
        }

        if (!popups_.empty()) {
            const auto scope = input_scope();
            flush_scroll_layout();
        }

        if (blocked()) {
            popups_.close();
        } else if (auto updated = popups_.update(device_, top_level(), target_.root()); !updated) {
            return updated;
        }

        needs_paint_ = detail::set_window_focus(target_.root(), (focused_ || popups_.focused()) && !blocked()) || needs_paint_;
        detail::set_window_active(target_.root(), (focused_ || popups_.focused()) && !blocked());
        follow_keyboard();
        follow_window();
        return {};
    }

    bool take_reported() { return std::exchange(reported_changed_, false); }

    // The compositor sends the next frame callback only after a commit.
    void start_frame() {
        if (!frame_requested_) {
            needs_paint_ = true;
        }
    }

    std::expected<void, std::string> paint() {
        native_top_level& shown = top_level();
        {
            const auto scope = input_scope();
            needs_paint_ = mouse_.refresh(target_.root()) || needs_paint_;
        }

        const cursor_shape over_content = target_.cursor_hidden() ? cursor_shape::hidden : mouse_.cursor();
        shown.set_cursor(edge_ ? detail::resize_cursor(*edge_) : over_content);
        auto wanted = mouse_.tooltip();

        if (popups_.empty()) {
            keyboard_tooltip_.refresh(target_.root());
        } else {
            keyboard_tooltip_.refresh({});
        }

        if (!wanted) {
            wanted = keyboard_tooltip_.tooltip();
        }

        if (auto updated = tooltip_.update(device_, shown, wanted); !updated) {
            return updated;
        }

        const color background = window_background(target_);

        if (!painted_background_ || painted_background_->r != background.r || painted_background_->g != background.g ||
            painted_background_->b != background.b || painted_background_->a != background.a) {
            needs_paint_ = true;
        }

        const auto updates = detail::element_access::updates(target_.root());

        if (updates) {
            needs_paint_ = needs_paint_ || updates->needs_paint;
        }

        const bool needs_composite = updates && updates->needs_composite;

        if ((needs_paint_ || needs_composite) && !presentation_.blocked() && shown.configured()) {
            const auto size = shown.size();

            if (size.width <= 0 || size.height <= 0) {
                frame_requested_ = false;
                presentation_.defer(presentation_result::deferred);
                return {};
            }

            const bool composited = !needs_paint_ && detail::composite_kept(kept_, *updates, size, shown.scale());

            if (!composited) {
                needs_paint_ = false;
                canvas frame(device_.atlas(), shown.scale());
                paint_window(target_, shown.size(), frame);

                if (window_) {
                    fit_window(frame);
                } else {
                    fit_layer(frame.scale());
                }

                kept_ = detail::kept_frame{.drawing = std::move(frame), .size = shown.size()};
            }

            // Compositors can stop frame callbacks for hidden windows.
            if (!frame_requested_ && animations_running()) {
                shown.request_frame();
                frame_requested_ = true;
            }

            const auto presented = surface_->present(shown, kept_->drawing);

            if (!presented) {
                return std::unexpected(presented.error());
            }

            if (*presented != presentation_result::presented) {
                needs_paint_ = true;
                frame_requested_ = false;
                presentation_.defer(*presented);
                return {};
            }

            if (const auto painted = detail::element_access::updates(target_.root()); painted && !composited) {
                detail::presented_child_surfaces(*painted);
            }

            painted_background_ = kept_->drawing.clear_color();
            needs_paint_ = mouse_.refresh(target_.root()) || needs_paint_;
        }

        if (auto painted = tooltip_.paint(device_); !painted) {
            return painted;
        }

        if (auto painted = popups_.paint(device_); !painted) {
            return painted;
        }

        shown.set_text_input(detail::input_method_state(target_.root()));
        return {};
    }

private:
    std::expected<void, std::string> show_window(const native_display& display, const native_window* parent, bool modal, std::optional<point> follow_drag) {
        const float scale = parent ? parent->scale() : 1.0f;
        native_window_options options{
            .title = target_.title(),
            .app_id = target_.app_id(),
            .session_name = target_.session_name(),
            .session_reason = target_.session_reason(),
            .tag = target_.tag(),
            .size = detail::opening_size(target_, modal, scale),
            .parent = parent,
            .modal = modal,
            .decorations = untracked([this] { return target_.decorations(); }),
            .follow_drag = follow_drag,
            .on_state = [this](window_state state) {
                presentation_.resume();
                frame_requested_ = false;
                follow_state(state); },
            .on_actions = [this](window_actions actions) { follow_actions(actions); },
        };
        connect(options);
        auto created = native_window::create(display, std::move(options));

        if (!created) {
            return std::unexpected(std::move(created).error());
        }

        window_.emplace(*std::move(created));
        native_window& shown = *window_;
        title_binding_.emplace([this] {
            window_->set_title(target_.title());
            accessibility_changed_ = true;
        });
        limits_binding_.emplace([this] {
            std::ignore = target_.min_size();
            std::ignore = target_.max_size();
            std::ignore = target_.resizable();
            needs_paint_ = true;
        });
        decorations_binding_.emplace([this] { window_->set_decorations(target_.decorations()); });
        follow_actions(shown.actions());
        maximized_binding_.emplace([this] {
            if (const auto& source = target_.maximized(); source && (*source)() != reported_.maximized) {
                window_->set_maximized(!reported_.maximized);
            }
        });
        fullscreen_binding_.emplace([this] {
            const auto& source = target_.fullscreen();
            const std::string monitor = target_.fullscreen_monitor();

            if (source && (*source)() != reported_.fullscreen) {
                fullscreen_monitor_ = monitor;
                window_->set_fullscreen(!reported_.fullscreen, monitor);
            } else if (reported_.fullscreen && monitor != fullscreen_monitor_) {
                fullscreen_monitor_ = monitor;
                window_->set_fullscreen(true, monitor);
            }
        });
        icon_binding_.emplace([this] {
            const aqr::image icon = target_.icon();

            if (icon.empty() && !icon_set_) {
                return;
            }

            icon_set_ = !icon.empty();
            window_->set_icon(icon.width(), icon.height(), icon.rgba());
        });
        return {};
    }

    std::expected<void, std::string> show_layer(const native_display& display) {
        const auto& layer = *detail::window_access::layer(target_);
        const layer_settings settings = untracked([&layer] { return layer.current(); });
        requested_layer_size_ = layer_content_size(settings.anchors, {}, 1);
        native_layer_options options{
            .layer_namespace = layer.layer_namespace,
            .monitor = layer.monitor,
            .settings = settings,
            .size = *requested_layer_size_,
        };
        connect(options);
        auto created = native_layer_surface::create(display, std::move(options));

        if (!created) {
            return std::unexpected(std::move(created).error());
        }

        layer_.emplace(*std::move(created));
        layer_binding_.emplace([this] {
            layer_->set_settings(detail::window_access::layer(target_)->current());
            needs_paint_ = true;
        });
        return {};
    }

    aqr::size layer_content_size(layer_anchors anchors, aqr::size current, float scale) const {
        if (detail::window_access::size_set(target_)) {
            return untracked([this] { return target_.size(); });
        }

        detail::element_access::prepare(target_.root());
        const bool stretched = anchors.left && anchors.right && current.width > 0;
        const float width = stretched ? current.width : std::ceil(bounded_preferred(target_.root().measure_width(scale)));
        return {width, std::ceil(bounded_preferred(target_.root().measure_height(width, scale)))};
    }

    template <class Options>
    void connect(Options& options) {
        options.on_resize = [this](aqr::size) {
            presentation_.resume();
            frame_requested_ = false;
            needs_paint_ = true;
            accessibility_changed_ = true;
        };
        options.on_scale = [this](float) {
            presentation_.resume();
            frame_requested_ = false;
            needs_paint_ = true;
        };
        options.on_close = [this] { request_close(); };
        options.on_mouse = [this](const mouse_event& event) { mouse(event); };
        options.on_touch = [this](const touch_event& event) {
            if (blocked()) {
                if (event.type == touch_event_type::down) {
                    activate_blocker();
                }

                return;
            }

            const auto scope = input_scope();
            flush_scroll_layout();
            needs_paint_ = touch_.dispatch(target_.root(), event) || needs_paint_;
        };
        const auto pan = [this](const pan_event& event) {
            if (blocked()) {
                return true;
            }

            const auto scope = input_scope();
            flush_scroll_layout();
            const bool handled = touch_.dispatch(target_.root(), event);
            needs_paint_ = handled || needs_paint_;
            return handled;
        };
        options.on_pan = pan;
        options.on_pan_or_scroll = pan;
        options.on_pinch = [this](const pinch_event& event) {
            if (blocked()) {
                return;
            }

            const auto scope = input_scope();
            flush_scroll_layout();
            needs_paint_ = touch_.dispatch(target_.root(), event) || needs_paint_;
        };
        options.on_drop = [this](const drop_event& event) -> std::optional<drop_answer> {
            if (blocked() && event.phase != drop_phase::leave) {
                return std::nullopt;
            }

            const auto scope = input_scope();
            flush_scroll_layout();
            return drops_.dispatch(target_.root(), event);
        };
        options.on_key = [this](const key_event& event) { key(event); };
        options.on_focus = [this](bool focused) {
            popups_.set_window_focused(focused);
            focused_ = focused;
            accessibility_changed_ = true;
            needs_paint_ = detail::set_window_focus(target_.root(), focused && !blocked()) || needs_paint_;
            detail::set_window_active(target_.root(), focused && !blocked());
        };
        options.on_text_input = [this](const text_input_event& event) {
            if (blocked()) {
                return;
            }

            const auto scope = input_scope();
            flush_scroll_layout();
            needs_paint_ = detail::dispatch_text_input(target_.root(), event) || needs_paint_;
        };
        options.on_frame = [this] {
            presentation_.resume();
            frame_requested_ = false;
        };
        options.on_monitors = [this](std::vector<std::string> names) {
            if (const auto& target = target_.current_monitors(); target && untracked(*target) != names) {
                target->set(std::move(names));
            }
        };
    }

    struct input_scope_guard {
        detail::file_dialog_parent_scope dialogs;
        detail::input_window_scope window;
    };
    input_scope_guard input_scope() const {
        return {detail::file_dialog_parent_scope([this] { return dialog_parent(); }), detail::input_window_scope(services_)};
    }

    void flush_scroll_layout() { needs_paint_ |= mouse_.flush_scroll_layout(target_.root()); }

    void fit_window(canvas& frame) {
        native_window& shown = *window_;
        auto limits = detail::window_size_limits(target_, frame.scale());
        // The compositor applies a new minimum only on the next resize.
        const aqr::size current = shown.size();
        const aqr::size grown{std::max(current.width, std::ceil(limits.min.width)), std::max(current.height, std::ceil(limits.min.height))};

        if (target_.resizable() && (grown.width != current.width || grown.height != current.height) && shown.resize(grown)) {
            frame = canvas(device_.atlas(), shown.scale());
            paint_window(target_, shown.size(), frame);
        }

        if (!target_.resizable()) {
            limits = {.min = shown.size(), .max = shown.size()};
        }

        if (limits != applied_limits_) {
            shown.set_size_limits(limits.min, limits.max);
            applied_limits_ = limits;
        }
    }

    void fit_layer(float scale) {
        const auto& layer = *detail::window_access::layer(target_);
        const aqr::size wanted = layer_content_size(untracked([&layer] { return layer.anchors(); }), layer_->size(), scale);

        if (!requested_layer_size_ || wanted.width != requested_layer_size_->width || wanted.height != requested_layer_size_->height) {
            requested_layer_size_ = wanted;
            layer_->request_size(wanted);
        }
    }

    native_top_level& top_level() { return window_ ? static_cast<native_top_level&>(*window_) : *layer_; }
    const native_top_level& top_level() const { return window_ ? static_cast<const native_top_level&>(*window_) : *layer_; }

    std::optional<window_edge> resize_edge(point position) const {
        if (!window_) {
            return std::nullopt;
        }

        const window_state state = window_->state();

        if (window_->server_decorated() || state.maximized || state.fullscreen || !target_.resizable()) {
            return std::nullopt;
        }

        return detail::edge_at(position, window_->size(), target_.style().resize_border);
    }

    void describe_popups(a11y::tree_update& into, a11y::node& window_node) {
        popup_targets_.clear();
        std::optional<a11y::node_id> popup_focus;

        for (const auto& shown : popups_.accessible_popups()) {
            a11y::tree_update part{.nodes = {}, .root = 0, .focus = {}};
            detail::accessibility_targets targets;
            auto top = detail::collect_accessibility(shown.content, part, targets);

            for (auto& [id, described] : part.nodes) {
                a11y::translate(described, shown.origin);
            }

            if (part.focus) {
                popup_focus = part.focus;
            }

            const a11y::node_id owner = shown.owner->accessibility_id();
            const auto holder = std::ranges::find(into.nodes, owner, [](const auto& entry) { return entry.first; });
            auto& children = holder != into.nodes.end() ? holder->second.children : window_node.children;
            children.insert(children.end(), top.begin(), top.end());
            std::ranges::move(part.nodes, std::back_inserter(into.nodes));
            popup_targets_.emplace_back(shown.content, std::move(targets));
        }

        if (popup_focus) {
            into.focus = popup_focus;
        }

        popups_.accessibility_described();
    }

    // A compositor can report a temporary focus gap between a window and its popup.
    void follow_keyboard() {
        constexpr auto keyboard_return_time = std::chrono::milliseconds(300);
        const bool keyboard = focused_ || popups_.focused();

        if (had_keyboard_ && !keyboard) {
            keyboard_returning_ = true;
            keyboard_return_ = after(keyboard_return_time, [this] {
                keyboard_returning_ = false;
                accessibility_changed_ = true;
            });
        } else if (keyboard && keyboard_returning_) {
            keyboard_returning_ = false;
            keyboard_return_.stop();
        }

        had_keyboard_ = keyboard;
    }

    void follow_state(window_state state) {
        const window_state previous = std::exchange(reported_, state);

        if (const auto& target = target_.maximized(); target && state.maximized != previous.maximized) {
            target->set(state.maximized);
        }

        if (const auto& target = target_.fullscreen(); target && state.fullscreen != previous.fullscreen) {
            target->set(state.fullscreen);
        }

        if (const auto updates = detail::element_access::updates(target_.root())) {
            updates->reported_state.set(state);
        }

        detail::window_access::follow_decorations(target_, state.server_decorated);
        needs_paint_ = true;
    }

    void follow_window() {
        const auto report = [this]<class T>(const std::optional<signal<T>>& target, T value, auto same) {
            if (target && !same(untracked(*target), value)) {
                target->set(std::move(value));
                reported_changed_ = true;
            }
        };
        report(target_.focused(), (focused_ || popups_.focused()) && !blocked(), std::equal_to{});
        report(target_.current_size(), top_level().size(), [](aqr::size a, aqr::size b) { return a.width == b.width && a.height == b.height; });
        report(target_.scale(), top_level().scale(), std::equal_to{});
    }

    void follow_actions(window_actions actions) {
        if (const auto& target = target_.actions()) {
            target->set(actions);
        }

        if (const auto updates = detail::element_access::updates(target_.root())) {
            updates->offered_actions.set(actions);
        }

        needs_paint_ = true;
    }

    void mouse(const mouse_event& event) {
        if (blocked()) {
            if (event.type == mouse_event_type::press) {
                activate_blocker();
            }

            return;
        }

        const auto scope = input_scope();
        const auto& inspector = detail::installed_inspector();
        const auto handler = target_.on_mouse();

        if (inspector || handler || event.type == mouse_event_type::press) {
            flush_scroll_layout();
        }

        if (inspector && inspector->mouse(target_, event)) {
            needs_paint_ = true;
            return;
        }

        if (event.type == mouse_event_type::leave || event.type == mouse_event_type::cancel) {
            edge_.reset();
        } else if (event.type != mouse_event_type::scroll) {
            edge_ = resize_edge(event.position);
        }

        const bool notice = event.type == mouse_event_type::enter || event.type == mouse_event_type::leave || event.type == mouse_event_type::cancel;

        if (handler && detail::invoke_callback(handler, event) && !notice) {
            needs_paint_ = true;
            return;
        }

        if (edge_ && event.type == mouse_event_type::press && event.button == mouse_button::left) {
            window_->begin_resize(*edge_);
            return;
        }

        if (dismissing_.drops(event, [&] { return popups_.pressed(0, target_.root(), event); })) {
            return;
        }

        needs_paint_ = mouse_.dispatch(target_.root(), event, !inspector && !handler) || needs_paint_;
    }

    void key(const key_event& event) {
        if (blocked()) {
            if (event.type == key_event_type::press) {
                activate_blocker();
            }

            return;
        }

        const auto scope = input_scope();
        flush_scroll_layout();

        if (popups_.route_key(event)) {
            return;
        }

        if (const auto handler = target_.on_key(); handler && detail::invoke_callback(handler, event)) {
            needs_paint_ = true;
            return;
        }

        const auto result = detail::send_key(target_.root(), event);
        needs_paint_ = result.used || result.changed || needs_paint_;

        if (!result.used && event.type == key_event_type::press && unused_key_ && detail::invoke_callback(unused_key_, event)) {
            needs_paint_ = true;
            return;
        }

        const bool plain = !event.modifiers.control && !event.modifiers.alt && !event.modifiers.super && !event.modifiers.shift;
        const bool escape = !result.used && event.type == key_event_type::press && event.key == key::escape && plain;

        if (escape && keyboard_tooltip_.dismiss()) {
            needs_paint_ = true;
            return;
        }

        if (modal_ && escape) {
            request_close();
        }
    }

    void activate_blocker() {
        // Portal file dialogs belong to another process.
        if (!blocker_) {
            return;
        }

        window_host* top = blocker_;
        while (top->blocker_) {
            top = top->blocker_;
        }

        if (top->window_) {
            top->window_->activate();
        }
    }

    window target_;
    const graphics_device& device_;
    std::shared_ptr<bool> closing_ = std::make_shared<bool>(false);
    std::weak_ptr<const void> pending_close_;
    bool modal_ = false;
    window_host* blocker_ = nullptr;
    bool file_dialog_blocks_ = false;
    std::optional<window_edge> edge_;
    window_state reported_;
    bool icon_set_ = false;
    bool decorations_known_ = false;
    bool needs_paint_ = true;
    detail::presentation_schedule presentation_;
    bool frame_requested_ = false;
    std::optional<color> painted_background_;
    std::optional<detail::kept_frame> kept_;
    detail::mouse_dispatcher mouse_;
    detail::touch_dispatcher touch_{[this](const mouse_event& event) { mouse(event); }};
    detail::drop_dispatcher drops_;
    std::function<bool(const key_event&)> unused_key_;
    detail::keyboard_tooltip keyboard_tooltip_;
    detail::dismissing_click dismissing_;
    bool focused_ = false;
    bool reported_changed_ = false;
    popup_stack popups_;
    std::shared_ptr<detail::window_services> services_ = std::make_shared<detail::window_services>();
    std::optional<detail::window_limits> applied_limits_;
    const a11y::node_id accessibility_id_ = a11y::new_node_id();
    std::string described_locale_;
    detail::accessibility_targets accessibility_targets_;
    std::vector<std::pair<element, detail::accessibility_targets>> popup_targets_;
    bool accessibility_changed_ = true;
    bool had_keyboard_ = false;
    bool keyboard_returning_ = false;
    timer keyboard_return_;
    std::optional<native_window> window_;
    std::optional<native_layer_surface> layer_;
    std::optional<effect> layer_binding_;
    std::optional<aqr::size> requested_layer_size_;
    std::optional<effect> title_binding_;
    std::optional<effect> limits_binding_;
    std::optional<effect> decorations_binding_;
    std::optional<effect> maximized_binding_;
    std::optional<effect> fullscreen_binding_;
    std::string fullscreen_monitor_;
    std::optional<effect> icon_binding_;
    std::optional<window_surface> surface_;
    tooltip_popup tooltip_;
};

}

namespace aqr::detail {

export class app_service {
public:
    virtual ~app_service() = default;

    virtual void sync() = 0;

    virtual std::optional<wait_source> source() const = 0;
    virtual std::optional<std::chrono::steady_clock::time_point> deadline() const = 0;

    virtual void dispatch() = 0;

    virtual bool shortcut(const key_event& event) = 0;

    virtual std::string name() = 0;

    virtual std::string app_id() = 0;
};

export class window_runner {
public:
    static std::expected<std::unique_ptr<window_runner>, std::string> create(
        const window& main_window, const native_display& display, const graphics_device& device
    ) {
        auto wake = wake_event::create();

        if (!wake) {
            return std::unexpected(std::move(wake).error());
        }

        auto main = std::make_unique<window_host>(main_window, device);

        if (auto shown = main->show(display); !shown) {
            return std::unexpected(std::move(shown).error());
        }

        return std::unique_ptr<window_runner>(new window_runner(display, device, std::move(main), std::nullopt, *std::move(wake)));
    }

    static std::expected<std::unique_ptr<window_runner>, std::string> create(
        element root, const native_display& display, const graphics_device& device
    ) {
        auto wake = wake_event::create();

        if (!wake) {
            return std::unexpected(std::move(wake).error());
        }

        return std::unique_ptr<window_runner>(new window_runner(display, device, nullptr, std::move(root), *std::move(wake)));
    }

    window_runner(const window_runner&) = delete;
    window_runner& operator=(const window_runner&) = delete;

    ~window_runner() {
        set_ui_wake(nullptr);
        main_window_services().reset();
        file_dialogs_.reset();
        while (!secondary_.empty()) {
            close(secondary_.size() - 1);
        }

        if (accessibility_ && main_) {
            accessibility_->detach_window(main_->accessibility_id());
        }

        if (inspector_root_) {
            element_access::unmount(*inspector_root_);
        }

        if (current() == this) {
            current() = nullptr;
        }
    }

    static window_runner*& current() {
        static window_runner* shown = nullptr;
        return shown;
    }

    void close_all() {
        file_dialogs_.reset();
        while (!secondary_.empty()) {
            notify_closed(close(secondary_.size() - 1));
        }

        if (!main_) {
            return;
        }

        if (accessibility_) {
            accessibility_->detach_window(main_->accessibility_id());
        }

        const window target = main_->target();
        main_.reset();
        notify_closed(target);
    }

    void request_close(std::size_t index) { all_hosts().at(index)->request_close(); }

    void serve(std::unique_ptr<app_service> service) { service_ = std::move(service); }

    std::string app_id() const {
        if (main_ && !main_->target().app_id().empty()) {
            return main_->target().app_id();
        }

        return service_ ? service_->app_id() : std::string();
    }

    std::expected<bool, std::string> update(bool sync = true) {
        if (modal_error_) {
            return std::unexpected(*std::exchange(modal_error_, std::nullopt));
        }

        if (!running()) {
            return false;
        }

        run_timers(timer_clock::now());
        wake_.clear();
        run_posted();
        flush_updates();

        if (auto synced = sync ? sync_windows() : std::expected<void, std::string>{}; !synced) {
            return std::unexpected(std::move(synced).error());
        }

        update_blockers();
        const auto hosts = all_hosts();

        for (window_host* host : hosts) {
            if (auto prepared = host->prepare(); !prepared) {
                return std::unexpected(std::move(prepared).error());
            }
        }

        if (std::ranges::count_if(hosts, &window_host::take_reported) > 0) {
            flush_updates();
            reported_ = true;
        }

        if (animations_running() && std::ranges::any_of(hosts, &window_host::frame_due)) {
            advance_animations(std::chrono::steady_clock::now());
            flush_updates();

            for (window_host* host : hosts) {
                host->start_frame();
            }
        }

        for (window_host* host : hosts) {
            if (auto painted = host->paint(); !painted) {
                return std::unexpected(std::move(painted).error());
            }
        }

        if (std::exchange(detail::layout_wrote_signals, false)) {
            reported_ = true;
        }

        update_accessibility();

        if (service_) {
            service_->sync();
        }

        return running();
    }

    void update_in_modal_loop() {
        if (modal_error_) {
            return;
        }

        if (auto updated = update(display_.system_drag_active()); !updated) {
            modal_error_ = std::move(updated).error();
        }
    }

    std::expected<void, std::string> wait() {
        if (std::exchange(reported_, false) || std::ranges::any_of(all_hosts(), &window_host::ready) || waiting_to_open() ||
            std::ranges::any_of(all_hosts(), std::not_fn(&window_host::open))) {
            dispatch_accessibility();
            dispatch_event_sources();
            return {};
        }

        std::vector<wait_source> sources{wake_.source()};
        auto deadline = next_timer_deadline();
        wait_for_file_dialogs(sources, deadline);
        wait_for_notifications(sources, deadline);
        wait_for_settings(sources, deadline);
        prepare_event_sources(sources, deadline);

        if (service_) {
            if (const auto source = service_->source()) {
                sources.push_back(*source);
            }

            if (const auto due = service_->deadline(); due && (!deadline || *due < *deadline)) {
                deadline = due;
            }
        }

        if (accessibility_) {
            if (const auto source = accessibility_->source()) {
                sources.push_back(*source);
            }

            if (const auto due = accessibility_->deadline(); due && (!deadline || *due < *deadline)) {
                deadline = due;
            }
        }

        display_.wait(deadline, sources);

        if (auto dispatched = display_.dispatch(); !dispatched) {
            return dispatched;
        }

        dispatch_file_dialogs();
        dispatch_notifications();
        dispatch_settings();
        dispatch_accessibility();
        dispatch_event_sources();

        if (service_) {
            service_->dispatch();
        }

        return {};
    }

    void serve_accessibility(std::unique_ptr<accessibility_backend> backend) {
        if (accessibility_) {
            for (window_host* host : all_hosts()) {
                accessibility_->detach_window(host->accessibility_id());
            }
        }

        accessibility_ = std::move(backend);
        accessibility_changed_ = true;

        if (accessibility_) {
            for (window_host* host : all_hosts()) {
                accessibility_->attach_window(host->accessibility_id(), host->native().token());
            }
        }
    }

    a11y::tree_update accessibility_tree() {
        accessibility_changed_ = false;
        a11y::tree_update update{.nodes = {}, .root = application_id_, .focus = {}};
        a11y::node application;
        application.role = a11y::role::application;
        if (main_) {
            const auto& main = main_->target();
            application.name = main.app_id().empty() ? untracked([&] { return main.title(); }) : main.app_id();
        } else if (service_) {
            application.name = service_->name();
        }

        for (window_host* host : all_hosts()) {
            application.children.push_back(host->describe_accessibility(update));
        }

        update.nodes.emplace_back(application_id_, std::move(application));
        return update;
    }

    std::size_t window_count() const { return all_hosts().size(); }

    std::vector<window> windows() const {
        return all_hosts() | std::views::transform([](const window_host* host) { return host->target(); }) | std::ranges::to<std::vector>();
    }

    bool blocked(std::size_t index) const { return all_hosts().at(index)->blocked(); }

    window_state state(std::size_t index) const { return all_hosts().at(index)->native_window_of()->state(); }
    window_actions actions(std::size_t index) const { return all_hosts().at(index)->native_window_of()->actions(); }

private:
    struct shown_window {
        std::weak_ptr<window_request> request;
        std::shared_ptr<update_state> tree;
        window_host* parent = nullptr;
        bool modal = false;
        std::unique_ptr<window_host> host;
    };

    window_runner(
        const native_display& display, const graphics_device& device, std::unique_ptr<window_host> main, std::optional<element> root, wake_event wake
    )
        : display_(display), device_(device), main_(std::move(main)), root_(std::move(root)), wake_(std::move(wake)) {
        notifications_.emplace([this] { return app_id(); });
        file_dialogs_.emplace([this] {
            const auto hosts = all_hosts();
            return hosts.empty() ? native_window_token() : hosts.front()->dialog_parent();
        });

        if (main_) {
            main_window_services() = main_->services();
            follow_shortcuts(*main_);
        }

        if (const auto& inspector = installed_inspector()) {
            inspector_root_ = inspector->root();
            element_access::mount(*inspector_root_, inspector_theme_);
            flush_updates();
        }

        current() = this;
        set_ui_wake([this] { wake_.notify(); });
    }

    bool running() const { return !quit_requested() && (!main_ || main_->open()); }

    void follow_shortcuts(window_host& host) {
        host.on_unused_key([this, &host](const key_event& event) {
            if (const auto& inspector = installed_inspector(); inspector && inspector->shortcut(event)) {
                return true;
            }

            for (auto* other : all_hosts()) {
                if (other != &host && !other->blocked() && detail::find_application_shortcut(other->target().root(), event)) {
                    return true;
                }
            }

            return service_ && service_->shortcut(event);
        });
    }

    std::vector<window_host*> all_hosts() const {
        std::vector<window_host*> hosts;

        if (main_) {
            hosts.push_back(main_.get());
        }

        for (const auto& shown : secondary_) {
            hosts.push_back(shown.host.get());
        }

        return hosts;
    }

    bool hosting(const std::shared_ptr<window_request>& request) const {
        return std::ranges::any_of(secondary_, [&](const shown_window& shown) { return shown.request.lock() == request; });
    }

    std::vector<const element*> windowless_trees() const {
        std::vector<const element*> trees;

        for (const auto* tree : {&root_, &inspector_root_}) {
            if (*tree) {
                trees.push_back(&**tree);
            }
        }

        return trees;
    }

    bool waiting_to_open() const {
        for (const element* tree : windowless_trees()) {
            if (std::ranges::any_of(open_windows(*tree), [this](const auto& request) { return !hosting(request); })) {
                return true;
            }
        }

        return std::ranges::any_of(all_hosts(), [this](const window_host* host) {
            return host->mapped() && std::ranges::any_of(open_windows(host->target().root()), [this](const auto& request) {
                       return !hosting(request);
                   });
        });
    }

    window close(std::size_t index) {
        accessibility_changed_ = true;
        const window target = secondary_[index].host->target();

        if (accessibility_) {
            accessibility_->detach_window(secondary_[index].host->accessibility_id());
        }

        secondary_.erase(secondary_.begin() + static_cast<std::ptrdiff_t>(index));
        update_blockers();
        element_access::unmount(target.root());
        return target;
    }

    static void report_layer_error(const window& target, const std::string& message) {
        if (const auto& handler = window_access::layer(target)->on_error) {
            invoke_callback(handler, message);
        } else {
            log_error(app_log, "Can't show the layer surface: {}", message);
        }
    }

    static void notify_closed(const window& target) {
        if (const auto handler = target.on_closed()) {
            invoke_callback(handler);
        }
    }

    void update_blockers() {
        for (window_host* host : all_hosts()) {
            window_host* blocker = nullptr;

            for (const auto& shown : secondary_) {
                if (shown.modal && shown.parent == host) {
                    blocker = shown.host.get();
                }
            }

            host->set_blocker(blocker, host->has_window() && detail::modal_file_dialog_over(host->dialog_parent()));
        }
    }

    std::expected<void, std::string> sync_windows() {
        for (bool closed = true; closed;) {
            closed = false;
            std::vector<bool> closing(secondary_.size());

            for (std::size_t index = 0; index < secondary_.size(); ++index) {
                const auto& shown = secondary_[index];
                const auto request = shown.request.lock();
                const bool parent_closing = std::ranges::any_of(std::views::iota(std::size_t{0}, index), [&](std::size_t other) {
                    return closing[other] && secondary_[other].host.get() == shown.parent;
                });
                closing[index] = parent_closing || !shown.host->open() || !request || !request->mounted_in(*shown.tree) ||
                                 !untracked(request->open);
            }

            for (std::size_t index = secondary_.size(); index-- > 0;) {
                if (!closing[index]) {
                    continue;
                }

                const bool dismissed = !secondary_[index].host->open();
                const auto request = secondary_[index].request.lock();
                const window target = close(index);
                closed = true;

                if (dismissed && request && untracked(request->open)) {
                    request->open.set(false);
                }

                notify_closed(target);
            }

            flush_updates();
        }

        for (const element* tree : windowless_trees()) {
            if (auto opened = open_requested(nullptr, *tree); !opened) {
                return opened;
            }
        }

        for (window_host* parent : all_hosts()) {
            if (!parent->mapped()) {
                continue;
            }

            if (auto opened = open_requested(parent, parent->target().root()); !opened) {
                return opened;
            }
        }

        return {};
    }

    std::expected<void, std::string> open_requested(window_host* parent, const element& tree) {
        for (const auto& request : open_windows(tree)) {
            if (hosting(request)) {
                continue;
            }

            const window target = untracked(request->factory);

            if (const auto* theme = request->theme_source()) {
                window_access::inherit(target, *theme);
            }

            element_access::mount(target.root(), inherited_from(*request).with(target.theme()));

            if (request->modal) {
                focus_first(target.root());
            }

            flush_updates();
            auto host = std::make_unique<window_host>(target, device_);
            follow_shortcuts(*host);

            const auto offset = request->follow_drag ? std::optional{untracked(request->follow_drag)} : std::nullopt;

            if (auto opened = host->show(display_, parent ? parent->native_window_of() : nullptr, request->modal, offset); !opened) {
                host.reset();
                element_access::unmount(target.root());

                if (!request->layer) {
                    return opened;
                }

                request->open.set(false);
                report_layer_error(target, opened.error());
                flush_updates();
                continue;
            }

            accessibility_changed_ = true;

            if (accessibility_) {
                accessibility_->attach_window(host->accessibility_id(), host->native().token());
            }

            secondary_.push_back({
                .request = request,
                .tree = element_access::updates(tree),
                .parent = parent,
                .modal = request->modal,
                .host = std::move(host),
            });
            update_blockers();
        }

        return {};
    }

    void update_accessibility() {
        if (!accessibility_ || !accessibility_->active()) {
            return;
        }

        if (!accessibility_changed_ && std::ranges::none_of(all_hosts(), &window_host::accessibility_changed)) {
            return;
        }

        accessibility_->update(accessibility_tree());
    }

    void dispatch_accessibility() {
        if (!accessibility_) {
            return;
        }

        const auto requests = accessibility_->dispatch();

        for (const auto& request : requests) {
            for (window_host* host : all_hosts()) {
                if (host->perform_accessibility_action(request)) {
                    break;
                }
            }
        }

        if (!requests.empty()) {
            flush_updates();
        }
    }

    native_display display_;
    const graphics_device& device_;
    std::unique_ptr<window_host> main_;
    std::optional<element> root_;
    signal<theme> inspector_theme_{preferred_theme()};
    std::optional<element> inspector_root_;
    bool reported_ = false;
    std::vector<shown_window> secondary_;
    std::optional<file_dialog_scope> file_dialogs_;
    std::optional<notification_scope> notifications_;
    wake_event wake_;
    const a11y::node_id application_id_ = a11y::new_node_id();
    bool accessibility_changed_ = true;
    std::optional<std::string> modal_error_;
    std::unique_ptr<accessibility_backend> accessibility_;
    std::unique_ptr<app_service> service_;
};

}

namespace aqr {

namespace detail {

std::vector<window> shown_windows() {
    const auto* runner = window_runner::current();
    return runner ? runner->windows() : std::vector<window>{};
}

export int show_failure(const std::string& message) {
    log_error(app_log, "Can't show the window: {}", message);
    return 1;
}

export int run_until_closed(window_runner& runner, const native_display& display) {
    if (auto bridge = connect_accessibility([&runner] { return runner.accessibility_tree(); })) {
        runner.serve_accessibility(*std::move(bridge));
    }

    display.on_modal_loop([&runner] { runner.update_in_modal_loop(); });

    const auto finish = [&runner, &display](int code) {
        display.on_modal_loop({});
        runner.close_all();
        return code;
    };

    while (true) {
        const auto updated = runner.update();

        if (!updated) {
            return finish(show_failure(updated.error()));
        }

        if (!*updated) {
            break;
        }

        if (auto waited = runner.wait(); !waited) {
            return finish(show_failure(waited.error()));
        }
    }

    return finish(0);
}

}

/** Runs the UI loop with the given main window. Returns 1 if the window cannot open. */
export int run(const window& main_window, graphics_options options = {}) {
    struct close_queue {
        ~close_queue() { detail::close_ui_queue(); }
    } closing;
    detail::quit_requested() = false;
    const detail::settings_scope settings;
    detail::element_access::mount(main_window.root(), main_window.theme());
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

    const auto runner = detail::window_runner::create(main_window, *display, *device);

    if (!runner) {
        return detail::show_failure(runner.error());
    }

    return detail::run_until_closed(**runner, *display);
}

/**
    Runs with the layer surface as the main window, until it closes or `aqr::quit`. Returns 1 when
    the surface can't open.
*/
export int run(const layer_surface& surface, graphics_options options = {}) {
    return run(detail::layer_surface_access::window_of(surface), options);
}

}
