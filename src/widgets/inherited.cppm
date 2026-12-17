export module aqr.widgets:inherited;

import std;
import aqr.core;

namespace aqr::detail {

export class inherited_values {
public:
    template <class T>
    const signal<T>* find() const {
        const entry* found = find_entry(&key<T>);
        return found ? static_cast<const signal<T>*>(found->value.get()) : nullptr;
    }

    template <class T>
    inherited_values with(signal<T> source) const {
        auto next = std::make_shared<std::vector<entry>>();

        if (entries_) {
            next->reserve(entries_->size() + 1);

            for (const auto& item : *entries_) {
                if (item.key != &key<T>) {
                    next->push_back(item);
                }
            }
        }

        next->push_back({
            .key = &key<T>,
            .value = std::make_shared<const signal<T>>(std::move(source)),
            .same = [](const void* left, const void* right) {
                return static_cast<const signal<T>*>(left)->same_source(*static_cast<const signal<T>*>(right));
            },
        });
        inherited_values result;
        result.entries_ = std::move(next);
        return result;
    }

    bool operator==(const inherited_values& other) const {
        if (entries_ == other.entries_) {
            return true;
        }

        if (size() != other.size()) {
            return false;
        }

        for (const auto& item : *entries_) {
            const entry* match = other.find_entry(item.key);

            if (!match || !item.same(item.value.get(), match->value.get())) {
                return false;
            }
        }

        return true;
    }

private:
    struct entry {
        const void* key;
        std::shared_ptr<const void> value;
        bool (*same)(const void*, const void*);
    };

    template <class T>
    static constexpr char key = 0;

    std::size_t size() const { return entries_ ? entries_->size() : 0; }

    const entry* find_entry(const void* wanted) const {
        if (!entries_) {
            return nullptr;
        }

        const auto found = std::ranges::find(*entries_, wanted, &entry::key);
        return found == entries_->end() ? nullptr : &*found;
    }

    std::shared_ptr<const std::vector<entry>> entries_;
};

template <std::default_initializable T>
const signal<T>& inherited_source(const inherited_values* values) {
    if (const auto* found = values ? values->find<T>() : nullptr) {
        return *found;
    }

    thread_local const signal<T> defaults{T{}};
    return defaults;
}

template <std::default_initializable T>
read_only_signal<T> inherited_or_default(const inherited_values* values) {
    return read_only_signal<T>(inherited_source<T>(values));
}

const inherited_values*& active_inherited() {
    thread_local const inherited_values* values = nullptr;
    return values;
}

class inherited_scope {
public:
    explicit inherited_scope(const inherited_values& values) : previous_(std::exchange(active_inherited(), &values)) {}

    ~inherited_scope() { active_inherited() = previous_; }

    inherited_scope(const inherited_scope&) = delete;
    inherited_scope& operator=(const inherited_scope&) = delete;

private:
    const inherited_values* previous_;
};
}

namespace aqr {

/**
    Returns the nearest value of type `T` that `aqr::provide` gives, while a style function runs.
    Elsewhere, or without a provider, it returns `T{}`. A style that calls it updates when the value
    changes.
*/
export template <std::default_initializable T>
const T& inherited() {
    return detail::inherited_source<T>(detail::active_inherited())();
}

/**
    Returns a signal with the nearest value of type `T` that `aqr::provide` gives, while a style
    function runs. Keep it to read that value after the style function returns. Elsewhere, or
    without a provider, the signal holds `T{}`.
*/
export template <std::default_initializable T>
read_only_signal<T> inherited_signal() {
    return detail::inherited_or_default<T>(detail::active_inherited());
}

}
