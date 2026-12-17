export module aqr.widgets:touch;

import std;
import aqr.core;
import aqr.platform;
import aqr.gui;
import :widget;

namespace aqr::detail {

export bool pan_claims(pan_axis axis, point translation, float threshold) {
    const float across = std::abs(translation.x);
    const float along = std::abs(translation.y);
    switch (axis) {
    case pan_axis::horizontal:
        return across >= threshold && across >= along;
    case pan_axis::vertical:
        return along >= threshold && along > across;
    case pan_axis::any:
        break;
    }

    return std::hypot(across, along) >= threshold;
}

export class touch_dispatcher {
public:
    explicit touch_dispatcher(std::function<void(const mouse_event&)> mouse = {}) : mouse_(std::move(mouse)) {}

    bool dispatch(const element& root, const touch_event& event) {
        switch (event.type) {
        case touch_event_type::down:
            return down(root, event);
        case touch_event_type::move:
            return move(event);
        case touch_event_type::up:
        case touch_event_type::cancel:
            break;
        }

        return finish(event);
    }

    bool dispatch(const element& root, const pan_event& event) {
        if (event.phase == gesture_phase::begin) {
            swipe_ = {.candidates = pan_candidates(root, event.position), .owner = {}, .active = true};
            return false;
        }

        if (!swipe_.active) {
            return false;
        }

        if (event.phase == gesture_phase::end || event.phase == gesture_phase::cancel) {
            const auto owner = std::exchange(swipe_, {}).owner;
            const auto target = owner ? owner->live() : nullptr;
            return target && target->send_pan(event);
        }

        if (swipe_.owner) {
            const auto target = swipe_.owner->live();
            return target && target->send_pan(event);
        }

        while (auto chosen = claim(swipe_.candidates, event.translation)) {
            const auto target = chosen->live();

            if (target->send_pan({.phase = gesture_phase::begin, .position = event.position, .delta = event.translation, .translation = event.translation, .fingers = event.fingers})) {
                if (swipe_.active) {
                    swipe_.owner = *chosen;
                    swipe_.candidates.clear();
                }

                return true;
            }
        }

        return false;
    }

    bool dispatch(const element& root, const pinch_event& event) {
        if (event.phase == gesture_phase::begin) {
            pinch_.reset();
            std::vector<std::shared_ptr<node>> path;
            root.hit_path(event.position, path);
            std::vector<std::size_t> generations;

            for (const auto& candidate : path) {
                generations.push_back(candidate->input_generation());
            }

            for (std::size_t index = path.size(); index-- > 0;) {
                const auto& candidate = path[index];

                if (candidate->input_generation() != generations[index] || candidate->disabled() || !candidate->takes_pinch()) {
                    continue;
                }

                if (candidate->send_pinch(event)) {
                    pinch_ = member{candidate, generations[index]};
                    return true;
                }
            }

            return false;
        }

        const auto owner = event.phase == gesture_phase::update ? pinch_ : std::exchange(pinch_, std::nullopt);
        const auto target = owner ? owner->live() : nullptr;
        return target && target->send_pinch(event);
    }

private:
    struct member {
        std::weak_ptr<node> target;
        std::size_t generation = 0;

        std::shared_ptr<node> live() const {
            auto current = target.lock();
            return current && current->input_generation() == generation ? current : nullptr;
        }
    };

    struct contact {
        point start;
        point last;
        std::optional<member> owner;
        bool panning = false;
        std::vector<member> candidates;
        bool mouse = false;
    };

    struct swipe {
        std::vector<member> candidates;
        std::optional<member> owner;
        bool active = false;
    };

    static std::vector<member> pan_candidates(const element& root, point position) {
        std::vector<std::shared_ptr<node>> path;
        root.hit_path(position, path);
        std::vector<member> found;

        for (const auto& candidate : path | std::views::reverse) {
            if (candidate->pan_direction() && !candidate->disabled()) {
                found.push_back({candidate, candidate->input_generation()});
            }
        }

        return found;
    }

    static std::optional<member> claim(std::vector<member>& candidates, point translation) {
        const float threshold = untracked(system_preferences().input).drag_threshold;
        const auto found = std::ranges::find_if(candidates, [&](const member& candidate) {
            const auto target = candidate.live();
            const auto axis = target ? target->pan_direction() : std::nullopt;
            return axis && !target->disabled() && pan_claims(*axis, translation, threshold);
        });

        if (found == candidates.end()) {
            return std::nullopt;
        }

        const member chosen = *found;
        candidates.erase(found);
        return chosen;
    }

