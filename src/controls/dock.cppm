export module aqr.controls:dock;

import std;
import aqr.core;
import aqr.gfx;
import aqr.layout;
import aqr.platform;
import aqr.widgets;
import :pane;
import :splitter;

namespace aqr {

/** Start and end follow the window's layout direction. */
export enum class dock_edge {
    start,
    end,
    bottom,
};

/** Panels shown as tabs. */
export struct dock_group {
    std::vector<std::string> panels;
    std::size_t selected = 0;
    /**
        The group's length along its area in logical pixels, or 0 for its panels' size. The last
        group of an area takes the rest.
    */
    float size = 0;

    bool operator==(const dock_group&) const = default;
};

/** A dock edge's ordered panel groups and their shared area size. */
export struct dock_area {
    std::vector<dock_group> groups;
    /** The width of a side area, or the height of the bottom one, or 0 for its panels' size. */
    float size = 0;

    bool operator==(const dock_area&) const = default;
};

/** Where a dock's panels are. A panel the layout doesn't name isn't shown. */
export struct dock_layout {
    dock_area start;
    dock_area end{};
    dock_area bottom{};
    /** Panels in windows of their own. */
    std::vector<std::string> floating{};

    /** Returns a mutable reference to the area at an edge. */
    dock_area& area(dock_edge edge) { return edge == dock_edge::start ? start : edge == dock_edge::end ? end
                                                                                                       : bottom; }
    /** Returns the area at an edge. */
    const dock_area& area(dock_edge edge) const { return edge == dock_edge::start ? start : edge == dock_edge::end ? end
                                                                                                                   : bottom; }

    bool operator==(const dock_layout&) const = default;
};

/** Writes a layout as lines of text, which parse_dock_layout reads back. */
export std::string format_dock_layout(const dock_layout& layout);

/** Reads a saved layout produced by `format_dock_layout()`. Returns an empty result for invalid text. */
export std::optional<dock_layout> parse_dock_layout(std::string_view text);

/** Appearance and drag target sizing for the dock. */
export struct dock_style {
    float header_height = 30;
    insets header_padding{4, 0, 4, 0};
    insets tab_padding{8, 4, 8, 4};
    text_style title{.size = 11.5f, .weight = font_weight::semi_bold};
    std::optional<color> header_background;
    std::optional<color> title_fill;
    std::optional<color> selected_title_fill;
    /** The line under the selected tab of a group with more than one panel. */
    std::optional<color> selected_tab;
    std::optional<color> tab_hover;
    std::optional<color> border;
    /** Fills the gap where a dragged panel would go. */
    std::optional<color> placeholder;
    /** How far from the dock's edge a drag shows a new area on a side that has none. */
    float edge_zone = 32;

    bool operator==(const dock_style&) const = default;
};

/** Fills unset dock colors from the theme. */
export dock_style resolve_style(dock_style style, const theme& source) {
    style.header_background = style.header_background.value_or(source.colors.background);
    style.title_fill = style.title_fill.value_or(source.colors.muted_text);
    style.selected_title_fill = style.selected_title_fill.value_or(source.colors.text);
    style.selected_tab = style.selected_tab.value_or(source.colors.accent);
    style.tab_hover = style.tab_hover.value_or(source.colors.control_hover);
    style.border = style.border.value_or(source.colors.border);
    style.placeholder = style.placeholder.value_or(source.colors.accent);
    return style;
}

namespace detail {

struct dock_panel_state {
    std::string id;
    std::function<std::string()> title;
    std::function<element(bool)> content;
    std::function<element()> actions;
    aqr::size size{240, 240};
    bool closable = false;
};

}

/**
    A dock panel. The content factory receives whether the panel has a separate window.
    The factory runs again each time the panel moves between a window and the dock.
*/
export class dock_panel {
public:
    /** Creates a named panel. Use a unique ID to preserve its position in a saved layout. */
    dock_panel(std::string id, value_source<std::string> auto title, std::function<element(bool floating)> content)
        : state_(std::make_shared<detail::dock_panel_state>()) {
        detail::require(!id.empty() && std::ranges::none_of(id, [](unsigned char c) { return std::isspace(c) != 0; }), "A dock panel's id must be nonempty, without spaces.");
        detail::require(static_cast<bool>(content), "A dock panel needs content.");
        state_->id = std::move(id);
        state_->title = as_value_factory<std::string>(std::move(title));
        state_->content = std::move(content);
    }

    /** Buttons shown in the group's header while the panel is selected. */
    dock_panel actions(std::function<element()> factory) const {
        state_->actions = std::move(factory);
        return *this;
    }

    /** The width and height the panel starts with in a new area or group, and its window's size. */
    dock_panel size(aqr::size value) const {
        detail::require(value.width > 0 && value.height > 0, "A dock panel's size must be positive.");
        state_->size = value;
        return *this;
    }

    /**
        Shows a close button in the panel's header, which takes the panel out of the layout. Closing
        the panel's window does the same, instead of docking it. Showing the panel again is up to the
        owner of the layout.
    */
    dock_panel closable(bool enabled = true) const {
        state_->closable = enabled;
        return *this;
    }

private:
    friend class dock;

