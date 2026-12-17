export module aqr.widgets:text_editor;

import std;
import aqr.core;
import aqr.a11y;
import aqr.gfx;
import aqr.platform;
import aqr.text;
import aqr.gui;
import :source;
import :theme;
import :widget;
import :widget_node;
import :text_selector;
import :rich_text;

namespace aqr {

/** Document ranges use UTF-8 byte offsets. Editor operations clamp them to grapheme boundaries. */
export struct text_client_range {
    std::size_t start = 0;
    std::size_t end = 0;
};

/** The anchor and caret byte offsets of a document selection. */
export struct text_client_selection {
    std::size_t anchor = 0;
    std::size_t caret = 0;
};

export template <class Derived, class Style>
class text_editor_widget;

/**
    A text editor: a widget that edits a string, with selection, undo, input methods, the clipboard,
    the platform's edit menu and accessibility. A derived editor lays out and paints the text, and
    overrides the pure virtual functions that map between offsets and positions. Offsets are UTF-8
    byte offsets into `text()`. `Style` has a `padding`, an `undo_group_interval` and an `undo_limit`.
*/
export template <class Style>
class text_editor_node : public styled_widget_node<Style> {
public:
    /** Returns the committed text of the editor. */
    const std::string& text() const { return value; }

    /** Returns the caret's UTF-8 byte offset in the document. */
    std::size_t caret() const { return selector_.caret(); }
    /** Returns the anchor's UTF-8 byte offset in the document. */
    std::size_t anchor() const { return selector_.anchor(); }
    /** Returns the selection's byte offsets in document order. */
    std::pair<std::size_t, std::size_t> selection() const { return selector_.range(); }
    /** Returns the anchor and caret in their original order. */
    text_client_selection selected_text() const { return {anchor(), caret()}; }

    /** Reads the text in a byte range, clamping the range to valid grapheme boundaries. */
    std::string read_text(text_client_range range) const {
        range = clamp_text_range(range);
        return value.substr(range.start, range.end - range.start);
    }

    /** Sets the selection using document byte offsets, clamped to grapheme boundaries. */
    void select_text(text_client_selection selection) {
        selector_.select(segments().floor(std::min(selection.anchor, value.size())), {segments().floor(std::min(selection.caret, value.size()))});
    }

    /** Replaces the range with the text that `accepted_text` keeps, as one undo step. */
    void replace_text(text_client_range range, std::string_view text) { edit_text(range, text, edit_kind::other); }

    /** Performs the requested edit command. Returns whether the editor used it. */
    bool execute_edit_command(text_edit_action action, std::string_view text = {}) {
        using enum text_edit_command;
        const auto [start, end] = selection();
        const bool selected = start != end;
        const std::size_t caret = this->caret();
        switch (action.command) {
        case delete_backward:
        case delete_word_backward:
            if (selected) {
                replace(start, end, {});
            } else if (caret > 0 && action.command == delete_word_backward) {
                replace(password ? 0uz : segments().previous_word_start(caret), caret, {});
            } else if (caret > 0) {
                replace(segments().previous(caret), caret, {}, edit_kind::deleting_backward);
            }

            return true;
        case delete_forward:
        case delete_word_forward:
        case cut_or_delete_forward:
            if (password && action.command == cut_or_delete_forward) {
                return true;
            }

            if (action.command == cut_or_delete_forward && selected && !read_only) {
                this->copy();
            }

            if (selected) {
                replace(start, end, {});
            } else if (caret < value.size() && action.command == delete_word_forward) {
                replace(caret, password ? value.size() : segments().next_word_end(caret), {});
            } else if (caret < value.size()) {
                replace(caret, segments().next(caret), {}, edit_kind::deleting_forward);
            }

            return true;
        case cut:
            if (password || read_only) {
                return true;
            }

            this->copy();

            if (selected) {
                replace(start, end, {});
            }

            return true;
        case paste:
            this->paste();
            return true;
        case undo:
            this->undo();
            return true;
        case redo:
            this->redo();
            return true;
        case submit: {
            const auto handler = on_submit_;

            if (handler && *handler) {
                aqr::detail::invoke_callback(*handler, value);
                return true;
            }

            return !multi_line();
        }
        case insert_text:
            edit_text({start, end}, text, edit_kind::typing);
            return true;
        case insert_line_break:
            edit_text({start, end}, "\n", edit_kind::typing);
            return true;
        case insert_tab:
            edit_text({start, end}, "\t", edit_kind::typing);
            return true;
        default:
            return selector_.on_action(action);
        }
    }

