module;

#include <sys/mman.h>
#include <unistd.h>

#include <xcb/present.h>
#include <xcb/shm.h>
#include <xcb/xcb.h>

module aqr.platform;

import std;
import :x11;

namespace aqr::detail {

namespace {

// PutImage's request header, which counts against the maximum request length.
constexpr std::uint32_t put_image_header = 24;

const xcb_visualtype_t* find_visual(const xcb_screen_t& screen, xcb_visualid_t id) {
    for (auto depths = xcb_screen_allowed_depths_iterator(&screen); depths.rem > 0; xcb_depth_next(&depths)) {
        for (auto visuals = xcb_depth_visuals_iterator(depths.data); visuals.rem > 0; xcb_visualtype_next(&visuals)) {
            if (visuals.data->visual_id == id) {
                return visuals.data;
            }
        }
    }

    return nullptr;
}

std::optional<std::uint8_t> bits_per_pixel(const xcb_setup_t& setup, std::uint8_t depth) {
    for (auto formats = xcb_setup_pixmap_formats_iterator(&setup); formats.rem > 0; xcb_format_next(&formats)) {
        if (formats.data->depth == depth) {
            return formats.data->bits_per_pixel;
        }
    }

    return std::nullopt;
}

}

x11_software_surface::x11_software_surface(std::shared_ptr<x11_display> display, x11_surface& surface, bool alpha)
    : display_(std::move(display)), surface_(&surface), alpha_(alpha && surface.depth == 32) {
    surface.software = this;
    xcb_connection_t* connection = display_->connection;
    gc_ = xcb_generate_id(connection);
    const std::uint32_t exposures = 0;
    xcb_create_gc(connection, gc_, surface.window, XCB_GC_GRAPHICS_EXPOSURES, &exposures);

    // Servers read ZPixmap data in their own byte order. Little-endian 0xAARRGGBB is BGRA in memory.
    if (const auto* visual = find_visual(*display_->screen, surface.visual)) {
        bgra_ = visual->red_mask != 0xff;
    }

    swap_bytes_ = xcb_get_setup(connection)->image_byte_order == XCB_IMAGE_ORDER_MSB_FIRST;
}

x11_software_surface::~x11_software_surface() {
    if (surface_) {
        surface_->software = nullptr;
    }

    for (auto& buffer : slots_) {
        release(buffer);
    }

    xcb_free_gc(display_->connection, gc_);
    display_->flush();
}

bool x11_software_surface::supports_alpha() const {
    return alpha_ && display_->composited;
}

void x11_software_surface::release(slot& buffer) {
    xcb_connection_t* connection = display_->connection;

    if (buffer.pixmap) {
        xcb_free_pixmap(connection, std::exchange(buffer.pixmap, 0));
    }

    if (buffer.segment) {
        xcb_shm_detach(connection, std::exchange(buffer.segment, 0));
        munmap(buffer.pixels.data(), buffer.pixels.size());
    }

    buffer.pixels = {};
    buffer.memory.clear();
    buffer.memory.shrink_to_fit();
    buffer.width = 0;
    buffer.height = 0;
    buffer.uploading = false;
    buffer.presenting = false;
}

std::expected<void, std::string> x11_software_surface::allocate(slot& buffer, int width, int height) {
    release(buffer);
    xcb_connection_t* connection = display_->connection;
    const std::size_t bytes = static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4;

    if (display_->shm_fd) {
        const int fd = memfd_create("aqr-frame", MFD_CLOEXEC);

        if (fd < 0) {
            return std::unexpected("Cannot create shared memory.");
        }

        void* mapped = MAP_FAILED;

        if (ftruncate(fd, static_cast<off_t>(bytes)) == 0) {
            mapped = mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        }

        if (mapped == MAP_FAILED) {
            close(fd);
            return std::unexpected("Cannot map shared memory.");
        }

        buffer.segment = xcb_generate_id(connection);
        // xcb closes the descriptor once it sends the request.
        xcb_shm_attach_fd(connection, buffer.segment, fd, 0);
        buffer.pixels = {static_cast<std::uint8_t*>(mapped), bytes};
    } else {
        buffer.memory.resize(bytes);
        buffer.pixels = buffer.memory;
    }

    buffer.pixmap = xcb_generate_id(connection);
    xcb_create_pixmap(connection, surface_->depth, buffer.pixmap, surface_->window, static_cast<std::uint16_t>(width), static_cast<std::uint16_t>(height));
    buffer.width = width;
    buffer.height = height;
    return {};
}

std::expected<std::optional<software_buffer>, std::string> x11_software_surface::acquire(int width, int height) {
    if (!surface_) {
        return std::unexpected("The window is gone.");
    }

    if (width <= 0 || height <= 0 || width > std::numeric_limits<std::uint16_t>::max() || height > std::numeric_limits<std::uint16_t>::max()) {
        return std::unexpected("X11 pixmaps can't have this size.");
    }

    if (bits_per_pixel(*xcb_get_setup(display_->connection), surface_->depth) != 32) {
        return std::unexpected("The X server's pixel format for this window isn't 32 bits per pixel.");
    }

    for (auto& buffer : slots_) {
        if (&buffer == retained_ || buffer.uploading || buffer.presenting) {
            continue;
        }

        if (buffer.width != width || buffer.height != height) {
            if (auto allocated = allocate(buffer, width, height); !allocated) {
                return std::unexpected(allocated.error());
            }
        }

        acquired_ = &buffer;
        return software_buffer{width, height, static_cast<std::size_t>(width) * 4, buffer.pixels, bgra_};
    }

    return std::optional<software_buffer>{};
}

void x11_software_surface::upload(slot& buffer) {
    xcb_connection_t* connection = display_->connection;
    const auto width = static_cast<std::uint16_t>(buffer.width);
    const auto height = static_cast<std::uint16_t>(buffer.height);

    if (buffer.segment) {
        xcb_shm_put_image(
            connection, buffer.pixmap, gc_, width, height, 0, 0, width, height, 0, 0, surface_->depth, XCB_IMAGE_FORMAT_Z_PIXMAP, 1, buffer.segment, 0
        );
        buffer.uploading = true;
        return;
    }

    const std::size_t stride = static_cast<std::size_t>(buffer.width) * 4;
    const std::size_t rows = std::max<std::size_t>(1, (display_->maximum_request_bytes - put_image_header) / stride);

    for (std::size_t top = 0; top < static_cast<std::size_t>(buffer.height); top += rows) {
        const std::size_t count = std::min(rows, static_cast<std::size_t>(buffer.height) - top);
        xcb_put_image(
            connection, XCB_IMAGE_FORMAT_Z_PIXMAP, buffer.pixmap, gc_, width, static_cast<std::uint16_t>(count), 0, static_cast<std::int16_t>(top), 0,
            surface_->depth, static_cast<std::uint32_t>(count * stride), buffer.pixels.data() + top * stride
        );
    }
}

std::expected<void, std::string> x11_software_surface::submit() {
    slot& buffer = *std::exchange(acquired_, nullptr);

    if (!surface_) {
        return {};
    }

    if (swap_bytes_) {
        for (std::size_t index = 0; index + 3 < buffer.pixels.size(); index += 4) {
            std::swap(buffer.pixels[index], buffer.pixels[index + 3]);
            std::swap(buffer.pixels[index + 1], buffer.pixels[index + 2]);
        }
    }

    upload(buffer);
    xcb_connection_t* connection = display_->connection;

    if (display_->present.present) {
        xcb_present_pixmap(
            connection, surface_->window, buffer.pixmap, 0, XCB_NONE, XCB_NONE, 0, 0, XCB_NONE, XCB_NONE, XCB_NONE, XCB_PRESENT_OPTION_NONE, 0, 0, 0, 0,
            nullptr
        );
        buffer.presenting = true;
    } else {
        xcb_copy_area(
            connection, buffer.pixmap, surface_->window, gc_, 0, 0, 0, 0, static_cast<std::uint16_t>(buffer.width), static_cast<std::uint16_t>(buffer.height)
        );
    }

    retained_ = &buffer;
    display_->flush();
    return {};
}

void x11_software_surface::ready() {
    if (ready_) {
        invoke_callback(ready_);
    }
}

void x11_software_surface::uploaded(std::uint32_t segment) {
    for (auto& buffer : slots_) {
        if (buffer.segment == segment && buffer.uploading) {
            buffer.uploading = false;
            ready();
            return;
        }
    }
}

void x11_software_surface::idle(std::uint32_t pixmap) {
    for (auto& buffer : slots_) {
        if (buffer.pixmap == pixmap && buffer.presenting) {
            buffer.presenting = false;
            ready();
            return;
        }
    }
}

void x11_software_surface::expose(int x, int y, int width, int height) {
    if (!surface_ || !retained_ || !retained_->pixmap) {
        return;
    }

    const int right = std::min(x + width, retained_->width);
    const int bottom = std::min(y + height, retained_->height);

    if (right <= x || bottom <= y) {
        return;
    }

    xcb_copy_area(
        display_->connection, retained_->pixmap, surface_->window, gc_, static_cast<std::int16_t>(x), static_cast<std::int16_t>(y), static_cast<std::int16_t>(x),
        static_cast<std::int16_t>(y), static_cast<std::uint16_t>(right - x), static_cast<std::uint16_t>(bottom - y)
    );
    display_->flush();
}

}
