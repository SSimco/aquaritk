export module aqr.widgets:widget;

import std;
import aqr.core;
import aqr.a11y;
import aqr.gfx;
import aqr.image;
import aqr.layout;
import aqr.platform;
import aqr.gui;
import :theme;
import :inherited;
import aqr.i18n;
import :source;

namespace aqr {

export class element;
export class diagnostics;
export template <class Derived, class Style>
class styled_widget;

/** The focus, pointer, and availability state of a widget. */
export struct widget_state {
    bool hovered = false;
    bool pressed = false;
    bool focused = false;
    bool disabled = false;

    bool operator==(const widget_state&) const = default;
};

/** Restricts a pan gesture to one axis or allows both. */
export enum class pan_axis {
    any,
    horizontal,
    vertical,
};

/** Data that a drag offers to other windows and applications. */
export struct drag_request {
    /** The data callbacks supply each offered format on demand during the drag. */
    std::vector<clipboard_format> formats;
    drop_action actions = drop_action::copy;
    /** Shown under the pointer at the image's scale. An empty image shows no icon. */
    image icon{};
    /** The pointer's place in the icon, in logical units. */
    point hotspot{};
    /** Runs once when the drag ends. */
    std::function<void(drag_result)> on_finished;
};

/**
    Invalidation stages are ordered by cost. Each stage includes the less expensive stages. Composite
    applies layer opacity and transform changes to recorded content.
*/
export enum class invalidation : std::uint8_t {
    composite,
    paint,
    arrange,
    layout,
};

namespace detail {

export class node;
class widget_host;
struct tooltip_source;
export struct popup_source;
struct layout_collector;

struct grid_placement {
    std::optional<std::size_t> row;
    std::optional<std::size_t> column;
    std::size_t row_span = 1;
    std::size_t column_span = 1;
    cross_alignment horizontal = cross_alignment::stretch;
    cross_alignment vertical = cross_alignment::stretch;

    bool operator==(const grid_placement&) const = default;
};

struct stack_position {
    std::optional<float> x;
    std::optional<float> y;
    std::optional<float> width;
    std::optional<float> height;
};

class child_surface_owner {
public:
    virtual void begin_paint() = 0;
    virtual void end_paint() = 0;
    virtual void presented() = 0;
    virtual void release_surface() = 0;

protected:
    ~child_surface_owner() = default;
};

bool start_drag(const window_services* services, drag_request request) {
    if (!services || !services->start_drag) {
        return false;
    }

    const auto pixels = request.icon.rgba();
    return services->start_drag({
        .formats = std::move(request.formats),
        .actions = request.actions,
        .icon_width = request.icon.width(),
        .icon_height = request.icon.height(),
        .icon_pixels = {pixels.begin(), pixels.end()},
        .icon_scale = request.icon.scale(),
        .hotspot = request.hotspot,
        .on_finished = std::move(request.on_finished),
    });
}

}

/**
    A member of a widget's node that invalidates `Stage` of its owner when its value changes. The owner
    is the node that holds the property, such as a `widget_node`.
*/
export template <class T, invalidation Stage>
class node_property {
public:
    /** Initializes the property with its value type's default. */
    node_property() = default;
    /** Initializes the property without invalidating its owner. */
    explicit node_property(T initial) : value_(std::move(initial)) {}
    node_property(const node_property&) = delete;
    node_property& operator=(const node_property&) = delete;

    /** Reads the current property value. */
    const T& operator*() const { return value_; }
    /** Accesses members of the current property value. */
    const T* operator->() const { return &value_; }

    /** Returns whether the value changed. */
    template <class Owner>
    bool set(Owner& owner, T next) {
        if (value_ == next) {
            return false;
        }

        value_ = std::move(next);
        owner.invalidate(Stage);
        return true;
    }

    /** `changed` runs after the value changes and before the owner is invalidated. */
    template <class Owner>
    void bind(Owner& owner, std::function<T()> source, std::function<void(const T&)> changed = {}) {
        binding_.reset();
        binding_ = std::make_unique<effect>([this, &owner, source = std::move(source), changed = std::move(changed)] {
            const auto keep_alive = owner_alive(owner);
            T next = source();

            if (value_ == next) {
                return;
            }

            value_ = std::move(next);

            if (changed) {
                changed(value_);
            }

            owner.invalidate(Stage);
        });
        detail::effect_access::set_owner(*binding_, address_of(owner));
    }

private:
    template <class Owner>
    static const void* address_of(const Owner& owner) {
        if constexpr (std::is_polymorphic_v<Owner>) {
            return dynamic_cast<const void*>(&owner);
        } else {
            return &owner;
        }
    }

    template <class Owner>
    static auto owner_alive(Owner& owner) {
        if constexpr (requires { owner.weak_from_this(); }) {
            return owner.weak_from_this().lock();
        } else {
            return owner.keep_alive();
        }
    }

    T value_{};
    std::unique_ptr<effect> binding_;
};

template <class T, invalidation Stage>
class overridable_property : public node_property<T, Stage> {
public:
    using node_property<T, Stage>::node_property;

    const T& operator*() const { return forced_ ? *forced_ : node_property<T, Stage>::operator*(); }
    const T* operator->() const { return &**this; }

    template <class Owner>
    void force(Owner& owner, std::optional<T> value) {
        if (forced_ == value) {
            return;
        }

        forced_ = std::move(value);
        owner.invalidate(Stage);
    }

    bool forced() const { return forced_.has_value(); }

private:
    std::optional<T> forced_;
};

namespace detail {

export struct update_state {
    bool needs_layout = true;
    bool needs_arrange = true;
    bool needs_relayout = false;
    std::size_t layout_generation = 0;
    std::size_t arrangement_generation = 0;
    std::size_t scroll_viewport_visits = 0;
    bool needs_paint = true;
    std::size_t paint_generation = 0;
    bool needs_composite = false;
    bool needs_accessibility = true;
    std::vector<std::weak_ptr<const node>> layers;
    std::optional<aqr::size> layout_size;
    float layout_scale = 0;
    insets layout_padding;
    layout_direction direction = layout_direction::left_to_right;
    std::optional<effect> direction_watch;
    std::optional<signal<translation_overrides>> translation_source;
    std::optional<effect> translation_watch;
    std::weak_ptr<node> root;
    std::weak_ptr<node> focused;
    bool window_focused = true;
    signal<bool> window_active{true};
    bool focus_visible = false;
    std::shared_ptr<window_services> services;
    signal<aqr::window_state> reported_state{aqr::window_state{}};
    signal<aqr::window_actions> offered_actions{aqr::window_actions{}};
    std::vector<std::weak_ptr<node>> popup_anchors;
    std::vector<std::weak_ptr<node>> window_requests;
    std::vector<std::weak_ptr<child_surface_owner>> child_surfaces;
    std::function<void()> close_popups;
    std::vector<std::weak_ptr<node>> resized;
};

thread_local bool layout_wrote_signals = false;

struct layout_scope {
    std::size_t generation = 0;
};

struct size_group_state {
    struct axis_members {
        std::vector<std::weak_ptr<node>> members;
        std::vector<std::pair<std::weak_ptr<update_state>, std::pair<float, float>>> shared;
        bool measuring = false;
    };

    std::array<axis_members, 2> axes;
    signal<std::size_t> changes{0};
};

struct layer_frame {
    std::weak_ptr<const node> owner;
    std::shared_ptr<layer_frame> parent;
};

export struct mount_context {
    inherited_values inherited;
    std::shared_ptr<update_state> updates;
    std::shared_ptr<layout_scope> layout{};
    std::optional<computed<bool>> disabled{};
    std::optional<computed<bool>> hidden{};
    std::optional<computed<bool>> inert{};
    std::shared_ptr<layer_frame> frame{};

    const signal<aqr::theme>& theme_source() const { return *inherited.find<aqr::theme>(); }
};

struct inherited_flag {
    std::function<bool()> own;
    std::optional<computed<bool>> scope;
    std::optional<computed<bool>> scope_parent;
    std::optional<computed<bool>> watched;
    std::optional<effect> watch;
    bool shown = false;
};

export struct element_access {
    static void mount(element value, const mount_context& context);
    static void mount(element value, const signal<aqr::theme>& source);
    static void mount(element value, const inherited_values& inherited);
    static void follow_direction(const std::shared_ptr<update_state>& updates);
    static void unmount(element value);
    static bool participates_in_layout(element value);
    static void collect_layout_items(element value, layout_collector& items);
    static std::optional<cross_alignment> self_alignment(element value);
    static int layout_order(element value);
    static const grid_placement* grid_cell(element value);
    static bool stack_only(element value);
    static bool positioned(element value, axis direction);
    static stack_position position_in_stack(element value, aqr::size parent);
    static std::shared_ptr<update_state> updates(element value);
    static void ensure_mounted(element value);
    static void prepare(element value);
    static void arrange(element value, rect bounds);
    static std::optional<float> baseline(element value, aqr::size outer);
    static axis_constraints in_slot(element value, axis direction, axis_constraints measured, float slot);
    static bool arrange_pending(element value);
    static void run_resize_handlers(const std::shared_ptr<update_state>& state);
    static void add_effect(element value, std::function<void()> fn);
    static void add_timer(element value, std::function<aqr::timer()> start);
    static void add_task(element value, std::function<aqr::task()> start);
    static std::shared_ptr<node> node_of(const element& value);
    static element from_node(std::shared_ptr<node> value);
};

export bool set_focus(update_state& state, std::shared_ptr<node> next);

export inherited_values inherited_from(const node& owner);
export bool set_focus_visible(update_state& state, bool visible);

export class node : public std::enable_shared_from_this<node> {
public:
    virtual ~node() = default;

    virtual widget_host* hosted() { return nullptr; }

    virtual void inspect(diagnostics& into) const = 0;

    std::string describe() const;

    diagnostics diagnose() const;

    virtual void mount(const mount_context& context) {
        const bool source_changed = !context_ || !context_->theme_source().same_source(context.theme_source());
        const bool inherited_changed = !context_ || context_->inherited != context.inherited;
        const bool updates_changed = updates_ != context.updates;

        if (updates_changed) {
            invalidate_layout();
            updates_ = context.updates;
            cache_ = {};
        }

        if (context_ && context_->layout != context.layout) {
            cache_ = {};
        }

        context_ = context;

        if (popup_ || context_menu_ || part_menu_) {
            register_popup();
        }

        if (source_changed) {
            bind_theme(context.theme_source());
        }

        if (inherited_changed) {
            bind_inherited();
        }

        if (source_changed || updates_changed) {
            invalidate_layout();
        }

        if (context_) {
            bind_flag(disabled_, context_->disabled);
        }

        if (context_) {
            bind_flag(hidden_, context_->hidden);
        }

        if (context_) {
            bind_flag(inert_, context_->inert);
        }

        start_effects();
        watch_size_groups();
    }
    virtual void prepare() {}
    virtual bool participates_in_layout() const { return true; }

    virtual void unmount() {
        mount_phase_ = mount_phase::unmounted;

        if (updates_->focused.lock().get() == this) {
            updates_->focused.reset();

            if (updates_->window_focused) {
                notify_focus(false);
            }
        }

        change_state([](widget_state& state) { state.hovered = state.pressed = false; });
        running_effects_.clear();

        if (attached_effects_) {
            attached_effects_->running.clear();
        }

        running_timers_.clear();
        running_tasks_.clear();

        for (auto* flag : {&disabled_, &hidden_, &inert_}) {
            flag->watch.reset();
            flag->scope.reset();
        }

        invalidate_layout();
        ++input_generation_;
        ++mount_generation_;
        on_mouse({.type = mouse_event_type::cancel});
        on_mouse({.type = mouse_event_type::leave});
        cancel_handler_press();
        context_.reset();
        updates_ = std::make_shared<update_state>();
        cache_ = {};

        if (resize_) {
            resize_->reported.reset();
            resize_->queued = false;
        }

        if (groups_) {
            groups_->watch.reset();
        }
    }

    std::size_t input_generation() const { return input_generation_; }

    std::size_t mount_generation() const { return mount_generation_; }

    void add_effect(std::function<void()> fn) {
        effect_functions_.push_back(std::move(fn));

        if (context_) {
            start_effects();
        }
    }

    void add_timer(std::function<aqr::timer()> start) {
        timer_functions_.push_back(std::move(start));

        if (context_) {
            start_effects();
        }
    }

    void add_task(std::function<aqr::task()> start) {
        task_functions_.push_back(std::move(start));

        if (context_) {
            start_effects();
        }
    }

    void invalidate_layout() {
        if (context_ && context_->layout) {
            ++context_->layout->generation;
        } else {
            ++updates_->layout_generation;
            updates_->needs_layout = true;
        }

        updates_->needs_arrange = true;
        updates_->needs_paint = true;
        updates_->needs_accessibility = true;
    }
    void invalidate_arrange() {
        updates_->needs_arrange = true;
        updates_->needs_paint = true;
        updates_->needs_accessibility = true;
    }
    void invalidate_paint() {
        updates_->needs_paint = true;
        updates_->needs_accessibility = true;
    }
    void invalidate_accessibility() { updates_->needs_accessibility = true; }

    void invalidate(invalidation stage) {
        switch (stage) {
        case invalidation::composite:
            updates_->needs_composite = true;
            break;
        case invalidation::paint:
            invalidate_paint();
            break;
        case invalidation::arrange:
            invalidate_arrange();
            break;
        case invalidation::layout:
            invalidate_layout();
            break;
        }
    }

    virtual aqr::size natural_size(float) { return {}; }

    virtual axis_constraints measure_width(float scale) {
        natural_ = natural_size(scale);
        return content_sized(natural_.width);
    }

    virtual axis_constraints measure_height(float, float) { return content_sized(natural_.height); }

    virtual std::optional<float> baseline(aqr::size /*content*/) { return std::nullopt; }

    virtual void arrange(rect bounds) { bounds_ = bounds; }

    virtual void collect_layout_items(layout_collector& items);

    virtual std::optional<cross_alignment> self_alignment() const { return *self_alignment_; }
    virtual int layout_order() const { return *layout_order_; }

    virtual std::optional<float> layout_stretch() const { return std::nullopt; }

    virtual const grid_placement* grid_cell() const { return nullptr; }

    virtual bool stack_only() const { return false; }

    virtual bool positioned(axis) const { return false; }

    virtual stack_position position_in_stack(aqr::size) { return {}; }

    virtual void paint(canvas& target) const = 0;

    virtual bool composite(canvas& /*kept*/) const { return false; }

    bool contains(point position) const { return aqr::contains(bounds_, position); }

    virtual std::shared_ptr<node> hit_test(point position) { return contains(position) ? shared_from_this() : nullptr; }

    virtual bool allows_input(point) const { return true; }

    virtual bool releases_anywhere() const { return false; }

    virtual aqr::transform child_transform() const { return {}; }

    aqr::transform window_transform() const {
        aqr::transform result;

        for (auto frame = context_ ? context_->frame : nullptr; frame; frame = frame->parent) {
            if (const auto owner = frame->owner.lock()) {
                result = owner->child_transform() * result;
            }
        }

        return result;
    }

    rect to_window(rect area) const { return detail::bounding(window_transform(), area); }

    point from_window(point position) const {
        if (!context_ || !context_->frame) {
            return position;
        }

        const auto inverse = window_transform().inverse();
        return inverse ? inverse->apply(position) : position;
    }

    template <class Event>
    Event from_window(Event event) const {
        if (!context_ || !context_->frame) {
            return event;
        }

        const auto inverse = window_transform().inverse();

        if (!inverse) {
            return event;
        }

        event.position = inverse->apply(event.position);
        const auto turned = [&inverse](point movement) { return point{(inverse->a * movement.x) + (inverse->c * movement.y), (inverse->b * movement.x) + (inverse->d * movement.y)}; };

        if constexpr (requires { event.delta; }) {
            event.delta = turned(event.delta);
        }

        if constexpr (requires { event.translation; }) {
            event.translation = turned(event.translation);
        }

        return event;
    }

    virtual bool hit_path(point position, std::vector<std::shared_ptr<node>>& path) {
        if (auto target = hit_test(position)) {
            path.push_back(std::move(target));
            return true;
        }

        return false;
    }

    virtual bool on_mouse(const mouse_event&) { return false; }

    virtual point on_scroll(const mouse_event& event) { return !disabled() && on_mouse(event) ? point{} : event.scroll; }

    virtual cursor_shape cursor() const { return cursor_shape::arrow; }

    bool focusable() const { return focus_override_.value_or(accepts_focus()); }

    virtual bool accepts_focus() const { return false; }

    virtual bool tab_stop() const { return focusable(); }

    virtual bool on_key(const key_event&) { return false; }

    virtual bool on_shortcut(const key_event&) { return false; }

    virtual bool on_touch(const touch_event&) { return false; }