    std::shared_ptr<detail::dock_panel_state> state_;
};

namespace detail {

constexpr std::string_view dock_mime_type = "application/x-aqr-dock-panel";

struct dock_target {
    dock_edge edge = dock_edge::start;
    bool tab = false;
    std::size_t group = 0;
    std::size_t index = 0;

    bool operator==(const dock_target&) const = default;
};

struct dock_drag {
    std::string panel;
    dock_layout before;
    std::optional<dock_target> target{};
    bool carries = false;
    bool from_window = false;

    bool operator==(const dock_drag&) const = default;
};

struct dock_tab_view {
    std::optional<std::size_t> index;
    element shown;
};

struct dock_group_view {
    dock_edge edge = dock_edge::start;
    std::optional<std::size_t> group;
    std::size_t panels = 0;
    bool placeholder_selected = false;
    element frame;
    element header;
    std::vector<dock_tab_view> tabs;
};

constexpr std::array dock_edges{dock_edge::start, dock_edge::end, dock_edge::bottom};

std::string_view edge_name(dock_edge edge) {
    return edge == dock_edge::start ? "start" : edge == dock_edge::end ? "end"
                                                                       : "bottom";
}

dock_layout normalized(dock_layout layout, const std::vector<std::string>& known) {
    std::set<std::string> seen;
    const auto keep = [&](const std::string& id) { return std::ranges::contains(known, id) && seen.insert(id).second; };

    for (const auto edge : dock_edges) {
        auto& groups = layout.area(edge).groups;

        for (auto& group : groups) {
            const auto selected = group.selected < group.panels.size() ? std::optional{group.panels[group.selected]} : std::nullopt;
            std::erase_if(group.panels, [&](const std::string& id) { return !keep(id); });
            const auto found = selected ? std::ranges::find(group.panels, *selected) : group.panels.end();
            group.selected = found == group.panels.end() ? std::min(group.selected, group.panels.empty() ? 0 : group.panels.size() - 1)
                                                         : static_cast<std::size_t>(found - group.panels.begin());
        }

        std::erase_if(groups, [](const dock_group& group) { return group.panels.empty(); });
    }

    std::erase_if(layout.floating, [&](const std::string& id) { return !keep(id); });
    return layout;
}

std::optional<dock_target> place_of(const dock_layout& layout, const std::string& id) {
    for (const auto edge : dock_edges) {
        const auto& groups = layout.area(edge).groups;

        for (std::size_t group = 0; group < groups.size(); ++group) {
            const auto& panels = groups[group].panels;

            if (const auto found = std::ranges::find(panels, id); found != panels.end()) {
                return panels.size() == 1 ? dock_target{.edge = edge, .tab = false, .group = group, .index = group}
                                          : dock_target{.edge = edge, .tab = true, .group = group, .index = static_cast<std::size_t>(found - panels.begin())};
            }
        }
    }

    return std::nullopt;
}

dock_layout without(dock_layout layout, const std::string& id) {
    for (const auto edge : dock_edges) {
        auto& groups = layout.area(edge).groups;

        for (auto& group : groups) {
            if (const auto found = std::ranges::find(group.panels, id); found != group.panels.end()) {
                const auto index = static_cast<std::size_t>(found - group.panels.begin());
                group.panels.erase(found);

                if (group.selected > index || group.selected >= group.panels.size()) {
                    group.selected = group.selected == 0 ? 0 : group.selected - 1;
                }
            }
        }

        std::erase_if(groups, [](const dock_group& group) { return group.panels.empty(); });
    }

    std::erase(layout.floating, id);
    return layout;
}

dock_layout floated(dock_layout layout, const std::string& id) {
    layout = without(std::move(layout), id);
    layout.floating.push_back(id);
    return layout;
}

dock_layout placed(dock_layout layout, const std::string& id, dock_target target) {
    layout = without(std::move(layout), id);
    auto& groups = layout.area(target.edge).groups;

    if (target.tab && target.group < groups.size()) {
        auto& group = groups[target.group];
        const auto index = std::min(target.index, group.panels.size());
        group.panels.insert(group.panels.begin() + static_cast<std::ptrdiff_t>(index), id);
        group.selected = index;
        return layout;
    }

    const auto index = std::min(target.tab ? groups.size() : target.index, groups.size());
    groups.insert(groups.begin() + static_cast<std::ptrdiff_t>(index), dock_group{.panels = {id}});
    return layout;
}

struct dock_shared {
    std::vector<std::shared_ptr<dock_panel_state>> panels;
    std::shared_ptr<element> center;
    binding<dock_layout> layout;
    signal<std::optional<dock_layout>> preview = std::optional<dock_layout>{};
    signal<std::optional<dock_drag>> drag = std::optional<dock_drag>{};
    signal<point> grab = point{};
    signal<dock_style> style = resolve_style(dock_style{}, default_theme());
    std::vector<signal<bool>> open;
    std::vector<bool> opened;
    std::map<std::string, dock_target> last_place;
    std::map<std::string, element> pages;
    std::function<element(std::string_view, element)> floating_content;
    std::optional<element> root;
    std::vector<dock_group_view> views;

    explicit dock_shared(binding<dock_layout> layout) : layout(std::move(layout)) {}

    dock_layout shown() const {
        if (auto next = preview()) {
            return *std::move(next);
        }

        return normalized(layout(), known());
    }

