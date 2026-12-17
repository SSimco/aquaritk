export module aqr.inspect:inspector;

import std;
import aqr.core;
import aqr.platform;
import aqr.gfx;
import aqr.layout;
import aqr.widgets;
import aqr.controls;

namespace aqr::detail {

export struct inspector_row {
    std::size_t depth = 0;
    std::string text;
    std::weak_ptr<node> target;
    std::uintptr_t key = 0;
    bool has_children = false;

    bool operator==(const inspector_row& other) const {
        return depth == other.depth && text == other.text && key == other.key && has_children == other.has_children &&
               !target.owner_before(other.target) && !other.target.owner_before(target);
    }
};

export struct inspector_property {
    std::string name;
    std::string value;

    bool operator==(const inspector_property&) const = default;
};

export std::string inspector_value_text(const diagnostic_value& value) {
    return std::visit(
        [](const auto& shown) -> std::string {
            using shown_type = std::remove_cvref_t<decltype(shown)>;

            if constexpr (std::same_as<shown_type, std::string>) {
                return std::format("{:?}", shown);
            } else if constexpr (std::same_as<shown_type, diagnostic_symbol>) {
                return shown.name;
            } else if constexpr (std::same_as<shown_type, color>) {
                return to_hex(shown, shown.a < 1);
            } else if constexpr (std::same_as<shown_type, aqr::size>) {
                return std::format("{}x{}", shown.width, shown.height);
            } else if constexpr (std::same_as<shown_type, rect>) {
                return std::format("{}, {}, {}x{}", shown.x, shown.y, shown.width, shown.height);
            } else if constexpr (std::same_as<shown_type, insets>) {
                return std::format("start {}, top {}, end {}, bottom {}", shown.start, shown.top, shown.end, shown.bottom);
            } else {
                return std::format("{}", shown);
            }
        },
        value
    );
}

export std::string inspector_insets_text(insets value) { return std::format("{}, {}, {}, {}", value.start, value.top, value.end, value.bottom); }

export std::optional<insets> parse_inspector_insets(std::string_view text) {
    std::vector<float> values;

    for (const auto part : text | std::views::split(',')) {
        auto trimmed = std::string_view(part);

        while (!trimmed.empty() && trimmed.front() == ' ') {
            trimmed.remove_prefix(1);
        }

        while (!trimmed.empty() && trimmed.back() == ' ') {
            trimmed.remove_suffix(1);
        }

        float value = 0;
        const auto [end, error] = std::from_chars(trimmed.data(), trimmed.data() + trimmed.size(), value);

        if (trimmed.empty() || error != std::errc{} || end != trimmed.data() + trimmed.size() || !std::isfinite(value) || value < 0) {
            return std::nullopt;
        }

        values.push_back(value);
    }

    switch (values.size()) {
    case 1:
        return insets::uniform(values[0]);
    case 2:
        return insets::horizontal_vertical(values[0], values[1]);
    case 4:
        return insets{values[0], values[1], values[2], values[3]};
    default:
        return std::nullopt;
    }
}

// A custom widget can report a cycle in its children.
constexpr std::size_t inspector_depth_limit = 256;

std::uintptr_t inspector_key(const node* target) { return reinterpret_cast<std::uintptr_t>(target); }

void add_inspector_rows(std::vector<inspector_row>& rows, const element& value, const std::string& label, std::size_t depth) {
    const auto target = element_access::node_of(value);

    if (!target || depth > inspector_depth_limit) {
        return;
    }

    diagnostics found;
    target->inspect(found);

    if (found.kind().empty()) {
        for (const diagnostic_child& child : found.children()) {
            add_inspector_rows(rows, child.value, child.label.empty() ? label : child.label, depth);
        }

        return;
    }

    rows.push_back({
        .depth = depth,
        .text = label.empty() ? found.heading() : std::format("{}: {}", label, found.heading()),
        .target = target,
        .key = inspector_key(target.get()),
    });

    for (const diagnostic_child& child : found.children()) {
        add_inspector_rows(rows, child.value, child.label, depth + 1);
    }
}

export std::vector<inspector_row> inspector_rows(std::span<const window> windows) {
    std::vector<inspector_row> rows;

    for (const window& shown : windows) {
        const auto root = element_access::node_of(shown.root());

        if (!root) {
            continue;
        }

        rows.push_back({
            .depth = 0,
            .text = std::format("window {:?}", untracked([&] { return shown.title(); })),
            .target = root,
            .key = inspector_key(root.get()),
        });
        diagnostics found;
        root->inspect(found);

        for (const diagnostic_child& child : found.children()) {
            add_inspector_rows(rows, child.value, child.label, 1);
        }
    }

    for (std::size_t index = 0; index + 1 < rows.size(); ++index) {
        rows[index].has_children = rows[index + 1].depth > rows[index].depth;
    }

    return rows;
}

export std::vector<inspector_row> visible_inspector_rows(std::span<const inspector_row> rows, const std::set<std::uintptr_t>& collapsed) {
    std::vector<inspector_row> shown;
    std::optional<std::size_t> hidden_below;

    for (const inspector_row& row : rows) {
        if (hidden_below && row.depth > *hidden_below) {
            continue;
        }

        hidden_below.reset();
        shown.push_back(row);

        if (row.has_children && collapsed.contains(row.key)) {
            hidden_below = row.depth;
        }
    }

    return shown;
}

bool inside_object(const effect& value, const void* object, std::size_t size) {
    const auto at = reinterpret_cast<std::uintptr_t>(&value);
    const auto start = reinterpret_cast<std::uintptr_t>(object);
    return object != nullptr && at >= start && at < start + size;
}

std::string effect_source_text(const signal_description& source) {
    const std::string named = source.name.empty() ? "signal" : source.name;
    return source.value ? std::format("{} = {}", named, *source.value) : named;
}

export std::vector<inspector_property> inspector_effects(node& target) {
    const void* host = dynamic_cast<const void*>(&target);
    const void* client = nullptr;
    std::size_t client_size = 0;

    if (const auto* hosted_client = widget_node_access::client(target)) {
        client = dynamic_cast<const void*>(hosted_client);
        client_size = widget_node_access::extent(*hosted_client);
    }

    std::vector<inspector_property> listed;
    effect_access::for_each([&](const effect& shown) {
        const void* owner = effect_access::owner(shown);

        if (owner != host && (owner != client || !client) && !inside_object(shown, host, target.extent()) && !inside_object(shown, client, client_size)) {
            return;
        }

        auto text = std::format("{} runs", effect_access::run_count(shown));
        const auto sources = effect_access::sources(shown);

        if (!sources.empty()) {
            text += ", reads " + (sources | std::views::transform(effect_source_text) |
                                  std::views::join_with(std::string_view(", ")) | std::ranges::to<std::string>());
        }

        listed.push_back({.name = std::format("effect {}", listed.size() + 1), .value = std::move(text)});
    });
    return listed;
}

export std::vector<inspector_property> inspector_properties(node& target) {
    const diagnostics found = untracked([&] { return target.diagnose(); });
    std::vector<inspector_property> listed{{.name = "kind", .value = found.kind()}};

    for (const diagnostic_property& property : found.properties()) {
        listed.push_back({.name = property.name, .value = inspector_value_text(property.value)});
    }

    std::ranges::move(inspector_effects(target), std::back_inserter(listed));
    return listed;
}

export std::shared_ptr<node> inspector_pick(const window& target, point position, std::span<const inspector_row> rows) {
    std::vector<std::shared_ptr<node>> path;
    target.root().hit_path(position, path);

    for (auto found = path.rbegin(); found != path.rend(); ++found) {
        if (std::ranges::contains(rows, inspector_key(found->get()), &inspector_row::key)) {
            return *found;
        }
    }

    return path.empty() ? nullptr : path.back();
}

struct inspector_state {
    explicit inspector_state(bool shown) : open(shown) {}

