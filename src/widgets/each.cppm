export module aqr.widgets:each;

import std;
import aqr.core;
import aqr.gfx;
import aqr.layout;
import :source;
import :widget;
import :container;
import :list_model;

namespace aqr {

namespace detail {

template <class Source, bool = std::invocable<Source&>>
struct list_source_traits {
    using range_type = Source;
};

template <class Source>
struct list_source_traits<Source, true> {
    using range_type = std::invoke_result_t<Source&>;
};

export template <class Source>
using list_range_t = typename list_source_traits<Source>::range_type;

export template <class Source>
using list_value_t = std::ranges::range_value_t<list_range_t<Source>>;

export template <class Key>
concept list_key = std::copyable<Key> && std::equality_comparable<Key> && requires(const Key& key) {
    { std::hash<Key>{}(key) } -> std::convertible_to<std::size_t>;
};

}

/** Builds one child per keyed item and retains the child while its key remains in the source. */
export template <std::copyable T, detail::list_key Key>
class each : public element {
    struct source_entry {
        std::optional<Key> key;
        std::variant<T, signal<T>> value;
    };

public:
    /** Builds children from a range and a function that provides a stable key for each value. */
    template <class Source, class KeyFunction, value_factory<element, signal<T>> Factory>
        requires std::ranges::input_range<detail::list_range_t<Source>> &&
                 std::same_as<detail::list_value_t<Source>, T> && value_factory<KeyFunction, Key, const T&>
    each(Source source, KeyFunction key, Factory factory)
        : element(std::make_shared<state>([source = std::move(source)]() mutable {
              auto values = [&] {
                  if constexpr (std::invocable<Source&>) {
                      return std::ranges::to<std::vector<T>>(std::invoke(source));
                  } else {
                      return std::ranges::to<std::vector<T>>(source);
                  }
              }();
              return untracked([&] {
                  std::vector<source_entry> entries;
                  entries.reserve(values.size());

                  for (auto&& value : values) {
                      entries.push_back({std::nullopt, T(std::move(value))});
                  }

                  return entries;
              });
          },
                                          std::move(factory), as_value_factory<Key, const T&>(std::move(key)))) {}

    /** Builds children from the items of a list model, retaining the model's stable keys. */
    template <value_factory<element, signal<T>> Factory>
        requires std::same_as<Key, model_key>
    each(list_model<T> model, Factory factory)
        : element(std::make_shared<state>([model = std::move(model)] {
              const auto& values = detail::list_model_access::entries(model);
              std::vector<source_entry> entries;
              entries.reserve(values.size());

              for (const auto& value : values) {
                  entries.push_back({value.key, value.item});
              }

              return entries;
          },
                                          std::move(factory))) {}

private:
    struct entry {
        entry(Key key, signal<T> item) : key(std::move(key)), item(std::move(item)) {}

        Key key;
        signal<T> item;
        element child;
        std::size_t mount_version = 0;
        bool active = false;
    };

    struct state : detail::container_node {
        state(std::function<std::vector<source_entry>()> source, std::function<element(signal<T>)> factory, std::function<Key(const T&)> key = {})
            : container_node("each", axis::vertical, {}, true),
              source(std::move(source)), factory(std::move(factory)), key(std::move(key)) {}

        ~state() override {
            for (const auto& child : children) {
                detail::element_access::unmount(child);
            }
        }

        std::function<std::vector<source_entry>()> source;
        std::function<element(signal<T>)> factory;
        std::function<Key(const T&)> key;
        std::vector<std::shared_ptr<entry>> entries;
        std::shared_ptr<effect> binding;
        std::optional<std::vector<source_entry>> requested;
        std::size_t mount_version = 1;
        bool starting = false;
        bool reconciling = false;

