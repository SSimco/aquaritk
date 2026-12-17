export module aqr.widgets:source;

import std;
import aqr.core;

namespace aqr {

/** A callable that can produce a value from the specified arguments. */
export template <class Func, class Value, class... Args>
concept value_factory = requires(Func& func, Args... args) {
    { std::invoke(func, std::forward<Args>(args)...) } -> std::convertible_to<Value>;
};

/** A plain value or a callable, including a signal, that can provide the value. */
export template <class Source, class Value, class... Args>
concept value_source =
    value_factory<Source, Value, Args...> ||
    std::convertible_to<Source, Value>;

namespace detail {

template <class Source, class Value, class Arguments, std::size_t... Indices>
consteval bool value_factory_accepts_arguments(std::index_sequence<Indices...>) {
    return value_factory<Source, Value, std::tuple_element_t<Indices, Arguments>...>;
}

template <class Source, class Value, class... Args>
consteval std::size_t value_factory_argument_count(bool prefer_nullary) {
    constexpr auto accepts = []<std::size_t... Counts>(std::index_sequence<Counts...>) {
        return std::array{value_factory_accepts_arguments<Source, Value, std::tuple<Args...>>(std::make_index_sequence<Counts>{})...};
    }(std::make_index_sequence<sizeof...(Args) + 1>{});

    for (std::size_t count = prefer_nullary ? 0 : 1; count < accepts.size(); ++count) {
        if (accepts[count]) {
            return count;
        }
    }

    return accepts[0] ? 0 : accepts.size();
}

}

/** A source that can provide a value with or without an available prefix of context arguments. */
export template <class Source, class Value, class... Args>
concept contextual_value_source = value_source<Source, Value> ||
                                  (detail::value_factory_argument_count<Source, Value, Args...>(true) <= sizeof...(Args));

/** Wraps a value source in a callable that returns the requested type. */
export template <class Value, class... Args, class Source>
    requires value_source<std::decay_t<Source>, Value, Args...>
auto as_value_factory(Source&& source) -> std::function<Value(Args...)> {
    if constexpr (value_factory<std::decay_t<Source>, Value, Args...>) {
        return std::forward<Source>(source);
    } else {
        return [value = Value(std::forward<Source>(source))](Args...) { return value; };
    }
}

/** Uses the shortest nonempty argument prefix. Falls back to a nullary call if no prefix matches. */
export template <class Value, class... Args, class Source>
    requires contextual_value_source<std::decay_t<Source>, Value, Args...>
auto as_contextual_value_factory(Source&& source) -> std::function<Value(Args...)> {
    constexpr auto count = detail::value_factory_argument_count<std::decay_t<Source>, Value, Args...>(false);

    if constexpr (count >= sizeof...(Args)) {
        return as_value_factory<Value, Args...>(std::forward<Source>(source));
    } else {
        return [fn = std::forward<Source>(source)](Args... args) mutable -> Value {
            auto arguments = std::forward_as_tuple(std::forward<Args>(args)...);
            return [&]<std::size_t... Indices>(std::index_sequence<Indices...>) -> Value {
                return std::invoke(fn, std::get<Indices>(std::move(arguments))...);
            }(std::make_index_sequence<count>{});
        };
    }
}

/**
    Calls argument factories only when the source function requires arguments.
    Prefers a nullary function when the source supports both forms.
*/
export template <class Value, class Source, class... ArgumentFactories>
    requires(std::invocable<std::decay_t<ArgumentFactories>&> && ...) &&
            contextual_value_source<std::decay_t<Source>, Value, std::invoke_result_t<std::decay_t<ArgumentFactories>&>...>
auto bind_value_factory(Source&& source, [[maybe_unused]] ArgumentFactories&&... arguments) -> std::function<Value()> {
    constexpr auto count = detail::value_factory_argument_count<std::decay_t<Source>, Value, std::invoke_result_t<std::decay_t<ArgumentFactories>&>...>(true);

    if constexpr (count == 0 || count > sizeof...(ArgumentFactories)) {
        return as_value_factory<Value>(std::forward<Source>(source));
    } else {
        return [fn = std::forward<Source>(source), factories = std::tuple<std::decay_t<ArgumentFactories>...>(std::forward<ArgumentFactories>(arguments)...)]() mutable -> Value {
            return [&]<std::size_t... Indices>(std::index_sequence<Indices...>) -> Value {
                return std::invoke(fn, std::invoke(std::get<Indices>(factories))...);
            }(std::make_index_sequence<count>{});
        };
    }
}

/** A binding, signal, or plain value that can provide writable state of the specified type. */
export template <class Source, class Value>
concept binding_source =
    std::same_as<std::remove_cvref_t<Source>, binding<Value>> ||
    std::same_as<std::remove_cvref_t<Source>, signal<Value>> ||
    std::convertible_to<Source, Value>;

/** Uses an existing binding or signal, or creates private signal state from a plain value. */
export template <class Value, binding_source<Value> Source>
binding<Value> as_binding(Source&& source) {
    if constexpr (std::same_as<std::remove_cvref_t<Source>, binding<Value>>) {
        return std::forward<Source>(source);
    } else if constexpr (std::same_as<std::remove_cvref_t<Source>, signal<Value>>) {
        return binding<Value>(std::forward<Source>(source));
    } else {
        return binding<Value>(signal<Value>(static_cast<Value>(std::forward<Source>(source))));
    }
}

template <class T>
struct source_value {
    using type = T;
};

template <class T>
struct source_value<signal<T>> {
    using type = T;
};

template <class T>
struct source_value<binding<T>> {
    using type = T;
};

/** The value type of a signal or binding, or the decayed value type itself. */
export template <class T>
using source_value_t =
    typename source_value<std::remove_cvref_t<T>>::type;

/** The element type of a collection supplied directly or through a signal or binding. */
export template <class Source>
using source_element_t =
    typename source_value_t<Source>::value_type;

}