    signal<bool> open;
    signal<std::vector<inspector_row>> rows{std::vector<inspector_row>{}};
    signal<std::set<std::uintptr_t>> collapsed{std::set<std::uintptr_t>{}};
    signal<std::uintptr_t> selected{0};
    signal<std::size_t> edits{0};
    signal<bool> picking{false};
    signal<std::vector<inspector_property>> properties{std::vector<inspector_property>{}};
    std::vector<inspector_row> all_rows;
    std::weak_ptr<node> selected_node;
    std::weak_ptr<node> hovered_node;
    std::weak_ptr<node> own_root;
    std::function<void(std::size_t)> scroll_to;
    bool swallow_release = false;

    void refresh() {
        auto windows = shown_windows();
        const auto own = own_root.lock();
        std::erase_if(windows, [&](const window& shown) { return element_access::node_of(shown.root()) == own; });
        all_rows = inspector_rows(windows);
        show_rows();
        const auto target = selected_node.lock();
        properties.set(target ? inspector_properties(*target) : std::vector<inspector_property>{});
    }

    void show_rows() { rows.set(visible_inspector_rows(all_rows, untracked(collapsed))); }

    void toggle(std::uintptr_t key) {
        collapsed.update([key](std::set<std::uintptr_t>& keys) {
            if (!keys.erase(key)) {
                keys.insert(key);
            }
        });
        show_rows();
    }

