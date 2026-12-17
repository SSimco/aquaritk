module;
#include <initializer_list>
export module aqr.a11y:tree;

import std;
import aqr.core;
import :text;

namespace aqr::a11y {

/** Identifies a node for its lifetime. Node IDs are not reused. */
export using node_id = std::uint64_t;

/** Allocates a new ID for an accessible node. */
export node_id new_node_id() {
    static std::atomic<node_id> next{1};
    return next.fetch_add(1, std::memory_order_relaxed);
}

/** The semantic role exposed to assistive technology. */
export enum class role {
    application,
    window,
    dialog,
    group,
    label,
    button,
    checkbox,
    radio_button,
    radio_group,
    toggle_switch,
    slider,
    progress_bar,
    separator,
    text_box,
    menu_bar,
    menu,
    menu_item,
    check_menu_item,
    radio_menu_item,
    combo_box,
    list_box,
    option,
    list,
    list_item,
    table,
    row,
    cell,
    column_header,
    tool_tip,
    spin_button,
    tab_list,
    tab,
    tab_panel,
    document,
    heading,
    link,
    calendar,
};

/** The direction of a column's current sort. */
export enum class sort_order {
    ascending,
    descending,
};

/** The number of data rows and columns in a table. */
export struct table_shape {
    /** Rows of cells, without the row of headers. Rows out of view count too. */
    std::size_t rows = 0;
    std::size_t columns = 0;
};

/** Marks a container whose items, its child rows or list items, can be selected. */
export struct selection_shape {
    bool multiple = false;
};

/** The state of a control that can be checked, unchecked, or partially checked. */
export enum class checked_state {
    unchecked,
    checked,
    mixed,
};

/** A numeric control's current value, limits, and increment. */
export struct range_value {
    double current = 0;
    double min = 0;
    double max = 0;
    /** The smallest change, or 0 for any. */
    double step = 0;

    bool operator==(const range_value&) const = default;
};

/** The axis of a control that acts horizontally or vertically. */
export enum class orientation {
    horizontal,
    vertical,
};

/** An operation assistive technology can request on an accessible node. */
export enum class action {
    click,
    focus,
    set_value,
    set_selection,
    replace_text,
    copy_text,
    cut_text,
    paste_text,
    /** The request anchor is the item's position minus one. */
    select_item,
    deselect_item,
    select_all_items,
    clear_item_selection,
};

/** An action and its arguments, addressed to a node by ID. */
export struct action_request {
    node_id target = 0;
    a11y::action action = action::click;
    double value = 0;
    /** For set_selection and the text actions, as byte offsets in the node's text. */
    std::size_t anchor = 0;
    std::size_t caret = 0;
    std::string text{};
};

/**
    An accessible tree that another process serves, such as a web engine's. On Linux, the bus name
    and object path of its root on the AT-SPI bus.
*/
export struct embedded_tree {
    std::string bus_name;
    std::string path;