    /** Returns whether the undo history has an entry. */
    bool can_undo() const { return !undo_stack_.empty(); }
    /** Returns whether the redo history has an entry. */
    bool can_redo() const { return !redo_stack_.empty(); }

    /** Restores the previous edit if the editor permits undo. */
    void undo() {
        if (!password && !this->disabled() && !read_only) {
            restore(undo_stack_, redo_stack_);
        }
    }

    /** Reapplies the last undone edit if the editor permits redo. */
    void redo() {
        if (!password && !this->disabled() && !read_only) {
            restore(redo_stack_, undo_stack_);
        }
    }

    /** Copies the selection to the clipboard. */
    void copy() const { selector_.copy(); }

    /** Pastes from the clipboard, or the primary selection when `primary` is true. */
    void paste(bool primary = false) {
        if (read_only) {
            return;
        }

        auto take = [this](std::string text) {
            if (!this->mounted() || text.empty()) {
                return;
            }

            const auto [start, end] = selection();
            paste_text({start, end}, text);
        };

        if (primary) {
            this->request_primary_selection_text(std::move(take));
        } else {
            this->request_clipboard_text(std::move(take));
        }
    }

    /** Focuses the editor now, or when it mounts. */
    void take_focus() {
        if (this->mounted()) {
            focus();
        } else {
            focus_on_mount_ = true;
        }
    }

    /** Maps a logical widget position to a document byte offset and caret affinity. */
    virtual text_position position_at(point target) const = 0;
    /** Returns the caret rectangle in logical widget coordinates. */
    virtual rect caret_rect() const = 0;

protected:
    /** The styled node base that supplies layout, paint, and theme access. */
    using base = styled_widget_node<Style>;
    using base::content_bounds;
    using base::contains;
    using base::disabled;
    using base::focus;
    using base::has_focus;
    using base::invalidate_layout;
    using base::invalidate_paint;
    using base::layout_direction;
    using base::mounted;
    /** Exposes the resolved style to derived editors. */
    using base::style;
    using base::uses_tab;

    /** Creates an editor for the supplied text binding, with optional password behavior. */
    explicit text_editor_node(aqr::binding<std::string> source, bool password = false) : source(std::move(source)), password(password) {}

    aqr::binding<std::string> source;
    std::string value;
    const bool password;
    bool revealed = false;
    std::string placeholder_text;
    float scale = 1;
    bool read_only = false;
    node_property<text_direction, invalidation::layout> direction{text_direction::automatic};
    bool focused = false;
    std::vector<styled_range> styles;

    /** Returns the document's grapheme, word, and sentence boundaries. */
    const text_segments& segments() const {
        if (!segments_) {
            segments_.emplace(value);
        }

        return *segments_;
    }

    /** Clamps a byte offset to the preceding grapheme boundary or the text end. */
    std::size_t boundary_at_or_before(std::size_t offset) const {
        if (offset == 0 || offset >= value.size()) {
            return std::min(offset, value.size());
        }

        return segments().floor(offset);
    }

    /** The input method's uncommitted text, shown at the caret. */
    const std::string& preedit() const { return preedit_; }
    /** Returns whether the caret uses the preceding character's trailing edge. */
    bool upstream() const { return selector_.upstream(); }
    /** Returns whether the caret should currently be painted. */
    bool caret_shown() const { return blink_.shown(); }
    /** Returns whether the pointer is dragging a text selection. */
    bool selecting() const { return selector_.dragging(); }

    /** Updates the shaped text for display. */
    virtual void reshape() = 0;
    /** Scrolls the editor as needed to keep the caret visible. */
    virtual void keep_caret_visible() = 0;
    /** Filters or normalizes input before it is inserted. */
    virtual std::string accepted_text(std::string_view text) const = 0;
    /** Returns the laid-out lines and caret positions for assistive technology. */
    virtual std::vector<a11y::text_line> accessibility_lines() const = 0;
    /** Returns whether the editor supports multiple lines. */
    virtual bool multi_line() const = 0;

