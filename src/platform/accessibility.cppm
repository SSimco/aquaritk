export module aqr.platform:accessibility;

import std;
import aqr.core;
import aqr.a11y;
import :window;
import :wait;

namespace aqr::detail {

export class accessibility_backend {
public:
    virtual ~accessibility_backend() = default;

    // Attach before the first assistive technology query and keep the native handle valid until detachment.
    virtual void attach_window(a11y::node_id id, native_window_token window) = 0;
    virtual void detach_window(a11y::node_id id) = 0;

    virtual std::optional<wait_source> source() const = 0;
    virtual std::optional<std::chrono::steady_clock::time_point> deadline() const = 0;
    virtual std::vector<a11y::action_request> dispatch() = 0;
    virtual bool active() const = 0;
    virtual void update(a11y::tree_update changes) = 0;
};

// The first assistive technology query calls build_tree on the UI thread.
export std::expected<std::unique_ptr<accessibility_backend>, std::string> connect_accessibility(std::function<a11y::tree_update()> build_tree);

}
