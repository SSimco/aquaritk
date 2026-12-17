export module aqr.widgets:selection;

import std;
import aqr.core;
import aqr.a11y;
import aqr.platform;
import aqr.text;
import aqr.gui;
import :text_selector;
import :widget;
import :widget_node;

namespace aqr {

/** Selects single-item or multiple-item selection behavior. */
export enum class selection_mode {
    single,
    multiple,
};

/** Manages index-based selection for a widget node, including keyboard and accessibility actions. */
export class item_selection {
public:
    /** Creates selection state owned by the helper and associated with a widget node. */
    explicit item_selection(widget_node& owner, selection_mode mode = selection_mode::single)
        : item_selection(owner, signal<std::vector<std::size_t>>(std::vector<std::size_t>{}), mode) {}

    /** Uses a caller-owned signal for the selected indexes. */
    item_selection(widget_node& owner, signal<std::vector<std::size_t>> selected, selection_mode mode = selection_mode::single)
        : owner_(&owner), selected_(std::move(selected)), mode_(mode) {
        detail::widget_node_access::add_effect(owner, [owner = owner_, selected = selected_] {
            selected();
            detail::widget_node_access::invalidate_paint(*owner);
            detail::widget_node_access::invalidate_accessibility(*owner);
        });
    }

    item_selection(const item_selection&) = delete;
    item_selection& operator=(const item_selection&) = delete;

    /** Returns whether the selection permits one or many items. */
    selection_mode mode() const { return mode_; }
    /** The signal of selected zero-based indexes. Keep indexes sorted when writing through it. */
    const signal<std::vector<std::size_t>>& selected() const { return selected_; }
    /** Returns whether the given index is selected. */
    bool is_selected(std::size_t index) const {
        return untracked([&] { return std::ranges::binary_search(selected_(), index); });
    }

    /** Returns the current keyboard navigation index, if any. */
    std::optional<std::size_t> current() const { return current_; }
    /** Moves the current keyboard navigation index without changing selection. */
    void set_current(std::optional<std::size_t> index) {
        detail::require(!index || *index < count_, "The current item must be one of the items.");

        if (std::exchange(current_, index) != index) {
            detail::widget_node_access::invalidate_paint(*owner_);
            detail::widget_node_access::invalidate_accessibility(*owner_);
        }
    }

    /** Returns the number of items available for selection. */
    std::size_t count() const { return count_; }
    /** Changes the item count and removes selected indexes outside the new range. */
    void set_count(std::size_t count) {
        count_ = count;

        if (current_ && *current_ >= count) {
            set_current(count > 0 ? std::optional(count - 1) : std::nullopt);
        }

        if (anchor_ && *anchor_ >= count) {
            anchor_.reset();
        }

        auto next = untracked(selected_);

        if (std::erase_if(next, [count](std::size_t index) { return index >= count; }) > 0) {
            selected_.set(std::move(next));
        }
    }

    /** Selects as a click would. Shift extends a multiple selection, and Control toggles the item. */
    void select(std::size_t index, key_modifiers held = {}) {
        detail::require(index < count_, "Only an item can be selected.");
        set_current(index);

        if (held.shift && mode_ == selection_mode::multiple) {
            select_range(index);
        } else if (held.control) {
            toggle(index);
        } else {
            select_only(index);
        }
    }

    /** Selects all items in multiple-selection mode. */
    void select_all() {
        if (mode_ == selection_mode::multiple) {
            selected_.set(std::views::iota(0uz, count_) | std::ranges::to<std::vector>());
        }
    }

    /** Clears selection and keeps the current navigation index. */
    void clear() { selected_.set({}); }

    /** Handles navigation and selection keys. `page` is the number of items moved by a page key. */
    bool on_key(const key_event& event, std::size_t page = 10) {
        if (event.type == key_event_type::release || event.modifiers.alt || event.modifiers.super || count_ == 0) {
            return false;
        }

        const auto held = event.modifiers;
        const std::size_t index = current_.value_or(0);
        const std::size_t last = count_ - 1;
        const auto move = [&](std::size_t next) {
            if (held.control && !held.shift) {
                set_current(next);
            } else {
                select(next, {.shift = held.shift});
            }

            return true;
        };
        switch (event.key) {
        case key::up:
            return current_ ? index > 0 && move(index - 1) : move(index);
        case key::down:
            return current_ ? index < last && move(index + 1) : move(index);
        case key::page_up:
            return index > 0 && move(index - std::min(index, std::max(page, 1uz)));
        case key::page_down:
            return index < last && move(std::min(index + std::max(page, 1uz), last));
        case key::home:
            return move(0);
        case key::end:
            return move(last);
        case key::space:
            if (held.control && !held.shift) {
                set_current(index);
                toggle(index);
                return true;
            }

            select(index, {.shift = held.shift});
            return true;
        case key::a:
            if (!held.control || held.shift || mode_ != selection_mode::multiple) {
                return false;
            }

            select_all();
            return true;
        default:
            return false;
        }
    }