    bool operator==(const embedded_tree&) const = default;
};

/** A hyperlink within the text of its parent node. */
export struct hyperlink_range {
    /** UTF-8 byte offsets in the parent's text. */
    std::size_t start = 0;
    std::size_t end = 0;
    std::string uri;
};

/** The semantics, geometry, and actions of one accessible object. */
export struct node {
    a11y::role role = role::group;
    std::string name{};
    std::string description{};
    std::optional<checked_state> checked{};
    std::optional<range_value> value{};
    std::string value_text{};
    std::optional<a11y::orientation> orientation{};
    bool focusable = false;
    bool disabled = false;
    bool read_only = false;
    bool active = false;
    bool modal = false;
    /** In the coordinates of the window that holds the node. */
    rect bounds{};
    std::vector<action> actions{};
    std::vector<node_id> children{};
    /** Ignore label nodes outside the tree. */
    std::vector<node_id> labelled_by{};
    std::vector<node_id> described_by{};
    std::optional<text_content> text{};
    std::optional<bool> expanded{};
    std::optional<bool> selected{};
    /** Keys act on this descendant while focus stays on the owner or its controlling field. */
    std::optional<node_id> active_descendant{};
    std::string shortcut{};
    /** List items and rows use positions from 1. The total includes items outside the viewport. */
    std::optional<std::size_t> position{};
    std::optional<std::size_t> set_size{};
    std::optional<table_shape> table{};
    std::optional<selection_shape> selection{};
    /** For cells and column headers, from 0. A cell's row is its row's position. */
    std::optional<std::size_t> column{};
    std::optional<a11y::sort_order> sort{};
    bool password = false;
    /** Shown after the children, as the node's last child. */
    std::optional<embedded_tree> embedded{};
    std::string locale{};
    std::string announcement{};
    bool invalid_entry = false;
    std::optional<hyperlink_range> hyperlink{};
};

/** A boolean accessibility state that a node can report. */
export enum class state {
    focused,
    focusable,
    disabled,
    checked,
    mixed,
    active,
    modal,
    expanded,
    selected,
    read_only,
    /** Only tooltips need an explicit showing event because all nodes in the tree are visible. */
    showing,
    invalid_entry,
};

/** Omitted nodes keep their state. Nodes unreachable from the root are removed. */
export struct tree_update {
    std::vector<std::pair<node_id, node>> nodes{};
    node_id root = 0;
    std::optional<node_id> focus{};
};

/**
    index refers to the parent after an addition and before a removal. Only the topmost changed
    subtree appears.
*/
export struct child_change {
    node_id parent = 0;
    node_id child = 0;
    std::size_t index = 0;
    bool added = true;
};

/** A node property that can change and be reported to assistive technology. */
export enum class property {
    role,
    name,
    description,
    value,
    bounds,
    caret,
    selection,
    active_descendant,
    sort,
    text_attributes,
    password,
    locale,
    announcement,
};

/** Identifies an updated property on a node. */
export struct property_change {
    node_id target = 0;
    a11y::property property = property::name;
};

/** Reports whether a node's state has turned on or off. */
export struct state_change {
    node_id target = 0;
    a11y::state state = state::focused;
    bool on = false;
};

/** start uses bytes and refers to the same offset before and after the change. */
export struct text_change {
    node_id target = 0;
    std::size_t start = 0;
    std::string removed;
    std::string inserted;
};

/** One event emitted by a change to the accessible tree. */
export using tree_event = std::variant<child_change, property_change, state_change, text_change>;

/** The current accessible tree. Apply updates to track nodes and receive change events. */
export class tree {
public:
    /**
        Applies a tree update and returns the changes it produces. The root and all children must exist after the update.
    */
    std::vector<tree_event> apply(tree_update update);

    /** Returns true when the tree has no accessible nodes. */
    bool empty() const { return nodes_.empty(); }
    /** Returns the root's ID, or zero for an empty tree. */
    node_id root() const { return root_; }
    /** Returns the focused node's ID when the tree has focus. */
    std::optional<node_id> focus() const { return focus_; }

    /** Looks up a node by ID. Returns null when it is absent. */
    const node* find(node_id id) const {
        const auto found = nodes_.find(id);
        return found == nodes_.end() ? nullptr : &found->second.value;
    }

    /** Returns the parent of an existing non-root node. */
    std::optional<node_id> parent(node_id id) const {
        const auto found = nodes_.find(id);
        return found == nodes_.end() ? std::nullopt : found->second.parent;
    }

    /** Returns the zero-based index among a node's siblings, or zero if it has no parent. */
    std::size_t index_in_parent(node_id id) const;

    /** Returns the node's labels that exist in the tree. */
    std::vector<node_id> labelled_by(node_id id) const;

    /** Returns the nodes that provide descriptions for the given ID. */
    std::vector<node_id> described_by(node_id id) const;
    /** Returns the IDs of nodes which the given node describes, in ascending ID order. */
    std::vector<node_id> descriptions_for(node_id id) const;

    /** Returns the IDs of nodes which the given node labels, in ascending ID order. */
    std::vector<node_id> labels_for(node_id id) const;

    /** Returns the roots of embedded trees paired with the IDs of their host nodes. */
    std::vector<std::pair<node_id, embedded_tree>> embedded_trees() const;

    /** Returns whether a node has the state, including focus held by the tree. */
    bool has_state(node_id id, state which) const;

    /** Returns the nearest ancestor whose role is a table. */
    std::optional<node_id> table_of(node_id id) const;

    /** Rows and columns start at 0. Row 0 follows the headers. */
    std::optional<std::pair<std::size_t, std::size_t>> cell_position(node_id id) const;

    /** Looks up a data cell by zero-based row and column. Only materialized cells can be found. */
    std::optional<node_id> cell_at(node_id table, std::size_t row, std::size_t column) const;