    void set_mouse_handler(std::function<bool(const mouse_event&)> handler) { handlers().mouse = std::move(handler); }
    void set_key_handler(std::function<bool(const key_event&)> handler) { handlers().key = std::move(handler); }
    void set_touch_handler(std::function<bool(const touch_event&)> handler) { handlers().touch = std::move(handler); }
    void set_pan_handler(std::function<bool(const pan_event&)> handler, pan_axis axis) {
        handlers().pan = std::move(handler);
        handlers().pan_direction = axis;
    }
    void set_pinch_handler(std::function<bool(const pinch_event&)> handler) { handlers().pinch = std::move(handler); }
    void set_file_drop_handler(std::function<bool(const file_drop_event&)> handler) { handlers().file_drop = std::move(handler); }
    void set_drop_handler(std::function<std::optional<drop_answer>(const drop_event&)> handler) { handlers().drop = std::move(handler); }
    void set_drag_start_handler(std::function<std::optional<drag_request>(point)> handler) {
        handlers().drag_start = std::move(handler);
        handlers().drag_press.reset();
    }
    void set_click_handler(std::function<void(const mouse_event&)> handler) { handlers().click = std::move(handler); }
    void set_double_click_handler(std::function<void(const mouse_event&)> handler) { handlers().double_click = std::move(handler); }
    void set_hover_handler(std::function<void(bool)> handler) { handlers().hover = std::move(handler); }
    void set_activate_handler(std::function<void()> handler) {
        handlers().activate = std::move(handler);
        invalidate_accessibility();
    }
    void set_focus_opted_in(bool enabled) {
        focus_opted_in_ = enabled;
        focus_override_ = enabled;

        if (!enabled && holds_focus()) {
            set_focus(*updates_, nullptr);
        }

        invalidate_paint();
        invalidate_accessibility();
    }
    void set_accessible_role(a11y::role role) {
        accessible_role_ = role;
        invalidate_accessibility();
    }
    bool activates() const { return handlers_ && handlers_->activate; }
    bool focus_opted_in() const { return focus_opted_in_; }
    const std::optional<a11y::role>& accessible_role() const { return accessible_role_; }
    void add_shortcut(aqr::shortcut keys, std::function<void()> handler, shortcut_scope scope) {
        require(keys.key != key::unknown, "A shortcut needs a key.");
        handlers().shortcuts.push_back({keys, std::move(handler), scope});
    }

    bool send_mouse(const mouse_event& window_event) noexcept {
        const bool drags = notice_drag_press(window_event);
        return deliver_mouse(window_event) || drags;
    }

    bool send_captured_mouse(const mouse_event& window_event, bool ending, bool shown = true) noexcept {
        if (drag_past_threshold(window_event)) {
            return true;
        }

        return deliver_captured_mouse(window_event, ending, shown);
    }

private:
    bool deliver_mouse(const mouse_event& window_event) {
        const mouse_event event = from_window(window_event);
        const bool notice = event.type == mouse_event_type::enter || event.type == mouse_event_type::leave;

        if (notice && handlers_ && !disabled()) {
            report_hover(event.type == mouse_event_type::enter);
        }

        if (handlers_ && handlers_->mouse && !disabled()) {
            if (notice) {
                const bool handled = handlers_->mouse(local(event));
                return on_mouse(event) || handled;
            }

            if (handlers_->mouse(local(event))) {
                handler_press_ = event.type == mouse_event_type::press;
                return true;
            }
        }

        const bool used = on_mouse(event);

        if (event.type != mouse_event_type::press) {
            return used;
        }

        if (used) {
            notice_press(event);
            return true;
        }

        return take_click_press(event);
    }

    bool deliver_captured_mouse(const mouse_event& window_event, bool ending, bool shown) {
        const mouse_event event = from_window(window_event);

        if (click_press_) {
            if (ending) {
                click_press_ = false;

                if (event.type == mouse_event_type::release && shown && contains(event.position) && handlers_ && handlers_->click) {
                    const auto keep_alive = shared_from_this();
                    const auto handler = handlers_->click;
                    handler(local(event));
                }
            }

            return false;
        }

        if (!handler_press_) {
            return on_mouse(shown || releases_anywhere() ? event : mouse_event{.type = mouse_event_type::cancel, .position = event.position});
        }

        if (ending) {
            handler_press_ = false;
        }

        return handlers_ && handlers_->mouse && handlers_->mouse(local(event));
    }

    bool notice_drag_press(const mouse_event& window_event) {
        if (window_event.type != mouse_event_type::press || !handlers_ || !handlers_->drag_start) {
            return false;
        }

        handlers_->drag_press.reset();

        if (window_event.button != mouse_button::left || disabled()) {
            return false;
        }

        handlers_->drag_press = from_window(window_event.position);
        return true;
    }

    bool drag_past_threshold(const mouse_event& window_event) {
        if (!handlers_ || !handlers_->drag_press) {
            return false;
        }

        if (window_event.type != mouse_event_type::move) {
            if (window_event.type == mouse_event_type::release || window_event.type == mouse_event_type::cancel) {
                handlers_->drag_press.reset();
            }

            return false;
        }

        const point at = from_window(window_event.position);
        const point pressed = *handlers_->drag_press;

        if (std::hypot(at.x - pressed.x, at.y - pressed.y) < untracked(system_preferences().input).drag_threshold) {
            return false;
        }

        handlers_->drag_press.reset();
        const auto keep_alive = shared_from_this();
        const auto handler = handlers_->drag_start;
        auto request = handler({pressed.x - bounds_.x, pressed.y - bounds_.y});

        if (!request || !start_drag(input_window().get(), *std::move(request))) {
            return false;
        }

        cancel_handler_press();
        return true;
    }

public:
    point send_scroll(const mouse_event& window_event) noexcept {
        const mouse_event event = from_window(window_event);

        if (handlers_ && handlers_->mouse && !disabled() && handlers_->mouse(local(event))) {
            return {};
        }

        return on_scroll(event);
    }

    bool has_mouse_handler() const { return handlers_ && handlers_->mouse; }

    bool send_key(const key_event& event) noexcept {
        if (handlers_ && handlers_->key && handlers_->key(event)) {
            return true;
        }

        if (on_key(event)) {
            return true;
        }

        return activate_from_key(event);
    }

    bool send_shortcut(const key_event& event, bool application_only) noexcept {
        if (handlers_) {
            for (const auto& binding : handlers_->shortcuts) {
                if ((!application_only || binding.scope == shortcut_scope::application) && binding.keys.matches(event)) {
                    const auto handler = binding.handler;

                    if (handler) {
                        handler();
                    }

                    return true;
                }
            }
        }

        return !application_only && on_shortcut(event);
    }

    bool send_touch(const touch_event& window_event) noexcept {
        const touch_event event = from_window(window_event);

        if (handlers_ && handlers_->touch) {
            auto relative = event;
            relative.position = {event.position.x - bounds_.x, event.position.y - bounds_.y};

            if (handlers_->touch(relative)) {
                return true;
            }
        }

        return on_touch(event);
    }

    std::optional<pan_axis> pan_direction() const {
        return handlers_ && handlers_->pan ? std::optional(handlers_->pan_direction) : std::nullopt;
    }

    bool send_pan(const pan_event& event) noexcept {
        if (!handlers_ || !handlers_->pan) {
            return false;
        }

        auto relative = from_window(event);
        relative.position = {event.position.x - bounds_.x, event.position.y - bounds_.y};
        return handlers_->pan(relative);
    }

    bool takes_pinch() const { return handlers_ && handlers_->pinch; }

    bool send_pinch(const pinch_event& event) noexcept {
        if (!takes_pinch()) {
            return false;
        }

        auto relative = from_window(event);
        relative.position = {event.position.x - bounds_.x, event.position.y - bounds_.y};
        return handlers_->pinch(relative);
    }

    bool takes_drop(const drop_event& event) const { return handlers_ && (handlers_->drop || (handlers_->file_drop && event.files)); }

    std::optional<drop_answer> send_drop(const drop_event& event) noexcept {
        if (!takes_drop(event)) {
            return std::nullopt;
        }

        const auto keep_alive = shared_from_this();
        const auto drop = handlers_->drop;
        const auto file_drop = event.files ? handlers_->file_drop : nullptr;
        auto relative = from_window(event);
        relative.position = {relative.position.x - bounds_.x, relative.position.y - bounds_.y};
        std::optional<drop_answer> answer;

        if (drop) {
            answer = drop(relative);
        }

        if (!answer && file_drop && file_drop({.phase = relative.phase, .position = relative.position, .paths = relative.paths})) {
            answer = drop_answer{};
        }

        return answer;
    }

    virtual bool keeps_focus_on_press() const { return false; }

    virtual void on_focus_change(bool) {}

    virtual std::optional<text_input_state> input_method_state() const { return std::nullopt; }

    virtual bool on_text_input(const text_input_event&) { return false; }

    virtual void on_keyboard_focus(bool /*backward*/) {}

    virtual bool uses_tab() const { return false; }

    virtual rect scroll_into_view(rect area) { return area; }

    virtual bool describe_accessibility(a11y::node&) const { return false; }

    virtual void add_accessibility_parts(a11y::node&, std::vector<std::pair<a11y::node_id, a11y::node>>&) const {}
    virtual std::optional<a11y::node_id> accessibility_editor() const { return std::nullopt; }

    virtual std::optional<std::pair<a11y::node_id, a11y::node>> accessibility_wrapper(std::size_t) const { return std::nullopt; }

    virtual std::optional<a11y::node_id> accessibility_focus() const { return std::nullopt; }

    virtual bool accessibility_action(const a11y::action_request& request) {
        if (request.action != a11y::action::click || !activates()) {
            return false;
        }

        activate();
        return true;
    }

    a11y::node_id accessibility_id() const {
        if (accessibility_id_ == 0) {
            accessibility_id_ = a11y::new_node_id();
        }

        return accessibility_id_;
    }

    const std::optional<std::string>& accessible_name() const { return accessible_name_; }
    const std::optional<std::string>& accessible_description() const { return accessible_description_; }
    const std::optional<std::string>& accessible_locale() const { return accessible_locale_; }
    const std::optional<std::string>& accessible_announcement() const { return accessible_announcement_; }
    void bind_accessible_name(std::function<std::string()> source) { bind_accessible_text(accessible_name_binding_, accessible_name_, std::move(source)); }
    void bind_accessible_description(std::function<std::string()> source) {
        bind_accessible_text(accessible_description_binding_, accessible_description_, std::move(source));
    }
    void bind_accessible_locale(std::function<std::string()> source) {
        bind_accessible_text(accessible_locale_binding_, accessible_locale_, std::move(source));
    }
    void bind_accessible_announcement(std::function<std::string()> source) {
        bind_accessible_text(accessible_announcement_binding_, accessible_announcement_, std::move(source));
    }

    const std::vector<std::weak_ptr<node>>& labelled_by() const { return labelled_by_; }
    void set_labelled_by(std::vector<std::weak_ptr<node>> labels) {
        labelled_by_ = std::move(labels);
        invalidate_accessibility();
    }

    virtual void for_each_child(const std::function<void(const element&)>&) const {}

    virtual void for_each_accessibility_child(const std::function<void(const element&)>& visit) const { for_each_child(visit); }

    virtual void for_each_focus_child(const std::function<void(const element&)>& visit) const { for_each_child(visit); }

    bool has_focus() const { return updates_->window_focused && updates_->focused.lock().get() == this; }

    bool focus_visible() const { return has_focus() && updates_->focus_visible; }

    const widget_state& current_state() const { return state_; }

    const signal<widget_state>& state_signal() {
        if (!state_signal_) {
            state_signal_.emplace(state_);
        }

        return *state_signal_;
    }

    void set_hovered(bool hovered) {
        change_state([hovered](widget_state& state) { state.hovered = hovered; });
    }
    void set_pressed(bool pressed) {
        change_state([pressed](widget_state& state) { state.pressed = pressed; });
    }

    void notify_focus(bool focused) {
        change_state([focused](widget_state& state) { state.focused = focused; });

        if (focus_opted_in_) {
            invalidate_paint();
        }

        invoke_callback(&node::on_focus_change, *this, focused);
    }

    void paint_opted_in_focus(canvas& target) const;

    const rect& bounds() const { return bounds_; }

    aqr::layout_direction layout_direction() const { return updates_->direction; }
    bool right_to_left() const { return updates_->direction == aqr::layout_direction::right_to_left; }

    const signal<aqr::theme>* theme_source() const { return context_ ? &context_->theme_source() : nullptr; }
    const inherited_values* inherited() const { return context_ ? &context_->inherited : nullptr; }
    std::string translate_builtin(std::string_view context, std::string_view source) const {
        return library_tr(context, source, inherited_or_default<translation_overrides>(inherited())());
    }

    const std::shared_ptr<tooltip_source>& tooltip() const { return tooltip_; }
    void set_tooltip(std::shared_ptr<tooltip_source> source) { tooltip_ = std::move(source); }

    const std::optional<cursor_shape>& cursor_override() const { return cursor_override_; }
    void bind_cursor(std::function<cursor_shape()> source) {
        add_effect([this, source = std::move(source)] {
            const cursor_shape next = source();

            if (std::exchange(cursor_override_, next) != next) {
                invalidate_paint();
            }
        });
    }

    const std::shared_ptr<popup_source>& popup() const { return popup_; }
    void set_popup(std::shared_ptr<popup_source> source) {
        popup_ = std::move(source);

        if (context_ && popup_) {
            register_popup();
        }
    }

    const std::shared_ptr<popup_source>& context_menu() const { return context_menu_; }
    void set_context_menu(std::shared_ptr<popup_source> source) {
        context_menu_ = std::move(source);

        if (context_ && context_menu_) {
            register_popup();
        }
    }

    const std::shared_ptr<popup_source>& part_menu() const { return part_menu_; }
    void set_part_menu(std::shared_ptr<popup_source> source) {
        part_menu_ = std::move(source);

        if (context_ && part_menu_) {
            register_popup();
        }
    }

    virtual std::shared_ptr<popup_source> context_menu_at(std::optional<point>) { return context_menu_; }
    virtual bool open_default_context_menu(std::optional<point>) { return false; }

    bool owns_popup(const std::shared_ptr<popup_source>& source) const {
        return source && (source == popup_ || source == context_menu_ || source == part_menu_);
    }

    bool holds_focus() const { return updates_->focused.lock().get() == this; }

    bool mounted_in(const update_state& state) const { return context_ && updates_.get() == &state; }

    void focus() {
        if (focusable() && !disabled() && !hidden() && !inert()) {
            set_focus(*updates_, shared_from_this());
        }
    }

    bool disabled() const { return flag_value(disabled_, context_ ? &context_->disabled : nullptr); }

    bool hidden() const { return flag_value(hidden_, context_ ? &context_->hidden : nullptr); }

    bool inert() const { return flag_value(inert_, context_ ? &context_->inert : nullptr); }

    void bind_disabled(std::function<bool()> source) { bind_own_flag(disabled_, std::move(source)); }
    void bind_hidden(std::function<bool()> source) { bind_own_flag(hidden_, std::move(source)); }
    void bind_inert(std::function<bool()> source) { bind_own_flag(inert_, std::move(source)); }

    mount_context child_context() const {
        auto result = *context_;

        if (disabled_.scope) {
            result.disabled = disabled_.scope;
        }

        if (hidden_.scope) {
            result.hidden = hidden_.scope;
        }

        if (inert_.scope) {
            result.inert = inert_.scope;
        }

        return result;
    }

    const insets& margin() const { return *margin_; }
    const insets& padding() const { return *padding_; }

    void bind_margin(std::function<insets()> source) { margin_.bind(*this, std::move(source)); }
    void bind_padding(std::function<insets()> source) { padding_.bind(*this, std::move(source)); }

    void override_margin(std::optional<insets> value) { margin_.force(*this, std::move(value)); }
    void override_padding(std::optional<insets> value) { padding_.force(*this, std::move(value)); }
    void override_hidden(std::optional<bool> value) { override_flag(hidden_, saved_flags().hidden, value); }
    void override_disabled(std::optional<bool> value) { override_flag(disabled_, saved_flags().disabled, value); }

    bool overridden() const { return margin_.forced() || padding_.forced() || (saved_flags_ && (saved_flags_->hidden || saved_flags_->disabled)); }

    std::size_t extent() const { return extent_; }
    void note_extent(std::size_t size) { extent_ = std::max(extent_, size); }

    enum class size_setting {
        min,
        preferred,
        max,
        fixed,
    };