    std::vector<std::string> known() const {
        std::vector<std::string> ids;

        for (const auto& panel : panels) {
            ids.push_back(panel->id);
        }

        return ids;
    }

    void write(dock_layout next) const { layout.set(normalized(std::move(next), known())); }

    const dock_panel_state* panel(std::string_view id) const {
        const auto found = std::ranges::find(panels, id, [](const auto& panel) { return std::string_view{panel->id}; });
        return found == panels.end() ? nullptr : found->get();
    }

    float along(const dock_group& group, dock_edge edge) const {
        if (group.size > 0) {
            return group.size;
        }

        float size = 0;

        for (const auto& id : group.panels) {
            if (const auto* found = panel(id)) {
                size = std::max(size, edge == dock_edge::bottom ? found->size.width : found->size.height);
            }
        }

        return size;
    }

    float across(const dock_area& area, dock_edge edge) const {
        if (area.size > 0) {
            return area.size;
        }

        float size = 0;

        for (const auto& group : area.groups) {
            for (const auto& id : group.panels) {
                if (const auto* found = panel(id)) {
                    size = std::max(size, edge == dock_edge::bottom ? found->size.height : found->size.width);
                }
            }
        }

        return size;
    }

    bool window_wanted(std::size_t index) const {
        const auto& id = panels[index]->id;
        const auto dragging = drag();

        if (dragging && dragging->panel == id && !dragging->carries && !dragging->from_window) {
            return false;
        }

        return std::ranges::contains(normalized(layout(), known()).floating, id);
    }
};

std::string structure_key(const dock_shared& shared) {
    const auto shown = shared.shown();
    const auto dragging = shared.drag();
    std::string key = dragging ? dragging->panel : std::string{};

    for (const auto edge : dock_edges) {
        key += std::format("|{}", edge_name(edge));

        for (const auto& group : shown.area(edge).groups) {
            key += ":";

            for (const auto& id : group.panels) {
                key += id + ",";
            }
        }
    }

    return key;
}

void select_tab(const std::weak_ptr<dock_shared>& weak, dock_edge edge, std::size_t group, std::size_t index) {
    const auto shared = weak.lock();

    if (!shared || untracked(shared->drag)) {
        return;
    }

    auto next = untracked(shared->layout);
    auto& groups = next.area(edge).groups;

    if (group < groups.size() && index < groups[group].panels.size()) {
        groups[group].selected = index;
        shared->write(std::move(next));
    }
}

void pop_out(const std::weak_ptr<dock_shared>& weak, const std::string& id) {
    const auto shared = weak.lock();

    if (!shared || untracked(shared->drag)) {
        return;
    }

    const auto current = untracked(shared->layout);

    if (const auto place = place_of(current, id)) {
        shared->last_place[id] = *place;
    }

    shared->write(floated(current, id));
}

void dock_back(const std::weak_ptr<dock_shared>& weak, const std::string& id) {
    const auto shared = weak.lock();

    if (!shared) {
        return;
    }

    const auto found = shared->last_place.find(id);
    const dock_target target = found != shared->last_place.end() ? found->second : dock_target{.edge = dock_edge::start, .index = std::numeric_limits<std::size_t>::max()};
    shared->write(placed(untracked(shared->layout), id, target));
}

void close_panel(const std::weak_ptr<dock_shared>& weak, const std::string& id) {
    const auto shared = weak.lock();

    if (!shared || untracked(shared->drag)) {
        return;
    }

    shared->write(without(untracked(shared->layout), id));
}

void finish_drag(const std::weak_ptr<dock_shared>& weak, drag_result result) {
    const auto shared = weak.lock();

    if (!shared) {
        return;
    }

    const auto dragging = untracked(shared->drag);
    shared->drag.set(std::nullopt);
    shared->preview.set(std::nullopt);

    if (dragging && !result.dropped) {
        shared->write(dragging->before);
    }
}

std::optional<drag_request> start_panel_drag(const std::weak_ptr<dock_shared>& weak, const std::string& id, point at, bool from_window) {
    const auto shared = weak.lock();

    if (!shared || untracked(shared->drag)) {
        return std::nullopt;
    }

    const auto before = untracked(shared->layout);

    if (const auto place = place_of(before, id)) {
        shared->last_place[id] = *place;
    }

    const auto& services = input_window();
    const auto style = untracked(shared->style);
    shared->grab.set({at.x + style.header_padding.start, at.y + style.header_padding.top});
    shared->drag.set(dock_drag{
        .panel = id,
        .before = before,
        .carries = services && services->carries_windows && services->carries_windows(),
        .from_window = from_window,
    });
    shared->write(floated(before, id));
    return drag_request{
        .formats = {{.mime_type = std::string{dock_mime_type}, .data = [id] {
                         const auto bytes = std::as_bytes(std::span(id));
                         return std::vector<std::byte>(bytes.begin(), bytes.end());
                     }}},
        .actions = drop_action::move,
        .on_finished = [weak](drag_result result) { finish_drag(weak, result); },
    };
}

std::optional<dock_target> target_at(const dock_shared& shared, point at) {
    const auto dragging = untracked(shared.drag);

    if (!dragging || !shared.root) {
        return std::nullopt;
    }

    const auto keep = dragging->target;
    const auto style = untracked(shared.style);
    const bool right_to_left = element_access::node_of(*shared.root)->layout_direction() == layout_direction::right_to_left;

    for (const auto& view : shared.views) {
        const auto box = view.frame.bounds_in(*shared.root);

        if (!box || !contains(*box, at)) {
            continue;
        }

        if (!view.group) {
            return keep;
        }

        if (const auto header = view.header.bounds_in(*shared.root); header && contains(*header, at)) {
            std::size_t index = 0;

            for (const auto& tab : view.tabs) {
                const auto shown = tab.shown.bounds_in(*shared.root);

                if (shown && contains(*shown, at) && !tab.index) {
                    return keep;
                }

                if (shown && tab.index && (shown->x + shown->width / 2 < at.x) != right_to_left) {
                    index = *tab.index + 1;
                }
            }

            return dock_target{.edge = view.edge, .tab = true, .group = *view.group, .index = index};
        }

        if (view.placeholder_selected) {
            return keep;
        }

        const bool across_x = view.edge == dock_edge::bottom;
        const float start = across_x ? box->x : box->y;
        const float length = across_x ? box->width : box->height;
        float share = length > 0 ? ((across_x ? at.x : at.y) - start) / length : 0.5f;

        if (across_x && right_to_left) {
            share = 1 - share;
        }

        if (share < 1.0f / 3) {
            return dock_target{.edge = view.edge, .group = *view.group, .index = *view.group};
        }

        if (share > 2.0f / 3) {
            return dock_target{.edge = view.edge, .group = *view.group + 1, .index = *view.group + 1};
        }

        return dock_target{.edge = view.edge, .tab = true, .group = *view.group, .index = view.panels};
    }

    const auto whole = shared.root->bounds_in(*shared.root);

    if (!whole) {
        return std::nullopt;
    }

    const auto base = untracked(shared.layout);

    const dock_edge left = right_to_left ? dock_edge::end : dock_edge::start;
    const dock_edge right = right_to_left ? dock_edge::start : dock_edge::end;

    if (base.area(left).groups.empty() && at.x < style.edge_zone) {
        return dock_target{.edge = left};
    }

    if (base.area(right).groups.empty() && at.x > whole->width - style.edge_zone) {
        return dock_target{.edge = right};
    }

    if (base.bottom.groups.empty() && at.y > whole->height - style.edge_zone) {
        return dock_target{.edge = dock_edge::bottom};
    }

    return std::nullopt;
}

void show_target(dock_shared& shared, std::optional<dock_target> target) {
    const auto dragging = untracked(shared.drag);

    if (!dragging || dragging->target == target) {
        return;
    }

    shared.drag.update([&](std::optional<dock_drag>& current) { current->target = target; });
    shared.preview.set(target ? std::optional{placed(untracked(shared.layout), dragging->panel, *target)} : std::nullopt);
}

std::optional<drop_answer> take_drop(const std::weak_ptr<dock_shared>& weak, const drop_event& event) {
    const auto shared = weak.lock();

    if (!shared || !untracked(shared->drag) || !std::ranges::contains(event.mime_types, dock_mime_type)) {
        return std::nullopt;
    }

    if (event.phase == drop_phase::leave) {
        show_target(*shared, std::nullopt);
        return std::nullopt;
    }

    const auto target = target_at(*shared, event.position);
    show_target(*shared, target);

    if (!target) {
        return std::nullopt;
    }

    if (event.phase == drop_phase::drop) {
        const auto dragging = untracked(shared->drag);
        shared->drag.set(std::nullopt);
        shared->preview.set(std::nullopt);
        shared->write(placed(untracked(shared->layout), dragging->panel, *target));
    }

    return drop_answer{.actions = drop_action::move, .preferred = drop_action::move};
}

element dock_icon(const std::weak_ptr<dock_shared>& weak, bool into_window) {
    return draw(aqr::size{12, 12}, [weak, into_window](canvas& target, rect area, const theme&) {
        const auto shared = weak.lock();

        if (!shared) {
            return;
        }

        const color stroke = *untracked(shared->style).title_fill;
        target.stroke_rounded_rect({area.x + 0.5f, area.y + 2.5f, 9, 9}, 1.5f, 1, stroke);

        if (into_window) {
            target.draw_line({area.x + 5, area.y + 7}, {area.x + 11.5f, area.y + 0.5f}, 1, stroke);
            target.draw_line({area.x + 7.5f, area.y + 0.5f}, {area.x + 11.5f, area.y + 0.5f}, 1, stroke);
            target.draw_line({area.x + 11.5f, area.y + 0.5f}, {area.x + 11.5f, area.y + 4.5f}, 1, stroke);
        } else {
            target.fill_rounded_rect({area.x + 0.5f, area.y + 2.5f, 9, 3}, 1.5f, stroke);
        }
    });
}

element close_icon(const std::weak_ptr<dock_shared>& weak) {
    return draw(aqr::size{12, 12}, [weak](canvas& target, rect area, const theme&) {
        const auto shared = weak.lock();

        if (!shared) {
            return;
        }

        const color stroke = *untracked(shared->style).title_fill;
        target.draw_line({area.x + 2, area.y + 2}, {area.x + 10, area.y + 10}, 1.25f, stroke);
        target.draw_line({area.x + 10, area.y + 2}, {area.x + 2, area.y + 10}, 1.25f, stroke);
    });
}

struct dock_header_node : pane_node {
    dock_header_node(element child, a11y::role role, std::function<std::string(const dock_header_node&)> name)
        : pane_node(std::move(child)), role(role), name(std::move(name)) {}

