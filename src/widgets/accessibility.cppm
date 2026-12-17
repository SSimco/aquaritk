export module aqr.widgets:accessibility;

import std;
import aqr.core;
import aqr.i18n;
import aqr.a11y;
import aqr.gfx;
import :widget;

namespace aqr::detail {

export using accessibility_targets = std::unordered_map<a11y::node_id, std::weak_ptr<node>>;

std::string label_text(const node& from);

std::string content_text(const node& from) {
    std::string result;
    from.for_each_child([&](const element& child) {
        const auto inner = element_access::node_of(child);

        if (!inner || inner->hidden()) {
            return;
        }

        auto text = label_text(*inner);

        if (text.empty()) {
            return;
        }

        if (!result.empty()) {
            result += ' ';
        }

        result += text;
    });
    return result;
}

std::string label_text(const node& from) {
    if (const auto& name = from.accessible_name()) {
        return *name;
    }

    a11y::node described;
    from.describe_accessibility(described);

    if (!described.name.empty()) {
        return described.name;
    }

    return content_text(from);
}

void collect_accessibility(const std::shared_ptr<node>& from, const update_state& tree, a11y::tree_update& into, accessibility_targets& targets, std::vector<a11y::node_id>& siblings) {
    if (!from || from->hidden() || from->inert()) {
        return;
    }

    a11y::node described;
    const bool included = from->describe_accessibility(described) || from->accessible_name() || from->accessible_role() ||
                          from->focus_opted_in() || from->activates() || from->accessible_announcement();
    auto& children = included ? described.children : siblings;
    const auto first_child = into.nodes.size();
    std::size_t index = 0;
    from->for_each_accessibility_child([&](const element& child) {
        auto wrapper = from->accessibility_wrapper(index++);

        if (!wrapper) {
            collect_accessibility(element_access::node_of(child), tree, into, targets, children);
            return;
        }

        collect_accessibility(element_access::node_of(child), tree, into, targets, wrapper->second.children);
        targets[wrapper->first] = from;
        children.push_back(wrapper->first);
        into.nodes.push_back(std::move(*wrapper));
    });

    if (!included) {
        return;
    }

    if (const auto& name = from->accessible_name()) {
        described.name = *name;
    }

    std::string labelled;

    for (const auto& reference : from->labelled_by()) {
        const auto label = reference.lock();

        if (!label || !label->mounted_in(tree)) {
            continue;
        }

        described.labelled_by.push_back(label->accessibility_id());
        auto text = label_text(*label);

        if (text.empty()) {
            continue;
        }

        if (!labelled.empty()) {
            labelled += ' ';
        }

        labelled += text;
    }

    if (!labelled.empty()) {
        described.name = std::move(labelled);
    }

    if (const auto& description = from->accessible_description()) {
        described.description = *description;
    }

    described.locale = from->accessible_locale().value_or(untracked([&] {
        const auto& tag = current_locale().language;
        return tag.empty() ? aqr::language() : tag;
    }));
    if (described.text && !described.locale.empty()) {
        auto language = described.locale.substr(0, described.locale.find_first_of(".@"));
        std::ranges::replace(language, '_', '-');
        described.text->default_attributes.emplace_back("language", std::move(language));
    }

    if (const auto& announcement = from->accessible_announcement()) {
        described.announcement = *announcement;
    }

    if (const auto& role = from->accessible_role()) {
        described.role = *role;
    }

    if (described.name.empty() && (from->accessible_role() || from->focus_opted_in() || from->activates())) {
        described.name = content_text(*from);
    }

    if (from->activates() && !std::ranges::contains(described.actions, a11y::action::click)) {
        described.actions.push_back(a11y::action::click);
    }

    // HTML accessibility rules use the tooltip as a fallback name or, if a name exists, as a description.
    if (const auto& tooltip = from->tooltip(); tooltip && tooltip->text && (!tooltip->enabled || untracked(tooltip->enabled))) {
        if (described.name.empty()) {
            described.name = untracked(tooltip->text);
        } else if (!from->accessible_description()) {
            described.description = untracked(tooltip->text);
        }
    }

    if (const auto& popup = from->popup(); popup && !described.expanded) {
        described.expanded = untracked([&] { return popup->open(); });
    }

    if (const auto editor = from->accessibility_editor()) {
        auto subtree = std::span(into.nodes).subspan(first_child);
        const auto found = std::ranges::find(subtree, *editor, [](const auto& child) { return child.first; });

        if (found != subtree.end()) {
            auto& field = found->second;

            if (!described.name.empty() && field.labelled_by.empty()) {
                field.name = described.name;
                field.labelled_by = described.labelled_by;
            }

            if (field.description.empty()) {
                field.description = described.description;
            }

            field.invalid_entry = field.invalid_entry || described.invalid_entry;
        }
    }

    described.focusable = from->focusable();
    described.disabled = from->disabled();
    described.bounds = from->bounds();
    const a11y::node_id id = from->accessibility_id();
    std::vector<std::pair<a11y::node_id, a11y::node>> parts;
    from->add_accessibility_parts(described, parts);
    const aqr::transform shown = from->window_transform();

    if (shown != aqr::transform{}) {
        described.bounds = detail::bounding(shown, described.bounds);

        for (auto& part : parts) {
            part.second.bounds = detail::bounding(shown, part.second.bounds);
        }
    }

    for (auto& part : parts) {
        targets[part.first] = from;
        into.nodes.push_back(std::move(part));
    }

    if (from->has_focus()) {
        into.focus = from->accessibility_focus().value_or(id);
    }

    targets[id] = from;
    into.nodes.emplace_back(id, std::move(described));
    siblings.push_back(id);
}

export std::vector<a11y::node_id> collect_accessibility(const element& root, a11y::tree_update& into, accessibility_targets& targets) {
    std::vector<a11y::node_id> top;

    if (const auto updates = element_access::updates(root)) {
        collect_accessibility(element_access::node_of(root), *updates, into, targets, top);
    }

    return top;
}

export void describe_tooltip(const node& owner, const element& content, a11y::node_id id, rect bounds, a11y::tree_update& into, std::vector<a11y::node_id>& fallback) {
    a11y::tree_update part{.nodes = {}, .root = 0, .focus = {}};
    accessibility_targets targets;
    a11y::node tip;
    tip.role = a11y::role::tool_tip;

    if (const auto& source = owner.tooltip(); source && source->text) {
        tip.name = untracked(source->text);
    } else {
        tip.children = collect_accessibility(content, part, targets);
    }

    tip.bounds = {0, 0, bounds.width, bounds.height};
    part.nodes.emplace_back(id, std::move(tip));

    for (auto& [part_id, described] : part.nodes) {
        a11y::translate(described, {bounds.x, bounds.y});
    }

    const auto holder = std::ranges::find(into.nodes, owner.accessibility_id(), [](const auto& entry) { return entry.first; });

    if (holder != into.nodes.end()) {
        holder->second.children.push_back(id);
        holder->second.described_by.push_back(id);
    } else {
        fallback.push_back(id);
    }

    std::ranges::move(part.nodes, std::back_inserter(into.nodes));
}

export bool perform_accessibility_action(const element& root, const accessibility_targets& targets, const a11y::action_request& request) {
    const auto found = targets.find(request.target);

    if (found == targets.end()) {
        return false;
    }

    const auto target = found->second.lock();
    const auto updates = element_access::updates(root);

    if (!target || !updates || !target->mounted_in(*updates) || target->disabled() || target->hidden() || target->inert()) {
        return false;
    }

    if (request.action != a11y::action::focus) {
        return target->accessibility_action(request);
    }

    if (!target->focusable()) {
        return false;
    }

    set_focus_visible(*updates, true);

    if (request.target != target->accessibility_id() && target->accessibility_action(request)) {
        scroll_into_view(root, *target);
        return target->holds_focus();
    }

    target->focus();
    scroll_into_view(root, *target);
    return target->holds_focus();
}

}
