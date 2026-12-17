export module aqr.widgets:text_selector;

import std;
import aqr.core;
import aqr.platform;
import aqr.gui;

namespace aqr {

/** An editing command independent of the key or gesture that requested it. */
export enum class text_edit_command {
    move_backward,
    move_forward,
    move_word_backward,
    move_word_forward,
    move_left,
    move_right,
    move_word_left,
    move_word_right,
    move_line_start,
    move_line_end,
    move_document_start,
    move_document_end,
    move_up,
    move_down,
    move_page_up,
    move_page_down,
    delete_backward,
    delete_forward,
    delete_word_backward,
    delete_word_forward,
    cut_or_delete_forward,
    select_all,
    copy,
    cut,
    paste,
    undo,
    redo,
    submit,
    insert_text,
    insert_line_break,
    insert_tab,
};

/** An editing command and whether it extends selection instead of moving the caret alone. */
export struct text_edit_action {
    text_edit_command command;
    bool extend_selection = false;
};

/** A text position and its caret affinity at a wrap. `upstream` selects the end of the preceding line. */
export template <class Position>
struct text_place {
    Position position{};
    bool upstream = false;
};

namespace detail {

std::optional<text_edit_action> text_edit_action_for_key(const key_event& event, bool multi_line, bool takes_tab) {
    if (event.type == key_event_type::release) {
        return std::nullopt;
    }

    using enum text_edit_command;
    const key_modifiers& held = event.modifiers;
    switch (event.key) {
    case key::home:
        return text_edit_action{held.control ? move_document_start : move_line_start, held.shift};
    case key::end:
        return text_edit_action{held.control ? move_document_end : move_line_end, held.shift};
    case key::up:
        return text_edit_action{move_up, held.shift};
    case key::down:
        return text_edit_action{move_down, held.shift};
    case key::page_up:
        return text_edit_action{move_page_up, held.shift};
    case key::page_down:
        return text_edit_action{move_page_down, held.shift};
    case key::left:
        return text_edit_action{held.control ? move_word_left : move_left, held.shift};
    case key::right:
        return text_edit_action{held.control ? move_word_right : move_right, held.shift};
    case key::backspace:
        return text_edit_action{held.control ? delete_word_backward : delete_backward};
    case key::del:
        return text_edit_action{held.control ? delete_word_forward : held.shift ? cut_or_delete_forward
                                                                                : delete_forward};
    case key::insert:
        if (held.control) {
            return text_edit_action{copy};
        }

        if (held.shift) {
            return text_edit_action{paste};
        }

        break;
    case key::enter:
        if (!multi_line) {
            return text_edit_action{submit};
        }

        if (held.alt || held.super) {
            return std::nullopt;
        }

        return text_edit_action{held.control ? submit : insert_line_break};
    case key::tab:
        if (multi_line && takes_tab && !held.shift && !held.control && !held.alt && !held.super) {
            return text_edit_action{insert_tab};
        }

        return std::nullopt;
    default:
        break;
    }

    if (held.control && !held.alt && !held.super) {
        switch (event.key) {
        case key::a:
            return text_edit_action{select_all};
        case key::c:
            return text_edit_action{copy};
        case key::x:
            return text_edit_action{cut};
        case key::v:
            return text_edit_action{paste};
        case key::z:
            return text_edit_action{held.shift ? redo : undo};
        case key::y:
            return text_edit_action{redo};
        default:
            break;
        }
    }

    if (!event.text.empty() && !held.control && !held.alt && !held.super) {
        return text_edit_action{insert_text};
    }

    return std::nullopt;
}

template <class Position>
struct selectable_text {
    std::function<Position()> end;
    std::function<Position(Position)> next;
    std::function<Position(Position)> previous;
    std::function<Position(Position)> next_word_end;
    std::function<Position(Position)> previous_word_start;
    std::function<std::pair<Position, Position>(Position)> word_at;
    std::function<std::pair<Position, Position>(Position)> line_at;
    std::function<std::string(Position, Position)> text_between;
    std::function<text_place<Position>(point)> place_at;
    std::function<std::optional<text_place<Position>>(text_place<Position>, bool end)> line_edge;
    std::function<float(text_place<Position>)> caret_x;
    std::function<std::optional<text_place<Position>>(text_place<Position>, bool right)> move_visually{};
    std::function<bool(text_place<Position>)> right_to_left{};
    std::function<std::optional<text_place<Position>>(text_edit_command, text_place<Position>, float x)> move_vertically;
    std::function<void(bool from_keys)> changed;
    std::function<void(std::string, bool primary)> offer;
};

template <class Position>
class text_selector {
public:
    using place = text_place<Position>;