    /** Runs when the shown text changes while the editor is mounted. Layout shapes the text before then. */
    virtual void text_changed() {
        reshape();
        keep_caret_visible();
    }

    /** Refreshes the displayed text if the editor is mounted. */
    void refresh_text() {
        if (mounted()) {
            text_changed();
        }
    }

    /** Returns the byte range of the line containing the specified offset. The default covers the whole text. */
    virtual std::pair<std::size_t, std::size_t> line_range(std::size_t) const { return {0, value.size()}; }

    /** Finds the start or end of the current line for line navigation. */
    virtual std::optional<text_place<std::size_t>> line_edge(text_place<std::size_t>, bool end) const {
        return text_place<std::size_t>{end ? value.size() : 0};
    }

    /** Returns the horizontal caret coordinate preserved when moving between lines. */
    virtual float vertical_x(text_place<std::size_t>) const { return 0; }
    /** Finds the next vertical caret position at the requested horizontal coordinate. */
    virtual std::optional<text_place<std::size_t>> vertical_place(text_edit_command, text_place<std::size_t>, float) const { return std::nullopt; }
    /** Finds the neighboring caret to the left or right in visual order. */
    virtual std::optional<text_place<std::size_t>> visual_place(text_place<std::size_t>, bool) const { return std::nullopt; }
    /** Reports the reading direction at the given caret position. */
    virtual bool right_to_left_at(text_place<std::size_t>) const { return false; }
    /** Handles a wheel event within the editor. Returns whether it was used. */
    virtual bool handle_wheel(const mouse_event&) { return false; }

    /** Replaces the document's bytes in the given half-open range. */
    virtual void replace_value(std::size_t start, std::size_t end, std::string_view text) { value.replace(start, end - start, text); }
    /** Inserts clipboard text into the given range. */
    virtual void paste_text(text_client_range range, std::string_view text) { replace_text(range, text); }
    /** Runs when text input is committed. */
    virtual void committed() {}
    /** Takes keys before the editing keys do, after the application's key handler. */
    virtual bool handle_shortcut(const key_event&) { return false; }
    /** Runs after the selection changes. */
    virtual void selection_changed() {}
    /** Called before the text goes to the clipboard or the primary selection, with the selection still in place. */
    virtual void offered(std::string_view, bool) {}

    /** Call from the derived constructor. This function calls virtual layout functions. */
    void bind_value() {
        value_binding_.emplace([this] { take_value(this->source()); });
    }

    /** Shows `next` as the text, keeping the selection where it fits. Clears the undo history. */
    void take_value(std::string next) {
        if (next == value) {
            return;
        }

        value = std::move(next);
        segments_.reset();
        selector_.assign(boundary_at_or_before(anchor()), boundary_at_or_before(caret()));
        undo_stack_.clear();
        redo_stack_.clear();
        last_edit_ = edit_kind::other;
        preedit_.clear();
        preedit_cursor_.reset();
        refresh_text();
        invalidate_paint();
    }

    /** Changes `value` or `styles` as one undo step, then publishes the result. */
    void apply_edit(std::invocable auto change) {
        record(edit_kind::other, {});
        change();
        commit();
    }

    /** Returns the text area after applying the editor's padding. */
    rect text_bounds() const { return shrunk_by(content_bounds(), *style().padding, layout_direction()); }

    /** Returns `count` bullet characters for a password mask. */
    static std::string mask(std::size_t count) {
        std::string result;
        result.reserve(count * 3);

        for (std::size_t index = 0; index < count; ++index) {
            result += "\u2022";
        }

        return result;
    }

    /** Maps a document byte offset to the corresponding byte offset in masked text. */
    static std::size_t mask_offset(const text_segments& text, std::size_t offset) {
        const auto& stops = text.boundaries();
        return static_cast<std::size_t>(std::ranges::upper_bound(stops, offset) - stops.begin() - 1) * 3;
    }

    /** Returns whether the editor displays password masking. */
    bool masked() const { return password && !revealed; }

    /** Maps a document byte offset to the text exposed to assistive technology. */
    std::size_t accessibility_offset(std::size_t offset) const { return password ? mask_offset(segments(), offset) : offset; }

    /** Maps an accessibility byte offset to the document, including for masked text. */
    std::size_t accessibility_value_offset(std::size_t offset) const {
        const auto& stops = segments().boundaries();
        return password ? stops[std::min(offset / 3, stops.size() - 1)] : offset;
    }