        void reconcile(std::vector<source_entry> values) {
            if (reconciling) {
                requested = std::move(values);
                return;
            }

            struct reset_flag {
                bool& value;
                ~reset_flag() { value = false; }
            } reset{reconciling};
            reconciling = true;

            for (;;) {
                requested.reset();
                apply(std::move(values));

                if (!context_ || !requested) {
                    break;
                }

                values = std::move(*requested);
            }
        }

        void apply(std::vector<source_entry> values) {
            std::unordered_set<Key> unique_keys;
            unique_keys.reserve(values.size());

            for (auto& value : values) {
                if (!value.key) {
                    value.key = key(std::get<T>(value.value));
                }

                detail::require(unique_keys.insert(*value.key).second, "List keys must be unique.");
            }

            if (!context_) {
                return;
            }

            std::unordered_map<Key, std::shared_ptr<entry>> previous;
            previous.reserve(entries.size());

            for (const auto& current : entries) {
                previous.emplace(current->key, current);
            }

            std::vector<std::shared_ptr<entry>> next;
            next.reserve(values.size());
            std::vector<element> next_children;
            next_children.reserve(values.size());

            for (auto& value : values) {
                if (const auto found = previous.find(*value.key); found != previous.end()) {
                    next.push_back(found->second);
                } else {
                    auto item = std::visit([](auto& value) -> signal<T> {
                        if constexpr (std::same_as<std::remove_cvref_t<decltype(value)>, T>) {
                            return signal<T>(std::move(value));
                        } else {
                            return value;
                        }
                    },
                                           value.value);
                    auto added = std::make_shared<entry>(*value.key, std::move(item));
                    added->child = factory(added->item);
                    next.push_back(std::move(added));
                }

                if (!context_) {
                    return;
                }

                next_children.push_back(next.back()->child);
            }

            const bool structure_changed = entries != next;
            const auto old_entries = std::exchange(entries, std::move(next));

            for (const auto& current : entries) {
                current->active = true;
            }

            for (const auto& removed : old_entries) {
                if (!unique_keys.contains(removed->key)) {
                    removed->active = false;
                }
            }

            if (structure_changed) {
                children = std::move(next_children);
                invalidate_layout();
            }

            for (const auto& [current, value] : std::views::zip(entries, values)) {
                if (previous.contains(*value.key)) {
                    if (auto* replaced = std::get_if<T>(&value.value)) {
                        current->item.set(std::move(*replaced));
                    }
                }
            }

            for (const auto& removed : old_entries) {
                if (!removed->active) {
                    detail::element_access::unmount(removed->child);
                }
            }

            if (!starting) {
                mount_entries();
            }
        }

        void mount_entries() {
            const auto current_entries = entries;

            for (const auto& current : current_entries) {
                if (!context_) {
                    break;
                }

                if (!current->active || current->mount_version == mount_version) {
                    continue;
                }

                const auto context = *context_;
                current->mount_version = mount_version;
                detail::element_access::mount(current->child, context);
            }
        }

        void mount(const detail::mount_context& context) override {
            const auto keep_alive = shared_from_this();
            const auto current_context = context;

            if (!context_ || context_->inherited != current_context.inherited || updates_ != current_context.updates) {
                ++mount_version;
            }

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

                    auto values = source();

                    if (context_) {
                        untracked([&] { reconcile(std::move(values)); });
                    }
                });

                if (!context_) {
                    binding.reset();
                }
            }

            if (context_) {
                untracked([&] { mount_entries(); });
            }
        }

        void unmount() override {
            binding.reset();
            requested.reset();
            ++mount_version;
            container_node::unmount();
        }
    };
};

/** Deduces item and key types from the range and key function. */
export template <class Source, class KeyFunction, class Factory>
each(Source, KeyFunction, Factory)
    -> each<detail::list_value_t<Source>, std::remove_cvref_t<std::invoke_result_t<KeyFunction&, const detail::list_value_t<Source>&>>>;

/** Uses the value type and stable key type of the list model. */
export template <class T, class Factory>
each(list_model<T>, Factory) -> each<T, model_key>;

}
