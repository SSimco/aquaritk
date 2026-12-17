export module aqr.gui:clipboard;

import std;
import aqr.core;
import aqr.image;
import aqr.platform;
import :window_services;

namespace aqr {

/** Why a clipboard request cannot supply the requested data. */
export enum class clipboard_error {
    /** No window can reach the clipboard, such as before aqr::run shows one. */
    unavailable,
    /** The clipboard holds nothing of the requested type. */
    not_offered,
    /** The clipboard image fails to decode. */
    undecodable,
};

/** The requested clipboard data, or a clipboard error. */
export template <class T>
using clipboard_result = std::expected<T, clipboard_error>;

/** Offers the image as PNG. Without PNG support, returns empty data. */
export clipboard_format png_clipboard_format(image source) {
    detail::require(!source.empty(), "Copying an image needs pixels");
    struct encoding {
        image source;
        std::vector<std::byte> png;
    };
    auto state = std::make_shared<encoding>(std::move(source));
    return {
        .mime_type = "image/png",
        .data = [state] {
            if (!state->source.empty()) {
                auto png = encode_png(state->source);
                state->png = png ? *std::move(png) : std::vector<std::byte>();
                state->source = {};
            }

            return state->png;
        },
    };
}

/** Offers UTF-8 text under the platform-independent text MIME type. */
export clipboard_format text_clipboard_format(std::string text) {
    const auto view = std::as_bytes(std::span(text));
    auto bytes = std::make_shared<const std::vector<std::byte>>(view.begin(), view.end());
    return {
        .mime_type = std::string(text_mime_type),
        .data = [bytes] { return *bytes; },
    };
}

}

namespace aqr::detail {

std::optional<std::string> pasted_image_type(std::span<const std::string> offered) {
    for (const auto type : decodable_mime_types()) {
        if (std::ranges::contains(offered, type)) {
            return std::string(type);
        }
    }

    return std::nullopt;
}

export void set_clipboard(const window_services* services, std::vector<clipboard_format> formats) {
    for (const auto& format : formats) {
        require(!format.mime_type.empty() && static_cast<bool>(format.data), "A clipboard format needs a MIME type and data");
    }

    if (services && services->set_clipboard) {
        services->set_clipboard(std::move(formats));
    }
}

export void set_clipboard_image(const window_services* services, image source) {
    auto format = png_clipboard_format(std::move(source));

    if (!std::ranges::contains(decodable_mime_types(), "image/png")) {
        set_clipboard(services, {});
        return;
    }

    set_clipboard(services, {std::move(format)});
}

export std::vector<std::string> clipboard_mime_types(const window_services* services) {
    return services && services->clipboard_mime_types ? services->clipboard_mime_types() : std::vector<std::string>();
}

export void request_clipboard(
    const window_services* services, std::string mime_type, std::function<void(clipboard_result<std::vector<std::byte>>)> on_data
) {
    require(!mime_type.empty() && static_cast<bool>(on_data), "A clipboard request needs a MIME type and a callback");

    if (!services || !services->request_clipboard) {
        invoke_callback(on_data, std::unexpected(clipboard_error::unavailable));
        return;
    }

    services->request_clipboard(std::move(mime_type), [on_data = std::move(on_data)](std::optional<std::vector<std::byte>> bytes) {
        if (!bytes) {
            invoke_callback(on_data, std::unexpected(clipboard_error::not_offered));
            return;
        }

        invoke_callback(on_data, *std::move(bytes));
    });
}

export void request_clipboard_image(const window_services* services, std::function<void(clipboard_result<image>)> on_image) {
    require(static_cast<bool>(on_image), "A clipboard request needs a callback");

    if (!services || !services->request_clipboard) {
        invoke_callback(on_image, std::unexpected(clipboard_error::unavailable));
        return;
    }

    const auto type = pasted_image_type(clipboard_mime_types(services));

    if (!type) {
        invoke_callback(on_image, std::unexpected(clipboard_error::not_offered));
        return;
    }

    request_clipboard(services, *type, [on_image = std::move(on_image)](clipboard_result<std::vector<std::byte>> bytes) {
        if (!bytes) {
            invoke_callback(on_image, std::unexpected(bytes.error()));
            return;
        }

        decode_image_async(*std::move(bytes), [on_image](std::expected<image, std::string> decoded) {
            if (!decoded) {
                invoke_callback(on_image, std::unexpected(clipboard_error::undecodable));
                return;
            }

            invoke_callback(on_image, *std::move(decoded));
        });
    });
}
}

namespace aqr {

/**
    Replaces the clipboard contents with the offered formats. Other applications choose which format
    to request. Uses the current input window or the main window. On Wayland, that window needs
    keyboard focus.
*/
export void set_clipboard(std::vector<clipboard_format> formats) {
    detail::set_clipboard(detail::input_or_main_window().get(), std::move(formats));
}

/** Replaces the clipboard with UTF-8 text. */
export void set_clipboard_text(std::string text) {
    if (const auto services = detail::input_or_main_window(); services && services->set_clipboard_text) {
        services->set_clipboard_text(std::move(text));
    }
}

/**
    Offers the image as PNG, which needs the library to be built with PNG support. Without it, the
    clipboard is left empty.
*/
export void set_clipboard_image(image source) {
    detail::set_clipboard_image(detail::input_or_main_window().get(), std::move(source));
}

/** The MIME types of the clipboard's content, in the order its owner offered them. */
export std::vector<std::string> clipboard_mime_types() {
    return detail::clipboard_mime_types(detail::input_or_main_window().get());
}

/** Returns whether the clipboard offers an image type this build can decode. */
export bool clipboard_has_image() {
    return detail::pasted_image_type(clipboard_mime_types()).has_value();
}

/**
    Requests one clipboard MIME type through the current input window or the main window.
    Clipboard request callbacks run on the UI thread. They can run before the request returns, for
    example when the application owns the clipboard data or the clipboard is unavailable.
    The callback receives the requested bytes or a clipboard error.
    Use `aqr::text_mime_type` to accept text under the platform's supported text types.
*/
export void request_clipboard(std::string mime_type, std::function<void(clipboard_result<std::vector<std::byte>>)> on_data) {
    detail::request_clipboard(detail::input_or_main_window().get(), std::move(mime_type), std::move(on_data));
}

/** Calls back with empty text when the clipboard holds no text. */
export void request_clipboard_text(std::function<void(std::string)> on_text) {
    detail::require(static_cast<bool>(on_text), "A clipboard request needs a callback");
    const auto services = detail::input_or_main_window();

    if (!services || !services->request_clipboard_text) {
        detail::invoke_callback(on_text, std::string{});
        return;
    }

    services->request_clipboard_text([on_text = std::move(on_text)](std::string text) {
        detail::invoke_callback(on_text, std::move(text));
    });
}

/** Requests the first supported image type, decodes it off the UI thread, and delivers the result on the UI thread. */
export void request_clipboard_image(std::function<void(clipboard_result<image>)> on_image) {
    detail::request_clipboard_image(detail::input_or_main_window().get(), std::move(on_image));
}

}