    using pane_node::layout_direction;
    using pane_node::translate_builtin;

    a11y::role role;
    std::function<std::string(const dock_header_node&)> name;
    node_property<bool, invalidation::paint> selected{false};
    std::function<void()> choose;

    void inspect(diagnostics& into) const override { into.kind("dock_header_control").child(content()); }

    bool hit(point position) const override { return contains(position); }

    bool tab_stop() const override { return role != a11y::role::tab || *selected; }

    bool describe_accessibility(a11y::node& into) const override {
        into.role = role;
        into.name = untracked([this] { return name(*this); });

        if (role == a11y::role::tab) {
            into.selected = *selected;
        }

        return true;
    }
};

struct dock_header_control : widget {
    explicit dock_header_control(std::shared_ptr<dock_header_node> node) : widget(std::move(node)) {}
};

dock_header_control dock_button(element icon, std::function<std::string(const dock_header_node&)> name, std::function<void()> act) {
    auto node = std::make_shared<dock_header_node>(std::move(icon), a11y::role::button, std::move(name));
    return dock_header_control(std::move(node))
        .padding(insets::uniform(4))
        .focusable()
        .on_click([act](const mouse_event&) { act(); })
        .on_activate(act);
}

element tab_view(const std::weak_ptr<dock_shared>& weak, const std::string& id, std::function<bool()> selected, bool lone, bool from_window, std::function<void()> choose) {
    const auto shared = weak.lock();
    const auto* panel = shared->panel(id);
    const signal<bool> hovered = false;
    const auto paint = [weak, selected, lone, hovered](canvas& target, rect area, const theme&) {
        const auto shared = weak.lock();

        if (!shared) {
            return;
        }

        const auto style = shared->style();

        if (hovered() && !lone) {
            target.fill_rounded_rect(area, 4, *style.tab_hover);
        }

        if (selected() && !lone) {
            target.fill_rounded_rect({area.x + 4, area.y + area.height - 2, area.width - 8, 2}, 1, *style.selected_tab);
        }
    };
    const auto title = label(panel ? panel->title : std::function<std::string()>{[] { return std::string{}; }}).style([weak, selected]() {
        const auto shared = weak.lock();
        auto style = shared ? shared->style() : dock_style{};
        label_style shown{.text = style.title};
        shown.text.fill = selected() ? style.selected_title_fill : style.title_fill;
        return shown;
    });
    const auto visual = stack(draw(aqr::size{}, paint), title.padding(untracked(shared->style).tab_padding))
                            .alignment(cross_alignment::stretch)
                            .on_hover([hovered](bool inside) { hovered.set(inside); });
    const auto drag = [weak, id, from_window](point at) { return start_panel_drag(weak, id, at, from_window); };

    if (lone) {
        return visual.on_drag_start(drag);
    }

    auto name = panel ? panel->title : std::function<std::string()>{[] { return std::string{}; }};
    auto node = std::make_shared<dock_header_node>(visual, a11y::role::tab, [name = std::move(name)](const dock_header_node&) { return name(); });
    node->selected.bind(*node, std::move(selected));
    node->choose = choose;

    return dock_header_control(std::move(node))
        .focusable()
        .on_click([choose](const mouse_event&) { choose(); })
        .on_activate(choose)
        .on_drag_start(drag);
}

element header_view(const std::weak_ptr<dock_shared>& weak, std::vector<element> tabs, std::function<std::string()> selected_id, element button) {
    const auto close = dock_button(
                           close_icon(weak),
                           [](const dock_header_node& button) { return button.translate_builtin("close_tab", "Close"); },
                           [weak, selected_id] { close_panel(weak, selected_id()); }
    )
                           .visible([weak, selected_id] {
                               const auto shared = weak.lock();
                               const auto* panel = shared ? shared->panel(selected_id()) : nullptr;
                               return panel && panel->closable;
                           });
    const auto shared = weak.lock();
    const auto style = untracked(shared->style);
    const auto paint = [weak](canvas& target, rect area, const theme&) {
        const auto shared = weak.lock();

        if (!shared) {
            return;
        }

        const auto style = shared->style();
        target.fill_rounded_rect(area, 0, *style.header_background);
        target.fill_rounded_rect({area.x, area.y + area.height - 1, area.width, 1}, 0, *style.border);
    };
    const auto actions = dynamic(std::move(selected_id), [weak](const std::string& id) {
        const auto shared = weak.lock();
        const auto* panel = shared ? shared->panel(id) : nullptr;
        return panel && panel->actions ? panel->actions() : element(row().width(0));
    });
    std::vector<layout_item> parts;

    if (tabs.size() > 1) {
        const auto bar = row(tabs).spacing(2).accessible_role(a11y::role::tab_list).on_key([tabs](const key_event& event) {
            if (event.type != key_event_type::press || event.modifiers.control || event.modifiers.alt || event.modifiers.super) {
                return false;
            }

            const auto focused = std::ranges::find_if(tabs, &element::contains_focus);

            if (focused == tabs.end() || (event.key != key::left && event.key != key::right)) {
                return false;
            }

            const auto* current = focused->widget_node_as<dock_header_node>();
            const auto direction = directed_key(event.key, current->layout_direction()) == key::right ? 1 : -1;
            const auto count = std::ssize(tabs);
            const auto& next = tabs.at((focused - tabs.begin() + count + direction) % count);
            next.focus();
            next.widget_node_as<dock_header_node>()->choose();
            return true;
        });
        parts.emplace_back(bar);
    } else if (!tabs.empty()) {
        parts.emplace_back(std::move(tabs.front()));
    }

    parts.push_back(layout_item(row()).stretch(1));
    parts.emplace_back(actions);
    parts.emplace_back(std::move(button));
    parts.emplace_back(close);
    const auto content = row(std::move(parts)).spacing(2).cross_alignment(cross_alignment::center).padding(style.header_padding).min_height(style.header_height);
    return stack(draw(aqr::size{}, paint), content).alignment(cross_alignment::stretch);
}

element placeholder_view(const std::weak_ptr<dock_shared>& weak) {
    return draw(aqr::size{}, [weak](canvas& target, rect area, const theme&) {
        const auto shared = weak.lock();

        if (!shared) {
            return;
        }

        const color fill = *shared->style().placeholder;
        const rect inset{area.x + 4, area.y + 4, std::max(area.width - 8, 0.0f), std::max(area.height - 8, 0.0f)};
        target.fill_rounded_rect(inset, 6, fill.with_alpha(0.12f));
        target.stroke_rounded_rect(inset, 6, 1.5f, fill);
    });
}

element page_of(dock_shared& shared, const std::string& id) {
    if (const auto found = shared.pages.find(id); found != shared.pages.end()) {
        return found->second;
    }

    const auto* panel = shared.panel(id);
    auto page = panel ? panel->content(false) : element(column());
    shared.pages.emplace(id, page);
    return page;
}

element group_view(const std::weak_ptr<dock_shared>& weak, dock_shared& shared, dock_edge edge, std::size_t group, const dock_group& shown, std::optional<std::size_t> base_group, const std::optional<dock_drag>& dragging) {
    const auto selected = [weak, edge, group] {
        const auto shared = weak.lock();

        if (!shared) {
            return std::size_t{0};
        }

        const auto layout = shared->shown();
        const auto& groups = layout.area(edge).groups;
        return group < groups.size() ? groups[group].selected : 0;
    };
    const auto selected_id = [weak, edge, group]() -> std::string {
        const auto shared = weak.lock();

        if (!shared) {
            return {};
        }

        const auto layout = shared->shown();
        const auto& groups = layout.area(edge).groups;
        return group < groups.size() && groups[group].selected < groups[group].panels.size() ? groups[group].panels[groups[group].selected] : std::string{};
    };
    std::vector<element> tabs;
    std::vector<dock_tab_view> tab_views;
    std::vector<element> pages;
    std::size_t base_index = 0;
    const bool lone = shown.panels.size() == 1;

    for (std::size_t index = 0; index < shown.panels.size(); ++index) {
        const auto& id = shown.panels[index];
        const bool moving = dragging && dragging->panel == id;
        auto tab = tab_view(weak, id, [selected, index] { return selected() == index; }, lone, false, [weak, edge, group, index] { select_tab(weak, edge, group, index); });
        tabs.push_back(tab);
        tab_views.push_back({moving ? std::nullopt : std::optional{base_index}, tab});
        base_index += moving ? 0 : 1;
        auto page = moving ? placeholder_view(weak) : page_of(shared, id);
        pages.push_back(stack(page).alignment(cross_alignment::stretch).visible([selected, index] { return selected() == index; }));
    }

    const auto button = dock_button(
        dock_icon(weak, true),
        [](const dock_header_node& button) { return button.translate_builtin("dock_float", "Float panel"); },
        [weak, selected_id] { pop_out(weak, selected_id()); }
    );
    const auto header = header_view(weak, std::move(tabs), selected_id, button);
    const auto frame = column(header, layout_item(stack(std::move(pages)).alignment(cross_alignment::stretch)).stretch(1));
    const bool placeholder_selected = dragging && shown.selected < shown.panels.size() && shown.panels[shown.selected] == dragging->panel;
    shared.views.push_back({.edge = edge, .group = base_group, .panels = base_index, .placeholder_selected = placeholder_selected, .frame = frame, .header = header, .tabs = std::move(tab_views)});
    return frame;
}

element area_view(const std::weak_ptr<dock_shared>& weak, dock_shared& shared, const dock_layout& layout, dock_edge edge, const std::optional<dock_drag>& dragging) {
    const auto& groups = layout.area(edge).groups;
    std::vector<element> shown;
    std::size_t base = 0;

    for (std::size_t index = 0; index < groups.size(); ++index) {
        const auto& group = groups[index];
        const bool only_moving = dragging && group.panels.size() == 1 && group.panels.front() == dragging->panel;
        shown.push_back(group_view(weak, shared, edge, index, group, only_moving ? std::nullopt : std::optional{base}, dragging));
        base += only_moving ? 0 : 1;
    }

    element rest = shown.back();

    for (std::size_t index = shown.size() - 1; index-- > 0;) {
        const binding<float> size{
            [weak, edge, index] {
                const auto shared = weak.lock();

                if (!shared) {
                    return 0.0f;
                }

                const auto layout = shared->shown();
                const auto& groups = layout.area(edge).groups;
                return index < groups.size() ? shared->along(groups[index], edge) : 0.0f;
            },
            [weak, edge, index](float value) {
                const auto shared = weak.lock();

                if (!shared || untracked(shared->drag)) {
                    return;
                }

                auto next = untracked(shared->layout);
                auto& groups = next.area(edge).groups;

                if (index < groups.size()) {
                    groups[index].size = value;
                    shared->layout.set(std::move(next));
                }
            },
        };

        if (edge == dock_edge::bottom) {
            rest = split_row(shown[index], rest).position(size);
        } else {
            rest = split_column(shown[index], rest).position(size);
        }
    }

    return rest;
}

binding<float> area_size(const std::weak_ptr<dock_shared>& weak, dock_edge edge) {
    return binding<float>{
        [weak, edge] {
            const auto shared = weak.lock();
            return shared ? shared->across(shared->shown().area(edge), edge) : 0.0f;
        },
        [weak, edge](float value) {
            const auto shared = weak.lock();

            if (!shared || untracked(shared->drag)) {
                return;
            }

            auto next = untracked(shared->layout);
            next.area(edge).size = value;
            shared->layout.set(std::move(next));
        },
    };
}

element body_view(const std::weak_ptr<dock_shared>& weak) {
    const auto shared = weak.lock();

    if (!shared) {
        return column();
    }

    shared->views.clear();
    const auto layout = untracked([&] { return shared->shown(); });
    const auto dragging = untracked(shared->drag);
    element middle = *shared->center;

    if (!layout.bottom.groups.empty()) {
        middle = split_column(middle, area_view(weak, *shared, layout, dock_edge::bottom, dragging)).fixed_pane(split_pane::end).position(area_size(weak, dock_edge::bottom));
    }

    if (!layout.end.groups.empty()) {
        middle = split_row(middle, area_view(weak, *shared, layout, dock_edge::end, dragging)).fixed_pane(split_pane::end).position(area_size(weak, dock_edge::end));
    }

    if (!layout.start.groups.empty()) {
        middle = split_row(area_view(weak, *shared, layout, dock_edge::start, dragging), middle).position(area_size(weak, dock_edge::start));
    }

    return middle;
}

element floating_window(const std::weak_ptr<dock_shared>& weak, std::size_t index) {
    const auto shared = weak.lock();
    const auto panel = shared->panels[index];
    return window_when(shared->open[index], [weak, panel] {
               const auto shared = weak.lock();
               const auto tab = tab_view(weak, panel->id, [] { return true; }, true, true, [] {});
               const auto button = dock_button(
                   dock_icon(weak, false),
                   [](const dock_header_node& button) { return button.translate_builtin("dock_redock", "Dock panel"); },
                   [weak, id = panel->id] { dock_back(weak, id); }
               );
               element content = column(header_view(weak, {tab}, [id = panel->id] { return id; }, button), layout_item(panel->content(true)).stretch(1));

               if (shared && shared->floating_content) {
                   content = shared->floating_content(panel->id, std::move(content));
               }

               return window(std::move(content)).title(panel->title).size(panel->size).padding(insets{});
           })
        .follow_drag(shared->grab);
}

void sync_windows(const std::weak_ptr<dock_shared>& weak) {
    const auto shared = weak.lock();

    if (!shared) {
        return;
    }

    for (std::size_t index = 0; index < shared->panels.size(); ++index) {
        const bool wanted = shared->window_wanted(index);
        const bool open = shared->open[index]();

        if (!open && shared->opened[index] && wanted) {
            shared->opened[index] = false;
            const auto& panel = *shared->panels[index];
            untracked([&] { panel.closable ? close_panel(weak, panel.id) : dock_back(weak, panel.id); });
            return;
        }

        if (open != wanted) {
            shared->opened[index] = wanted;
            untracked([&] { shared->open[index].set(wanted); });
        }
    }
}

}

/**
    Places tabbed panel groups to the left, right, and bottom of a center element.
    A tab drag joins a group at its header or center.
    A drop at a group's start or end creates a group.
    A drop at an empty dock edge creates an area.
    A drop elsewhere opens a separate window. A gap marks the drop position.

    Escape cancels the drag.
    When a panel window closes, the panel returns to its previous dock position, unless the panel is closable.
*/
export class dock : public styled_widget<dock, dock_style> {
public:
    /** Builds a dock around center content with the supplied panels. */
    dock(element center, std::vector<dock_panel> panels) : dock(make_shared_state(std::move(center), std::move(panels))) {}