    /** Returns the displayed byte length of the input method's uncommitted text. */
    std::size_t preedit_display_size() const {
        return masked() && !preedit_.empty() ? (text_segments(preedit_).boundaries().size() - 1) * 3 : preedit_.size();
    }

    /** Returns the displayed text with preedit and password masking applied. */
    std::string display_text() const {
        if (masked()) {
            return mask(segments().boundaries().size() + text_segments(preedit_).boundaries().size() - 2);
        }

        if (preedit_.empty()) {
            return value;
        }

        return value.substr(0, caret()) + preedit_ + value.substr(caret());
    }

    /** Maps a document byte offset to its position in the displayed text. */
    std::size_t display_offset(std::size_t offset) const {
        const std::size_t shown = masked() ? mask_offset(segments(), offset) : offset;
        return offset <= caret() ? shown : shown + preedit_display_size();
    }

    /** Maps a displayed byte offset back to the corresponding document offset. */
    std::size_t value_offset(std::size_t offset) const {
        const std::size_t start = display_offset(caret());

        if (offset > start) {
            offset = offset < start + preedit_display_size() ? start : offset - preedit_display_size();
        }

        return masked() ? accessibility_value_offset(offset) : offset;
    }

    /** Returns the caret's byte offset in the displayed text, if the caret is visible. */
    std::optional<std::size_t> visible_caret() const {
        if (preedit_.empty()) {
            return display_offset(caret());
        }

        if (!preedit_cursor_) {
            return std::nullopt;
        }

        const std::size_t offset = std::min(preedit_cursor_->first, preedit_.size());
        return display_offset(caret()) + (masked() ? mask_offset(text_segments(preedit_), offset) : offset);
    }

    bool focusable() const override { return true; }

    cursor_shape cursor() const override { return cursor_shape::text; }

    bool describe_accessibility(a11y::node& into) const override {
        into.role = a11y::role::text_box;
        into.password = password;
        into.name = placeholder_text;
        const auto [start, end] = selection();
        into.text = a11y::text_content{
            .value = password ? mask(segments().boundaries().size() - 1) : value,
            .caret = accessibility_offset(caret()),
            .selection_start = accessibility_offset(start),
            .selection_end = accessibility_offset(end),
            .multi_line = multi_line(),
            .lines = accessibility_lines(),
            .words = password ? std::vector<std::pair<std::size_t, std::size_t>>{} : segments().words(),
            .sentences = password ? std::vector<std::pair<std::size_t, std::size_t>>{} : segments().sentences(),
        };
        into.read_only = read_only;

        if (read_only) {
            into.actions = {a11y::action::set_selection, a11y::action::copy_text};
        } else {
            into.actions = {a11y::action::set_selection, a11y::action::replace_text, a11y::action::copy_text, a11y::action::cut_text, a11y::action::paste_text};
        }

        if (password) {
            std::erase(into.actions, a11y::action::copy_text);
            std::erase(into.actions, a11y::action::cut_text);
        }

        return true;
    }

    bool accessibility_action(const a11y::action_request& request) override {
        if (password && (request.action == a11y::action::copy_text || request.action == a11y::action::cut_text)) {
            return false;
        }

        const std::size_t anchor = accessibility_value_offset(request.anchor);
        const std::size_t caret = accessibility_value_offset(request.caret);
        commit_preedit();
        const text_client_range range = clamp_text_range({anchor, caret});
        switch (request.action) {
        case a11y::action::set_selection:
            select_text({anchor, caret});
            publish_selection();
            return true;
        case a11y::action::replace_text:
            if (disabled() || read_only) {
                return false;
            }

            replace_text(range, request.text);
            return true;
        case a11y::action::copy_text:
        case a11y::action::cut_text: {
            if (request.action == a11y::action::cut_text && read_only) {
                return false;
            }

            if (range.start != range.end) {
                this->set_clipboard_text(read_text(range));
            }

            if (request.action == a11y::action::cut_text && range.start != range.end && !disabled()) {
                replace_text(range, {});
            }

            return true;
        }
        case a11y::action::paste_text:
            if (disabled() || read_only) {
                return false;
            }

            select_text({caret, caret});
            paste();
            return true;
        default:
            return false;
        }
    }