    /** Applies an assistive technology selection request. Returns whether the request was handled. */
    bool accessibility_action(const a11y::action_request& request) {
        switch (request.action) {
        case a11y::action::select_item:
        case a11y::action::deselect_item: {
            if (request.anchor >= count_) {
                return false;
            }

            if (is_selected(request.anchor) != (request.action == a11y::action::select_item)) {
                select(request.anchor, {.control = mode_ == selection_mode::multiple || is_selected(request.anchor)});
            }

            return true;
        }
        case a11y::action::select_all_items:
            if (mode_ != selection_mode::multiple) {
                return false;
            }

            select_all();
            return true;
        case a11y::action::clear_item_selection:
            clear();
            return true;
        default:
            return false;
        }
    }

private:
    void select_only(std::size_t index) {
        anchor_ = index;
        selected_.set(std::vector{index});
    }

    void toggle(std::size_t index) {
        anchor_ = index;
        auto next = untracked(selected_);
        const auto found = std::ranges::lower_bound(next, index);

        if (found != next.end() && *found == index) {
            next.erase(found);
        } else if (mode_ == selection_mode::single) {
            next = {index};
        } else {
            next.insert(found, index);
        }

        selected_.set(std::move(next));
    }

    void select_range(std::size_t index) {
        const std::size_t from = anchor_.value_or(index);
        anchor_ = from;
        selected_.set(std::views::iota(std::min(from, index), std::max(from, index) + 1) | std::ranges::to<std::vector>());
    }

    widget_node* owner_;
    signal<std::vector<std::size_t>> selected_;
    selection_mode mode_;
    std::size_t count_ = 0;
    std::optional<std::size_t> current_;
    std::optional<std::size_t> anchor_;
};

namespace detail {

template <class Items, class Key>
concept keyed_items = requires(const Items& items, std::size_t index, const Key& key, std::function<void(std::size_t, const Key&)> visit) {
    { items.item_count() } -> std::same_as<std::size_t>;
    { items.key_at(index) } -> std::convertible_to<Key>;
    { items.index_of(key) } -> std::same_as<std::optional<std::size_t>>;
    items.for_each_key(visit);
};

export template <class Key>
struct key_selection {
    std::optional<Key> anchor;
    std::optional<Key> current;

    void bind(signal<std::optional<Key>> source) {
        single_ = std::move(source);
        multiple_.reset();
    }

    void bind(signal<std::vector<Key>> source) {
        multiple_ = std::move(source);
        single_.reset();
    }

    bool enabled() const { return single_ || multiple_; }
    bool multiple() const { return multiple_.has_value(); }
    bool contains(const Key& key) const { return selected_.contains(key); }

    void refresh() {
        std::unordered_set<Key> next;

        if (single_) {
            if (const auto& value = (*single_)()) {
                next.insert(*value);
            }
        }

        if (multiple_) {
            next.insert_range((*multiple_)());
        }

        selected_ = std::move(next);
    }

    void select_only(const Key& key) {
        anchor = key;

        if (single_) {
            single_->set(key);
        }

        if (multiple_) {
            multiple_->set(std::vector<Key>{key});
        }
    }

    void toggle(const Key& key) {
        anchor = key;

        if (single_) {
            const bool chosen = untracked([&] { return (*single_)() == key; });
            single_->set(chosen ? std::nullopt : std::optional(key));
        }

        if (multiple_) {
            auto next = untracked(*multiple_);

            if (const auto found = std::ranges::find(next, key); found != next.end()) {
                next.erase(found);
            } else {
                next.push_back(key);
            }

            multiple_->set(std::move(next));
        }
    }

