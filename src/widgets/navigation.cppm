export module aqr.widgets:navigation;

import std;
import aqr.core;
import aqr.gfx;
import aqr.layout;
import :widget;
import :layer;

namespace aqr {

export template <class... Routes>
class navigation_manager;

namespace detail {

template <class>
struct navigation_callable_argument {};

template <class C, class R, class A, class... Rest>
struct navigation_callable_argument<R (C::*)(A, Rest...) const> {
    using type = std::remove_cvref_t<A>;
    using arguments = std::tuple<A, Rest...>;
};

template <class C, class R, class A, class... Rest>
struct navigation_callable_argument<R (C::*)(A, Rest...)> {
    using type = std::remove_cvref_t<A>;
    using arguments = std::tuple<A, Rest...>;
};

template <class C, class R, class A, class... Rest>
struct navigation_callable_argument<R (C::*)(A, Rest...) const noexcept> {
    using type = std::remove_cvref_t<A>;
    using arguments = std::tuple<A, Rest...>;
};

template <class C, class R, class A, class... Rest>
struct navigation_callable_argument<R (C::*)(A, Rest...) noexcept> {
    using type = std::remove_cvref_t<A>;
    using arguments = std::tuple<A, Rest...>;
};

struct navigation_manager_parameter {};

template <class F>
using navigation_generic_signature_t = decltype(&F::template operator()<navigation_manager_parameter>);

template <class Signature>
concept navigation_generic_signature = requires {
    typename navigation_callable_argument<Signature>::arguments;
    requires(std::tuple_size_v<typename navigation_callable_argument<Signature>::arguments> == 2);
    requires std::same_as<std::remove_cvref_t<std::tuple_element_t<1, typename navigation_callable_argument<Signature>::arguments>>, navigation_manager_parameter>;
    requires(!std::same_as<typename navigation_callable_argument<Signature>::type, navigation_manager_parameter>);
};

template <class F, class = void>
struct navigation_route_argument {};

template <class F>
struct navigation_route_argument<F, std::void_t<decltype(&F::operator())>>
    : navigation_callable_argument<decltype(&F::operator())> {};

template <class F>
    requires navigation_generic_signature<navigation_generic_signature_t<F>>
struct navigation_route_argument<F, std::void_t<navigation_generic_signature_t<F>>>
    : navigation_callable_argument<navigation_generic_signature_t<F>> {};

template <class R, class A, class... Rest>
struct navigation_route_argument<R (*)(A, Rest...)> {
    using type = std::remove_cvref_t<A>;
};

template <class R, class A, class... Rest>
struct navigation_route_argument<R (*)(A, Rest...) noexcept> {
    using type = std::remove_cvref_t<A>;
};

template <class F>
using navigation_route_t = typename navigation_route_argument<std::decay_t<F>>::type;

template <class F, class Manager>
concept navigation_managed_matcher = requires(F& function, navigation_route_t<F> route, const Manager& manager) {
    { std::invoke(function, std::move(route), manager) } -> std::convertible_to<element>;
};

template <class F, class Manager>
concept navigation_matcher = navigation_managed_matcher<F, Manager> || requires(F& function, navigation_route_t<F> route) {
    { std::invoke(function, std::move(route)) } -> std::convertible_to<element>;
};

template <class F>
concept navigation_typed_matcher = requires { typename navigation_route_t<F>; };

template <class... Ts>
struct navigation_unique : std::true_type {};

template <class T, class... Ts>
struct navigation_unique<T, Ts...>
    : std::bool_constant<((!std::same_as<T, Ts>) && ...) && navigation_unique<Ts...>::value> {};

template <class... Fs>
concept navigation_matchers = sizeof...(Fs) > 0 &&
                              (navigation_typed_matcher<Fs> && ...) &&
                              navigation_unique<navigation_route_t<Fs>...>::value &&
                              (std::copy_constructible<navigation_route_t<Fs>> && ...);

template <class Manager, class... Fs>
concept navigation_matchers_for = navigation_matchers<Fs...> && (navigation_matcher<Fs, Manager> && ...);

template <class Route, class... Routes>
concept navigation_route_type = (std::same_as<Route, Routes> || ...);

template <class F, class Manager>
struct navigation_handler {
    F function;