    void select(const std::shared_ptr<node>& target) {
        repaint(selected_node.lock());
        selected_node = target;
        selected.set(inspector_key(target.get()));
        repaint(target);
        refresh();
    }

    void reveal(const std::shared_ptr<node>& target) {
        select(target);
        const auto found = std::ranges::find(all_rows, inspector_key(target.get()), &inspector_row::key);

        if (found == all_rows.end()) {
            return;
        }

        auto keys = untracked(collapsed);
        std::size_t depth = found->depth;

        for (auto above = std::make_reverse_iterator(found); above != all_rows.rend(); ++above) {
            if (above->depth < depth) {
                keys.erase(above->key);
                depth = above->depth;
            }
        }

        collapsed.set(std::move(keys));
        show_rows();
        const auto& shown = untracked(rows);
        const auto index = std::ranges::find(shown, found->key, &inspector_row::key);

        if (scroll_to && index != shown.end()) {
            scroll_to(static_cast<std::size_t>(index - shown.begin()));
        }
    }

    void hover(const std::shared_ptr<node>& target) {
        if (hovered_node.lock() == target) {
            return;
        }

        repaint(hovered_node.lock());
        hovered_node = target;
        repaint(target);
    }

    void stop_picking() {
        picking.set(false);
        hover(nullptr);
    }

    void reset_edits() {
        if (const auto target = selected_node.lock()) {
            target->override_margin(std::nullopt);
            target->override_padding(std::nullopt);
            target->override_hidden(std::nullopt);
            target->override_disabled(std::nullopt);
        }

        edits.set(untracked(edits) + 1);
        refresh();
    }

    void clear() {
        stop_picking();
        repaint(selected_node.lock());
        selected_node.reset();
        selected.set(0);
        properties.set({});
    }