    /** Looks up the header node for a zero-based column, if present. */
    std::optional<node_id> column_header(node_id table, std::size_t column) const;

    /** Returns the zero-based positions of selected data rows in ascending order. */
    std::vector<std::size_t> selected_rows(node_id table) const;

    /** Returns a text outline of the tree for inspection. */
    std::string describe() const;

private:
    struct entry {
        node value;
        std::optional<node_id> parent;
    };

    void remove_subtree(node_id id);
    void describe(node_id id, std::string& into) const;

    std::unordered_map<node_id, entry> nodes_;
    node_id root_ = 0;
    std::optional<node_id> focus_;
};

/** Shifts the node and its text geometry by `offset`. */
export void translate(node& target, point offset) {
    target.bounds.x += offset.x;
    target.bounds.y += offset.y;

    if (target.text) {
        translate(*target.text, offset);
    }
}

/** Returns the lowercase name used to describe a role. */
export std::string_view role_name(role value) {
    switch (value) {
    case role::application:
        return "application";
    case role::window:
        return "window";
    case role::dialog:
        return "dialog";
    case role::group:
        return "group";
    case role::label:
        return "label";
    case role::button:
        return "button";
    case role::checkbox:
        return "checkbox";
    case role::radio_button:
        return "radio_button";
    case role::radio_group:
        return "radio_group";
    case role::toggle_switch:
        return "toggle_switch";
    case role::slider:
        return "slider";
    case role::progress_bar:
        return "progress_bar";
    case role::separator:
        return "separator";
    case role::text_box:
        return "text_box";
    case role::menu_bar:
        return "menu_bar";
    case role::menu:
        return "menu";
    case role::menu_item:
        return "menu_item";
    case role::check_menu_item:
        return "check_menu_item";
    case role::radio_menu_item:
        return "radio_menu_item";
    case role::combo_box:
        return "combo_box";
    case role::list_box:
        return "list_box";
    case role::option:
        return "option";
    case role::list:
        return "list";
    case role::list_item:
        return "list_item";
    case role::table:
        return "table";
    case role::row:
        return "row";
    case role::cell:
        return "cell";
    case role::column_header:
        return "column_header";
    case role::tool_tip:
        return "tool_tip";
    case role::spin_button:
        return "spin_button";
    case role::tab_list:
        return "tab_list";
    case role::tab:
        return "tab";
    case role::tab_panel:
        return "tab_panel";
    case role::document:
        return "document";
    case role::heading:
        return "heading";
    case role::link:
        return "link";
    case role::calendar:
        return "calendar";
    }
    return "unknown";
}

/** Tests a node's own properties for the given state. Use `tree::has_state()` to include focus. */
export bool has_own_state(const node& target, state which) {
    switch (which) {
    case state::focused:
        return false;
    case state::focusable:
        return target.focusable && !target.disabled;
    case state::disabled:
        return target.disabled;
    case state::checked:
        return target.checked == checked_state::checked;
    case state::mixed:
        return target.checked == checked_state::mixed;
    case state::active:
        return target.active;
    case state::modal:
        return target.modal;
    case state::expanded:
        return target.expanded == true;
    case state::selected:
        return target.selected == true;
    case state::read_only:
        return target.read_only;
    case state::invalid_entry:
        return target.invalid_entry;
    case state::showing:
        return true;
    }
    return false;
}

std::optional<text_change> difference(node_id id, std::string_view before, std::string_view after) {
    if (before == after) {
        return std::nullopt;
    }

    std::size_t start = 0;
    while (start < before.size() && start < after.size() && before[start] == after[start]) {
        ++start;
    }
    start = std::min(character_start(before, start), character_start(after, start));
    std::size_t shared_end = 0;
    while (shared_end < before.size() - start && shared_end < after.size() - start &&
           before[before.size() - 1 - shared_end] == after[after.size() - 1 - shared_end]) {
        ++shared_end;
    }
    while (shared_end > 0 && (character_start(before, before.size() - shared_end) != before.size() - shared_end ||
                              character_start(after, after.size() - shared_end) != after.size() - shared_end)) {
        --shared_end;
    }
    return text_change{
        .target = id,
        .start = start,
        .removed = std::string(before.substr(start, before.size() - shared_end - start)),
        .inserted = std::string(after.substr(start, after.size() - shared_end - start)),
    };
}

void add_text_events(node_id id, const std::optional<text_content>& before, const std::optional<text_content>& after, std::vector<tree_event>& events) {
    if (!before && !after) {
        return;
    }

    static const text_content empty;
    const text_content& old = before ? *before : empty;
    const text_content& now = after ? *after : empty;

    if (auto change = difference(id, old.value, now.value)) {
        events.push_back(std::move(*change));
    }

    if (now.caret != old.caret) {
        events.push_back(property_change{id, property::caret});
    }

    const bool selected = now.selection_start != now.selection_end || old.selection_start != old.selection_end;

    if (selected && (now.selection_start != old.selection_start || now.selection_end != old.selection_end)) {
        events.push_back(property_change{id, property::selection});
    }

    if (now.attribute_runs != old.attribute_runs || now.default_attributes != old.default_attributes) {
        events.push_back(property_change{id, property::text_attributes});
    }
}

std::vector<tree_event> tree::apply(tree_update update) {
    std::vector<tree_event> events;
    std::vector<node_id> appeared;
    std::vector<std::pair<node_id, std::optional<node>>> changed;

    for (auto& [id, value] : update.nodes) {
        auto found = nodes_.find(id);

        if (found == nodes_.end()) {
            if (value.role == role::tool_tip) {
                appeared.push_back(id);
            }

            nodes_.emplace(id, entry{.value = std::move(value), .parent = std::nullopt});
            changed.emplace_back(id, std::nullopt);
        } else {
            changed.emplace_back(id, std::exchange(found->second.value, std::move(value)));
        }
    }

    for (const auto& [id, old] : changed) {
        if (!old) {
            continue;
        }

        const auto& children = nodes_.at(id).value.children;

        for (std::size_t index = old->children.size(); index-- > 0;) {
            const node_id child = old->children[index];

            if (std::ranges::contains(children, child)) {
                continue;
            }

            events.push_back(child_change{.parent = id, .child = child, .index = index, .added = false});

            if (const auto found = nodes_.find(child); found != nodes_.end() && found->second.parent == id) {
                found->second.parent.reset();
            }
        }
    }

    for (const auto& [id, old] : changed) {
        const auto& children = nodes_.at(id).value.children;

        for (std::size_t index = 0; index < children.size(); ++index) {
            const node_id child = children[index];
            const auto found = nodes_.find(child);
            detail::require(found != nodes_.end(), "An accessibility node's children must be in the tree.");
            found->second.parent = id;

            if (old && !std::ranges::contains(old->children, child)) {
                events.push_back(child_change{.parent = id, .child = child, .index = index, .added = true});
            }
        }
    }

    if (update.root != root_ && root_ != 0 && nodes_.contains(root_)) {
        nodes_.at(root_).parent.reset();
    }

    root_ = update.root;
    detail::require(nodes_.contains(root_), "An accessibility tree's root must be in the tree.");
    nodes_.at(root_).parent.reset();

    std::vector<node_id> orphans;

    for (const auto& [id, value] : nodes_) {
        if (id != root_ && !value.parent) {
            orphans.push_back(id);
        }
    }

    for (const node_id id : orphans) {
        remove_subtree(id);
    }

    for (const auto& [id, old] : changed) {
        const auto found = nodes_.find(id);

        if (!old || found == nodes_.end()) {
            continue;
        }

        const node& now = found->second.value;

        if (now.role != old->role) {
            events.push_back(property_change{id, property::role});
        }

        if (now.password != old->password) {
            events.push_back(property_change{id, property::password});
        }

        if (now.name != old->name) {
            events.push_back(property_change{id, property::name});
        }

        if (now.description != old->description) {
            events.push_back(property_change{id, property::description});
        }

        if (now.value != old->value || now.value_text != old->value_text) {
            events.push_back(property_change{id, property::value});
        }

        if (now.locale != old->locale) {
            events.push_back(property_change{id, property::locale});
        }

        if (!now.announcement.empty() && now.announcement != old->announcement) {
            events.push_back(property_change{id, property::announcement});
        }

        add_text_events(id, old->text, now.text, events);

        if (now.active_descendant != old->active_descendant) {
            events.push_back(property_change{id, property::active_descendant});
        }

        if (now.sort != old->sort) {
            events.push_back(property_change{id, property::sort});
        }

        if (now.bounds.x != old->bounds.x || now.bounds.y != old->bounds.y || now.bounds.width != old->bounds.width ||
            now.bounds.height != old->bounds.height) {
            events.push_back(property_change{id, property::bounds});
        }

        constexpr std::array states{
            state::focusable,
            state::disabled,
            state::checked,
            state::mixed,
            state::active,
            state::modal,
            state::expanded,
            state::selected,
            state::read_only,
            state::invalid_entry,
        };

        for (const state which : states) {
            const bool on = has_own_state(now, which);

            if (on != has_own_state(*old, which)) {
                events.push_back(state_change{id, which, on});
            }
        }
    }

    for (const node_id id : appeared) {
        if (nodes_.contains(id)) {
            events.push_back(state_change{id, state::showing, true});
        }
    }

    const auto next_focus = update.focus && nodes_.contains(*update.focus) ? update.focus : std::nullopt;

    if (next_focus != focus_) {
        if (focus_ && nodes_.contains(*focus_)) {
            events.push_back(state_change{*focus_, state::focused, false});
        }

        if (next_focus) {
            events.push_back(state_change{*next_focus, state::focused, true});
        }

        focus_ = next_focus;
    }

    return events;
}

void tree::remove_subtree(node_id id) {
    const auto found = nodes_.find(id);

    if (found == nodes_.end()) {
        return;
    }

    const auto children = std::move(found->second.value.children);
    nodes_.erase(found);

    for (const node_id child : children) {
        if (const auto inner = nodes_.find(child); inner != nodes_.end() && (!inner->second.parent || inner->second.parent == id)) {
            remove_subtree(child);
        }
    }
}

std::size_t tree::index_in_parent(node_id id) const {
    const auto parent_id = parent(id);

    if (!parent_id) {
        return 0;
    }

    const auto& siblings = nodes_.at(*parent_id).value.children;
    return static_cast<std::size_t>(std::ranges::find(siblings, id) - siblings.begin());
}

std::vector<node_id> tree::labelled_by(node_id id) const {
    const node* target = find(id);

    if (!target) {
        return {};
    }

    std::vector<node_id> result;

    for (const node_id label : target->labelled_by) {
        if (nodes_.contains(label)) {
            result.push_back(label);
        }
    }

    return result;
}

std::vector<node_id> tree::described_by(node_id id) const {
    const node* target = find(id);

    if (!target) {
        return {};
    }

    std::vector<node_id> result;

    for (const node_id description : target->described_by) {
        if (nodes_.contains(description)) {
            result.push_back(description);
        }
    }

    return result;
}

std::vector<node_id> tree::descriptions_for(node_id id) const {
    std::vector<node_id> result;

    if (!nodes_.contains(id)) {
        return result;
    }

    for (const auto& [other, value] : nodes_) {
        if (std::ranges::contains(value.value.described_by, id)) {
            result.push_back(other);
        }
    }

    std::ranges::sort(result);
    return result;
}

std::vector<std::pair<node_id, embedded_tree>> tree::embedded_trees() const {
    std::vector<std::pair<node_id, embedded_tree>> found;

    for (const auto& [id, value] : nodes_) {
        if (value.value.embedded) {
            found.emplace_back(id, *value.value.embedded);
        }
    }

    return found;
}

std::vector<node_id> tree::labels_for(node_id id) const {
    std::vector<node_id> result;

    if (!nodes_.contains(id)) {
        return result;
    }

    for (const auto& [other, value] : nodes_) {
        if (std::ranges::contains(value.value.labelled_by, id)) {
            result.push_back(other);
        }
    }

    std::ranges::sort(result);
    return result;
}

std::optional<node_id> tree::table_of(node_id id) const {
    for (auto current = parent(id); current; current = parent(*current)) {
        if (find(*current)->role == role::table) {
            return current;
        }
    }

    return std::nullopt;
}

std::optional<std::pair<std::size_t, std::size_t>> tree::cell_position(node_id id) const {
    const node* cell = find(id);
    const auto row_id = parent(id);

    if (!cell || cell->role != role::cell || !cell->column || !row_id) {
        return std::nullopt;
    }

    const node& row = *find(*row_id);

    if (!row.position || *row.position == 0) {
        return std::nullopt;
    }

    return std::pair{*row.position - 1, *cell->column};
}

template <class Function>
void for_each_row(const tree& from, node_id id, Function visit) {
    for (const node_id child : from.find(id)->children) {
        if (from.find(child)->role == role::row) {
            visit(child, *from.find(child));
        } else if (from.find(child)->role != role::table) {
            for_each_row(from, child, visit);
        }
    }
}

std::optional<node_id> tree::cell_at(node_id table, std::size_t row, std::size_t column) const {
    if (!find(table)) {
        return std::nullopt;
    }

    std::optional<node_id> found;
    for_each_row(*this, table, [&](node_id, const node& shown) {
        if (found || shown.position != row + 1) {
            return;
        }

        for (const node_id cell : shown.children) {
            if (find(cell)->role == role::cell && find(cell)->column == column) {
                found = cell;
            }
        }
    });
    return found;
}

std::optional<node_id> tree::column_header(node_id table, std::size_t column) const {
    if (!find(table)) {
        return std::nullopt;
    }

    std::optional<node_id> found;
    for_each_row(*this, table, [&](node_id, const node& shown) {
        for (const node_id header : shown.children) {
            if (!found && find(header)->role == role::column_header && find(header)->column == column) {
                found = header;
            }
        }
    });
    return found;
}

std::vector<std::size_t> tree::selected_rows(node_id table) const {
    std::vector<std::size_t> result;

    if (!find(table)) {
        return result;
    }

    for_each_row(*this, table, [&](node_id, const node& shown) {
        if (shown.selected == true && shown.position) {
            result.push_back(*shown.position - 1);
        }
    });
    std::ranges::sort(result);
    return result;
}

bool tree::has_state(node_id id, state which) const {
    const node* target = find(id);

    if (!target) {
        return false;
    }

    if (which == state::focused) {
        return focus_ == id;
    }

    return has_own_state(*target, which);
}

std::string tree::describe() const {
    std::string result;

    if (nodes_.contains(root_)) {
        describe(root_, result);
    }

    return result;
}

void tree::describe(node_id id, std::string& into) const {
    const node& target = nodes_.at(id).value;
    into += role_name(target.role);
    std::vector<std::string> parts;

    if (!target.name.empty()) {
        parts.push_back(std::format("{:?}", target.name));
    }

    if (!target.description.empty()) {
        parts.push_back(std::format("description {:?}", target.description));
    }

    if (target.value) {
        parts.push_back(std::format("{} in {}..{}", target.value->current, target.value->min, target.value->max));
    }

    if (target.text && !(target.role == role::label && target.text->value == target.name)) {
        parts.push_back(std::format("text {:?}", target.text->value));
    }

    if (!target.value_text.empty()) {
        parts.push_back(std::format("value {:?}", target.value_text));
    }

    if (target.expanded) {
        parts.emplace_back(*target.expanded ? "expanded" : "collapsed");
    }

    if (target.selected == true) {
        parts.emplace_back("selected");
    }

    if (!target.shortcut.empty()) {
        parts.push_back(std::format("shortcut {:?}", target.shortcut));
    }

    if (target.position && target.set_size) {
        parts.push_back(std::format("{} of {}", *target.position, *target.set_size));
    }

    if (target.table) {
        parts.push_back(std::format("{} by {}", target.table->rows, target.table->columns));
    }

    if (target.column) {
        parts.push_back(std::format("column {}", *target.column));
    }

    if (target.sort) {
        parts.emplace_back(*target.sort == sort_order::ascending ? "ascending" : "descending");
    }

    if (target.embedded) {
        parts.push_back(std::format("embeds {} {}", target.embedded->bus_name, target.embedded->path));
    }

    for (const auto& [which, word] : {std::pair{state::checked, "checked"}, {state::mixed, "mixed"}, {state::disabled, "disabled"}, {state::read_only, "read only"}, {state::active, "active"}, {state::modal, "modal"}, {state::focused, "focused"}}) {
        if (has_state(id, which)) {
            parts.emplace_back(word);
        }
    }

    if (!parts.empty()) {
        into += '(';

        for (std::size_t index = 0; index < parts.size(); ++index) {
            if (index > 0) {
                into += ", ";
            }

            into += parts[index];
        }

        into += ')';
    }

    if (target.children.empty()) {
        return;
    }

    into += '[';

    for (std::size_t index = 0; index < target.children.size(); ++index) {
        if (index > 0) {
            into += ", ";
        }

        describe(target.children[index], into);
    }

    into += ']';
}

}
