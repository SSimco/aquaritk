export module aqr.widgets:when;

import std;
import aqr.core;
import aqr.gfx;
import aqr.layout;
import :source;
import :widget;
import :content_node;

namespace aqr {

/** Shows content while a boolean source is true. Use `otherwise` for the false branch. */
export class when : public element {
public:
    /** Creates conditional content. The factory may take a reactive transition amount. */
    when(value_source<bool> auto predicate, contextual_value_source<element, animated<float>> auto factory)
        : element(std::make_shared<state>(as_value_factory<bool>(std::move(predicate)), std::move(factory))) {}

    /** Sets the motion used when showing or hiding the content. */
    when transition(motion how) const {
        node_as<when::state>().how = std::move(how);
        return *this;
    }

    /** Supplies the content factory for the false branch. */
    when otherwise(value_factory<element> auto factory) const {
        auto result = *this;
        auto& state = node_as<when::state>();
        state.otherwise_factory = std::make_shared<std::function<element()>>(as_value_factory<element>(std::move(factory)));
        ++state.otherwise_version;

        if (state.context_available() && state.selected == false) {
            untracked([&] { state.select(false); });
        }

        return result;
    }

private:
    struct state : detail::content_node {
        template <class Factory>
        state(std::function<bool()> predicate, Factory factory)
            : predicate(std::move(predicate)), animates(value_factory<Factory, element, animated<float>> && !value_factory<Factory, element>) {
            if constexpr (value_factory<Factory, element>) {
                this->factory = std::make_shared<std::function<element(animated<float>)>>(
                    as_contextual_value_factory<element, animated<float>>(as_value_factory<element>(std::move(factory)))
                );
            } else {
                this->factory = std::make_shared<std::function<element(animated<float>)>>(
                    as_contextual_value_factory<element, animated<float>>(std::move(factory))
                );
            }
        }

        ~state() override { clear_content(); }

        std::function<bool()> predicate;
        std::shared_ptr<std::function<element(animated<float>)>> factory;
        bool animates = false;
        motion how = tween{};
        std::optional<animated<float>> progress;
        bool leaving = false;
        std::size_t leave_generation = 0;
        std::shared_ptr<std::function<element()>> otherwise_factory;
        std::optional<bool> selected;
        std::optional<bool> requested;
        std::size_t otherwise_version = 0;
        std::size_t applied_otherwise_version = 0;
        std::shared_ptr<effect> binding;
        bool starting = false;
        bool selecting = false;

        bool context_available() const { return context_.has_value(); }

        void select(bool next) {
            if (selecting) {
                requested = next;
                return;
            }

            struct reset_flag {
                bool& value;
                ~reset_flag() { value = false; }
            } reset{selecting};
            selecting = true;

            for (;;) {
                requested.reset();
                const auto version = otherwise_version;

                if (next && leaving) {
                    leaving = false;
                    selected = true;
                    progress->animate_to(1, how);
                } else if (!next && selected == true && progress && !leaving) {
                    start_leaving(version);
                } else if (leaving) {
                } else if (selected != next || (!next && applied_otherwise_version != version)) {
                    show(next, version);
                }

                if (requested) {
                    next = *requested;
                } else if (next || leaving || applied_otherwise_version == otherwise_version) {
                    break;
                }
            }
        }

        void show(bool next, std::size_t version) {
            const auto current_factory = factory;
            const auto current_otherwise = otherwise_factory;
            std::optional<animated<float>> next_progress;
            element replacement;

            if (next) {
                if (animates) {
                    next_progress.emplace(0.0f);
                }

                replacement = (*current_factory)(next_progress.value_or(animated<float>(1.0f)));
            } else if (current_otherwise) {
                replacement = (*current_otherwise)();
            }

            progress = next_progress;
            leaving = false;
            selected = next;
            applied_otherwise_version = version;
            replace_content(std::move(replacement), !starting);

            if (progress) {
                progress->animate_to(1, how);
            }
        }

        void start_leaving(std::size_t version) {
            leaving = true;
            selected = false;
            applied_otherwise_version = version;

            if (const auto focused = updates_->focused.lock(); focused && !detail::path_to(content, focused.get()).empty()) {
                detail::set_focus(*updates_, nullptr);
            }

            invalidate_paint();
            const std::size_t generation = ++leave_generation;
            progress->animate_to(0, how, [self = std::weak_ptr(std::static_pointer_cast<state>(shared_from_this())), generation] {
                const auto shown = self.lock();

                if (!shown || !shown->leaving || shown->leave_generation != generation) {
                    return;
                }

                untracked([&] { shown->show(false, shown->otherwise_version); });
            });
        }

        void mount(const detail::mount_context& context) override {
            const auto keep_alive = shared_from_this();
            const auto current_context = context;
            node::mount(current_context);

            if (!binding && !starting) {
                struct reset_flag {
                    bool& value;
                    ~reset_flag() { value = false; }
                } reset{starting};
                starting = true;
                binding = std::make_shared<effect>([this] {
                    const auto keep_alive = shared_from_this();
                    const auto current_binding = binding;

                    if (!context_) {
                        return;
                    }

                    const bool next = predicate();

                    if (context_) {
                        untracked([&] { select(next); });
                    }
                });

                if (!context_) {
                    binding.reset();
                }
            }

            untracked([&] { mount_content(); });
        }

        void unmount() override {
            binding.reset();

            if (leaving) {
                untracked([&] { show(false, otherwise_version); });
            }

            content_node::unmount();
        }

        bool accepts_content_input() const override { return !leaving; }

        void inspect(diagnostics& into) const override { into.kind("when").child(content); }
    };
};

}