    void bind_size(axis direction, size_setting setting, std::function<float()> source) {
        auto& limits = direction == axis::horizontal ? horizontal_limits_ : vertical_limits_;
        const int key = (static_cast<int>(direction) * 8) + static_cast<int>(setting);

        if (relative_.at(static_cast<std::size_t>(direction))) {
            const int relative = (static_cast<int>(direction) * 8) + relative_key;
            std::erase_if(layout_bindings_, [relative](const auto& binding) { return binding.first == relative; });
            relative_.at(static_cast<std::size_t>(direction)).reset();
            invalidate_layout();
        }

        bind_setting<invalidation::layout>(key, [&limits, setting, source = std::move(source)] {
            const float next = source();

            if (setting == size_setting::max) {
                require(!std::isnan(next) && next >= 0, "A maximum size must be nonnegative.");
            } else {
                require(std::isfinite(next) && next >= 0, "A size must be finite and nonnegative.");
            }

            auto updated = limits;
            switch (setting) {
            case size_setting::min:
                updated.min = next;
                break;
            case size_setting::preferred:
                updated.preferred = next;
                break;
            case size_setting::max:
                updated.max = next;
                break;
            case size_setting::fixed:
                updated.min = updated.preferred = updated.max = next;
                break;
            }

            if (updated.min == limits.min && updated.preferred == limits.preferred && updated.max == limits.max &&
                updated.stretch == limits.stretch) {
                return false;
            }

            limits = updated;
            return true;
        });
    }

    void bind_size(size_setting setting, std::function<aqr::size()> source) {
        const computed dimensions(std::move(source));
        bind_size(axis::horizontal, setting, [dimensions] { return dimensions().width; });
        bind_size(axis::vertical, setting, [dimensions] { return dimensions().height; });
    }

    void join_size_group(axis direction, std::shared_ptr<size_group_state> group) {
        if (!groups_) {
            groups_ = std::make_unique<group_membership>();
        }

        const auto index = static_cast<std::size_t>(direction);
        auto& current = groups_->groups.at(index);

        if (current) {
            std::erase_if(current->axes.at(index).members, [this](const std::weak_ptr<node>& member) {
                const auto locked = member.lock();
                return !locked || locked.get() == this;
            });
        }

        current = std::move(group);
        auto& members = current->axes.at(index).members;
        std::erase_if(members, [](const std::weak_ptr<node>& member) { return member.expired(); });
        members.push_back(weak_from_this());
        groups_->watch.reset();
        watch_size_groups();
        invalidate_layout();
    }

    void set_resize_handler(std::function<void(aqr::size)> handler) {
        resize_ = std::make_unique<resize_watch>(std::move(handler));
        invalidate_arrange();
    }

    void bind_relative_size(axis direction, std::function<percent()> source) {
        const int base = static_cast<int>(direction) * 8;

        for (const auto setting : {size_setting::min, size_setting::preferred, size_setting::max, size_setting::fixed}) {
            const int key = base + static_cast<int>(setting);
            std::erase_if(layout_bindings_, [key](const auto& binding) { return binding.first == key; });
        }

        auto& limits = direction == axis::horizontal ? horizontal_limits_ : vertical_limits_;
        limits.min.reset();
        limits.preferred.reset();
        limits.max.reset();
        auto& target = relative_.at(static_cast<std::size_t>(direction));
        bind_setting<invalidation::layout>(base + relative_key, [&target, source = std::move(source)] {
            const float next = source().value;
            require(std::isfinite(next) && next >= 0, "A percent must be finite and nonnegative.");

            if (target == next / 100) {
                return false;
            }

            target = next / 100;
            return true;
        });
        invalidate_layout();
    }

    virtual axis_constraints in_slot(axis direction, axis_constraints measured, float slot) {
        const auto share = relative_.at(static_cast<std::size_t>(direction));

        if (!share) {
            return measured;
        }

        const float outside = direction == axis::horizontal ? margin_->start + margin_->end : margin_->top + margin_->bottom;
        const float length = clamp_to(measured, (*share * std::max(slot - outside, 0.0f)) + outside);
        return {.min = length, .preferred = length, .max = length};
    }

    void bind_self_alignment(std::function<cross_alignment()> source) {
        self_alignment_.bind(*this, [source = std::move(source)] { return std::optional(source()); });
    }

    void bind_layout_order(std::function<int()> source) { layout_order_.bind(*this, std::move(source)); }

protected:
    float layout_scale() const { return cache_.scale; }

    const size_limits& vertical_limits() const { return vertical_limits_; }

    bool has_fixed_size() const {
        return horizontal_limits_.min && horizontal_limits_.min == horizontal_limits_.max &&
               vertical_limits_.min && vertical_limits_.min == vertical_limits_.max;
    }

    rect content_bounds() const {
        const rect inner = shrunk_by(bounds_, *padding_, layout_direction());
        return {inner.x, inner.y, std::max(inner.width, 0.0f), std::max(inner.height, 0.0f)};
    }

    virtual void bind_theme(const signal<aqr::theme>&) {}
    virtual void bind_inherited() {}

    rect bounds_;
    std::shared_ptr<update_state> updates_ = std::make_shared<update_state>();
    std::optional<mount_context> context_;

private:
    friend struct element_access;
    friend class widget_host;
    friend class aqr::element;

    void bind_accessible_text(std::optional<effect>& binding, std::optional<std::string>& target, std::function<std::string()> source) {
        binding.reset();
        binding.emplace([this, &target, source = std::move(source)] {
            const auto keep_alive = shared_from_this();
            auto next = source();

            if (target == next) {
                return;
            }

            target = std::move(next);
            invalidate_accessibility();
        });
    }

    template <invalidation Stage>
    void bind_setting(int key, std::function<bool()> update) {
        std::erase_if(layout_bindings_, [key](const auto& binding) { return binding.first == key; });
        layout_bindings_.emplace_back(key, std::make_unique<effect>([this, update = std::move(update)] {
                                          const auto keep_alive = shared_from_this();

                                          if (update()) {
                                              invalidate(Stage);
                                          }
                                      }));
    }

    axis_constraints box_width(float scale) {
        const std::size_t scope_generation = context_ && context_->layout ? context_->layout->generation : 0;

        if (cache_.generation != updates_->layout_generation || cache_.scope_generation != scope_generation || cache_.scale != scale) {
            cache_ = {.generation = updates_->layout_generation, .scope_generation = scope_generation, .scale = scale};
            cache_.width = limited_by(grown_by(measure_width(scale), padding_->start + padding_->end), horizontal_limits_);
        }

        return *cache_.width;
    }

    axis_constraints box_height(float width, float scale) {
        box_width(scale);

        if (!cache_.height || cache_.height->first != width) {
            const float inner = std::max(width - padding_->start - padding_->end, 0.0f);
            cache_.height.emplace(width, limited_by(grown_by(measure_height(inner, scale), padding_->top + padding_->bottom), vertical_limits_));
        }

        return cache_.height->second;
    }

    axis_constraints measured_width(float scale) {
        const auto own = box_width(scale);
        const auto grouped = in_size_group(axis::horizontal, own, [scale](node& member) { return member.box_width(scale); });
        return grown_by(grouped, margin_->start + margin_->end);
    }

    axis_constraints measured_height(float width, float scale) {
        const auto own = box_height(std::max(width - margin_->start - margin_->end, 0.0f), scale);
        const auto grouped = in_size_group(axis::vertical, own, [scale](node& member) {
            const float given = member.bounds_.width > 0 ? member.bounds_.width : bounded_preferred(member.box_width(scale));
            return member.box_height(given, scale);
        });
        return grown_by(grouped, margin_->top + margin_->bottom);
    }

    axis_constraints in_size_group(axis direction, axis_constraints own, const std::function<axis_constraints(node&)>& measure) {
        const auto index = static_cast<std::size_t>(direction);

        if (!groups_ || !groups_->groups.at(index) || !context_) {
            return own;
        }

        const auto group = groups_->groups.at(index);
        auto& members = group->axes.at(index);

        if (members.measuring) {
            return own;
        }

        float least = own.min;
        float preferred = bounded_preferred(own);
        {
            members.measuring = true;
            struct reset {
                bool& flag;
                ~reset() { flag = false; }
            } done{members.measuring};
            const auto current = members.members;

            for (const auto& weak : current) {
                const auto member = weak.lock();

                if (!member || member.get() == this || !member->context_ || member->updates_ != updates_) {
                    continue;
                }

                const auto measured = measure(*member);
                least = std::max(least, measured.min);
                preferred = std::max(preferred, bounded_preferred(measured));
            }
        }

        std::erase_if(members.shared, [](const auto& entry) { return entry.first.expired(); });
        const auto found = std::ranges::find_if(members.shared, [this](const auto& entry) { return entry.first.lock() == updates_; });
        const std::pair next{least, preferred};

        if (found == members.shared.end()) {
            members.shared.emplace_back(updates_, next);
        } else if (found->second != next) {
            found->second = next;
            group->changes.set(untracked(group->changes) + 1);
            layout_wrote_signals = true;
        }

        own.min = least;
        own.preferred = preferred;
        own.max = std::max(own.max, preferred);
        return own;
    }

    void watch_size_groups() {
        if (!groups_ || groups_->watch || !context_) {
            return;
        }

        groups_->watch.emplace([this, first = true] mutable {
            for (const auto& group : groups_->groups) {
                if (group) {
                    group->changes();
                }
            }

            if (!std::exchange(first, false)) {
                invalidate_layout();
            }
        });
    }

    struct layout_cache {
        std::size_t generation = std::numeric_limits<std::size_t>::max();
        std::size_t scope_generation = 0;
        float scale = 1;
        std::optional<axis_constraints> width{};
        std::optional<std::pair<float, axis_constraints>> height{};
    };

    struct input_handlers {
        struct shortcut_binding {
            aqr::shortcut keys;
            std::function<void()> handler;
            shortcut_scope scope = shortcut_scope::window;
        };

        std::function<bool(const mouse_event&)> mouse;
        std::function<bool(const key_event&)> key;
        std::function<bool(const touch_event&)> touch;
        std::function<bool(const pan_event&)> pan;
        std::function<bool(const pinch_event&)> pinch;
        std::function<bool(const file_drop_event&)> file_drop;
        std::function<std::optional<drop_answer>(const drop_event&)> drop;
        std::function<std::optional<drag_request>(point)> drag_start;
        std::optional<point> drag_press;
        std::function<void(const mouse_event&)> click;
        std::function<void(const mouse_event&)> double_click;
        std::function<void(bool)> hover;
        std::function<void()> activate;
        pan_axis pan_direction = pan_axis::any;
        std::vector<shortcut_binding> shortcuts;
        std::optional<std::chrono::steady_clock::time_point> last_press;
        point last_press_position;
        bool hover_reported = false;
    };

    input_handlers& handlers() {
        if (!handlers_) {
            handlers_ = std::make_unique<input_handlers>();
        }

        return *handlers_;
    }

    mouse_event local(mouse_event event) const {
        event.position = {event.position.x - bounds_.x, event.position.y - bounds_.y};
        return event;
    }

    void cancel_handler_press() {
        click_press_ = false;

        if (std::exchange(handler_press_, false) && handlers_ && handlers_->mouse) {
            invoke_callback(handlers_->mouse, mouse_event{.type = mouse_event_type::cancel});
        }

        report_hover(false);
    }

    void report_hover(bool hovered) {
        if (!handlers_ || std::exchange(handlers_->hover_reported, hovered) == hovered || !handlers_->hover) {
            return;
        }

        const auto keep_alive = shared_from_this();
        const auto handler = handlers_->hover;
        invoke_callback(handler, hovered);
    }

    bool take_click_press(const mouse_event& event) {
        if (event.button != mouse_button::left || !handlers_ || (!handlers_->click && !handlers_->double_click)) {
            return false;
        }

        click_press_ = true;
        notice_press(event);
        return true;
    }

    void notice_press(const mouse_event& event) {
        if (event.button != mouse_button::left || !handlers_ || !handlers_->double_click) {
            return;
        }

        auto& state = *handlers_;
        const auto now = std::chrono::steady_clock::now();
        const float dx = event.position.x - state.last_press_position.x;
        const float dy = event.position.y - state.last_press_position.y;
        const bool repeated =
            state.last_press && now - *state.last_press <= untracked(system_preferences().input).double_click_interval && dx * dx + dy * dy <= 16;
        state.last_press = repeated ? std::nullopt : std::optional(now);
        state.last_press_position = event.position;

        if (repeated) {
            const auto keep_alive = shared_from_this();
            const auto handler = state.double_click;
            handler(local(event));
        }
    }

    void activate() {
        const auto keep_alive = shared_from_this();
        const auto handler = handlers_->activate;
        invoke_callback(handler);
    }

    bool activate_from_key(const key_event& event) {
        if (!activates() || !has_focus() || event.type != key_event_type::press || event.modifiers.control || event.modifiers.alt ||
            event.modifiers.super) {
            return false;
        }

        if (event.key != key::enter && event.key != key::space) {
            return false;
        }

        activate();
        return true;
    }

    struct resize_watch {
        std::function<void(aqr::size)> handler;
        std::optional<aqr::size> reported;
        bool queued = false;
    };

    void queue_resize() {
        if (!resize_ || resize_->queued || !context_) {
            return;
        }

        if (resize_->reported && resize_->reported->width == bounds_.width && resize_->reported->height == bounds_.height) {
            return;
        }

        resize_->queued = true;
        updates_->resized.push_back(weak_from_this());
    }

    struct group_membership {
        std::array<std::shared_ptr<size_group_state>, 2> groups;
        std::optional<effect> watch;
    };

    static constexpr int relative_key = 5;

    std::unique_ptr<input_handlers> handlers_;
    std::unique_ptr<resize_watch> resize_;
    std::array<std::optional<float>, 2> relative_;
    std::unique_ptr<group_membership> groups_;
    bool handler_press_ = false;
    bool click_press_ = false;
    bool focus_opted_in_ = false;
    std::optional<bool> focus_override_;
    std::optional<a11y::role> accessible_role_;
    overridable_property<insets, invalidation::layout> margin_;
    overridable_property<insets, invalidation::layout> padding_;
    std::shared_ptr<tooltip_source> tooltip_;
    std::optional<cursor_shape> cursor_override_;
    std::shared_ptr<popup_source> popup_;
    std::shared_ptr<popup_source> context_menu_;
    std::shared_ptr<popup_source> part_menu_;
    size_limits horizontal_limits_;
    size_limits vertical_limits_;
    node_property<std::optional<cross_alignment>, invalidation::layout> self_alignment_;
    node_property<int, invalidation::layout> layout_order_;
    std::vector<std::pair<int, std::unique_ptr<effect>>> layout_bindings_;
    mutable a11y::node_id accessibility_id_ = 0;
    std::optional<std::string> accessible_name_;
    std::optional<std::string> accessible_description_;
    std::optional<effect> accessible_name_binding_;
    std::optional<effect> accessible_description_binding_;
    std::optional<std::string> accessible_locale_;
    std::optional<std::string> accessible_announcement_;
    std::optional<effect> accessible_locale_binding_;
    std::optional<effect> accessible_announcement_binding_;
    std::vector<std::weak_ptr<node>> labelled_by_;
    layout_cache cache_;
    aqr::size natural_;

    void register_popup() {
        auto& anchors = updates_->popup_anchors;
        std::erase_if(anchors, [](const std::weak_ptr<node>& anchor) { return anchor.expired(); });

        if (std::ranges::none_of(anchors, [this](const std::weak_ptr<node>& anchor) { return anchor.lock().get() == this; })) {
            anchors.push_back(weak_from_this());
        }
    }

    static const computed<bool>* flag_source(const inherited_flag& flag, const std::optional<computed<bool>>* parent) {
        if (flag.scope) {
            return &*flag.scope;
        }

        return parent && *parent ? &**parent : nullptr;
    }

    static bool flag_value(const inherited_flag& flag, const std::optional<computed<bool>>* parent) {
        if (const auto* source = flag_source(flag, parent)) {
            return untracked([&] { return (*source)(); });
        }

        return flag.own && untracked(flag.own);
    }

    void bind_own_flag(inherited_flag& flag, std::function<bool()> source) {
        flag.own = std::move(source);
        flag.scope.reset();

        if (context_) {
            const auto context = *context_;
            mount(context);
        }

        invalidate_paint();
    }

    void bind_flag(inherited_flag& flag, const std::optional<computed<bool>>& parent) {
        if (flag.own) {
            const bool same_parent = parent ? flag.scope_parent && flag.scope_parent->same_source(*parent) : !flag.scope_parent;

            if (!flag.scope || !same_parent) {
                flag.scope_parent = parent;
                flag.scope = computed([parent, own = flag.own] { return (parent && (*parent)()) || own(); });
            }
        }

        const auto* source = flag_source(flag, &parent);

        if (!source) {
            flag.watch.reset();
            flag.watched.reset();
            return;
        }

        if (flag.watch && flag.watched->same_source(*source)) {
            return;
        }

        flag.watched = *source;
        flag.watch.emplace([this, &flag, source = *source] {
            const auto keep_alive = shared_from_this();
            const bool next = source();

            if (std::exchange(flag.shown, next) == next) {
                return;
            }

            if (&flag == &disabled_) {
                change_state([next](widget_state& state) { state.disabled = next; });
            }

            invalidate_paint();

            if (next) {
                release_input();
            }
        });
    }

    void release_input();

    void add_attached_effect(std::function<void()> fn) {
        if (!attached_effects_) {
            attached_effects_ = std::make_unique<attached_effects>();
        }

        attached_effects_->functions.push_back(std::move(fn));
        start_attached_effects();
    }