    template <keyed_items<Key> Items>
    void select_range(std::size_t index, const Items& items) {
        const auto start = anchor ? items.index_of(*anchor) : std::nullopt;

        if (!start) {
            anchor = items.key_at(index);
        }

        const std::size_t from = start.value_or(index);
        std::vector<Key> keys;

        for (std::size_t item = std::min(from, index); item <= std::max(from, index); ++item) {
            keys.push_back(items.key_at(item));
        }

        multiple_->set(std::move(keys));
    }

    template <keyed_items<Key> Items>
    void choose(std::size_t index, key_modifiers held, const Items& items) {
        if (held.shift && multiple_) {
            select_range(index, items);
        } else if (held.control) {
            toggle(items.key_at(index));
        } else {
            select_only(items.key_at(index));
        }
    }

    template <keyed_items<Key> Items>
    bool select_all(const Items& items) {
        if (!multiple_) {
            return false;
        }

        std::vector<Key> keys;
        keys.reserve(items.item_count());
        items.for_each_key([&](std::size_t, const Key& key) { keys.push_back(key); });
        multiple_->set(std::move(keys));
        return true;
    }

    bool clear() {
        if (single_) {
            single_->set(std::nullopt);
        }

        if (multiple_) {
            multiple_->set(std::vector<Key>{});
        }

        return enabled();
    }

    template <keyed_items<Key> Items>
    bool set_selected(std::size_t index, bool selected, const Items& items) {
        if (!enabled() || index >= items.item_count()) {
            return false;
        }

        const Key key = items.key_at(index);

        if (contains(key) == selected) {
            return true;
        }

        if (single_) {
            single_->set(selected ? std::optional(key) : std::nullopt);
        } else {
            auto next = untracked(*multiple_);

            if (selected) {
                next.push_back(key);
            } else {
                std::erase(next, key);
            }

            multiple_->set(std::move(next));
        }

        anchor = key;
        return true;
    }

    template <keyed_items<Key> Items>
    bool accessibility_action(const a11y::action_request& request, const Items& items) {
        switch (request.action) {
        case a11y::action::select_item:
        case a11y::action::deselect_item:
            return set_selected(request.anchor, request.action == a11y::action::select_item, items);
        case a11y::action::select_all_items:
            return select_all(items);
        case a11y::action::clear_item_selection:
            return clear();
        default:
            return false;
        }
    }

    void remove(const std::function<bool(const Key&)>& gone) {
        if (single_) {
            if (const auto value = untracked(*single_); value && gone(*value)) {
                single_->set(std::nullopt);
            }
        }

        if (multiple_) {
            auto keys = untracked(*multiple_);

            if (std::erase_if(keys, gone) > 0) {
                multiple_->set(std::move(keys));
            }
        }
    }

private:
    std::optional<signal<std::optional<Key>>> single_;
    std::optional<signal<std::vector<Key>>> multiple_;
    std::unordered_set<Key> selected_;
};

}

/** A line and a UTF-8 byte offset on a grapheme boundary in that line. */
export struct text_location {
    std::size_t line = 0;
    std::size_t offset = 0;

    auto operator<=>(const text_location&) const = default;
};

/** The portion of a line covered by a selection, in UTF-8 bytes. */
export struct line_selection {
    std::size_t start = 0;
    std::size_t end = 0;
    bool through_end = false;
};

/** Manages selection and caret movement in a custom text widget. */
export class text_selection {
public:
    /** Provides the line text and the conversion between text locations and widget coordinates. */
    struct layout {
        std::function<std::size_t()> line_count;
        std::function<std::string(std::size_t)> line_text;
        std::function<text_location(point)> location_at;
        std::function<rect(text_location)> caret_bounds;
    };

    /** Creates a text selection for a node and its layout callbacks. */
    text_selection(widget_node& owner, layout source) : owner_(&owner), source_(std::move(source)), selector_(selectable()) {
        detail::require(source_.line_count && source_.line_text && source_.location_at && source_.caret_bounds, "A text selection needs every function of its layout.");
    }

    text_selection(const text_selection&) = delete;
    text_selection& operator=(const text_selection&) = delete;

    /** Returns the fixed end of the selection. */
    text_location anchor() const { return selector_.anchor(); }
    /** Returns the moving end of the selection. */
    text_location caret() const { return selector_.caret(); }
    /** Returns whether the selection has no text. */
    bool empty() const { return selector_.empty(); }
    /** Returns the selection endpoints in document order. */
    std::pair<text_location, text_location> range() const { return selector_.range(); }