    /**
        Binds the layout, which every gesture writes. Without one, the panels start in groups of
        their own on the left.
    */
    dock layout(binding_source<dock_layout> auto source) const {
        shared_->layout = as_binding<dock_layout>(std::move(source));
        return *this;
    }

    /** Wraps the content of each panel's window, given the panel's id, such as to give it shortcuts. */
    dock floating_content(std::function<element(std::string_view panel, element content)> wrap) const {
        shared_->floating_content = std::move(wrap);
        return *this;
    }

private:
    struct state : styled_widget_node<dock_style> {
        state(std::shared_ptr<detail::dock_shared> shared, element content) : shared(std::move(shared)), content(std::move(content)) {}

        std::shared_ptr<detail::dock_shared> shared;
        element content;

        invalidation style_invalidation(const dock_style& next) const override {
            detail::require(std::isfinite(next.header_height) && next.header_height >= 0, "A dock's header height must be finite and nonnegative.");
            detail::require(std::isfinite(next.edge_zone) && next.edge_zone >= 0, "A dock's edge zone must be finite and nonnegative.");
            untracked([&] {
                if (shared->style() != next) {
                    shared->style.set(next);
                }
            });
            return invalidation::layout;
        }

        void inspect(diagnostics& into) const override { into.kind("dock").child(content); }