    void start_attached_effects() {
        if (mount_phase_ != mount_phase::mounted || !attached_effects_ || attached_effects_->starting) {
            return;
        }

        auto& effects = *attached_effects_;
        effects.starting = true;
        struct reset_flag {
            bool& flag;
            ~reset_flag() { flag = false; }
        } reset{effects.starting};

        while (mount_phase_ == mount_phase::mounted && effects.running.size() < effects.functions.size()) {
            const auto generation = mount_generation_;
            auto running = std::make_unique<effect>(effects.functions[effects.running.size()]);

            if (mount_generation_ == generation && mount_phase_ == mount_phase::mounted) {
                effect_access::set_owner(*running, dynamic_cast<const void*>(this));
                effects.running.push_back(std::move(running));
            }
        }
    }

    void start_effects() {
        while (running_effects_.size() < effect_functions_.size()) {
            running_effects_.push_back(std::make_unique<effect>(effect_functions_[running_effects_.size()]));
            effect_access::set_owner(*running_effects_.back(), dynamic_cast<const void*>(this));
        }
        while (running_timers_.size() < timer_functions_.size()) {
            running_timers_.push_back(timer_functions_[running_timers_.size()]());
        }
        while (running_tasks_.size() < task_functions_.size()) {
            running_tasks_.push_back(task_functions_[running_tasks_.size()]());
        }
    }

    enum class mount_phase {
        unmounted,
        mounting,
        mounted,
    };

    struct attached_effects {
        std::vector<std::function<void()>> functions;
        std::vector<std::unique_ptr<effect>> running;
        bool starting = false;
    };

    struct flag_overrides {
        std::optional<std::function<bool()>> hidden;
        std::optional<std::function<bool()>> disabled;
    };

    flag_overrides& saved_flags() {
        if (!saved_flags_) {
            saved_flags_ = std::make_unique<flag_overrides>();
        }

        return *saved_flags_;
    }

    void override_flag(inherited_flag& flag, std::optional<std::function<bool()>>& saved, std::optional<bool> value) {
        if (value) {
            if (!saved) {
                saved = flag.own;
            }

            bind_own_flag(flag, [shown = *value] { return shown; });
        } else if (saved) {
            bind_own_flag(flag, *std::exchange(saved, std::nullopt));
        }
    }

    std::size_t extent_ = sizeof(node);
    std::unique_ptr<flag_overrides> saved_flags_;
    std::size_t input_generation_ = 0;
    std::size_t mount_generation_ = 0;
    mount_phase mount_phase_ = mount_phase::unmounted;
    inherited_flag disabled_;
    inherited_flag hidden_;
    inherited_flag inert_;
    widget_state state_;
    std::optional<signal<widget_state>> state_signal_;

    template <class Change>
    void change_state(Change change) {
        widget_state next = state_;
        change(next);

        if (next == state_) {
            return;
        }

        state_ = next;

        if (state_signal_) {
            state_signal_->set(next);
        }
    }
    std::vector<std::function<void()>> effect_functions_;
    std::vector<std::unique_ptr<effect>> running_effects_;
    std::unique_ptr<attached_effects> attached_effects_;
    std::vector<std::function<aqr::timer()>> timer_functions_;
    std::vector<aqr::timer> running_timers_;
    std::vector<std::function<aqr::task()>> task_functions_;
    std::vector<aqr::task> running_tasks_;
};

class widget_host {
public:
    explicit widget_host(node& host) : host_(host) {}

    node& host_node() const { return host_; }
    rect host_content_bounds() const { return host_.content_bounds(); }
    float host_scale() const { return host_.layout_scale(); }
    const std::shared_ptr<update_state>& host_updates() const { return host_.updates_; }

    void attach_child(const element& child) const;
    void attach_item(const element& child, const std::shared_ptr<layout_scope>& scope) const;

private:
    node& host_;
};

void begin_paint(update_state& state) { state.layers.clear(); }

void end_paint(update_state& state) {
    state.needs_paint = false;
    ++state.paint_generation;
    state.needs_composite = false;
}

export bool composite_layers(update_state& state, canvas& kept) {
    for (const auto& registered : state.layers) {
        if (const auto layer = registered.lock(); layer && !layer->composite(kept)) {
            return false;
        }
    }

    state.needs_composite = false;
    return true;
}

rect inside_margin(const node& target, rect bounds) {
    const rect inner = shrunk_by(bounds, target.margin(), target.layout_direction());
    return {inner.x, inner.y, std::max(inner.width, 0.0f), std::max(inner.height, 0.0f)};
}
}

/**
    A path of member pointers to a field inside a nested style, for
    `paint_fields()` lists.
*/
export template <class... Members>
struct style_field {
    /** Builds a path of member pointers from the outer style to its nested field. */
    constexpr explicit style_field(Members... path) : members(path...) {}

    std::tuple<Members...> members;
};

/** Prefixes each of a nested style's `paint_fields()` with the member that holds it. */
export template <class Style, class Nested>
constexpr auto nested_paint_fields(Nested Style::* member) {
    return std::apply(
        [member](const auto&... fields) {
            return std::tuple{[member]<class Field>(const Field& field) {
                if constexpr (std::is_member_object_pointer_v<Field>) {
                    return style_field{member, field};
                } else {
                    return std::apply([member](auto... path) { return style_field{member, path...}; }, field.members);
                }
            }(fields)...};
        },
        Nested::paint_fields()
    );
}

namespace detail {

template <class Object, class Member, class... Rest>
constexpr auto& follow_field(Object& object, Member member, Rest... rest) {
    if constexpr (sizeof...(Rest) == 0) {
        return object.*member;
    } else {
        return follow_field(object.*member, rest...);
    }
}

template <class Style, class Field>
void take_field(Style& into, const Style& from, const Field& field) {
    if constexpr (std::is_member_object_pointer_v<Field>) {
        into.*field = from.*field;
    } else {
        std::apply([&into, &from](auto... path) { follow_field(into, path...) = follow_field(from, path...); }, field.members);
    }
}

template <class Style>
concept staged_style = std::equality_comparable<Style> && requires { Style::paint_fields(); };

export template <staged_style Style>
invalidation style_invalidation(const Style& current, const Style& next) {
    Style kept = current;
    std::apply([&kept, &next](const auto&... fields) { (take_field(kept, next, fields), ...); }, Style::paint_fields());
    return kept == next ? invalidation::paint : invalidation::layout;
}

template <class Style>
invalidation default_style_invalidation(const Style& current, const Style& next) {
    if constexpr (staged_style<Style>) {
        return style_invalidation(current, next);
    } else {
        return invalidation::layout;
    }
}

template <animatable T>
T interpolate(const T& from, const T& to, float progress) {
    using traits = animation_traits<T>;
    auto parts = traits::to_components(from);

    for (auto&& [part, goal] : std::views::zip(parts, traits::to_components(to))) {
        part = (part * (1 - progress)) + (goal * progress);
    }

    return traits::from_components(parts);
}

template <class T>
void blend_value(T& into, const T& from, float progress) {
    if constexpr (animatable<T>) {
        into = interpolate(from, into, progress);
    }
}

template <animatable T>
void blend_value(std::optional<T>& into, const std::optional<T>& from, float progress) {
    if (into && from) {
        *into = interpolate(*from, *into, progress);
    }
}

template <class Style, class Field>
void blend_field(Style& into, const Style& from, const Field& field, float progress) {
    if constexpr (std::is_member_object_pointer_v<Field>) {
        blend_value(into.*field, from.*field, progress);
    } else {
        std::apply([&into, &from, progress](auto... path) { blend_value(follow_field(into, path...), follow_field(from, path...), progress); }, field.members);
    }
}

template <staged_style Style>
Style blend_style(const Style& from, Style to, float progress) {
    std::apply([&to, &from, progress](const auto&... fields) { (blend_field(to, from, fields, progress), ...); }, Style::paint_fields());
    return to;
}
}

/**
    The motion with which styled widgets inside `aqr::provide` animate changes of style, such as a
    change of theme. Without a motion, styles change at once.
*/
export struct style_transition {
    std::optional<motion> how;

    bool operator==(const style_transition&) const = default;
};

/**
    An amount from 0 to 1 that follows a flag, such as whether a widget is hovered, for blending
    colors in `paint`. It calls `changed` whenever the amount moves.
*/
export class state_fade {
public:
    /** Creates a fade with an initial state and a callback for value changes. */
    explicit state_fade(std::function<void()> changed, bool on = false)
        : amount_(on ? 1.0f : 0.0f), watch_([this, changed = std::move(changed)] {
              amount_();

              if (changed) {
                  changed();
              }
          }) {}

    state_fade(const state_fade&) = delete;
    state_fade& operator=(const state_fade&) = delete;

    /** Returns the current fade amount from zero through one. */
    float operator()() const { return std::clamp(untracked(amount_), 0.0f, 1.0f); }

    /** Moves towards `on` with `how`, or jumps to it without a motion. */
    void set(bool on, const std::optional<motion>& how) const {
        const float goal = on ? 1.0f : 0.0f;

        if (how) {
            amount_.animate_to(goal, *how);
        } else {
            amount_.set(goal);
        }
    }

private:
    animated<float> amount_;
    effect watch_;
};

/** Font family, size, weight, slant, and fill overrides for text. */
export struct text_style {
    std::optional<std::string> family{};
    std::optional<float> size{};
    std::optional<color> fill{};
    std::optional<font_weight> weight{};
    std::optional<bool> italic{};

    bool operator==(const text_style&) const = default;
    /** Lists the text style fields that can change without relayout. */
    static constexpr auto paint_fields() { return std::tuple{&text_style::fill}; }
};

/** Appearance of the ring drawn for keyboard focus. */
export struct focus_ring_style {
    std::optional<color> stroke;
    std::optional<float> width{};
    std::optional<float> offset{};

    bool operator==(const focus_ring_style&) const = default;
    /** Lists the focus ring fields that can change without relayout. */
    static constexpr auto paint_fields() { return std::tuple{&focus_ring_style::stroke, &focus_ring_style::width, &focus_ring_style::offset}; }
};

/** Fills unset focus ring values from the theme. */
export focus_ring_style resolve_style(focus_ring_style style, const theme& source) {
    return {
        .stroke = style.stroke.value_or(source.colors.accent),
        .width = style.width.value_or(source.focus_ring_width),
        .offset = style.offset.value_or(source.focus_ring_offset),
    };
}

/** Fills unset text style values from the theme. */
export text_style resolve_style(text_style style, const theme& source) {
    return {
        .family = std::move(style.family).value_or(source.font_family),
        .size = style.size.value_or(source.font_size),
        .fill = style.fill.value_or(source.colors.text),
        .weight = style.weight.value_or(source.font_weight),
        .italic = style.italic.value_or(false),
    };
}

/** A shared handle for one node in an AquariTK element tree. */
export class element {
public:
    /** Creates an empty element handle. */
    element() = default;

    template <std::derived_from<detail::node> Node>
    explicit element(std::shared_ptr<Node> node) : node_(std::move(node)) {
        if (node_) {
            node_->note_extent(sizeof(Node));
        }
    }

    /** Each call adds an effect that starts after the element finishes mounting, including a widget's `on_mount()`. */
    template <class Self>
    Self with_effect(this const Self& self, std::function<void()> fn) {
        detail::element_access::add_effect(self, std::move(fn));
        return self;
    }

    /** Each call adds a timer that runs while the element is mounted. */
    template <class Self>
    Self with_timer(this const Self& self, std::chrono::steady_clock::duration interval, std::function<void()> fn) {
        detail::require(interval > std::chrono::steady_clock::duration::zero(), "A timer interval must be positive.");
        detail::element_access::add_timer(self, [interval, fn = std::move(fn)] { return every(interval, fn); });
        return self;
    }

    /**
        Each call adds a task. Unmount requests stop and waits for the task.
        The task must check its stop token often. Use aqr::ui_writer for signal writes.
    */
    template <class Self>
    Self with_task(this const Self& self, std::function<void(std::stop_token)> work) {
        detail::element_access::add_task(self, [work = std::move(work)] { return start_task(work); });
        return self;
    }

    /** Returns a text outline of this element and its children. */
    std::string describe() const { return node_ ? node_->describe() : "empty"; }

    /** Measures the preferred logical size at the given display scale. */
    aqr::size measure(float scale) const {
        detail::element_access::ensure_mounted(*this);

        if (!node_) {
            return {};
        }

        node_->invalidate_layout();
        const float width = bounded_preferred(detail::invoke_callback(&detail::node::measured_width, *node_, scale));
        return {width, bounded_preferred(detail::invoke_callback(&detail::node::measured_height, *node_, width, scale))};
    }

    /** Measures width constraints at the given display scale. */
    axis_constraints measure_width(float scale) const {
        detail::element_access::ensure_mounted(*this);
        return node_ ? detail::invoke_callback(&detail::node::measured_width, *node_, scale) : axis_constraints{};
    }
    /** Measures height constraints for the supplied logical width and display scale. */
    axis_constraints measure_height(float width, float scale) const {
        detail::element_access::ensure_mounted(*this);
        return node_ ? detail::invoke_callback(&detail::node::measured_height, *node_, width, scale) : axis_constraints{};
    }

    /** Arranges the element in logical coordinates, including its outer margin. */
    void arrange(rect bounds) const {
        detail::element_access::ensure_mounted(*this);

        if (node_) {
            node_->invalidate_arrange();
            detail::invoke_callback(&detail::node::arrange, *node_, detail::inside_margin(*node_, bounds));
            node_->queue_resize();
            const auto updates = detail::element_access::updates(*this);

            if (updates->root.lock() == node_) {
                updates->needs_layout = false;
                updates->needs_arrange = false;
                updates->layout_size.reset();
                ++updates->arrangement_generation;
            }

            detail::element_access::run_resize_handlers(updates);
        }
    }
    /** Records the arranged element and its content into the canvas. */
    void paint(canvas& target) const {
        detail::element_access::ensure_mounted(*this);

        if (node_ && !node_->hidden()) {
            detail::invoke_callback(&detail::node::paint, *node_, target);
            node_->paint_opted_in_focus(target);
        }
    }

    /**
        Returns the distance from the top of `outer`, which includes the margin, to the first baseline
        of the element's text, or nothing when it has none.
    */
    std::optional<float> baseline(aqr::size outer) const { return detail::element_access::baseline(*this, outer); }

    /** Gives the element keyboard focus, unless it can't take focus or is disabled, hidden or inert. */
    void focus() const {
        if (node_) {
            node_->focus();
        }
    }

    /** Returns the element's accessibility ID, if the handle has a node. */
    std::optional<a11y::node_id> accessibility_id() const { return node_ ? std::optional(node_->accessibility_id()) : std::nullopt; }

    /** Whether the element or one of its descendants has keyboard focus in its window. */
    bool contains_focus() const;

    std::shared_ptr<detail::node> hit_test(point position) const {
        return node_ && !node_->hidden() && !node_->inert() ? node_->hit_test(position) : nullptr;
    }

    bool hit_path(point position, std::vector<std::shared_ptr<detail::node>>& path) const {
        return node_ && !node_->hidden() && !node_->inert() && node_->hit_path(position, path);
    }

    /**
        Returns the element bounds inside its margin, relative to ancestor, with layer transforms
        applied. Both elements must share a window and ancestor subtree. Use during paint; the query
        does not change layout.
    */
    std::optional<rect> bounds_in(const element& ancestor) const;

    /**
        Returns the node of a widget made from a `T`, a type derived from `widget_node`, or null for any
        other element.
    */
    template <class T>
    T* widget_node_as() const {
        return node_ ? dynamic_cast<T*>(T::client_if(node_.get())) : nullptr;
    }

protected:
    /** Returns the widget's node as its known concrete type. Use `widget_node_as` to check the type first. */
    template <class Node>
    Node& node_as() const {
        if constexpr (std::derived_from<Node, detail::node>) {
            return static_cast<Node&>(*node_);
        } else {
            return static_cast<Node&>(Node::client_of(*node_));
        }
    }

private:
    friend struct detail::element_access;
    friend class widget;

    std::shared_ptr<detail::node> node_;
};

namespace detail {

void widget_host::attach_child(const element& child) const {
    if (host_.context_) {
        element_access::mount(child, host_.child_context());
    }

    host_.invalidate_layout();
}

void widget_host::attach_item(const element& child, const std::shared_ptr<layout_scope>& scope) const {
    if (host_.context_) {
        auto context = host_.child_context();
        context.layout = scope;
        element_access::mount(child, context);
        element_access::prepare(child);
    }

    host_.invalidate_arrange();
}

}

/** A name that `describe()` shows without quotes, such as an alignment. */
export struct diagnostic_symbol {
    std::string name;