    /** Returns the selected span of the specified line, if that line intersects the selection. */
    std::optional<line_selection> line_range(std::size_t line) const {
        const auto [start, end] = range();

        if (empty() || line < start.line || line > end.line) {
            return std::nullopt;
        }

        const std::size_t from = line == start.line ? start.offset : 0;
        const std::size_t to = line == end.line ? end.offset : source_.line_text(line).size();
        return line_selection{.start = from, .end = to, .through_end = line < end.line};
    }

    /** Returns the selected text. */
    std::string text() const { return selector_.text(); }

    /** Sets the anchor and caret, clamping both to valid text locations. */
    void select(text_location anchor, text_location caret) { selector_.select(clamp(anchor), {clamp(caret)}); }

    /** Selects the entire text. */
    void select_all() { selector_.select_all(); }

    /** Copies the selected text to the clipboard. */
    void copy() const { selector_.copy(); }

    /** Handles mouse input that changes the caret or selection. Returns whether the input was handled. */
    bool on_mouse(const mouse_event& event) {
        if (event.type == mouse_event_type::press && !detail::widget_node_access::contains(*owner_, event.position)) {
            return false;
        }

        return selector_.on_mouse(event);
    }

    /** Handles keyboard caret and selection commands. Returns whether the input was handled. */
    bool on_key(const key_event& event) {
        const auto action = detail::text_edit_action_for_key(event, true, false);
        return action && selector_.on_action(*action);
    }

    /** Converts a line and column to a byte offset in the flattened text, counting line breaks. */
    std::size_t flat_offset(text_location location) const {
        std::size_t offset = 0;

        for (std::size_t line = 0; line < location.line; ++line) {
            offset += source_.line_text(line).size() + 1;
        }

        return offset + location.offset;
    }

    /** Converts a flattened byte offset back to a line and byte offset. */
    text_location location_of(std::size_t offset) const {
        const std::size_t lines = source_.line_count();

        for (std::size_t line = 0; line < lines; ++line) {
            const std::size_t size = source_.line_text(line).size();

            if (offset <= size || line + 1 == lines) {
                return clamp({line, offset});
            }

            offset -= size + 1;
        }

        return {};
    }

    /**
        Returns accessibility data for every line. Large text should expose visible lines as
        accessibility parts.
    */
    a11y::text_content accessibility_text() const {
        a11y::text_content result;
        result.multi_line = true;
        const std::size_t lines = source_.line_count();

        for (std::size_t line = 0; line < lines; ++line) {
            if (line > 0) {
                result.value += '\n';
            }

            const auto text = source_.line_text(line);
            const std::size_t start = result.value.size();
            result.value += text;
            a11y::text_line placed{.start = start, .end = result.value.size(), .bounds = {}, .carets = {}};
            const text_segments segments(text);
            float x = 0;

            for (std::size_t offset = 0; offset <= text.size(); ++offset) {
                if (segments.is_boundary(offset)) {
                    const rect caret = source_.caret_bounds({line, offset});
                    x = caret.x;

                    if (offset == 0) {
                        placed.bounds = caret;
                    }

                    placed.bounds.width = std::max(placed.bounds.width, caret.x + caret.width - placed.bounds.x);
                }

                placed.carets.push_back(x);
            }

            result.lines.push_back(std::move(placed));
        }

        const text_segments segments(result.value);
        result.words = segments.words();
        result.sentences = segments.sentences();
        result.caret = flat_offset(caret());
        const auto [start, end] = range();
        result.selection_start = flat_offset(start);
        result.selection_end = flat_offset(end);
        return result;
    }

    /** Handles accessibility selection and copy actions. Returns whether the request was handled. */
    bool accessibility_action(const a11y::action_request& request) {
        switch (request.action) {
        case a11y::action::set_selection:
            select(location_of(request.anchor), location_of(request.caret));
            selector_.publish();
            return true;
        case a11y::action::copy_text: {
            const auto from = location_of(request.anchor);
            const auto to = location_of(request.caret);
            const auto start = std::min(from, to);
            const auto end = std::max(from, to);

            if (start != end) {
                detail::widget_node_access::set_clipboard_text(*owner_, text_between(start, end));
            }

            return true;
        }
        default:
            return false;
        }
    }

private:
    using place = text_place<text_location>;