        void for_each_child(const std::function<void(const element&)>& visit) const override { visit(content); }

        axis_constraints measure_width(float scale) override { return content.measure_width(scale); }

        axis_constraints measure_height(float width, float scale) override { return content.measure_height(width, scale); }

        void arrange(rect area) override { arrange_child(content, area); }

        void paint(canvas& target) const override { content.paint(target); }
    };

    explicit dock(std::shared_ptr<detail::dock_shared> shared) : styled_widget(std::make_shared<state>(shared, root_of(shared))), shared_(std::move(shared)) {}

    static std::shared_ptr<detail::dock_shared> make_shared_state(element center, std::vector<dock_panel> panels) {
        dock_layout initial;

        for (const auto& panel : panels) {
            initial.start.groups.push_back({.panels = {panel.state_->id}});
        }

        auto shared = std::make_shared<detail::dock_shared>(binding<dock_layout>(signal<dock_layout>(initial)));
        shared->center = std::make_shared<element>(std::move(center));

        for (const auto& panel : panels) {
            detail::require(!shared->panel(panel.state_->id), "Each dock panel needs an id of its own.");
            shared->panels.push_back(panel.state_);
            shared->open.emplace_back(false);
            shared->opened.push_back(false);
        }

        return shared;
    }

    static element root_of(const std::shared_ptr<detail::dock_shared>& shared) {
        const std::weak_ptr<detail::dock_shared> weak = shared;
        std::vector<element> layers{dynamic([weak] {
                                        const auto shared = weak.lock();
                                        return shared ? detail::structure_key(*shared) : std::string{}; }, [weak](const std::string&) { return detail::body_view(weak); })};

        for (std::size_t index = 0; index < shared->panels.size(); ++index) {
            layers.push_back(detail::floating_window(weak, index));
        }

        const auto root = stack(std::move(layers))
                              .alignment(cross_alignment::stretch)
                              .on_drop([weak](const drop_event& event) { return detail::take_drop(weak, event); })
                              .with_effect([weak] { detail::sync_windows(weak); });
        shared->root = root;
        return root;
    }