    element operator()(navigation_route_t<F> route, const Manager& manager) {
        if constexpr (navigation_managed_matcher<F, Manager>) {
            return std::invoke(function, std::move(route), manager);
        } else {
            return std::invoke(function, std::move(route));
        }
    }
};

template <class... Handlers>
struct navigation_handlers : Handlers... {
    using Handlers::operator()...;
};

struct navigation_entry {
    virtual ~navigation_entry() = default;
};

using navigation_history = std::vector<std::shared_ptr<const navigation_entry>>;

}

export class navigation;

/** Manages a typed route history and the factories that create its pages. */
export template <class... Routes>
class navigation_manager {
    static_assert(sizeof...(Routes) > 0, "Supply at least one route type.");
    static_assert(detail::navigation_unique<Routes...>::value, "Route types must be unique.");
    static_assert((std::copy_constructible<Routes> && ...), "Routes must be copy-constructible.");

public:
    /** Holds any one of the manager's registered route types. */
    using route_variant = std::variant<Routes...>;

    /** Creates the history with the given initial route and a page factory for each route type. */
    template <class DefaultRoute, class... Matchers>
        requires(sizeof...(Routes) > 0) && detail::navigation_matchers<Matchers...> &&
                    detail::navigation_route_type<DefaultRoute, Routes...> &&
                    (sizeof...(Matchers) == sizeof...(Routes)) &&
                    (detail::navigation_route_type<detail::navigation_route_t<Matchers>, Routes...> && ...) &&
                    detail::navigation_matchers_for<navigation_manager, Matchers...>
    explicit navigation_manager(DefaultRoute default_route, Matchers... matchers)
        : factory_(make_factory(std::move(matchers)...)),
          history_(std::vector<std::shared_ptr<const entry>>{
              std::make_shared<entry>(route_variant(std::in_place_type<DefaultRoute>, std::move(default_route)), factory_),
          }) {}

    /** Pushes a route onto the history and makes it current. */
    template <class Route>
        requires(std::same_as<Route, Routes> || ...)
    void navigate(Route route) const {
        auto next = untracked(history_);
        next.push_back(std::make_shared<entry>(route_variant(std::in_place_type<Route>, std::move(route)), factory_));
        history_.set(std::move(next));
    }

    /** Returns to the previous route. Returns false when already at the initial route. */
    bool back() const {
        auto next = untracked(history_);

        if (next.size() == 1) {
            return false;
        }

        next.pop_back();
        history_.set(std::move(next));
        return true;
    }

    /** Returns the number of routes in the history. */
    auto history_size() const { return history_().size(); }

    /** Returns whether the history has a route before the current one. */
    bool can_go_back() const { return history_().size() > 1; }

    /** Returns the current route as a variant of the registered route types. */
    route_variant current() const { return history_().back()->route; }

private:
    friend class navigation;

    using factory_type = std::function<element(const route_variant&, const navigation_manager&)>;

    struct entry final : detail::navigation_entry {
        entry(route_variant route, std::shared_ptr<factory_type> factory)
            : route(std::move(route)), factory(std::move(factory)) {}

        element make(const navigation_manager& manager) const { return (*factory)(route, manager); }

        const route_variant route;
        const std::shared_ptr<factory_type> factory;
    };

    template <class... Matchers>
    static std::shared_ptr<factory_type> make_factory(Matchers... matchers) {
        using handlers = detail::navigation_handlers<detail::navigation_handler<Matchers, navigation_manager>...>;
        auto handler = std::make_shared<handlers>(handlers{detail::navigation_handler<Matchers, navigation_manager>{std::move(matchers)}...});
        return std::make_shared<factory_type>([handler = std::move(handler)](const route_variant& route, const navigation_manager& manager) {
            return std::visit([&](const auto& current) -> element { return aqr::detail::invoke_callback(*handler, current, manager); }, route);
        });
    }

