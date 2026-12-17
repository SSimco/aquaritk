export module aqr.core:callback;

import std;

namespace aqr::detail {

export template <class F, class... Args>
auto invoke_callback(F&& callback, Args&&... args) noexcept -> std::invoke_result_t<F, Args...> {
    return std::invoke(std::forward<F>(callback), std::forward<Args>(args)...);
}

}