    static void repaint(const std::shared_ptr<node>& target) {
        if (target) {
            target->invalidate_paint();
        }
    }
};

constexpr auto inspector_refresh_interval = std::chrono::milliseconds(500);

label_style inspector_code_style() { return {.text = {.family = current_theme().monospace_family}, .overflow = text_overflow::ellipsis}; }

label_style inspector_name_style() { return {.text = {.fill = current_theme().colors.muted_text}, .min_width = 120}; }

constexpr float inspector_arrow_size = 12;
constexpr float inspector_indent = 10;

void paint_inspector_arrow(canvas& target, rect bounds, bool collapsed, color fill) {
    const point center{bounds.x + bounds.width / 2, bounds.y + bounds.height / 2};
    const float half = inspector_arrow_size * 0.3f;
    const auto shape = collapsed ? path{}
                                       .move_to({center.x - half * 0.6f, center.y - half})
                                       .line_to({center.x + half * 0.8f, center.y})
                                       .line_to({center.x - half * 0.6f, center.y + half})
                                       .close()
                                 : path{}
                                       .move_to({center.x - half, center.y - half * 0.6f})
                                       .line_to({center.x + half, center.y - half * 0.6f})
                                       .line_to({center.x, center.y + half * 0.8f})
                                       .close();
    target.fill_path(shape, fill);
}

element inspector_tree(const std::shared_ptr<inspector_state>& state) {
    const auto tree = list(
        [state] { return state->rows(); },
        [](const inspector_row& line) { return line.key; },
        [state](signal<inspector_row> line) -> element {
            const auto arrow = draw(aqr::size{inspector_arrow_size, inspector_arrow_size}, [state, line](canvas& target, rect bounds, const theme& source) {
                                   const auto& shown = line();

                                   if (shown.has_children) {
                                       paint_inspector_arrow(target, bounds, state->collapsed().contains(shown.key), source.colors.muted_text);
                                   }
                               }).on_click([state, line](const mouse_event&) { state->toggle(untracked(line).key); });
            const auto text = label([line] { return line().text; })
                                  .style(inspector_code_style)
                                  .on_click([state, line](const mouse_event&) { state->select(untracked(line).target.lock()); });
            return decorated(row(arrow, layout_item(text).stretch(1)).spacing(2))
                .style([state, line] {
                    const bool chosen = state->selected() == line().key;
                    return decoration_style{.background = chosen ? std::optional(current_theme().colors.selection) : std::nullopt};
                })
                .padding([line] { return insets{2 + inspector_indent * static_cast<float>(line().depth), 2, 8, 2}; });
        }
    );
    state->scroll_to = [tree](std::size_t index) { tree.scroll_to_index(index); };
    return tree;
}

element inspector_insets_editor(std::string name, insets current, std::function<void(insets)> apply) {
    const signal typed = inspector_insets_text(current);
    const auto field = text_input(binding<std::string>([typed] { return typed(); }, [typed, apply](std::string next) {
                           typed.set(next);

                           if (const auto parsed = parse_inspector_insets(next)) {
                               apply(*parsed);
                           } })).accessible_name(name);
    return row(label(std::move(name)).style(inspector_name_style), layout_item(field).stretch(1)).spacing(12);
}

element inspector_flag_editor(std::string name, bool current, std::function<void(bool)> apply) {
    const signal shown = current;
    return checkbox(binding<bool>([shown] { return shown(); }, [shown, apply](bool next) {
               shown.set(next);
               apply(next); })).text(std::move(name));
}

element inspector_editors(const std::shared_ptr<inspector_state>& state) {
    return dynamic([state] { return std::pair(state->selected(), state->edits()); }, [state](const std::pair<std::uintptr_t, std::size_t>&) -> element {
        const auto target = state->selected_node.lock();

        if (!target) {
            return label("Select an element in the tree, or pick one in a window.");
        }

        const std::weak_ptr<node> weak = target;
        const auto apply = [state, weak](auto change) {
            return [state, weak, change](auto value) {
                if (const auto edited = weak.lock()) {
                    change(*edited, value);
                    state->refresh();
                }
            };
        };
        return column(
                   inspector_insets_editor("margin", target->margin(), apply([](node& edited, insets value) { edited.override_margin(value); })),
                   inspector_insets_editor("padding", target->padding(), apply([](node& edited, insets value) { edited.override_padding(value); })),
                   row(inspector_flag_editor("Hidden", target->hidden(), apply([](node& edited, bool value) { edited.override_hidden(value); })),
                       inspector_flag_editor("Disabled", target->disabled(), apply([](node& edited, bool value) { edited.override_disabled(value); })),
                       button("Reset edits").on_click([state] { state->reset_edits(); }))
                       .spacing(16)
        )
            .spacing(8); });
}

element inspector_details(const std::shared_ptr<inspector_state>& state) {
    const auto properties = dynamic([state] { return state->properties(); }, [](const std::vector<inspector_property>& shown) -> element {
        std::vector<element> lines;

        for (const inspector_property& property : shown) {
            lines.emplace_back(
                row(label(property.name).style(inspector_name_style),
                    layout_item(label(property.value).style([] { return label_style{.text = {.family = current_theme().monospace_family}}; }).wrap(true))
                        .stretch(1))
                    .spacing(12)
            );
        }

        return column(std::move(lines)).spacing(4); });
    return scroll_view(column(inspector_editors(state), separator(), properties).spacing(12).padding(insets::uniform(12)));
}

element inspector_toolbar(const std::shared_ptr<inspector_state>& state) {
    const auto pick = button("Pick")
                          .style([state] {
                              const auto colors = current_theme().colors;
                              return state->picking() ? button_style{.text = {.fill = colors.on_accent}, .background = colors.accent, .hover_background = colors.accent_hover}
                                                      : button_style{};
                          })
                          .on_click([state] {
                              if (untracked(state->picking)) {
                                  state->stop_picking();
                              } else {
                                  state->picking.set(true);
                              }
                          });
    const auto hint = label("Click an element in a window to select it, or Ctrl+Shift+click at any time. Escape stops.")
                          .style([] { return label_style{.text = {.fill = current_theme().colors.muted_text}, .overflow = text_overflow::ellipsis}; });
    return row(pick, layout_item(hint).stretch(1)).spacing(12).padding(insets::uniform(8));
}

window inspector_window(const std::shared_ptr<inspector_state>& state) {
    const auto panes = split_row(inspector_tree(state), inspector_details(state)).position(420.0f);
    const auto content = column(inspector_toolbar(state), separator(), layout_item(panes).stretch(1))
                             .with_timer(inspector_refresh_interval, [state] { state->refresh(); });
    const auto shown = window(content)
                           .title("Inspector")
                           .size(aqr::size{960, 640})
                           .tag("inspector")
                           .on_closed([state] { state->clear(); });
    state->own_root = element_access::node_of(shown.root());
    state->refresh();
    return shown;
}

void paint_highlight(const node& shown, canvas& onto, float strength) {
    const float scale = onto.scale();
    const float pixel = 1 / scale;
    const auto snapped = [scale](rect area) {
        const float left = std::floor(area.x * scale) / scale;
        const float top = std::floor(area.y * scale) / scale;
        const float right = std::ceil((area.x + area.width) * scale) / scale;
        const float bottom = std::ceil((area.y + area.height) * scale) / scale;
        return rect{left, top, right - left, bottom - top};
    };
    const bool flipped = shown.right_to_left();
    const auto around = [flipped](rect area, insets space, float sign) {
        const float left = (flipped ? space.end : space.start) * sign;
        const float right = (flipped ? space.start : space.end) * sign;
        return rect{area.x - left, area.y - space.top * sign, area.width + left + right, area.height + (space.top + space.bottom) * sign};
    };
    const rect exact = shown.to_window(shown.bounds());
    const rect box = snapped(exact);
    const rect outer = snapped(around(exact, shown.margin(), 1));
    const color margin_fill = rgb(0xd4a72c).with_alpha(0.3f * strength);

    if (outer.width > box.width || outer.height > box.height) {
        const float top = box.y - outer.y;
        const float bottom = outer.y + outer.height - box.y - box.height;
        onto.fill_rounded_rect({outer.x, outer.y, outer.width, top}, 0, margin_fill);
        onto.fill_rounded_rect({outer.x, box.y + box.height, outer.width, bottom}, 0, margin_fill);
        onto.fill_rounded_rect({outer.x, box.y, box.x - outer.x, box.height}, 0, margin_fill);
        onto.fill_rounded_rect({box.x + box.width, box.y, outer.x + outer.width - box.x - box.width, box.height}, 0, margin_fill);
    }

    const rect outline{box.x - pixel, box.y - pixel, box.width + 2 * pixel, box.height + 2 * pixel};
    onto.stroke_rounded_rect(outline, 0, border_width::hairline(), rgb(0x2f6fed).with_alpha(strength));

    if (shown.padding() != insets{}) {
        onto.stroke_rounded_rect(snapped(around(exact, shown.padding(), -1)), 0, border_width::hairline(), rgb(0x1a7f37).with_alpha(strength));
    }
}

class inspector_tool final : public inspector_hook {
public:
    element root() override {
        const auto requested = detail::environment_variable("AQR_INSPECT");
        state_ = std::make_shared<inspector_state>(requested && !requested->empty() && *requested != "0");
        const auto state = state_;
        return window_when(state->open, [state] { return inspector_window(state); });
    }