    std::shared_ptr<factory_type> factory_;
    signal<std::vector<std::shared_ptr<const entry>>> history_;
};

/** Deduces the supported route types from the page factories. */
export template <class DefaultRoute, class... Matchers>
    requires detail::navigation_matchers<Matchers...> &&
             detail::navigation_matchers_for<navigation_manager<detail::navigation_route_t<Matchers>...>, Matchers...> &&
             detail::navigation_route_type<DefaultRoute, detail::navigation_route_t<Matchers>...>
navigation_manager(DefaultRoute, Matchers...) -> navigation_manager<detail::navigation_route_t<Matchers>...>;

/** Chooses the visual transition between pages. */
export enum class navigation_transition {
    none,
    fade,
    slide,
};

/** Shows the current page of a navigation manager, with an optional transition. */
export class navigation : public element {
public:
    /** Shows the page associated with a navigation manager's current route. */
    template <class... Routes>
    explicit navigation(navigation_manager<Routes...> manager)
        : element(std::make_shared<state>([manager] {
                  const auto& history = manager.history_();
                  return detail::navigation_history(history.begin(), history.end()); }, [manager](const detail::navigation_entry& current) {
                  using entry_type = typename navigation_manager<Routes...>::entry;
                  return static_cast<const entry_type&>(current).make(manager); })) {}

    /** Sets the transition animation when the route changes. */
    navigation transition(navigation_transition kind, motion how = tween{}) const {
        auto result = *this;
        auto& current = result.node_as<state>();
        untracked([&] { current.configure_transition(kind, std::move(how)); });
        return result;
    }

private:
    struct page {
        explicit page(element content) : content(std::move(content)) {}

        element content;
        std::optional<layer> frame;
        signal<bool> inactive{false};
        std::optional<computed<bool>> inert_scope;
        element mounted;
        std::size_t mount_version = 0;
    };

    struct state : detail::node {
        state(std::function<detail::navigation_history()> source, std::function<element(const detail::navigation_entry&)> factory)
            : source(std::move(source)), factory(std::move(factory)) {}

        ~state() override {
            binding.reset();
            animation_binding.reset();
            progress.set(1);
            unmount_page(leaving);
            unmount_page(shown);
        }

        std::function<detail::navigation_history()> source;
        std::function<element(const detail::navigation_entry&)> factory;
        std::unordered_map<std::shared_ptr<const detail::navigation_entry>, std::shared_ptr<page>> pages;
        std::shared_ptr<const detail::navigation_entry> selected;
        std::shared_ptr<page> shown;
        std::shared_ptr<page> leaving;
        element content;
        std::shared_ptr<effect> binding;
        std::shared_ptr<effect> animation_binding;
        std::optional<detail::navigation_history> requested;
        navigation_transition transition_kind = navigation_transition::none;
        motion how = tween{};
        animated<float> progress{1};
        std::size_t transition_generation = 0;
        std::size_t selected_depth = 0;
        float direction = 1;
        std::size_t mount_version = 0;
        bool starting = false;
        bool selecting = false;

        element view_of(const std::shared_ptr<page>& target) {
            if (!target) {
                return {};
            }

            if (transition_kind == navigation_transition::none) {
                return target->content;
            }

            if (!target->frame) {
                target->frame.emplace(target->content);
            }

            return *target->frame;
        }

        static void unmount_page(const std::shared_ptr<page>& target) {
            if (target && std::exchange(target->mount_version, 0) != 0) {
                detail::element_access::unmount(std::exchange(target->mounted, {}));
            }
        }