    void on_mount() override {
        if (std::exchange(focus_on_mount_, false)) {
            focus();
        }
    }

    void on_unmount() override {
        blink_.stop();
        selector_.on_mouse({.type = mouse_event_type::cancel});
    }

    void on_focus_change(bool now) override {
        focused = now;

        if (now) {
            restart_blink();
        } else {
            blink_.stop();

            if (!preedit_.empty()) {
                preedit_.clear();
                preedit_cursor_.reset();
                refresh_text();
            }
        }

        invalidate_paint();

        if (const auto handler = on_focus_handler_; handler && *handler) {
            aqr::detail::invoke_callback(*handler, now);
        }
    }

    void on_keyboard_focus(bool) override { selector_.select(0, {value.size()}); }

    std::optional<text_input_state> input_method_state() const override {
        if (!focused || read_only) {
            return std::nullopt;
        }

        if (password) {
            return text_input_state{
                .surrounding_text = {},
                .cursor = caret(),
                .anchor = caret(),
                .caret = caret_rect(),
                .resets = input_method_resets_,
                .context_offset = caret(),
                .password = true,
            };
        }

        // Input methods limit the amount of surrounding text.
        constexpr std::size_t context = 1000;
        const auto [start, end] = selection();
        const std::size_t from = start > context ? segments().floor(start - context) : 0;
        const std::size_t to = value.size() - end > context ? segments().floor(end + context) : value.size();
        return text_input_state{
            .surrounding_text = read_text({from, to}),
            .cursor = caret(),
            .anchor = anchor(),
            .caret = caret_rect(),
            .resets = input_method_resets_,
            .context_offset = from,
        };
    }

    bool on_text_input(const text_input_event& event) override {
        if (read_only) {
            return false;
        }

        // A compositor can respond to caret rectangle changes with unchanged input state.
        std::string next_preedit = accepted_text(event.preedit);

        if (!event.edit && !event.delete_range && event.delete_before == 0 && event.delete_after == 0 && event.commit.empty() && next_preedit == preedit_ &&
            event.preedit_cursor == preedit_cursor_) {
            return true;
        }

        if (!password && event.edit) {
            const auto& edit = *event.edit;

            if (edit.range.first != edit.range.second || !edit.text.empty()) {
                edit_text({edit.range.first, edit.range.second}, edit.text, edit_kind::typing);
            }

            select_text({.anchor = edit.selection.first, .caret = edit.selection.second});
            publish_selection();
        } else if (!password && event.delete_range) {
            const std::size_t start = segments().floor(std::min(event.delete_range->first, value.size()));
            std::size_t end = std::min(std::max(event.delete_range->second, event.delete_range->first), value.size());

            if (!segments().is_boundary(end)) {
                end = segments().next(end);
            }

            if (start != end) {
                replace_text({start, end}, {});
            }
        } else if (!password && (event.delete_before > 0 || event.delete_after > 0)) {
            const std::size_t cursor = selected_text().caret;
            const std::size_t start = segments().floor(cursor - std::min(event.delete_before, cursor));
            std::size_t end = cursor + std::min(event.delete_after, value.size() - cursor);

            if (!segments().is_boundary(end)) {
                end = segments().next(end);
            }

            if (start != end) {
                replace_text({start, end}, {});
            }
        }

        if (!event.commit.empty()) {
            const auto [start, end] = selection();
            edit_text({start, end}, event.commit, edit_kind::typing);
        }

        preedit_ = std::move(next_preedit);
        preedit_cursor_ = event.preedit_cursor;
        refresh_text();
        restart_blink();
        invalidate_paint();
        return true;
    }

    bool on_key(const key_event& event) override {
        if (const auto handler = on_key_handler_; handler && *handler && aqr::detail::invoke_callback(*handler, event)) {
            return true;
        }

        const bool used = handle_shortcut(event) || handle_key(event);

        if (used) {
            publish_selection();
        }

        return used;
    }