    detail::selectable_text<text_location> selectable() {
        return {
            .end = [this] { return end(); },
            .next = [this](text_location from) { return from.offset < size(from.line) ? text_location{from.line, segments(from.line).next(from.offset)} : line_start(from, 1); },
            .previous = [this](text_location from) { return from.offset > 0 ? text_location{from.line, segments(from.line).previous(from.offset)} : line_end(from, -1); },
            .next_word_end = [this](text_location from) { return from.offset < size(from.line) ? text_location{from.line, segments(from.line).next_word_end(from.offset)} : line_start(from, 1); },
            .previous_word_start = [this](text_location from) { return from.offset > 0 ? text_location{from.line, segments(from.line).previous_word_start(from.offset)} : line_end(from, -1); },
            .word_at =
                [this](text_location at) {
                    const auto [start, end] = segments(at.line).word_at(at.offset);
                    return std::pair(text_location{at.line, start}, text_location{at.line, end});
                },
            .line_at = [this](text_location at) { return std::pair(text_location{at.line, 0}, text_location{at.line, size(at.line)}); },
            .text_between = [this](text_location start, text_location end) { return text_between(start, end); },
            .place_at = [this](point target) { return place{clamp(source_.location_at(target))}; },
            .line_edge = [this](place from, bool end) { return std::optional(place{{from.position.line, end ? size(from.position.line) : 0}}); },
            .caret_x = [this](place from) { return source_.caret_bounds(from.position).x; },
            .move_vertically = [this](text_edit_command command, place from, float x) { return move_vertically(command, from.position, x); },
            .changed =
                [this](bool from_keys) {
                    detail::widget_node_access::invalidate_paint(*owner_);
                    detail::widget_node_access::invalidate_accessibility(*owner_);

                    if (from_keys) {
                        detail::widget_node_access::scroll_to(*owner_, source_.caret_bounds(caret()));
                    }
                },
            .offer =
                [this](std::string text, bool primary) {
                    if (primary) {
                        detail::widget_node_access::set_primary_selection_text(*owner_, std::move(text));
                    } else {
                        detail::widget_node_access::set_clipboard_text(*owner_, std::move(text));
                    }
                },
        };
    }

    std::size_t size(std::size_t line) const { return source_.line_text(line).size(); }
    text_segments segments(std::size_t line) const { return text_segments(source_.line_text(line)); }

    text_location end() const {
        const std::size_t lines = source_.line_count();
        return lines > 0 ? text_location{lines - 1, size(lines - 1)} : text_location{};
    }

    text_location clamp(text_location location) const {
        const std::size_t lines = source_.line_count();

        if (lines == 0) {
            return {};
        }

        location.line = std::min(location.line, lines - 1);
        const auto text = source_.line_text(location.line);
        location.offset = text_segments(text).floor(std::min(location.offset, text.size()));
        return location;
    }

    text_location line_start(text_location from, int distance) const {
        const auto next = static_cast<std::ptrdiff_t>(from.line) + distance;
        return next >= 0 && std::cmp_less(next, source_.line_count()) ? text_location{static_cast<std::size_t>(next), 0} : from;
    }

    text_location line_end(text_location from, int distance) const {
        const auto start = line_start(from, distance);
        return start == from ? from : text_location{start.line, size(start.line)};
    }

    std::optional<place> move_vertically(text_edit_command command, text_location from, float x) const {
        using enum text_edit_command;

        if (command != move_up && command != move_down) {
            return std::nullopt;
        }

        const auto next = static_cast<std::ptrdiff_t>(from.line) + (command == move_up ? -1 : 1);

        if (next < 0 || std::cmp_greater_equal(next, source_.line_count())) {
            return place{{from.line, next < 0 ? 0 : size(from.line)}};
        }

        const rect target = source_.caret_bounds({static_cast<std::size_t>(next), 0});
        const auto location = clamp(source_.location_at({x, target.y + target.height / 2}));
        return place{{static_cast<std::size_t>(next), location.line == static_cast<std::size_t>(next) ? location.offset : 0}};
    }

    std::string text_between(text_location start, text_location end) const {
        std::string result;

        for (std::size_t line = start.line; line <= end.line && line < source_.line_count(); ++line) {
            const auto text = source_.line_text(line);
            const std::size_t from = line == start.line ? std::min(start.offset, text.size()) : 0;
            const std::size_t to = line == end.line ? std::min(end.offset, text.size()) : text.size();
            result.append(text, from, to - std::min(from, to));

            if (line < end.line) {
                result += '\n';
            }
        }

        return result;
    }

    widget_node* owner_;
    layout source_;
    detail::text_selector<text_location> selector_;
};

}