    explicit text_selector(selectable_text<Position> text) : text_(std::move(text)) {}

    text_selector(const text_selector&) = delete;
    text_selector& operator=(const text_selector&) = delete;

    Position caret() const { return caret_; }
    Position anchor() const { return anchor_; }
    bool upstream() const { return upstream_; }
    bool empty() const { return anchor_ == caret_; }
    std::pair<Position, Position> range() const { return std::minmax(anchor_, caret_); }
    bool dragging() const { return dragging_; }

    std::string text() const {
        const auto [start, end] = range();
        return text_.text_between(start, end);
    }

    void assign(Position anchor, Position caret) {
        if (std::pair(anchor, caret) != std::pair(anchor_, caret_)) {
            published_.reset();
        }

        anchor_ = anchor;
        caret_ = caret;
        upstream_ = false;
        goal_x_.reset();
    }

    void select(Position anchor, place caret, bool from_keys = false) {
        goal_x_.reset();
        set(anchor, caret, from_keys);
    }

    void select_all(bool from_keys = false) {
        select(Position{}, {text_.end()}, from_keys);
        publish();
    }

    void copy() const {
        if (!empty()) {
            text_.offer(text(), false);
        }
    }

    void publish() {
        if (empty() || published_ == range()) {
            return;
        }

        published_ = range();
        text_.offer(text(), true);
    }

    bool on_mouse(const mouse_event& event) {
        switch (event.type) {
        case mouse_event_type::press: {
            if (event.button != mouse_button::left) {
                return false;
            }

            const auto now = timer_clock::now();
            const float dx = event.position.x - last_click_position_.x;
            const float dy = event.position.y - last_click_position_.y;
            const bool repeated = now - last_click_ <= untracked(system_preferences().input).double_click_interval && dx * dx + dy * dy <= 16;
            clicks_ = repeated ? clicks_ % 3 + 1 : 1;
            last_click_ = now;
            last_click_position_ = event.position;
            const place at = text_.place_at(event.position);
            goal_x_.reset();

            if (clicks_ == 1) {
                origin_ = {at.position, at.position};
                set(event.modifiers.shift ? anchor_ : at.position, at, false);
            } else {
                origin_ = unit_at(at.position);
                set(origin_.first, {origin_.second}, false);
                publish();
            }

            dragging_ = true;
            return true;
        }
        case mouse_event_type::move: {
            if (!dragging_) {
                return false;
            }

            const place at = text_.place_at(event.position);

            if (clicks_ == 1) {
                set(anchor_, at, false);
                return true;
            }

            const auto [start, end] = unit_at(at.position);

            if (at.position < origin_.first) {
                set(origin_.second, {start}, false);
            } else {
                set(origin_.first, {std::max(end, origin_.second)}, false);
            }

            return true;
        }
        case mouse_event_type::release:
            if (event.button != mouse_button::left || !std::exchange(dragging_, false)) {
                return false;
            }

            publish();
            return true;
        case mouse_event_type::cancel:
            dragging_ = false;
            return false;
        default:
            return false;
        }
    }