    void send_mouse(mouse_event_type type, point position, mouse_button button = mouse_button::none) const {
        mouse_({.type = type, .position = position, .button = button, .scroll = {}, .modifiers = {}, .from_touch = true});
    }

    bool down(const element& root, const touch_event& event) {
        // A reused touch contact ID can arrive without an up event.
        if (contacts_.contains(event.id)) {
            finish({.type = touch_event_type::cancel, .id = event.id, .position = event.position});
        }

        std::vector<std::shared_ptr<node>> path;
        root.hit_path(event.position, path);
        std::vector<std::size_t> generations;

        for (const auto& candidate : path) {
            generations.push_back(candidate->input_generation());
        }

        const bool mouse = mouse_ && std::ranges::none_of(contacts_, [](const auto& entry) { return entry.second.mouse; });
        contacts_[event.id] = {.start = event.position, .last = event.position, .owner = {}, .panning = false, .candidates = pan_candidates(root, event.position), .mouse = false};

        for (std::size_t index = path.size(); index-- > 0;) {
            const auto& candidate = path[index];

            if (candidate->input_generation() != generations[index] || candidate->disabled()) {
                continue;
            }

            if (candidate->send_touch(event)) {
                if (const auto found = contacts_.find(event.id); found != contacts_.end()) {
                    found->second = {.start = event.position, .last = event.position, .owner = member{candidate, generations[index]}, .panning = false, .candidates = {}, .mouse = false};
                }

                return true;
            }
        }

        const auto found = contacts_.find(event.id);

        if (found == contacts_.end()) {
            return false;
        }

        found->second.mouse = mouse;

        if (!mouse) {
            return !found->second.candidates.empty();
        }

        send_mouse(mouse_event_type::move, event.position);
        send_mouse(mouse_event_type::press, event.position, mouse_button::left);
        return true;
    }

    bool move(const touch_event& event) {
        auto found = contacts_.find(event.id);

        if (found == contacts_.end()) {
            return false;
        }

        const point delta{event.position.x - found->second.last.x, event.position.y - found->second.last.y};
        const point translation{event.position.x - found->second.start.x, event.position.y - found->second.start.y};
        found->second.last = event.position;

        if (const auto owner = found->second.owner) {
            const auto target = owner->live();

            if (!target) {
                contacts_.erase(found);
                return false;
            }

            if (found->second.panning) {
                return target->send_pan({.phase = gesture_phase::update, .position = event.position, .delta = delta, .translation = translation, .fingers = 1});
            }

            return target->send_touch(event);
        }

        while (auto chosen = claim(found->second.candidates, translation)) {
            const auto target = chosen->live();
            const bool taken = target->send_pan({.phase = gesture_phase::begin, .position = event.position, .delta = translation, .translation = translation, .fingers = 1});
            found = contacts_.find(event.id);

            if (found == contacts_.end()) {
                return true;
            }

            if (!taken) {
                continue;
            }

            found->second.owner = *chosen;
            found->second.panning = true;
            found->second.candidates.clear();

            if (std::exchange(found->second.mouse, false)) {
                send_mouse(mouse_event_type::cancel, event.position);
            }

            return true;
        }

        if (!found->second.mouse) {
            return false;
        }

        send_mouse(mouse_event_type::move, event.position);
        return true;
    }

    bool finish(const touch_event& event) {
        const auto found = contacts_.find(event.id);

        if (found == contacts_.end()) {
            return false;
        }

        const contact ended = std::move(found->second);
        contacts_.erase(found);
        const bool cancelled = event.type == touch_event_type::cancel;

        if (ended.owner) {
            const auto target = ended.owner->live();

            if (!target) {
                return false;
            }

            if (ended.panning) {
                const point translation{event.position.x - ended.start.x, event.position.y - ended.start.y};
                return target->send_pan({.phase = cancelled ? gesture_phase::cancel : gesture_phase::end, .position = event.position, .delta = {}, .translation = translation, .fingers = 1});
            }

            return target->send_touch(event);
        }

        if (!ended.mouse) {
            return false;
        }

        if (cancelled) {
            send_mouse(mouse_event_type::cancel, event.position);
            return true;
        }

        send_mouse(mouse_event_type::release, event.position, mouse_button::left);
        send_mouse(mouse_event_type::leave, event.position);
        return true;
    }

    std::function<void(const mouse_event&)> mouse_;
    std::unordered_map<std::int32_t, contact> contacts_;
    swipe swipe_;
    std::optional<member> pinch_;
};

}
