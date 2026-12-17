export module aqr.platform;

import std;

export import aqr.core;
export import :wait;
export import :event_source;
export import :window;
export import :input;
export import :file_dialog;
export import :standard_paths;
export import :settings;
export import :accessibility;
export import :tray;
export import :notification;
export import :wake;
export import :desktop;

namespace aqr::detail {

std::expected<display_backend_kind, std::string> configured_display_backend(display_backend_kind selected);

}