        void mount_page(const std::shared_ptr<page>& target) {
            if (!context_ || !target || target->mount_version == mount_version) {
                return;
            }

            auto context = *context_;

            if (transition_kind != navigation_transition::none) {
                target->inert_scope.emplace([inactive = target->inactive, inherited = context.inert] {
                    return inactive() || (inherited && (*inherited)());
                });
                context.inert = target->inert_scope;
            }

            target->mounted = view_of(target);
            target->mount_version = mount_version;
            detail::element_access::mount(target->mounted, context);
        }

        void mount_content() {
            mount_page(leaving);
            mount_page(shown);
        }

        void update_visuals(float value) {
            if (!shown || !shown->frame) {
                return;
            }

            const float unit = std::clamp(value, 0.0f, 1.0f);
            const float width = content_bounds().width;
            const float side = right_to_left() ? -direction : direction;
            shown->frame->opacity(leaving && transition_kind == navigation_transition::fade ? unit : 1);
            shown->frame->translate(leaving && transition_kind == navigation_transition::slide ? point{side * width * (1 - unit), 0} : point{});

            if (leaving && leaving->frame) {
                leaving->frame->opacity(transition_kind == navigation_transition::fade ? 1 - unit : 1);
                leaving->frame->translate(transition_kind == navigation_transition::slide ? point{-side * width * unit, 0} : point{});
            }
        }

        void finish_transition() {
            ++transition_generation;
            animation_binding.reset();
            progress.set(1);
            const auto previous = std::exchange(leaving, {});
            update_visuals(1);
            unmount_page(previous);

            if (previous) {
                invalidate_layout();
            } else {
                invalidate_paint();
            }
        }

        void configure_transition(navigation_transition kind, motion next_how) {
            finish_transition();
            const bool change_view = (kind == navigation_transition::none) != (transition_kind == navigation_transition::none);

            if (change_view) {
                unmount_page(shown);
            }

            transition_kind = kind;
            how = std::move(next_how);
            content = view_of(shown);
            update_visuals(1);
            mount_content();
            invalidate_layout();
        }

        void start_transition() {
            const auto generation = ++transition_generation;
            progress.set(0);
            animation_binding = std::make_shared<effect>([this] {
                const auto keep_alive = shared_from_this();
                const float value = progress();
                untracked([&] { update_visuals(value); });
            });
            progress.animate_to(1, how, [self = std::weak_ptr(std::static_pointer_cast<state>(shared_from_this())), generation] {
                if (const auto current = self.lock(); current && current->transition_generation == generation) {
                    untracked([&] { current->finish_transition(); });
                }
            });
        }

        void select(detail::navigation_history history) {
            if (selecting) {
                requested = std::move(history);
                return;
            }

            struct reset_flag {
                bool& value;
                ~reset_flag() { value = false; }
            } reset{selecting};
            selecting = true;

            for (;;) {
                requested.reset();
                show(history);

                if (!context_ || !requested) {
                    break;
                }

                history = std::move(*requested);
            }
        }

        void show(const detail::navigation_history& history) {
            const auto next = history.back();

            if (!pages.contains(next)) {
                auto replacement = std::make_shared<page>(factory(*next));
                pages.emplace(next, std::move(replacement));
            }

            if (!context_ || requested) {
                return;
            }

            if (selected != next) {
                finish_transition();

                if (!context_ || requested) {
                    return;
                }

                const auto previous = std::exchange(shown, pages.at(next));
                const auto previous_content = std::exchange(content, view_of(shown));
                const bool animate = previous && previous->mount_version != 0 && transition_kind != navigation_transition::none;
                direction = history.size() < selected_depth ? -1.0f : 1.0f;
                selected_depth = history.size();
                selected = next;
                shown->inactive.set(false);

                if (const auto focused = updates_->focused.lock(); focused && !detail::path_to(previous_content, focused.get()).empty()) {
                    detail::set_focus(*updates_, nullptr);
                }

                if (animate && context_) {
                    leaving = previous;
                    previous->inactive.set(true);
                    start_transition();
                } else {
                    unmount_page(previous);
                    update_visuals(1);
                }

                invalidate_layout();
            }

            std::erase_if(pages, [&](const auto& page) { return !std::ranges::contains(history, page.first); });
            mount_content();
        }