    bool on_action(text_edit_action action) {
        using enum text_edit_command;
        const bool extend = action.extend_selection;
        const auto [start, end] = range();
        switch (action.command) {
        case move_backward:
        case move_word_backward:
            if (!extend && start != end) {
                return move({start}, false);
            }

            return move({action.command == move_word_backward ? text_.previous_word_start(caret_) : text_.previous(caret_)}, extend);
        case move_forward:
        case move_word_forward:
            if (!extend && start != end) {
                return move({end}, false);
            }

            return move({action.command == move_word_forward ? text_.next_word_end(caret_) : text_.next(caret_)}, extend);
        case move_left:
        case move_right:
        case move_word_left:
        case move_word_right: {
            const bool right = action.command == move_right || action.command == move_word_right;
            const bool forward = right != (text_.right_to_left && text_.right_to_left({caret_, upstream_}));
            const bool word = action.command == move_word_left || action.command == move_word_right;

            if (!word && (extend || start == end) && text_.move_visually) {
                if (const auto next = text_.move_visually({caret_, upstream_}, right)) {
                    return move(*next, extend);
                }
            }

            return on_action({word ? (forward ? move_word_forward : move_word_backward) : (forward ? move_forward : move_backward), extend});
        }
        case move_line_start:
        case move_line_end: {
            const auto edge = text_.line_edge({caret_, upstream_}, action.command == move_line_end);
            return edge && move(*edge, extend);
        }
        case move_document_start:
            return move({}, extend);
        case move_document_end:
            return move({text_.end()}, extend);
        case move_up:
        case move_down:
        case move_page_up:
        case move_page_down: {
            const float x = goal_x_.value_or(text_.caret_x({caret_, upstream_}));
            const auto next = text_.move_vertically(action.command, {caret_, upstream_}, x);

            if (!next) {
                return false;
            }

            move(*next, extend);
            goal_x_ = x;
            return true;
        }
        case select_all:
            this->select_all(true);
            return true;
        case copy:
            this->copy();
            return true;
        default:
            return false;
        }
    }

private:
    void set(Position anchor, place caret, bool from_keys) {
        if (std::pair(anchor, caret.position) != std::pair(anchor_, caret_)) {
            published_.reset();
        }

        anchor_ = anchor;
        caret_ = caret.position;
        upstream_ = caret.upstream;
        text_.changed(from_keys);
    }

    bool move(place to, bool extend) {
        goal_x_.reset();
        set(extend ? anchor_ : to.position, to, true);

        if (extend) {
            publish();
        }

        return true;
    }

    std::pair<Position, Position> unit_at(Position position) const { return clicks_ == 3 ? text_.line_at(position) : text_.word_at(position); }

    selectable_text<Position> text_;
    Position anchor_{};
    Position caret_{};
    bool upstream_ = false;
    std::optional<float> goal_x_;
    bool dragging_ = false;
    int clicks_ = 0;
    timer_clock::time_point last_click_;
    point last_click_position_;
    std::pair<Position, Position> origin_;
    std::optional<std::pair<Position, Position>> published_;
};

class caret_blink {
public:
    explicit caret_blink(std::function<void()> repaint) : repaint_(std::move(repaint)) {}

    caret_blink(const caret_blink&) = delete;
    caret_blink& operator=(const caret_blink&) = delete;

    bool shown() const { return shown_; }

    void restart(bool active) {
        shown_ = true;
        last_input_ = timer_clock::now();

        if (active) {
            schedule();
        } else {
            stop();
        }
    }

    void stop() { timer_.cancel(); }

private:
    void schedule() {
        const auto input = untracked(system_preferences().input);

        if (input.caret_blink_interval.count() <= 0) {
            stop();
            return;
        }

        timer_ = timer(timer_clock::now() + input.caret_blink_interval, [this, timeout = input.caret_blink_timeout] {
            shown_ = !shown_;
            repaint_();

            if (!shown_ || timer_clock::now() - last_input_ < timeout) {
                schedule();
            }
        });
    }

    std::function<void()> repaint_;
    bool shown_ = true;
    timer timer_;
    timer_clock::time_point last_input_;
};

}

}