    bool operator==(const diagnostic_symbol&) const = default;
};

/** The value of a property that an element reports to `diagnostics`. */
export using diagnostic_value = std::variant<bool, std::int64_t, double, std::string, diagnostic_symbol, color, aqr::size, rect, insets>;

/** A named value that an element reports, for the inspector and `describe()`. */
export struct diagnostic_property {
    std::string name;
    diagnostic_value value;
    /** The property's text in `describe()`, or nothing to leave it out. */
    std::optional<std::string> outline;
};

/** A child that an element reports, with the label that `describe()` shows before it. */
export struct diagnostic_child {
    std::string label;
    element value;
};

/**
    What an element reports about itself to the inspector, and to `element::describe()`, which shows it as
    `kind(properties)[children]`. A widget fills it in `widget_node::inspect`.
*/
export class diagnostics {
public:
    /**
        Names the kind of element, such as `button`. Without a kind, `describe()` shows only the
        children, so the element passes through to its content.
    */
    diagnostics& kind(std::string name) {
        kind_ = std::move(name);
        return *this;
    }
    /** Returns the kind reported for this element. */
    const std::string& kind() const { return kind_; }

    /**
        Adds a property that `describe()` shows as its value: text in quotes, and numbers and other
        values as `std::format` writes them. Colors, sizes, rectangles and insets need the outline.
    */
    template <class T>
    diagnostics& add(std::string name, const T& value) {
        static_assert(std::formattable<T, char> || std::same_as<T, diagnostic_symbol>, "Give the outline of a value that std::format can't write.");
        return add(std::move(name), value, outline_of(value));
    }

    /** Adds a property that `describe()` shows as `outline`, or leaves out. */
    template <class T>
    diagnostics& add(std::string name, const T& value, std::optional<std::string> outline) {
        properties_.push_back({.name = std::move(name), .value = value_of(value), .outline = std::move(outline)});
        return *this;
    }

    /** Adds a property that `describe()` shows as its name while it's set. */
    diagnostics& flag(std::string name, bool set) {
        auto outline = set ? std::optional(name) : std::nullopt;
        return add(std::move(name), set, std::move(outline));
    }

    /** Adds a child, which `describe()` shows in brackets after the properties. */
    diagnostics& child(const element& value) { return child({}, value); }
    /** Adds a child with a label that appears in the element outline. */
    diagnostics& child(std::string label, const element& value) {
        has_children_ = true;
        children_.push_back({.label = std::move(label), .value = value});
        return *this;
    }

    /** Adds the children, and shows the brackets even when there are none. */
    diagnostics& children(std::span<const element> values) {
        has_children_ = true;

        for (const element& value : values) {
            children_.push_back({.label = {}, .value = value});
        }

        return *this;
    }

    /** Returns the properties recorded by the node. */
    std::span<const diagnostic_property> properties() const { return properties_; }
    /** Returns the reported children in display order. */
    std::span<const diagnostic_child> children() const { return children_; }

    /** Returns the kind and the properties that `describe()` shows, without the children. */
    std::string heading() const {
        const auto outlined = [](const diagnostic_property& property) { return property.outline.has_value(); };

        if (!std::ranges::any_of(properties_, outlined)) {
            return kind_;
        }

        const auto shown = properties_ | std::views::filter(outlined) |
                           std::views::transform([](const diagnostic_property& property) { return *property.outline; }) |
                           std::views::join_with(std::string_view(", ")) | std::ranges::to<std::string>();
        return std::format("{}({})", kind_, shown);
    }

    /** Returns the text that `element::describe()` shows. */
    std::string outline() const {
        const auto listed = children_ | std::views::transform([](const diagnostic_child& child) {
                                return child.label.empty() ? child.value.describe() : std::format("{}: {}", child.label, child.value.describe());
                            }) |
                            std::views::join_with(std::string_view(", ")) | std::ranges::to<std::string>();

        if (kind_.empty()) {
            return listed;
        }

        return has_children_ ? std::format("{}[{}]", heading(), listed) : heading();
    }

private:
    template <class T>
    static std::string outline_of(const T& value) {
        if constexpr (std::same_as<T, diagnostic_symbol>) {
            return value.name;
        } else if constexpr (std::convertible_to<const T&, std::string_view>) {
            return std::format("{:?}", std::string_view(value));
        } else {
            return std::format("{}", value);
        }
    }

    template <class T>
    static diagnostic_value value_of(const T& value) {
        if constexpr (std::same_as<T, bool>) {
            return value;
        } else if constexpr (std::integral<T>) {
            return static_cast<std::int64_t>(value);
        } else if constexpr (std::floating_point<T>) {
            return static_cast<double>(value);
        } else if constexpr (std::convertible_to<const T&, std::string_view>) {
            return std::string(std::string_view(value));
        } else if constexpr (std::constructible_from<diagnostic_value, const T&>) {
            return diagnostic_value(value);
        } else {
            return std::format("{}", value);
        }
    }

    std::string kind_;
    std::vector<diagnostic_property> properties_;
    std::vector<diagnostic_child> children_;
    bool has_children_ = false;
};

namespace detail {

inline std::string node::describe() const {
    diagnostics into;
    inspect(into);
    return into.outline();
}

inline diagnostics node::diagnose() const {
    diagnostics into;
    inspect(into);
    into.add("bounds", to_window(bounds_), std::nullopt);
    into.add("margin", margin(), std::nullopt);
    into.add("padding", padding(), std::nullopt);
    into.add("hidden", hidden(), std::nullopt);
    into.add("disabled", disabled(), std::nullopt);
    into.add("inert", inert(), std::nullopt);
    into.add("focused", has_focus(), std::nullopt);
    into.add("hovered", current_state().hovered, std::nullopt);
    return into;
}

}

/** Controls whether an outside click that dismisses a popup is consumed or passed through. */
export enum class outside_click {
    /** Consumes the dismissal click. */
    closes,
    passes,
};

/** Where a popup opens: beside `anchor`, a rectangle in window coordinates, on its `side`, and moved by `offset`. */
export struct popup_placement {
    rect anchor;
    point offset{};
};

/**
    A popup that a widget's node opens with `widget_node::set_popup`. It shows while `open` is true, and
    writes false when a click outside or Escape closes it.
*/
export struct popup_options {
    signal<bool> open;
    element content;
    popup_side side = popup_side::below;
    outside_click click = outside_click::closes;
    /** When false, key presses stay with the focused widget in the window, as for a combo box's text input. */
    bool takes_keys = true;
    /** Runs as the popup opens. Returning true shows the focus ring at once, as after opening from the keyboard. */
    std::function<bool()> show_focus{};
    /** Runs as the popup opens, in place of anchoring it to the node's bounds. */
    std::function<popup_placement()> placement{};
};

namespace detail {

struct tooltip_source {
    std::function<std::string()> text;
    element content;
    element framed;
    std::function<bool()> enabled;
};

export struct popup_source {
    signal<bool> open;
    element content;
    popup_side side = popup_side::below;
    element framed;
    std::optional<rect> anchor;
    bool grab = true;
    outside_click click = outside_click::closes;
    std::function<bool()> show_focus{};
    std::function<popup_placement()> placement{};
};

std::shared_ptr<popup_source> make_popup_source(popup_options options) {
    return std::make_shared<popup_source>(popup_source{
        .open = std::move(options.open),
        .content = std::move(options.content),
        .side = options.side,
        .framed = {},
        .anchor = {},
        .grab = options.takes_keys,
        .click = options.click,
        .show_focus = std::move(options.show_focus),
        .placement = std::move(options.placement),
    });
}
}

/** A group that shares measured size across widgets attached to it. */
export class size_group {
public:
    /** Creates an independent group that widgets can join. */
    size_group() = default;

private:
    friend class widget;

    std::shared_ptr<detail::size_group_state> state_ = std::make_shared<detail::size_group_state>();
};

/** An element with a layout box and common appearance, input, and accessibility settings. */
export class widget : public element {
public:
    using element::element;

    /** Returns a signal that tracks the widget's interaction state. */
    read_only_signal<widget_state> observe_state() const {
        detail::require(static_cast<bool>(node_), "An empty widget has no state to observe.");
        return read_only_signal<widget_state>(node_->state_signal());
    }

    /** Creates a widget that hosts a custom widget node. */
    template <class Node>
        requires(!std::derived_from<Node, detail::node>)
    explicit widget(std::shared_ptr<Node> node) : element(Node::make_host(noted(std::move(node)))) {}

private:
    template <class Node>
    static std::shared_ptr<Node> noted(std::shared_ptr<Node> client) {
        if (client) {
            client->extent_ = std::max(client->extent_, sizeof(Node));
        }

        return client;
    }

public:
    /** Sets the space outside the widget's arranged bounds. */
    template <class Self>
    Self margin(this const Self& self, value_source<insets> auto source) {
        if (const auto& node = static_cast<const widget&>(self).node_) {
            node->bind_margin(as_value_factory<insets>(std::move(source)));
        }

        return self;
    }

    /** Sets the space between the widget's bounds and its content. */
    template <class Self>
    Self padding(this const Self& self, value_source<insets> auto source) {
        if (const auto& node = static_cast<const widget&>(self).node_) {
            node->bind_padding(as_value_factory<insets>(std::move(source)));
        }

        return self;
    }

    /** Sets both dimensions as fixed logical lengths. */
    template <class Self>
    Self size(this const Self& self, value_source<aqr::size> auto source) {
        return self.bind_size(detail::node::size_setting::fixed, std::move(source));
    }

    /** Sets the minimum logical width and height. */
    template <class Self>
    Self min_size(this const Self& self, value_source<aqr::size> auto source) {
        return self.bind_size(detail::node::size_setting::min, std::move(source));
    }

    /** Overrides the preferred logical width and height while keeping their limits. */
    template <class Self>
    Self preferred_size(this const Self& self, value_source<aqr::size> auto source) {
        return self.bind_size(detail::node::size_setting::preferred, std::move(source));
    }

    /** Sets the maximum logical width and height. */
    template <class Self>
    Self max_size(this const Self& self, value_source<aqr::size> auto source) {
        return self.bind_size(detail::node::size_setting::max, std::move(source));
    }

    /** Sets a fixed width in logical units. */
    template <class Self>
    Self width(this const Self& self, value_source<float> auto source) {
        return self.bind_size(axis::horizontal, detail::node::size_setting::fixed, std::move(source));
    }
    /** Sets a fixed height in logical units. */
    template <class Self>
    Self height(this const Self& self, value_source<float> auto source) {
        return self.bind_size(axis::vertical, detail::node::size_setting::fixed, std::move(source));
    }

    /** Sets the minimum width in logical units. */
    template <class Self>
    Self min_width(this const Self& self, value_source<float> auto source) {
        return self.bind_size(axis::horizontal, detail::node::size_setting::min, std::move(source));
    }
    /** Sets the minimum height in logical units. */
    template <class Self>
    Self min_height(this const Self& self, value_source<float> auto source) {
        return self.bind_size(axis::vertical, detail::node::size_setting::min, std::move(source));
    }
    /** Overrides the preferred width while keeping the minimum and maximum. */
    template <class Self>
    Self preferred_width(this const Self& self, value_source<float> auto source) {
        return self.bind_size(axis::horizontal, detail::node::size_setting::preferred, std::move(source));
    }
    /** Overrides the preferred height while keeping the minimum and maximum. */
    template <class Self>
    Self preferred_height(this const Self& self, value_source<float> auto source) {
        return self.bind_size(axis::vertical, detail::node::size_setting::preferred, std::move(source));
    }
    /** Sets the maximum width in logical units. */
    template <class Self>
    Self max_width(this const Self& self, value_source<float> auto source) {
        return self.bind_size(axis::horizontal, detail::node::size_setting::max, std::move(source));
    }
    /** Sets the maximum height in logical units. */
    template <class Self>
    Self max_height(this const Self& self, value_source<float> auto source) {
        return self.bind_size(axis::vertical, detail::node::size_setting::max, std::move(source));
    }

    /** Shows a tooltip from a text source while enabled. */
    template <class Self, value_source<bool> Enabled = bool>
    Self tooltip(this const Self& self, value_source<std::string> auto text, Enabled enabled = true) {
        if (const auto& node = static_cast<const widget&>(self).node_) {
            node->set_tooltip(std::make_shared<detail::tooltip_source>(detail::tooltip_source{
                .text = as_value_factory<std::string>(std::move(text)),
                .content = {},
                .framed = {},
                .enabled = as_value_factory<bool>(std::move(enabled)),
            }));
        }

        return self;
    }

    /** Shows custom content in a tooltip while enabled. */
    template <class Self, value_source<bool> Enabled = bool>
    Self tooltip(this const Self& self, element content, Enabled enabled = true) {
        if (const auto& node = static_cast<const widget&>(self).node_) {
            node->set_tooltip(std::make_shared<detail::tooltip_source>(detail::tooltip_source{
                .text = {},
                .content = std::move(content),
                .framed = {},
                .enabled = as_value_factory<bool>(std::move(enabled)),
            }));
        }

        return self;
    }

    /**
        Shows the cursor over the widget and over its content, in place of the widget's own. Content
        that shows a cursor of its own, such as a text input, keeps it, unless its own `cursor` is
        set too.
    */
    template <class Self>
    Self cursor(this const Self& self, value_source<cursor_shape> auto source) {
        if (const auto& node = static_cast<const widget&>(self).node_) {
            node->bind_cursor(as_value_factory<cursor_shape>(std::move(source)));
        }

        return self;
    }

    /** Open popups from a click or key press; compositors can dismiss popups without user input. */
    template <class Self>
    Self popup(this const Self& self, signal<bool> open, element content, popup_side side = popup_side::below, outside_click click = outside_click::closes) {
        if (const auto& node = static_cast<const widget&>(self).node_) {
            node->set_popup(std::make_shared<detail::popup_source>(detail::popup_source{.open = std::move(open), .content = std::move(content), .side = side, .framed = {}, .anchor = {}, .grab = true, .click = click}));
        }

        return self;
    }

    /** Installs a popup with explicit placement and input options. */
    template <class Self>
    Self popup(this const Self& self, popup_options options) {
        if (const auto& node = static_cast<const widget&>(self).node_) {
            node->set_popup(detail::make_popup_source(std::move(options)));
        }

        return self;
    }

    /** Installs content to show as the widget's context menu. */
    template <class Self>
    Self context_menu(this const Self& self, element content) {
        if (const auto& node = static_cast<const widget&>(self).node_) {
            node->set_context_menu(std::make_shared<detail::popup_source>(detail::popup_source{.open = signal<bool>(false), .content = std::move(content), .side = popup_side::below, .framed = {}, .anchor = {}, .grab = true}));
        }

        return self;
    }

    /** Disables interaction with the widget and its content while the source is true. */
    template <class Self>
    Self disabled(this const Self& self, value_source<bool> auto source) {
        if (const auto& node = static_cast<const widget&>(self).node_) {
            node->bind_disabled(as_value_factory<bool>(std::move(source)));
        }

        return self;
    }

    /**
        Excludes the widget and its content from input, focus, shortcuts, and accessibility.
        Appearance stays unchanged. Activation cancels any active press, hover, or focus.
    */
    template <class Self>
    Self inert(this const Self& self, value_source<bool> auto source) {
        if (const auto& node = static_cast<const widget&>(self).node_) {
            node->bind_inert(as_value_factory<bool>(std::move(source)));
        }

        return self;
    }

    /** Controls whether the widget participates in layout, paint, and input. */
    template <class Self>
    Self visible(this const Self& self, value_source<bool> auto source) {
        if (const auto& node = static_cast<const widget&>(self).node_) {
            auto shown = as_value_factory<bool>(std::move(source));
            node->bind_hidden([shown = std::move(shown)] { return !shown(); });
        }

        return self;
    }

    /** Sets the name reported to assistive technology. */
    template <class Self>
    Self accessible_name(this const Self& self, value_source<std::string> auto source) {
        if (const auto& node = static_cast<const widget&>(self).node_) {
            node->bind_accessible_name(as_value_factory<std::string>(std::move(source)));
        }

        return self;
    }

    /** Sets a description reported separately from the accessible name. */
    template <class Self>
    Self accessible_description(this const Self& self, value_source<std::string> auto source) {
        if (const auto& node = static_cast<const widget&>(self).node_) {
            node->bind_accessible_description(as_value_factory<std::string>(std::move(source)));
        }

        return self;
    }

    /** Sets the language of this accessible object as a POSIX locale name. */
    template <class Self>
    Self accessible_locale(this const Self& self, value_source<std::string> auto source) {
        if (const auto& node = static_cast<const widget&>(self).node_) {
            node->bind_accessible_locale(as_value_factory<std::string>(std::move(source)));
        }

        return self;
    }

    /** Asks the screen reader to politely speak the value when a nonempty value changes. */
    template <class Self>
    Self accessible_announcement(this const Self& self, value_source<std::string> auto source) {
        if (const auto& node = static_cast<const widget&>(self).node_) {
            node->bind_accessible_announcement(as_value_factory<std::string>(std::move(source)));
        }

        return self;
    }