    std::shared_ptr<detail::dock_shared> shared_;
};

std::string format_dock_layout(const dock_layout& layout) {
    std::string text;

    for (const auto edge : detail::dock_edges) {
        const auto& area = layout.area(edge);
        text += std::format("{} {}\n", detail::edge_name(edge), area.size);

        for (const auto& group : area.groups) {
            text += std::format("  group {} {}", group.size, group.selected);

            for (const auto& id : group.panels) {
                text += " " + id;
            }

            text += "\n";
        }
    }

    if (!layout.floating.empty()) {
        text += "floating";

        for (const auto& id : layout.floating) {
            text += " " + id;
        }

        text += "\n";
    }

    return text;
}

std::optional<dock_layout> parse_dock_layout(std::string_view text) {
    dock_layout layout;
    dock_area* area = nullptr;

    const auto number = [](std::string_view token, auto& value) {
        const auto [end, error] = std::from_chars(token.data(), token.data() + token.size(), value);
        return error == std::errc{} && end == token.data() + token.size();
    };

    for (const auto line : text | std::views::split('\n')) {
        std::vector<std::string_view> tokens;

        for (const auto token : std::string_view(line.begin(), line.end()) | std::views::split(' ')) {
            if (!token.empty()) {
                tokens.emplace_back(token.begin(), token.end());
            }
        }

        if (tokens.empty()) {
            continue;
        }

        const auto edge = std::ranges::find(detail::dock_edges, tokens[0], detail::edge_name);

        if (edge != detail::dock_edges.end()) {
            area = &layout.area(*edge);

            if (tokens.size() != 2 || !number(tokens[1], area->size) || !std::isfinite(area->size) || area->size < 0) {
                return std::nullopt;
            }
        } else if (tokens[0] == "group") {
            dock_group group;

            if (!area || tokens.size() < 4 || !number(tokens[1], group.size) || !std::isfinite(group.size) || group.size < 0 || !number(tokens[2], group.selected)) {
                return std::nullopt;
            }

            for (const auto id : tokens | std::views::drop(3)) {
                group.panels.emplace_back(id);
            }

            area->groups.push_back(std::move(group));
        } else if (tokens[0] == "floating") {
            for (const auto id : tokens | std::views::drop(1)) {
                layout.floating.emplace_back(id);
            }
        } else {
            return std::nullopt;
        }
    }

    return layout;
}

}