    bool show_default_menu(std::optional<point> position) override {
        if (password && read_only) {
            return false;
        }

        const auto action = [weak = std::weak_ptr(this->keep_alive())](text_edit_command command) {
            return [weak, command] {
                if (const auto self = std::static_pointer_cast<text_editor_node>(weak.lock()); self && self->mounted() && !self->disabled()) {
                    self->commit_preedit();
                    self->execute_edit_command({.command = command});
                    self->publish_selection();
                }
            };
        };
        const auto [start, end] = selection();
        std::vector<edit_menu_item> items;

        if (!password && !read_only) {
            items.push_back({this->translate_builtin("edit_cut", "Cut"), start != end, action(text_edit_command::cut)});
        }

        if (!password) {
            items.push_back({this->translate_builtin("edit_copy", "Copy"), start != end, action(text_edit_command::copy)});
        }

        if (!read_only) {
            items.push_back({this->translate_builtin("edit_paste", "Paste"), true, action(text_edit_command::paste)});
        }

        const rect anchor = position ? rect{position->x, position->y, 0, 0} : caret_rect();
        return this->show_edit_menu({anchor.x, anchor.y + anchor.height}, std::move(items));
    }

    bool on_mouse(const mouse_event& event) override {
        switch (event.type) {
        case mouse_event_type::press: {
            if (event.button == mouse_button::middle && !read_only && contains(event.position)) {
                commit_preedit();
                focus();
                const text_position found = position_at(event.position);
                selector_.select(found.offset, {found.offset, found.upstream});
                paste(true);
                return true;
            }

            if (event.button != mouse_button::left || !contains(event.position)) {
                return false;
            }

            commit_preedit();
            return selector_.on_mouse(event);
        }
        case mouse_event_type::scroll:
            return handle_wheel(event);
        default:
            return selector_.on_mouse(event);
        }
    }

private:
    template <class, class>
    friend class text_editor_widget;

    enum class edit_kind {
        other,
        typing,
        deleting_backward,
        deleting_forward,
    };

    struct snapshot {
        std::string value;
        std::size_t caret = 0;
        std::size_t anchor = 0;
        std::vector<styled_range> styles;
    };

    detail::text_selector<std::size_t> selector_{detail::selectable_text<std::size_t>{
        .end = [this] { return value.size(); },
        .next = [this](std::size_t offset) { return segments().next(offset); },
        .previous = [this](std::size_t offset) { return segments().previous(offset); },
        .next_word_end = [this](std::size_t offset) { return password ? value.size() : segments().next_word_end(offset); },
        .previous_word_start = [this](std::size_t offset) { return password ? 0uz : segments().previous_word_start(offset); },
        .word_at = [this](std::size_t offset) { return password ? std::pair{0uz, value.size()} : segments().word_at(offset); },
        .line_at = [this](std::size_t offset) { return line_range(offset); },
        .text_between = [this](std::size_t start, std::size_t end) { return password ? std::string{} : read_text({start, end}); },
        .place_at =
            [this](point target) {
                const text_position found = position_at(target);
                return text_place<std::size_t>{found.offset, found.upstream};
            },
        .line_edge = [this](text_place<std::size_t> from, bool end) { return line_edge(from, end); },
        .caret_x = [this](text_place<std::size_t> from) { return vertical_x(from); },
        .move_visually = [this](text_place<std::size_t> from, bool right) { return visual_place(from, right); },
        .right_to_left = [this](text_place<std::size_t> from) { return right_to_left_at(from); },
        .move_vertically = [this](text_edit_command command, text_place<std::size_t> from, float x) { return vertical_place(command, from, x); },
        .changed =
            [this](bool) {
                last_edit_ = edit_kind::other;
                restart_blink();
                keep_caret_visible();
                invalidate_paint();
                selection_changed();
            },
        .offer =
            [this](std::string text, bool primary) {
                if (password) {
                    return;
                }

                offered(text, primary);

                if (primary) {
                    this->set_primary_selection_text(std::move(text));
                } else {
                    this->set_clipboard_text(std::move(text));
                }
            },
    }};

    detail::caret_blink blink_{[this] { invalidate_paint(); }};
    mutable std::optional<text_segments> segments_;
    std::optional<effect> value_binding_;
    std::optional<effect> placeholder_binding_;
    std::shared_ptr<std::function<void(const std::string&)>> on_change_;
    std::shared_ptr<std::function<void(const std::string&)>> on_submit_;
    std::shared_ptr<std::function<bool(const key_event&)>> on_key_handler_;
    std::shared_ptr<std::function<bool(std::string_view)>> filter_;
    std::shared_ptr<std::function<void(bool)>> on_focus_handler_;
    std::optional<effect> read_only_binding_;
    bool focus_on_mount_ = false;
    std::vector<snapshot> undo_stack_;
    std::vector<snapshot> redo_stack_;
    edit_kind last_edit_ = edit_kind::other;
    detail::timer_clock::time_point last_edit_time_;
    std::size_t group_caret_ = 0;

