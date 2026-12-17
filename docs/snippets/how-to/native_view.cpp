import aqr;
import std;

// --8<-- [start:handles]
std::string describe(const aqr::native_handles& handles) {
    if (const auto* wayland = std::get_if<aqr::wayland_handles>(&handles)) {
        const auto* surface = static_cast<const void*>(wayland->surface);
        return std::format("Wayland surface {}", surface);
    }

    if (const auto* x11 = std::get_if<aqr::x11_handles>(&handles)) {
        return std::format("X11 window {}", x11->window);
    }

    const auto& win32 = std::get<aqr::win32_handles>(handles);
    return std::format("Win32 window {}", win32.window);
}
// --8<-- [end:handles]

std::string describe(aqr::native_view_size size) {
    return std::format("{}x{} pixels at scale {}", size.width, size.height, size.scale);
}

int main(int, char**) {
    const aqr::signal status = std::string("Waiting for the surface");

    // --8<-- [start:view]
    const auto on_attach = [status](const aqr::native_handles& handles, aqr::native_view_size size) {
        // Create your swapchain or context here, from the handles.
        status.set(describe(handles) + ", " + describe(size));
    };

    const auto on_resize = [status](aqr::native_view_size size) {
        // Resize your buffers here.
        status.set("Resized to " + describe(size));
    };

    const auto on_visible = [status](bool visible) {
        // Pause or resume rendering here.
        status.set(visible ? "Shown" : "Hidden");
    };

    const auto on_detach = [status] {
        // Stop rendering and release everything made from the handles here.
        status.set("Detached");
    };

    const auto view =
        aqr::native_view()
            .preferred_size(aqr::size{320, 200})
            .on_attach(on_attach)
            .on_resize(on_resize)
            .on_visible(on_visible)
            .on_detach(on_detach)
            .on_error([status](const std::string& message) { status.set(message); });
    // --8<-- [end:view]

    const auto content =
        aqr::column(
            aqr::label([status] { return status(); }),
            view
        )
            .spacing(8)
            .padding(aqr::insets::uniform(16));

    const auto shown =
        aqr::window(content)
            .title("Native view")
            .size(aqr::size{420, 320});
    return aqr::run(shown);
}