    /** Labels must share the window. Exposes label relationships to assistive technologies. */
    template <class Self>
    Self labelled_by(this const Self& self, const std::derived_from<element> auto&... labels) {
        static_assert(sizeof...(labels) > 0, "labelled_by takes at least one label.");

        if (const auto& node = static_cast<const widget&>(self).node_) {
            std::vector<std::weak_ptr<detail::node>> nodes;
            (nodes.push_back(static_cast<const element&>(labels).node_), ...);
            std::erase_if(nodes, [](const auto& label) { return label.expired(); });
            node->set_labelled_by(std::move(nodes));
        }

        return self;
    }

    /** Shares measured width with widgets in the same size group. */
    template <class Self>
    Self width_group(this const Self& self, const size_group& group) {
        if (const auto& node = static_cast<const widget&>(self).node_) {
            node->join_size_group(axis::horizontal, group.state_);
        }

        return self;
    }

    /** Shares measured height with widgets in the same size group. */
    template <class Self>
    Self height_group(this const Self& self, const size_group& group) {
        if (const auto& node = static_cast<const widget&>(self).node_) {
            node->join_size_group(axis::vertical, group.state_);
        }

        return self;
    }

    /** Signal writes take effect at the next flush_updates() so size feedback does not cause a layout loop. */
    template <class Self>
    Self on_resize(this const Self& self, std::function<void(aqr::size)> handler) {
        if (const auto& node = static_cast<const widget&>(self).node_) {
            node->set_resize_handler(std::move(handler));
        }

        return self;
    }

    /** Installs a pointer handler. Return true to consume an event. */
    template <class Self>
    Self on_mouse(this const Self& self, std::function<bool(const mouse_event&)> handler) {
        if (const auto& node = static_cast<const widget&>(self).node_) {
            node->set_mouse_handler(std::move(handler));
        }

        return self;
    }

    /**
        Calls the handler after a left press and release inside the widget, if its content does not
        consume the press. Both clicks of a double click call it.
    */
    template <class Self>
    Self on_click(this const Self& self, std::function<void(const mouse_event&)> handler) {
        if (const auto& node = static_cast<const widget&>(self).node_) {
            node->set_click_handler(std::move(handler));
        }

        return self;
    }

    /**
        Calls the handler on the second press within the desktop double-click interval and 4 pixels
        of the first. The on_click conditions apply.
    */
    template <class Self>
    Self on_double_click(this const Self& self, std::function<void(const mouse_event&)> handler) {
        if (const auto& node = static_cast<const widget&>(self).node_) {
            node->set_double_click_handler(std::move(handler));
        }

        return self;
    }

    /**
        Accepts Tab and click focus for a widget without control behavior. Shows a focus ring.
        on_activate supplies keyboard activation; role supplies accessibility semantics.
    */
    template <class Self>
    Self focusable(this const Self& self, bool enabled = true) {
        if (const auto& node = static_cast<const widget&>(self).node_) {
            node->set_focus_opted_in(enabled);
        }

        return self;
    }

    /**
        Calls the handler for Enter, Space, or an accessibility click when the widget has focus.
        Mouse clicks use on_click.
    */
    template <class Self>
    Self on_activate(this const Self& self, std::function<void()> handler) {
        if (const auto& node = static_cast<const widget&>(self).node_) {
            node->set_activate_handler(std::move(handler));
        }

        return self;
    }

    /**
        Sets the accessibility role. The accessible name or content text names the widget. Replaces
        any role that the widget supplies.
    */
    template <class Self>
    Self accessible_role(this const Self& self, a11y::role role) {
        if (const auto& node = static_cast<const widget&>(self).node_) {
            node->set_accessible_role(role);
        }

        return self;
    }

    /**
        Calls with true on pointer entry into the widget or its content. Calls with false on leave,
        disable, or unmount.
    */
    template <class Self>
    Self on_hover(this const Self& self, std::function<void(bool)> handler) {
        if (const auto& node = static_cast<const widget&>(self).node_) {
            node->set_hover_handler(std::move(handler));
        }

        return self;
    }

    /** Installs a key handler for the focused widget. Return true to consume an event. */
    template <class Self>
    Self on_key(this const Self& self, std::function<bool(const key_event&)> handler) {
        if (const auto& node = static_cast<const widget&>(self).node_) {
            node->set_key_handler(std::move(handler));
        }

        return self;
    }

    /** Installs a shortcut for the window or application. The widget can receive it without keyboard focus. */
    template <class Self>
    Self on_shortcut(this const Self& self, aqr::shortcut keys, std::function<void()> handler, shortcut_scope scope = shortcut_scope::window) {
        if (const auto& node = static_cast<const widget&>(self).node_) {
            node->add_shortcut(keys, std::move(handler), scope);
        }

        return self;
    }

    /** Installs a touch handler. Return true to take the contact. */
    template <class Self>
    Self on_touch(this const Self& self, std::function<bool(const touch_event&)> handler) {
        if (const auto& node = static_cast<const widget&>(self).node_) {
            node->set_touch_handler(std::move(handler));
        }

        return self;
    }

    /** Handles pan gestures on the specified axis. Return true to consume a gesture. */
    template <class Self>
    Self on_pan(this const Self& self, std::function<bool(const pan_event&)> handler, pan_axis axis = pan_axis::any) {
        if (const auto& node = static_cast<const widget&>(self).node_) {
            node->set_pan_handler(std::move(handler), axis);
        }

        return self;
    }

    /** Installs a pinch gesture handler. Return true to consume a gesture. */
    template <class Self>
    Self on_pinch(this const Self& self, std::function<bool(const pinch_event&)> handler) {
        if (const auto& node = static_cast<const widget&>(self).node_) {
            node->set_pinch_handler(std::move(handler));
        }

        return self;
    }

    /**
        Enter and move query ancestors until one accepts the drop. Leave follows when a widget stops
        receiving queries or the drag ends elsewhere. Drop targets the widget that accepts the last
        move.
    */
    template <class Self>
    Self on_file_drop(this const Self& self, std::function<bool(const file_drop_event&)> handler) {
        if (const auto& node = static_cast<const widget&>(self).node_) {
            node->set_file_drop_handler(std::move(handler));
        }

        return self;
    }

    /**
        Receives drags of any format, from other applications and from this one, as on_file_drop
        does. Enter and move return the actions the widget takes at the position, or nothing to
        refuse. The drop returns whether the widget takes it, and reads data with event.request.
    */
    template <class Self>
    Self on_drop(this const Self& self, std::function<std::optional<drop_answer>(const drop_event&)> handler) {
        if (const auto& node = static_cast<const widget&>(self).node_) {
            node->set_drop_handler(std::move(handler));
        }

        return self;
    }

    /**
        Starts a system drag when a left press on the widget moves past the drag threshold. The
        handler gets the press position and returns what to drag, or nothing to leave the press to
        the widget. Presses that a child takes don't start drags.
    */
    template <class Self>
    Self on_drag_start(this const Self& self, std::function<std::optional<drag_request>(point)> handler) {
        if (const auto& node = static_cast<const widget&>(self).node_) {
            node->set_drag_start_handler(std::move(handler));
        }

        return self;
    }

private:
    template <class Self>
    Self bind_size(this const Self& self, axis direction, detail::node::size_setting setting, value_source<float> auto source) {
        if (const auto& node = static_cast<const widget&>(self).node_) {
            node->bind_size(direction, setting, as_value_factory<float>(std::move(source)));
        }

        return self;
    }

    template <class Self>
    Self bind_size(this const Self& self, detail::node::size_setting setting, value_source<aqr::size> auto source) {
        if (const auto& node = static_cast<const widget&>(self).node_) {
            node->bind_size(setting, as_value_factory<aqr::size>(std::move(source)));
        }

        return self;
    }
};

namespace detail {

struct layout_collector {
    struct item {
        element value;
        std::optional<std::size_t> row_group;
    };

    std::vector<item> items;
    std::optional<std::size_t> row_group;
    std::size_t row_groups = 0;

    void add(element value) { items.push_back({std::move(value), row_group}); }

    std::optional<std::size_t> begin_row() { return std::exchange(row_group, row_groups++); }
    void end_row(std::optional<std::size_t> previous) { row_group = previous; }
};

std::vector<layout_collector::item> layout_items_of(std::span<const element> children) {
    layout_collector collector;

    for (const element& child : children) {
        element_access::collect_layout_items(child, collector);
    }

    return std::move(collector.items);
}

export bool same_text_metrics(const text_style& left, const text_style& right) {
    return left.family == right.family && left.size == right.size && left.weight == right.weight && left.italic == right.italic;
}

std::optional<aqr::theme> inactive_theme(const aqr::theme& current, const signal<bool>& active) {
    if (!current.inactive_colors || active()) {
        return std::nullopt;
    }

    aqr::theme result = current;
    result.colors = *current.inactive_colors;
    return result;
}

template <class Style>
struct style_theme {
    using type = aqr::theme;
};

template <class Style>
    requires requires { typename Style::theme_type; }
struct style_theme<Style> {
    using type = Style::theme_type;
};

template <class Style>
using style_theme_t = style_theme<Style>::type;

template <class T>
const T& inherited_default() {
    if constexpr (std::same_as<T, aqr::theme>) {
        return default_theme();
    } else {
        static const T value{};
        return value;
    }
}
}

/**
    Resolves a style that names its own `theme_type` with the nearest value of that type, as
    `aqr::inherited` finds it.
*/
export template <class Style>
    requires(!std::same_as<detail::style_theme_t<Style>, theme>) &&
            requires(Style style, const theme& source, const detail::style_theme_t<Style>& own) { resolve_style(std::move(style), source, own); }
Style resolve_style(Style style, const theme& source) {
    return resolve_style(std::move(style), source, inherited<detail::style_theme_t<Style>>());
}

namespace detail {

template <class Style>
Style resolve_with(Style style, const aqr::theme& theme, const style_theme_t<Style>& own) {
    using own_type = style_theme_t<Style>;

    if constexpr (std::same_as<own_type, aqr::theme>) {
        return resolve_style(std::move(style), theme);
    } else if constexpr (requires { resolve_style(std::move(style), theme, own); }) {
        return resolve_style(std::move(style), theme, own);
    } else {
        return resolve_style(std::move(style), own);
    }
}

export template <class Style>
class styled_node : public node {
public:
    explicit styled_node(std::function<Style()> source)
        : style(resolve_with(Style{}, default_theme(), inherited_default<style_theme_t<Style>>())),
          function_(std::move(source)) {
    }

    Style style;

    void unmount() override {
        binding_.reset();
        end_transition();
        first_paint_.reset();
        transition_.reset();
        node::unmount();
    }

    const std::optional<motion>& transition() const { return transition_; }

protected:
    virtual invalidation style_invalidation(const Style& next) const { return default_style_invalidation(style, next); }

    void bind_inherited() override { bind_style(); }

    void bind_style() {
        binding_.reset();

        if (!function_ || !context_) {
            return;
        }

        binding_.emplace([this, values = context_->inherited, theme = effective_theme_source(context_->theme_source(), updates_->window_active)] {
            const auto keep_alive = shared_from_this();
            const theme_scope themes(theme);
            const inherited_scope scope(values);
            transition_ = own_transition_ ? *own_transition_ : aqr::inherited<style_transition>().how;
            auto next = function_();

            if constexpr (std::same_as<style_theme_t<Style>, aqr::theme>) {
                apply_style(resolve_with(std::move(next), theme(), theme()));
            } else {
                apply_style(resolve_with(std::move(next), theme(), aqr::inherited<style_theme_t<Style>>()));
            }
        });
    }

private:
    template <class, class>
    friend class aqr::styled_widget;

    void apply_style(Style next) {
        if constexpr (staged_style<Style>) {
            if (target_ && next == *target_) {
                return;
            }

            const bool shown = painted_since_mount();

            if (transition_ && shown && !(next == style)) {
                start_transition(std::move(next));
                return;
            }
        }

        end_transition();
        const invalidation stage = std::max(style_invalidation(next), invalidation::paint);
        style = std::move(next);
        invalidate(stage);
    }

    bool painted_since_mount() {
        if (!first_paint_) {
            first_paint_ = updates_->paint_generation;
            return false;
        }

        return updates_->paint_generation != *first_paint_;
    }

    void start_transition(Style next) {
        if constexpr (staged_style<Style>) {
            const invalidation stage = std::max(style_invalidation(next), invalidation::paint);
            origin_ = style;
            target_ = std::move(next);
            style = blend_style(*origin_, *target_, 0);

            if (!progress_) {
                progress_.emplace(0.0f);
                progress_binding_.emplace([this] {
                    const float progress = std::clamp((*progress_)(), 0.0f, 1.0f);

                    if (!target_) {
                        return;
                    }

                    if (progress < 1) {
                        style = blend_style(*origin_, *target_, progress);
                    } else {
                        style = *std::exchange(target_, std::nullopt);
                        origin_.reset();
                    }

                    invalidate_paint();
                });
            }

            progress_->set(0);
            progress_->animate_to(1, *transition_);
            invalidate(stage);
        }
    }

    void end_transition() {
        if (target_) {
            style = *std::exchange(target_, std::nullopt);
            origin_.reset();
            invalidate_paint();
        }

        progress_binding_.reset();
        progress_.reset();
    }

    std::function<Style()> function_;
    std::optional<effect> binding_;
    std::optional<std::optional<motion>> own_transition_;
    std::optional<motion> transition_;
    std::optional<std::size_t> first_paint_;
    std::optional<Style> origin_;
    std::optional<Style> target_;
    std::optional<animated<float>> progress_;
    std::optional<effect> progress_binding_;
};

}

/** A widget handle with a resolved style, fluent style settings, and optional style transitions. */
export template <class Derived, class Style>
class styled_widget : public widget {
public:
    /** Supplies style overrides as a value, signal, or factory. */
    Derived style(value_source<Style> auto source) const {
        auto result = static_cast<const Derived&>(*this);
        auto& state = node_as<detail::styled_node<Style>>();
        state.binding_.reset();

        state.function_ = as_value_factory<Style>(std::move(source));

        if (state.context_) {
            state.bind_style();
        } else {
            state.invalidate_layout();
        }

        return result;
    }

    /**
        Animates changes of style with `how`, or changes them at once without a motion, in place of
        the nearest `aqr::style_transition`. Hover and press move with it too. The first style after
        the widget is shown doesn't animate, and fields outside `paint_fields()` change at once.
    */
    Derived transition(std::optional<motion> how) const {
        auto result = static_cast<const Derived&>(*this);
        auto& state = node_as<detail::styled_node<Style>>();
        state.own_transition_ = std::move(how);

        if (state.context_) {
            state.bind_style();
        }

        return result;
    }