    std::string preedit_;
    std::optional<std::pair<std::size_t, std::size_t>> preedit_cursor_;
    std::size_t input_method_resets_ = 0;

    void bind_read_only(std::function<bool()> fn) {
        read_only_binding_.reset();
        read_only_binding_.emplace([this, fn = std::move(fn)] {
            const auto alive = this->keep_alive();
            const bool next = fn();

            if (std::exchange(read_only, next) == next) {
                return;
            }

            if (next && !preedit_.empty()) {
                preedit_.clear();
                preedit_cursor_.reset();
                refresh_text();
            }

            invalidate_paint();
        });
    }

    void bind_direction(std::function<text_direction()> fn) {
        direction.bind(*this, std::move(fn), [this](text_direction) { refresh_text(); });
    }

    void bind_placeholder(std::function<std::string()> fn) {
        placeholder_binding_.reset();
        placeholder_binding_.emplace([this, fn = std::move(fn)] {
            const auto alive = this->keep_alive();
            std::string next = fn();

            if (next == placeholder_text) {
                return;
            }

            placeholder_text = std::move(next);

            if (mounted()) {
                reshape();
            }

            invalidate_paint();
        });
    }

    text_client_range clamp_text_range(text_client_range range) const {
        const std::size_t from = segments().floor(std::min(range.start, value.size()));
        const std::size_t to = segments().floor(std::min(range.end, value.size()));
        return {std::min(from, to), std::max(from, to)};
    }

    void edit_text(text_client_range range, std::string_view text, edit_kind kind) {
        range = clamp_text_range(range);
        replace(range.start, range.end, accepted_text(text), kind);
    }

    void restart_blink() { blink_.restart(focused); }

    void commit() {
        segments_.reset();
        refresh_text();
        restart_blink();
        invalidate_paint();
        source.set(value);
        take_value(untracked(source));
        const auto handler = on_change_;

        if (handler && *handler) {
            aqr::detail::invoke_callback(*handler, value);
        }

        committed();
    }

    void replace(std::size_t start, std::size_t end, std::string_view text, edit_kind kind = edit_kind::other) {
        if (read_only) {
            return;
        }

        if (const auto accepts = filter_; accepts && *accepts) {
            std::string next = value;
            next.replace(start, end - start, text);

            if (!(*accepts)(next)) {
                return;
            }
        }

        record(kind, text);
        replace_value(start, end, text);
        group_caret_ = start + text.size();
        selector_.assign(group_caret_, group_caret_);
        commit();
    }

    void record(edit_kind kind, std::string_view text) {
        if (password) {
            undo_stack_.clear();
            redo_stack_.clear();
            return;
        }

        const auto now = detail::timer_clock::now();
        const auto space = [](char value) { return value == ' ' || value == '\t' || value == '\n'; };
        const std::size_t caret = this->caret();
        const bool word_start = kind == edit_kind::typing && caret > 0 && space(value[caret - 1]) && !text.empty() && !space(text.front());
        const bool grouped = kind != edit_kind::other && kind == last_edit_ && caret == anchor() && caret == group_caret_ &&
                             now - last_edit_time_ <= *style().undo_group_interval && !word_start;

        if (!grouped) {
            undo_stack_.push_back({value, caret, anchor(), styles});

            if (undo_stack_.size() > *style().undo_limit) {
                undo_stack_.erase(undo_stack_.begin());
            }
        }

        redo_stack_.clear();
        last_edit_ = kind;
        last_edit_time_ = now;
    }

    void restore(std::vector<snapshot>& from, std::vector<snapshot>& to) {
        if (from.empty()) {
            return;
        }

        to.push_back({value, caret(), anchor(), styles});
        snapshot next = std::move(from.back());
        from.pop_back();
        value = std::move(next.value);
        styles = std::move(next.styles);
        selector_.assign(next.anchor, next.caret);
        last_edit_ = edit_kind::other;
        commit();
    }