    bool shortcut(const key_event& event) override {
        if (!state_) {
            return false;
        }

        if (toggle.matches(event)) {
            state_->open.set(!untracked(state_->open));
            return true;
        }

        if (untracked(state_->picking) && stop.matches(event)) {
            state_->stop_picking();
            return true;
        }

        return false;
    }

    void paint_over(const window& target, canvas& onto) override {
        if (!state_) {
            return;
        }

        const auto updates = element_access::updates(target.root());
        const auto paint = [&](const std::shared_ptr<node>& shown, float strength) {
            if (shown && updates && shown->mounted_in(*updates) && !shown->hidden()) {
                paint_highlight(*shown, onto, strength);
            }
        };
        paint(state_->selected_node.lock(), 1);
        paint(state_->hovered_node.lock(), 0.6f);
    }

    bool mouse(const window& target, const mouse_event& event) override {
        if (!state_ || !untracked(state_->open) || element_access::node_of(target.root()) == state_->own_root.lock()) {
            return false;
        }

        auto& state = *state_;
        const bool picking = untracked(state.picking);

        switch (event.type) {
        case mouse_event_type::move:
            if (picking) {
                state.hover(inspector_pick(target, event.position, state.all_rows));
            }

            return picking;
        case mouse_event_type::press:
            if (event.button == mouse_button::left && (picking || (event.modifiers.control && event.modifiers.shift))) {
                if (const auto found = inspector_pick(target, event.position, state.all_rows)) {
                    state.stop_picking();
                    state.reveal(found);
                }

                state.swallow_release = true;
                return true;
            }

            return picking;
        case mouse_event_type::release:
            return std::exchange(state.swallow_release, false) || picking;
        case mouse_event_type::leave:
        case mouse_event_type::cancel:
            state.hover(nullptr);
            return false;
        default:
            return picking;
        }
    }

private:
    static constexpr aqr::shortcut toggle{.key = key::i, .modifiers = {.shift = true, .control = true}};
    static constexpr aqr::shortcut stop{.key = key::escape};

    std::shared_ptr<inspector_state> state_;
};

}

namespace aqr {

/**
    Installs the inspector, a window that lists the elements of the application's windows and shows
    the properties of the one selected, which its window outlines. Ctrl+Shift+I opens and closes it,
    and `AQR_INSPECT=1` opens it as each run starts. Call it on the UI thread, before `aqr::run`.
*/
export void enable_inspector() {
    auto& inspector = detail::installed_inspector();

    if (!inspector) {
        inspector = std::make_shared<detail::inspector_tool>();
    }
}

}