    template <class Node>
        requires(!std::derived_from<Node, detail::node>)
    explicit styled_widget(std::shared_ptr<Node> node) : widget(std::move(node)) {}

protected:
    /** Creates a styled widget around a custom styled node. */
    template <std::derived_from<detail::styled_node<Style>> Node>
    explicit styled_widget(std::shared_ptr<Node> node) : widget(std::move(node)) {}
};

namespace detail {

export class mouse_dispatcher {
public:
    bool dispatch(const element& root, const mouse_event& event, bool defer_scroll_layout = false) {
        bool changed = false;

        if (const auto captured = captured_.lock(); captured && captured->input_generation() != captured_generation_) {
            captured_.reset();
            captured_button_ = mouse_button::none;
            clear_captured_path();
        }

        if (const auto hovered = hovered_.lock(); hovered && hovered->input_generation() != hovered_generation_) {
            hovered_.reset();
        }

        if (event.type == mouse_event_type::leave || event.type == mouse_event_type::cancel) {
            changed |= flush_scroll_layout(root);
            position_.reset();
            const auto captured = captured_.lock();
            captured_.reset();
            hovered_.reset();
            captured_button_ = mouse_button::none;
            clear_captured_path();
            hide_tooltip();

            if (captured) {
                changed |= captured->send_captured_mouse({.type = mouse_event_type::cancel, .position = event.position}, true);
            }

            changed |= track_hover({}, event.position);
            return changed;
        }

        position_ = event.position;
        const auto updates = element_access::updates(root);
        const bool continuing_scroll = defer_scroll_layout && continues_scroll(event, updates);
        std::vector<std::shared_ptr<node>> path;

        if (continuing_scroll) {
            root.hit_path(event.position, path);
        }

        if (!continuing_scroll || !same_hover_path(path)) {
            changed |= refresh(root);
            path.clear();
            root.hit_path(event.position, path);
        }

        auto target = path.empty() ? nullptr : path.back();
        std::vector<std::size_t> generations;
        generations.reserve(path.size());

        for (const auto& ancestor : path) {
            generations.push_back(ancestor->input_generation());
        }

        const auto target_generation = target ? target->input_generation() : 0;
        hovered_ = target;
        hovered_generation_ = target_generation;
        changed |= track_hover(path, event.position);
        track_tooltip(path, event.type == mouse_event_type::move);

        if (target && target->input_generation() != target_generation) {
            target.reset();
            hovered_.reset();
        }

        if (const auto captured = captured_.lock(); captured && captured->input_generation() != captured_generation_) {
            captured_.reset();
            captured_button_ = mouse_button::none;
            clear_captured_path();
        }

        if (event.type == mouse_event_type::enter) {
            return changed;
        }

        if (event.type == mouse_event_type::scroll) {
            auto remaining = event.scroll;
            const auto first_visit = updates ? updates->scroll_viewport_visits : 0;
            bool consumed = false;
            bool defer = false;

            for (const auto& [ancestor, generation] : std::views::zip(path, generations) | std::views::reverse) {
                if (remaining.x == 0 && remaining.y == 0) {
                    break;
                }

                if (ancestor->input_generation() != generation) {
                    continue;
                }

                auto forwarded = event;
                forwarded.scroll = remaining;
                const auto previous = updates ? updates->scroll_viewport_visits : 0;
                const auto unused = ancestor->send_scroll(forwarded);

                if (unused != remaining) {
                    defer = !consumed && unused == point{} && updates && previous == first_visit && updates->scroll_viewport_visits == previous + 1;
                    consumed = true;
                }

                remaining = unused;
            }

            changed |= consumed;

            if (defer_scroll_layout && defer && updates->needs_arrange && !updates->needs_layout && !captured_.lock() &&
                std::ranges::none_of(path, [](const auto& node) { return node->has_mouse_handler(); })) {
                pending_scroll_ = event;
            } else {
                changed |= refresh(root);
            }

            return changed;
        }

        if (event.type == mouse_event_type::release && event.button == captured_button_) {
            const auto captured = captured_.lock();
            captured_.reset();
            captured_button_ = mouse_button::none;
            bool allowed = true;

            for (const auto& [ancestor, generation] : captured_path_) {
                const auto current = ancestor.lock();

                if (!current || current->input_generation() != generation ||
                    (current != captured && !current->allows_input(current->from_window(event.position)))) {
                    allowed = false;
                    break;
                }
            }

            clear_captured_path();

            if (captured) {
                changed |= captured->send_captured_mouse(event, true, allowed);
            }

            return changed;
        }

        if (event.type == mouse_event_type::press && event.button == mouse_button::left && !captured_.lock()) {
            std::shared_ptr<node> focusable;
            bool keep = false;

            for (const auto& [ancestor, generation] : std::views::zip(path, generations) | std::views::reverse) {
                if (ancestor->input_generation() != generation) {
                    continue;
                }

                if (ancestor->focusable() && !ancestor->disabled()) {
                    focusable = ancestor;
                    break;
                }

                if (ancestor->keeps_focus_on_press()) {
                    keep = true;
                    break;
                }
            }

            if (const auto current_updates = element_access::updates(root); current_updates && !keep) {
                changed |= set_focus_visible(*current_updates, false);
                changed |= set_focus(*current_updates, focusable);
            }
        }

        if (event.type == mouse_event_type::press && event.button == mouse_button::right && !captured_.lock()) {
            bool opened = false;

            for (const auto& [ancestor, generation] : std::views::zip(path, generations) | std::views::reverse) {
                if (ancestor->input_generation() != generation || ancestor->disabled()) {
                    continue;
                }

                const point position = ancestor->from_window(event.position);
                const auto menu = ancestor->context_menu_at(position);

                if (menu) {
                    menu->anchor = rect{position.x, position.y, 0, 0};
                    menu->open.set(true);
                    opened = true;
                    break;
                }
            }

            if (!opened) {
                for (const auto& [ancestor, generation] : std::views::zip(path, generations) | std::views::reverse) {
                    if (ancestor->input_generation() == generation && !ancestor->disabled() &&
                        ancestor->open_default_context_menu(ancestor->from_window(event.position))) {
                        opened = true;
                        break;
                    }
                }
            }

            changed |= opened;
        }

        if (const auto captured = captured_.lock()) {
            changed |= captured->send_captured_mouse(event, false);
        } else if (event.type == mouse_event_type::press) {
            for (std::size_t index = target ? path.size() : 0; index-- > 0;) {
                const auto& handler = path[index];

                if (handler->input_generation() != generations[index] || handler->disabled()) {
                    continue;
                }

                if (!handler->send_mouse(event)) {
                    continue;
                }

                changed = true;

                if (handler->input_generation() == generations[index]) {
                    captured_ = handler;
                    captured_generation_ = generations[index];
                    captured_button_ = event.button;
                    clear_captured_path();

                    for (const auto& [ancestor, generation] : std::views::zip(path, generations) | std::views::take(index + 1)) {
                        captured_path_.emplace_back(ancestor, generation);
                    }

                    if (event.button == mouse_button::left) {
                        set_pressed_path(true);
                    }
                }

                break;
            }
        } else {
            for (std::size_t index = target ? path.size() : 0; index-- > 0;) {
                const auto& handler = path[index];

                if (handler->input_generation() != generations[index] || handler->disabled()) {
                    continue;
                }

                if (handler->send_mouse(event)) {
                    changed = true;
                    break;
                }
            }
        }

        return changed;
    }

    cursor_shape cursor() const {
        if (const auto captured = captured_.lock()) {
            return shown_cursor(*captured, captured_path_);
        }

        if (const auto hovered = hovered_.lock(); hovered && !hovered->disabled()) {
            return shown_cursor(*hovered, hover_path_);
        }

        return cursor_shape::arrow;
    }

    bool refresh(const element& root) {
        pending_scroll_.reset();
        element_access::arrange_pending(root);
        const bool rearranged = track_arrangement(root);

        if (!position_) {
            return false;
        }

        std::vector<std::shared_ptr<node>> path;
        root.hit_path(*position_, path);
        const auto target = root.hit_test(*position_);
        const point position = *position_;
        const auto generation = target ? target->input_generation() : 0;
        const bool same = hovered_.lock() == target && (!target || hovered_generation_ == generation);
        hovered_ = target;
        hovered_generation_ = generation;
        bool changed = track_hover(path, position);
        track_tooltip(path, false);

        if (same && rearranged && target && target->input_generation() == generation && !target->disabled()) {
            changed |= target->on_mouse({.type = mouse_event_type::enter, .position = target->from_window(position)});
        }

        return changed;
    }

    bool flush_scroll_layout(const element& root) { return pending_scroll_ && refresh(root); }

    struct tooltip_request {
        std::shared_ptr<node> owner;
        point position;
    };

    std::optional<tooltip_request> tooltip() const {
        const auto owner = tooltip_owner_.lock();

        if (!owner || !*tooltip_due_ || !position_ || owner->input_generation() != tooltip_generation_) {
            return std::nullopt;
        }

        return tooltip_request{owner, *position_};
    }

private:
    bool continues_scroll(const mouse_event& event, const std::shared_ptr<update_state>& updates) const {
        return pending_scroll_ && event.type == mouse_event_type::scroll && event.position == pending_scroll_->position &&
               event.modifiers == pending_scroll_->modifiers && event.from_touch == pending_scroll_->from_touch &&
               event.scroll.x * pending_scroll_->scroll.x >= 0 && event.scroll.y * pending_scroll_->scroll.y >= 0 &&
               updates && arrangement_updates_.lock() == updates && updates->arrangement_generation == arrangement_generation_ &&
               updates->needs_arrange && !updates->needs_layout;
    }

    bool same_hover_path(const std::vector<std::shared_ptr<node>>& path) const {
        return std::ranges::equal(path, hover_path_, [](const auto& node, const auto& previous) {
            return previous.first.lock() == node && previous.second == node->input_generation() && !node->has_mouse_handler();
        });
    }

    static cursor_shape shown_cursor(const node& target, const std::vector<std::pair<std::weak_ptr<node>, std::size_t>>& path) {
        if (const auto& set = target.cursor_override()) {
            return *set;
        }

        if (const cursor_shape own = target.cursor(); own != cursor_shape::arrow) {
            return own;
        }

        for (const auto& [ancestor, generation] : path | std::views::reverse) {
            if (const auto shown = ancestor.lock(); shown && shown->cursor_override()) {
                return *shown->cursor_override();
            }
        }

        return cursor_shape::arrow;
    }

    bool track_hover(const std::vector<std::shared_ptr<node>>& path, point position) {
        std::vector<std::shared_ptr<node>> left;

        for (const auto& [previous, generation] : hover_path_ | std::views::reverse) {
            if (const auto shown = previous.lock(); shown && !std::ranges::contains(path, shown)) {
                shown->set_hovered(false);

                if (shown->input_generation() == generation) {
                    left.push_back(shown);
                }
            }
        }

        std::vector<std::pair<std::shared_ptr<node>, std::size_t>> entered;

        for (const auto& current : path) {
            const auto generation = current->input_generation();
            const bool known = std::ranges::any_of(hover_path_, [&](const auto& entry) {
                return entry.second == generation && entry.first.lock() == current;
            });

            if (!known) {
                entered.emplace_back(current, generation);
            }
        }

        hover_path_.clear();

        for (const auto& current : path) {
            current->set_hovered(true);
            hover_path_.emplace_back(current, current->input_generation());
        }

        bool changed = false;

        for (const auto& shown : left) {
            changed |= shown->send_mouse({.type = mouse_event_type::leave, .position = position});
        }

        for (const auto& [current, generation] : entered) {
            if (current->input_generation() == generation && !current->disabled()) {
                changed |= current->send_mouse({.type = mouse_event_type::enter, .position = position});
            }
        }

        return changed;
    }

    void set_pressed_path(bool pressed) const {
        for (const auto& [ancestor, generation] : captured_path_) {
            if (const auto current = ancestor.lock()) {
                current->set_pressed(pressed);
            }
        }
    }

    void clear_captured_path() {
        set_pressed_path(false);
        captured_path_.clear();
    }

    void track_tooltip(const std::vector<std::shared_ptr<node>>& path, bool moved) {
        std::shared_ptr<node> owner;

        for (const auto& candidate : path | std::views::reverse) {
            const auto& source = candidate->tooltip();

            if (source && (!source->enabled || untracked(source->enabled))) {
                owner = candidate;
                break;
            }
        }

        if (owner != tooltip_owner_.lock() || (owner && owner->input_generation() != tooltip_generation_)) {
            hide_tooltip();

            if (!owner) {
                return;
            }

            tooltip_owner_ = owner;
            tooltip_generation_ = owner->input_generation();
            schedule_tooltip(*owner);
        } else if (owner && moved && !*tooltip_due_) {
            schedule_tooltip(*owner);
        }
    }

    void schedule_tooltip(const node& owner) {
        const auto* source = owner.theme_source();
        const auto delay = untracked([&] { return source ? (*source)().tooltip_delay : default_theme().tooltip_delay; });
        tooltip_timer_ = after(delay, [due = std::weak_ptr(tooltip_due_)] {
            if (const auto flag = due.lock()) {
                *flag = true;
            }
        });
    }

    void hide_tooltip() {
        tooltip_owner_.reset();
        tooltip_timer_.stop();
        *tooltip_due_ = false;
    }

    bool track_arrangement(const element& root) {
        const auto updates = element_access::updates(root);
        const auto generation = updates ? updates->arrangement_generation : 0;
        const bool changed = arrangement_updates_.lock() != updates || arrangement_generation_ != generation;
        arrangement_updates_ = updates;
        arrangement_generation_ = generation;
        return changed;
    }

    std::weak_ptr<node> hovered_;
    std::weak_ptr<node> captured_;
    mouse_button captured_button_ = mouse_button::none;
    std::size_t hovered_generation_ = 0;
    std::size_t captured_generation_ = 0;
    std::optional<point> position_;
    std::optional<mouse_event> pending_scroll_;
    std::vector<std::pair<std::weak_ptr<node>, std::size_t>> captured_path_;
    std::vector<std::pair<std::weak_ptr<node>, std::size_t>> hover_path_;
    std::weak_ptr<update_state> arrangement_updates_;
    std::size_t arrangement_generation_ = 0;
    std::weak_ptr<node> tooltip_owner_;
    std::size_t tooltip_generation_ = 0;
    aqr::timer tooltip_timer_;
    std::shared_ptr<bool> tooltip_due_ = std::make_shared<bool>(false);
};

bool set_focus(update_state& state, std::shared_ptr<node> next) {
    if (next && !next->focusable()) {
        return false;
    }

    const auto previous = state.focused.lock();

    if (previous == next) {
        return false;
    }

    state.focused = next;
    state.needs_accessibility = true;

    if (state.window_focused) {
        if (previous) {
            previous->notify_focus(false);
        }

        if (next) {
            next->notify_focus(true);
        }
    }

    return true;
}

bool set_focus_visible(update_state& state, bool visible) {
    if (state.focus_visible == visible) {
        return false;
    }

    state.focus_visible = visible;
    const auto target = state.focused.lock();

    if (target) {
        target->invalidate_paint();
    }

    return static_cast<bool>(target);
}

void paint_field_box(canvas& target, rect bounds, float radius, float border_width, color background, color border) {
    target.fill_rounded_rect(bounds, radius, background);
    target.stroke_rounded_rect(bounds, radius, border_width, border);
}

export void paint_focus_ring(canvas& target, rect bounds, float radius, const focus_ring_style& style);

void node::paint_opted_in_focus(canvas& target) const {
    if (!focus_opted_in_ || !focus_visible()) {
        return;
    }

    const aqr::theme& theme = context_ ? untracked(context_->theme_source()) : default_theme();
    paint_focus_ring(target, bounds_, theme.corner_radius, resolve_style(focus_ring_style{}, theme));
}

void paint_focus_ring(canvas& target, rect bounds, float radius, const focus_ring_style& style) {
    const float spread = *style.offset + *style.width;
    const rect ring{bounds.x - spread, bounds.y - spread, bounds.width + spread * 2, bounds.height + spread * 2};
    target.stroke_rounded_rect(ring, radius + spread, *style.width, *style.stroke);
}

export void collect_focusable(const std::shared_ptr<node>& from, std::vector<std::shared_ptr<node>>& found, const node* current = nullptr) {
    if (!from || from->disabled() || from->hidden() || from->inert()) {
        return;
    }

    if (from->focusable() && (from->tab_stop() || from.get() == current)) {
        found.push_back(from);
    }

    from->for_each_focus_child([&](const element& child) { collect_focusable(element_access::node_of(child), found, current); });
}

bool find_path(const std::shared_ptr<node>& from, const node* target, std::vector<std::shared_ptr<node>>& path) {
    if (!from) {
        return false;
    }

    path.push_back(from);

    if (from.get() == target) {
        return true;
    }

    bool found = false;
    from->for_each_child([&](const element& child) {
        if (!found) {
            found = find_path(element_access::node_of(child), target, path);
        }
    });

    if (!found) {
        path.pop_back();
    }

    return found;
}

std::vector<std::shared_ptr<node>> path_to(const element& root, const node* target) {
    std::vector<std::shared_ptr<node>> path;

    if (target) {
        find_path(element_access::node_of(root), target, path);
    }

    return path;
}

}

bool element::contains_focus() const {
    const auto focused = node_ ? node_->updates_->focused.lock() : nullptr;
    return focused && !detail::path_to(*this, focused.get()).empty();
}

namespace detail {

export class keyboard_tooltip {
public:
    void refresh(const element& root) {
        const auto updates = element_access::updates(root);
        const auto focused = updates ? updates->focused.lock() : nullptr;
        std::shared_ptr<node> found;

        if (focused && updates->focus_visible && updates->window_focused) {
            for (const auto& candidate : path_to(root, focused.get()) | std::views::reverse) {
                const auto& source = candidate->tooltip();

                if (source && (!source->enabled || untracked(source->enabled))) {
                    found = candidate;
                    break;
                }
            }
        }

        if (found && found->hidden()) {
            found.reset();
        }

        if (found == owner_.lock() && (!found || found->input_generation() == generation_)) {
            return;
        }

        owner_ = found;
        dismissed_ = false;
        *due_ = false;
        timer_.stop();

        if (!found) {
            return;
        }

        generation_ = found->input_generation();
        const auto* source = found->theme_source();
        const auto delay = untracked([&] { return source ? (*source)().tooltip_delay : default_theme().tooltip_delay; });
        timer_ = after(delay, [due = std::weak_ptr(due_)] {
            if (const auto flag = due.lock()) {
                *flag = true;
            }
        });
    }

    std::optional<mouse_dispatcher::tooltip_request> tooltip() const {
        const auto owner = owner_.lock();

        if (!owner || !*due_ || dismissed_ || owner->input_generation() != generation_) {
            return std::nullopt;
        }

        const rect bounds = owner->to_window(owner->bounds());
        return mouse_dispatcher::tooltip_request{owner, {bounds.x, bounds.y + bounds.height}};
    }

    bool dismiss() {
        if (!tooltip()) {
            return false;
        }

        dismissed_ = true;
        return true;
    }

private:
    std::weak_ptr<node> owner_;
    std::size_t generation_ = 0;
    bool dismissed_ = false;
    aqr::timer timer_;
    std::shared_ptr<bool> due_ = std::make_shared<bool>(false);
};

export void scroll_into_view(const element& root, const node& target, rect area) {
    auto path = path_to(root, &target);

    if (path.empty()) {
        return;
    }

    path.pop_back();

    for (const auto& ancestor : path | std::views::reverse) {
        area = ancestor->scroll_into_view(area);
    }
}

export void scroll_into_view(const element& root, const node& target) {
    scroll_into_view(root, target, target.bounds());
}

export struct open_popup {
    std::shared_ptr<node> owner;
    std::shared_ptr<popup_source> source;