    void publish_selection() { selector_.publish(); }

    void commit_preedit() {
        if (preedit_.empty()) {
            return;
        }

        const std::string composed = std::exchange(preedit_, {});
        preedit_cursor_.reset();
        const auto [start, end] = selection();
        edit_text({start, end}, composed, edit_kind::typing);
        ++input_method_resets_;
        refresh_text();
    }

    bool handle_key(const key_event& event) {
        const auto action = detail::text_edit_action_for_key(event, multi_line(), uses_tab());
        return action && execute_edit_command(*action, event.text);
    }
};

/** Common fluent settings and editing operations for text editor widgets. */
export template <class Derived, class Style>
class text_editor_widget : public styled_widget<Derived, Style> {
public:
    /** Sets the hint displayed when the editor is empty. */
    Derived placeholder(value_source<std::string> auto source) const {
        auto result = self();
        editor().bind_placeholder(as_value_factory<std::string>(std::move(source)));
        return result;
    }

    /** Enables read-only text interaction. */
    Derived read_only() const { return read_only(true); }

    /** Makes read-only state follow a boolean source. */
    Derived read_only(value_source<bool> auto enabled) const {
        auto result = self();
        editor().bind_read_only(as_value_factory<bool>(std::move(enabled)));
        return result;
    }

    /** Overrides the editor's paragraph reading direction. */
    Derived direction(value_source<text_direction> auto source) const {
        auto result = self();
        editor().bind_direction(as_value_factory<text_direction>(std::move(source)));
        return result;
    }

    /** Calls the handler after the user changes the text. */
    Derived on_change(std::function<void(const std::string&)> handler) const {
        auto result = self();
        editor().on_change_ = std::make_shared<std::function<void(const std::string&)>>(std::move(handler));
        return result;
    }

    /** Rejects proposed text changes when the predicate returns false. */
    Derived filter(std::function<bool(std::string_view)> accepts) const {
        auto result = self();
        editor().filter_ = std::make_shared<std::function<bool(std::string_view)>>(std::move(accepts));
        return result;
    }

    /** Lets the application handle a key before the editor's built-in commands. */
    Derived on_key(std::function<bool(const key_event&)> handler) const {
        auto result = self();
        editor().on_key_handler_ = std::make_shared<std::function<bool(const key_event&)>>(std::move(handler));
        return result;
    }

    /** Reports when the editor gains or loses keyboard focus. */
    Derived on_focus_change(std::function<void(bool)> handler) const {
        auto result = self();
        editor().on_focus_handler_ = std::make_shared<std::function<void(bool)>>(std::move(handler));
        return result;
    }

    /** Calls the supplied handler when the editor submits its text. */
    Derived on_submit(std::function<void(const std::string&)> handler) const {
        auto result = self();
        editor().on_submit_ = std::make_shared<std::function<void(const std::string&)>>(std::move(handler));
        return result;
    }

    /** Returns the caret byte offset in the document. */
    std::size_t caret() const { return editor().caret(); }
    /** Returns the selection anchor byte offset in the document. */
    std::size_t anchor() const { return editor().anchor(); }

    /** Selects a range using document byte offsets. */
    Derived select(std::size_t anchor, std::size_t caret) const {
        auto result = self();
        auto& state = editor();
        state.select_text({anchor, caret});
        return result;
    }

    /** Requests keyboard focus now or when the editor mounts. */
    Derived focus() const {
        auto result = self();
        editor().take_focus();
        return result;
    }

    /** Returns whether the editor has keyboard focus. */
    bool has_focus() const { return editor().has_focus(); }

    /** Undoes the last edit when undo is available. */
    void undo() const { editor().undo(); }
    /** Redoes the last undone edit when redo is available. */
    void redo() const { editor().redo(); }

protected:
    /** Wraps a custom text editor node in a fluent widget handle. */
    template <std::derived_from<text_editor_node<Style>> Node>
    explicit text_editor_widget(std::shared_ptr<Node> node) : styled_widget<Derived, Style>(std::move(node)) {}

    /** Returns the concrete fluent handle for use by derived editor widgets. */
    const Derived& self() const { return static_cast<const Derived&>(*this); }
    /** Returns the text editor node behind the widget. */
    text_editor_node<Style>& editor() const { return this->template node_as<text_editor_node<Style>>(); }
};

}