        void mount(const detail::mount_context& context) override {
            const auto keep_alive = shared_from_this();
            const auto version = ++mount_version;
            const auto current_context = context;
            node::mount(current_context);

            if (!context_ || mount_version != version) {
                return;
            }

            if (!binding && !starting) {
                struct reset_flag {
                    bool& value;
                    ~reset_flag() { value = false; }
                } reset{starting};
                starting = true;
                auto watch = std::make_shared<effect>([this] {
                    const auto keep_alive = shared_from_this();
                    const auto current_binding = binding;

                    if (!context_) {
                        return;
                    }

                    auto history = source();
                    untracked([&] { select(std::move(history)); });
                });

                if (context_) {
                    binding = std::move(watch);
                }
            } else {
                untracked([&] { select(source()); });
            }

            mount_content();
        }

        void unmount() override {
            const auto version = ++mount_version;
            binding.reset();
            finish_transition();

            if (mount_version != version) {
                return;
            }

            unmount_page(shown);

            if (mount_version == version) {
                node::unmount();
            }
        }

        void inspect(diagnostics& into) const override { into.kind("navigation").child(shown ? shown->content : element{}); }

        void for_each_child(const std::function<void(const element&)>& visit) const override { visit(content); }

        bool participates_in_layout() const override {
            return detail::element_access::participates_in_layout(content) ||
                   (leaving && detail::element_access::participates_in_layout(leaving->content));
        }
        std::optional<cross_alignment> self_alignment() const override { return detail::element_access::self_alignment(content); }
        int layout_order() const override { return detail::element_access::layout_order(content); }

        void prepare() override {
            if (leaving) {
                detail::element_access::prepare(view_of(leaving));
            }

            detail::element_access::prepare(content);
        }

        static axis_constraints combine_page_constraints(axis_constraints incoming, axis_constraints outgoing) {
            return {
                .min = std::max(incoming.min, outgoing.min),
                .preferred = std::max(bounded_preferred(incoming), bounded_preferred(outgoing)),
                .max = std::max(incoming.max, outgoing.max),
                .stretch = std::max(incoming.stretch, outgoing.stretch),
            };
        }

        axis_constraints measure_width(float scale) override {
            const auto incoming = content.measure_width(scale);
            return leaving ? combine_page_constraints(incoming, view_of(leaving).measure_width(scale)) : incoming;
        }

        axis_constraints measure_height(float width, float scale) override {
            const auto incoming = content.measure_height(width, scale);
            return leaving ? combine_page_constraints(incoming, view_of(leaving).measure_height(width, scale)) : incoming;
        }

        void collect_layout_items(detail::layout_collector& items) override {
            if (transition_kind == navigation_transition::none) {
                detail::element_access::collect_layout_items(content, items);
            } else {
                node::collect_layout_items(items);
            }
        }

        void arrange(rect bounds) override {
            node::arrange(bounds);
            update_visuals(untracked(progress));

            if (leaving) {
                detail::element_access::arrange(view_of(leaving), content_bounds());
            }

            detail::element_access::arrange(content, content_bounds());
        }

        void paint(canvas& target) const override {
            const bool clip = transition_kind != navigation_transition::none;

            if (clip) {
                target.push_clip(content_bounds());
            }

            if (leaving && leaving->frame) {
                leaving->frame->paint(target);
            }

            content.paint(target);

            if (clip) {
                target.pop_clip();
            }
        }

        std::shared_ptr<detail::node> hit_test(point position) override {
            return transition_kind != navigation_transition::none && !contains(position) ? nullptr : content.hit_test(position);
        }

        bool hit_path(point position, std::vector<std::shared_ptr<detail::node>>& path) override {
            if (transition_kind != navigation_transition::none && !contains(position)) {
                return false;
            }

            path.push_back(shared_from_this());

            if (content.hit_path(position, path)) {
                return true;
            }

            path.pop_back();
            return false;
        }
    };
};

}
