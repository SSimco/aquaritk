export module aqr.widgets:dynamic;

import std;
import aqr.core;
import :source;
import :widget;
import :content_node;

namespace aqr {

namespace detail {

template <class Source, bool = std::invocable<Source&>>
struct dynamic_source_traits {
    using key_type = Source;
};

template <class Source>
struct dynamic_source_traits<Source, true> {
    using key_type = std::remove_cvref_t<std::invoke_result_t<Source&>>;
};

template <class Source>
using dynamic_key_t = typename dynamic_source_traits<Source>::key_type;

}

/** Rebuilds its content from a reactive factory. A keyed factory rebuilds only when the key changes. */
export class dynamic : public element {
public:
    /** Creates a child from a factory that reruns when its signal dependencies change. */
    template <value_factory<element> Factory>
        requires std::copy_constructible<Factory>
    explicit dynamic(Factory factory)
        : element(std::make_shared<tracked_state>(as_value_factory<element>(std::move(factory)))) {}

    /** Creates a child factory that receives the new key when the source changes. */
    template <class Source, class Factory>
        requires std::copy_constructible<Source> && std::copy_constructible<Factory> &&
                 std::copy_constructible<detail::dynamic_key_t<Source>> && std::equality_comparable<detail::dynamic_key_t<Source>> &&
                 value_factory<Factory, element, const detail::dynamic_key_t<Source>&>
    dynamic(Source source, Factory factory)
        : element(std::make_shared<keyed_state<detail::dynamic_key_t<Source>>>(as_value_factory<detail::dynamic_key_t<Source>>(std::move(source)), std::move(factory))) {}

private:
    struct state : detail::content_node {
        std::shared_ptr<effect> binding;
        std::size_t generation = 0;
        std::size_t unmount_generation = 0;
        bool starting = false;

        bool current(std::size_t version) const { return context_ && generation == version; }

        virtual void refresh(std::size_t version) = 0;

        void mount(const detail::mount_context& context) override {
            const auto keep_alive = shared_from_this();
            const auto current_context = context;
            untracked([&] { node::mount(current_context); });

            if (!binding && !starting && context_) {
                const auto mounted = unmount_generation;
                struct reset_flag {
                    bool& value;
                    ~reset_flag() { value = false; }
                } reset{starting};
                starting = true;
                binding = std::make_shared<effect>([this] {
                    const auto keep_alive = shared_from_this();
                    const auto current_binding = binding;
                    const auto version = ++generation;

                    if (context_) {
                        refresh(version);
                    }
                });

                if (!context_ || unmount_generation != mounted) {
                    binding.reset();
                }
            }

            if (context_ && !binding && !starting) {
                const auto current = *context_;
                mount(current);
                return;
            }

            untracked([&] { mount_content(); });
        }

        void unmount() override {
            ++generation;
            ++unmount_generation;
            binding.reset();
            content_node::unmount();
        }

        void inspect(diagnostics& into) const override { into.kind("dynamic").child(content); }
    };

    struct tracked_state : state {
        explicit tracked_state(std::function<element()> factory) : factory(std::move(factory)) {}

        ~tracked_state() override { clear_content(); }

        std::function<element()> factory;

        void refresh(std::size_t version) override {
            auto replacement = factory();
            untracked([&] {
                if (current(version)) {
                    replace_content(std::move(replacement), !starting);
                }
            });
        }
    };

    template <class Key>
    struct keyed_state : state {
        keyed_state(std::function<Key()> source, std::function<element(const Key&)> factory)
            : source(std::move(source)), factory(std::move(factory)) {}

        ~keyed_state() override { clear_content(); }

        std::function<Key()> source;
        std::function<element(const Key&)> factory;
        std::shared_ptr<const Key> selected;

        void refresh(std::size_t version) override {
            auto value = source();
            untracked([&] {
                if (!current(version) || (selected && *selected == value)) {
                    return;
                }

                const auto next = std::make_shared<const Key>(std::move(value));
                auto replacement = factory(*next);

                if (current(version)) {
                    selected = next;
                    replace_content(std::move(replacement), !starting);
                }
            });
        }
    };
};

}