    bool operator==(const open_popup&) const = default;
};

export std::vector<open_popup> open_popups(const element& root) {
    std::vector<open_popup> found;
    const auto updates = element_access::updates(root);

    if (!updates) {
        return found;
    }

    std::erase_if(updates->popup_anchors, [](const std::weak_ptr<node>& anchor) { return anchor.expired(); });

    for (const auto& anchor : updates->popup_anchors) {
        auto owner = anchor.lock();

        if (!owner->mounted_in(*updates)) {
            continue;
        }

        for (const auto& source : {owner->popup(), owner->context_menu(), owner->part_menu()}) {
            if (source && untracked([&] { return source->open(); })) {
                found.push_back({owner, source});
            }
        }
    }

    return found;
}

export bool focus_first(const element& root) {
    const auto updates = element_access::updates(root);

    if (!updates || updates->focused.lock()) {
        return false;
    }

    std::vector<std::shared_ptr<node>> order;
    collect_focusable(element_access::node_of(root), order);
    return !order.empty() && set_focus(*updates, order.front());
}

export bool move_focus(const element& root, bool backward) {
    const auto updates = element_access::updates(root);

    if (!updates) {
        return false;
    }

    std::vector<std::shared_ptr<node>> order;
    const auto focused = updates->focused.lock();
    collect_focusable(element_access::node_of(root), order, focused.get());

    if (order.empty()) {
        return false;
    }

    const auto current = std::ranges::find(order, focused);
    std::size_t next = 0;

    if (current == order.end()) {
        next = backward ? order.size() - 1 : 0;
    } else {
        const auto index = static_cast<std::size_t>(current - order.begin());
        next = backward ? (index + order.size() - 1) % order.size() : (index + 1) % order.size();
    }

    bool changed = set_focus_visible(*updates, true);

    if (!set_focus(*updates, order[next])) {
        return changed;
    }

    order[next]->on_keyboard_focus(backward);
    scroll_into_view(root, *order[next]);
    return true;
}

bool find_shortcut(const std::shared_ptr<node>& from, const key_event& event, std::span<const std::shared_ptr<node>> focus_path, bool application_only = false) {
    if (!from || from->disabled() || from->hidden() || from->inert()) {
        return false;
    }

    if (from->send_shortcut(event, application_only)) {
        return true;
    }

    bool found = false;
    from->for_each_child([&](const element& child) {
        if (!found) {
            found = find_shortcut(element_access::node_of(child), event, focus_path, application_only);
        }
    });

    if (found) {
        return true;
    }

    if (const auto& source = from->popup(); source && find_shortcut(element_access::node_of(source->content), event, {}, application_only)) {
        return true;
    }

    const auto& menu = from->context_menu();
    return menu && std::ranges::contains(focus_path, from) && find_shortcut(element_access::node_of(menu->content), event, {}, application_only);
}

export bool find_application_shortcut(const element& root, const key_event& event) {
    return event.type == key_event_type::press && find_shortcut(element_access::node_of(root), event, {}, true);
}

export bool find_menu_shortcut(const element& menu, const key_event& event) {
    return event.type == key_event_type::press && find_shortcut(element_access::node_of(menu), event, {});
}

struct key_result {
    bool used = false;
    bool changed = false;
};

export key_result send_key(const element& root, const key_event& event) {
    const auto updates = element_access::updates(root);

    if (!updates) {
        return {};
    }

    const auto focused = updates->focused.lock();
    const bool changed = event.type != key_event_type::release && set_focus_visible(*updates, true);
    constexpr key_result used{.used = true, .changed = true};
    auto path = focused ? path_to(root, focused.get()) : std::vector<std::shared_ptr<node>>{};

    if (path.empty()) {
        if (auto top = element_access::node_of(root)) {
            path.push_back(std::move(top));
        }
    }

    for (const auto& target : path | std::views::reverse) {
        if (!target->disabled() && target->send_key(event)) {
            return used;
        }
    }

    if (event.type != key_event_type::release && event.key == key::tab && (!event.modifiers.control || (focused && focused->uses_tab())) && !event.modifiers.alt &&
        !event.modifiers.super) {
        return move_focus(root, event.modifiers.shift) ? used : key_result{.used = false, .changed = changed};
    }

    const bool plain = !event.modifiers.control && !event.modifiers.alt && !event.modifiers.super;

    if (event.type == key_event_type::press && plain &&
        ((event.key == key::menu && !event.modifiers.shift) || (event.key == key::f10 && event.modifiers.shift))) {
        for (const auto& target : path | std::views::reverse) {
            if (!focused || target->disabled()) {
                continue;
            }

            const auto menu = target->context_menu_at(std::nullopt);

            if (menu) {
                menu->anchor = focused->bounds();
                menu->open.set(true);
                return used;
            }
        }

        for (const auto& target : path | std::views::reverse) {
            if (!target->disabled() && target->open_default_context_menu(std::nullopt)) {
                return used;
            }
        }
    }

    if (event.type == key_event_type::press && find_shortcut(element_access::node_of(root), event, path)) {
        return used;
    }

    return {.used = false, .changed = changed};
}

export bool dispatch_key(const element& root, const key_event& event) {
    const auto result = send_key(root, event);
    return result.used || result.changed;
}

export bool dispatch_text_input(const element& root, const text_input_event& event) {
    const auto updates = element_access::updates(root);
    const auto target = updates ? updates->focused.lock() : nullptr;
    return target && invoke_callback(&node::on_text_input, *target, event);
}

export std::optional<text_input_state> input_method_state(const element& root) {
    const auto updates = element_access::updates(root);
    const auto target = updates && updates->window_focused ? updates->focused.lock() : nullptr;
    auto state = target ? target->input_method_state() : std::nullopt;

    if (state) {
        state->caret = target->to_window(state->caret);
    }

    return state;
}

export bool set_window_focus(const element& root, bool focused) {
    const auto updates = element_access::updates(root);

    if (!updates || updates->window_focused == focused) {
        return false;
    }

    updates->window_focused = focused;
    updates->needs_accessibility = true;
    const auto target = updates->focused.lock();

    if (target) {
        target->notify_focus(focused);
    }

    return static_cast<bool>(target);
}

export bool set_window_active(const element& root, bool active) {
    const auto updates = element_access::updates(root);

    if (!updates || untracked(updates->window_active) == active) {
        return false;
    }

    updates->window_active.set(active);
    return true;
}

font_description font_of(const text_style& style) {
    return {.family = *style.family, .weight = *style.weight, .italic = *style.italic};
}

}

/** Swaps Left and Right in a right-to-left layout, for keys that move between items in reading order. */
export constexpr key directed_key(key value, layout_direction direction) {
    if (direction == layout_direction::left_to_right) {
        return value;
    }

    return value == key::left ? key::right : value == key::right ? key::left
                                                                 : value;
}

/** The direction of text without a strong character, which follows the window's layout. */
export constexpr text_direction text_fallback(layout_direction direction) {
    return direction == layout_direction::right_to_left ? text_direction::right_to_left : text_direction::left_to_right;
}

/** Lets text exactly as wide as its box fit despite rounding, in device pixels. */
export constexpr float wrap_slack = 0.01f;

/** Converts a logical wrap width to device pixels with a small allowance for rounding at line breaks. */
export float wrap_pixels(float width, float scale) {
    return width * scale + wrap_slack;
}

namespace detail {

shaped_text shape_with(
    const text_style& style, std::string_view text, float scale, text_direction direction = text_direction::automatic,
    text_direction fallback = text_direction::left_to_right
) {
    const auto face = font::find(font_of(style));

    if (!face) {
        return {};
    }

    return shape(*face, text, *style.size * scale, direction, fallback);
}

paragraph layout_with(const text_style& style, std::string_view text, float scale, const paragraph_options& options = {}) {
    const auto face = font::find(font_of(style));

    if (!face) {
        return {};
    }

    return paragraph(*face, text, *style.size * scale, options);
}

paragraph layout_with(const text_style& style, std::string_view text, float scale, const paragraph_options& options, const paragraph& previous) {
    const auto face = font::find(font_of(style));

    if (!face) {
        return {};
    }

    return paragraph(*face, text, *style.size * scale, options, previous);
}

}

namespace detail {

void node::release_input() {
    if (holds_focus()) {
        set_focus(*updates_, nullptr);
    }

    change_state([](widget_state& state) { state.hovered = state.pressed = false; });

    for (const auto& source : {popup_, context_menu_, part_menu_}) {
        if (source) {
            source->open.set(false);
        }
    }

    ++input_generation_;
    on_mouse({.type = mouse_event_type::cancel});
    on_mouse({.type = mouse_event_type::leave});
    cancel_handler_press();
}

void element_access::mount(element value, const mount_context& context) {
    if (!value.node_) {
        return;
    }

    auto& target = *value.node_;
    const auto generation = target.mount_generation_;
    const bool first_mount = target.mount_phase_ == node::mount_phase::unmounted;

    if (first_mount) {
        target.mount_phase_ = node::mount_phase::mounting;
    }

    invoke_callback(&node::mount, target, context);

    if (target.mount_generation_ != generation) {
        return;
    }

    if (first_mount) {
        target.mount_phase_ = target.context_ ? node::mount_phase::mounted : node::mount_phase::unmounted;
    }

    target.start_attached_effects();
}

void element_access::mount(element value, const signal<aqr::theme>& source) {
    mount(std::move(value), inherited_values{}.with(source));
}

inherited_values inherited_from(const node& owner) {
    if (const auto* inherited = owner.inherited()) {
        return *inherited;
    }

    return inherited_values{}.with(signal<aqr::theme>(default_theme()));
}

void element_access::mount(element value, const inherited_values& inherited) {
    detail::require(inherited.find<aqr::theme>() != nullptr, "A root mount needs a theme.");

    if (!value.node_) {
        return;
    }

    if (value.node_->updates_->root.lock() != value.node_) {
        value.node_->invalidate_layout();
        value.node_->updates_->root = value.node_;
    }

    const auto& updates = value.node_->updates_;

    if (!updates->direction_watch) {
        follow_direction(updates);
    }

    const auto* wording = inherited.find<translation_overrides>();
    const bool wording_changed = wording ? !updates->translation_source || !wording->same_source(*updates->translation_source) : updates->translation_source.has_value();

    if (!updates->translation_watch || wording_changed) {
        updates->translation_source = wording ? std::optional(*wording) : std::nullopt;
        updates->translation_watch.emplace([weak = std::weak_ptr(updates), wording = updates->translation_source] {
            std::ignore = aqr::language();

            if (wording) {
                std::ignore = (*wording)();
            }

            if (const auto state = weak.lock()) {
                state->needs_accessibility = true;
            }
        });
    }

    mount(std::move(value), {.inherited = inherited, .updates = updates});
}

void element_access::follow_direction(const std::shared_ptr<update_state>& updates) {
    updates->direction_watch.reset();
    updates->direction_watch.emplace([weak = std::weak_ptr(updates)] {
        const auto direction = current_locale().direction;
        const auto state = weak.lock();

        if (!state || state->direction == direction) {
            return;
        }

        state->direction = direction;
        ++state->layout_generation;
        state->needs_layout = true;
        state->needs_arrange = true;
        state->needs_paint = true;
        state->needs_accessibility = true;
    });
}

void element_access::unmount(element value) {
    if (value.node_) {
        value.node_->unmount();
    }
}

bool element_access::participates_in_layout(element value) {
    ensure_mounted(value);
    return value.node_ && value.node_->participates_in_layout();
}

void node::collect_layout_items(layout_collector& items) {
    if (participates_in_layout()) {
        items.add(element(shared_from_this()));
    }
}

void element_access::collect_layout_items(element value, layout_collector& items) {
    ensure_mounted(value);

    if (value.node_) {
        value.node_->collect_layout_items(items);
    }
}

std::optional<cross_alignment> element_access::self_alignment(element value) {
    return value.node_ ? value.node_->self_alignment() : std::nullopt;
}

int element_access::layout_order(element value) {
    return value.node_ ? value.node_->layout_order() : 0;
}

const grid_placement* element_access::grid_cell(element value) {
    return value.node_ ? value.node_->grid_cell() : nullptr;
}

bool element_access::stack_only(element value) {
    return value.node_ && value.node_->stack_only();
}

bool element_access::positioned(element value, axis direction) {
    return value.node_ && value.node_->positioned(direction);
}

stack_position element_access::position_in_stack(element value, aqr::size parent) {
    return value.node_ ? value.node_->position_in_stack(parent) : stack_position{};
}

std::shared_ptr<update_state> element_access::updates(element value) {
    return value.node_ ? value.node_->updates_ : nullptr;
}

bool subtree_contains(const node& from, const node& target) {
    if (&from == &target) {
        return true;
    }

    bool found = false;
    from.for_each_child([&](const element& child) {
        const auto inner = element_access::node_of(child);
        found = found || (inner && subtree_contains(*inner, target));
    });
    return found;
}

void element_access::ensure_mounted(element value) {
    if (!value.node_ || value.node_->context_) {
        return;
    }

    static const signal<aqr::theme> defaults(default_theme());
    mount(std::move(value), defaults);
}

void element_access::prepare(element value) {
    ensure_mounted(value);

    if (value.node_) {
        value.node_->prepare();
    }
}

void element_access::arrange(element value, rect bounds) {
    ensure_mounted(value);

    if (value.node_) {
        value.node_->arrange(inside_margin(*value.node_, bounds));
        value.node_->queue_resize();

        if (value.node_->updates_->root.lock() == value.node_) {
            ++value.node_->updates_->arrangement_generation;
            run_resize_handlers(value.node_->updates_);
        }
    }
}

std::optional<float> element_access::baseline(element value, aqr::size outer) {
    if (!value.node_) {
        return std::nullopt;
    }

    const auto& node = *value.node_;
    const float left = node.margin_->start + node.margin_->end + node.padding_->start + node.padding_->end;
    const float top = node.margin_->top + node.padding_->top;
    const float vertical = top + node.margin_->bottom + node.padding_->bottom;
    const auto inner = value.node_->baseline({std::max(outer.width - left, 0.0f), std::max(outer.height - vertical, 0.0f)});
    return inner ? std::optional(top + *inner) : std::nullopt;
}

axis_constraints element_access::in_slot(element value, axis direction, axis_constraints measured, float slot) {
    return value.node_ ? value.node_->in_slot(direction, measured, slot) : measured;
}

void element_access::run_resize_handlers(const std::shared_ptr<update_state>& state) {
    auto pending = std::exchange(state->resized, {});

    for (const auto& entry : pending) {
        const auto target = entry.lock();

        if (!target || !target->resize_ || !target->resize_->queued || target->updates_ != state) {
            continue;
        }

        auto& watch = *target->resize_;
        watch.queued = false;
        const aqr::size size{target->bounds_.width, target->bounds_.height};

        if (watch.reported && watch.reported->width == size.width && watch.reported->height == size.height) {
            continue;
        }

        watch.reported = size;
        layout_wrote_signals = true;
        const auto handler = watch.handler;

        invoke_callback(handler, size);
    }
}

std::shared_ptr<node> element_access::node_of(const element& value) {
    return value.node_;
}

element element_access::from_node(std::shared_ptr<node> value) {
    return element(std::move(value));
}

void element_access::add_timer(element value, std::function<aqr::timer()> start) {
    if (value.node_) {
        value.node_->add_timer(std::move(start));
    }
}

void element_access::add_task(element value, std::function<aqr::task()> start) {
    if (value.node_) {
        value.node_->add_task(std::move(start));
    }
}

void element_access::add_effect(element value, std::function<void()> fn) {
    if (value.node_) {
        value.node_->add_attached_effect(std::move(fn));
    }
}

bool element_access::arrange_pending(element value) {
    if (!value.node_) {
        return false;
    }

    const auto updates = value.node_->updates_;

    if (updates->needs_layout || !updates->needs_arrange) {
        return false;
    }

    const auto root = updates->root.lock();

    if (!root) {
        return false;
    }

    updates->needs_arrange = false;
    root->arrange(root->bounds_);
    root->queue_resize();
    ++updates->arrangement_generation;
    run_resize_handlers(updates);
    return true;
}

}

std::optional<rect> element::bounds_in(const element& ancestor) const {
    const auto target = detail::element_access::node_of(*this);
    const auto outer = detail::element_access::node_of(ancestor);
    const auto updates = detail::element_access::updates(ancestor);

    if (!target || !outer || !updates || !outer->mounted_in(*updates) || !target->mounted_in(*updates) || !detail::subtree_contains(*outer, *target)) {
        return std::nullopt;
    }

    const rect inner = target->to_window(target->bounds());
    const rect origin = outer->to_window(outer->bounds());
    return rect{inner.x - origin.x, inner.y - origin.y, inner.width, inner.height};
}

}
