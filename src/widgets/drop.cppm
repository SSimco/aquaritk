export module aqr.widgets:drop;

import std;
import aqr.core;
import aqr.platform;
import :widget;

namespace aqr::detail {

export class drop_dispatcher {
public:
    std::optional<drop_answer> dispatch(const element& root, const drop_event& event) {
        switch (event.phase) {
        case drop_phase::enter:
        case drop_phase::move:
            return hover(root, event);
        case drop_phase::leave:
            leave(std::exchange(asked_, {}), nullptr, event);
            taker_.reset();
            return std::nullopt;
        case drop_phase::drop:
            break;
        }

        const auto taker = std::exchange(taker_, std::nullopt);
        const auto target = taker ? taker->live() : nullptr;
        leave(std::exchange(asked_, {}), target.get(), event);

        if (!target || target->disabled()) {
            return std::nullopt;
        }

        return target->send_drop(event);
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

    static bool has(const std::vector<member>& members, const node* target) {
        return std::ranges::any_of(members, [&](const member& entry) { return entry.live().get() == target; });
    }

    static drop_event left(const drop_event& event) {
        auto result = event;
        result.phase = drop_phase::leave;
        result.request = {};
        return result;
    }

    static void leave(const std::vector<member>& members, const node* kept, const drop_event& event) {
        for (const auto& entry : members) {
            if (const auto target = entry.live(); target && target.get() != kept) {
                target->send_drop(left(event));
            }
        }
    }

    std::optional<drop_answer> hover(const element& root, const drop_event& event) {
        std::vector<std::shared_ptr<node>> path;
        root.hit_path(event.position, path);
        std::vector<std::size_t> generations;
        generations.reserve(path.size());

        for (const auto& candidate : path) {
            generations.push_back(candidate->input_generation());
        }

        std::vector<member> asked;
        std::optional<member> taker;
        std::optional<drop_answer> answer;

        for (std::size_t index = path.size(); index-- > 0;) {
            const auto& candidate = path[index];

            if (candidate->input_generation() != generations[index] || candidate->disabled() || !candidate->takes_drop(event)) {
                continue;
            }

            auto forwarded = event;
            forwarded.phase = has(asked_, candidate.get()) ? drop_phase::move : drop_phase::enter;
            asked.push_back({candidate, generations[index]});
            answer = candidate->send_drop(forwarded);

            if (answer) {
                taker = asked.back();
                break;
            }
        }

        const auto previous = std::exchange(asked_, asked);
        taker_ = taker;

        for (const auto& entry : previous) {
            if (const auto target = entry.live(); target && !has(asked, target.get())) {
                target->send_drop(left(event));
            }
        }

        return answer;
    }

    std::vector<member> asked_;
    std::optional<member> taker_;
};

}
