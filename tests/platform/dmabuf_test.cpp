#include <catch2/catch_test_macros.hpp>

#include <fcntl.h>
#include <linux/udmabuf.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#include "../harness/harness.hpp"

import aqr.gfx;
import std;

#include "../device_fixture.hpp"

namespace {

// A linear buffer in memory that the test writes, shared as a DMA-BUF through udmabuf. Rows are
// 256-byte aligned, as AMD GPUs need for linear images.
class dmabuf_test_buffer {
public:
    dmabuf_test_buffer(int width, int height) : width_(width), height_(height), stride_((static_cast<std::size_t>(width) * 4 + 255) / 256 * 256) {
        const auto page = static_cast<std::size_t>(sysconf(_SC_PAGESIZE));
        size_ = (stride_ * static_cast<std::size_t>(height) + page - 1) / page * page;
        memfd_ = memfd_create("aqr-dmabuf-test", MFD_ALLOW_SEALING | MFD_CLOEXEC);

        if (memfd_ < 0 || ftruncate(memfd_, static_cast<off_t>(size_)) != 0 || fcntl(memfd_, F_ADD_SEALS, F_SEAL_SHRINK) != 0) {
            return;
        }

        void* mapped = mmap(nullptr, size_, PROT_READ | PROT_WRITE, MAP_SHARED, memfd_, 0);

        if (mapped == MAP_FAILED) {
            return;
        }

        pixels_ = static_cast<std::uint8_t*>(mapped);
        const int device = open("/dev/udmabuf", O_RDWR | O_CLOEXEC);

        if (device < 0) {
            return;
        }

        udmabuf_create request = {.memfd = static_cast<std::uint32_t>(memfd_), .flags = UDMABUF_FLAGS_CLOEXEC, .offset = 0, .size = size_};
        dmabuf_ = ioctl(device, UDMABUF_CREATE, &request);
        close(device);
    }

    dmabuf_test_buffer(const dmabuf_test_buffer&) = delete;
    dmabuf_test_buffer& operator=(const dmabuf_test_buffer&) = delete;

    ~dmabuf_test_buffer() {
        if (dmabuf_ >= 0) {
            close(dmabuf_);
        }

        if (pixels_) {
            munmap(pixels_, size_);
        }

        if (memfd_ >= 0) {
            close(memfd_);
        }
    }

    bool valid() const { return dmabuf_ >= 0; }

    void fill(std::array<std::uint8_t, 4> bytes) {
        for (std::size_t y = 0; y < static_cast<std::size_t>(height_); ++y) {
            for (std::size_t x = 0; x < static_cast<std::size_t>(width_); ++x) {
                std::ranges::copy(bytes, pixels_ + y * stride_ + x * 4);
            }
        }
    }

    aqr::dmabuf_frame frame(std::uint32_t fourcc, int* released = nullptr) const {
        return {
            .width = width_,
            .height = height_,
            .fourcc = fourcc,
            .modifier = aqr::detail::drm_mod_linear,
            .planes = {{.fd = dmabuf_, .offset = 0, .stride = static_cast<std::uint32_t>(stride_)}},
            .release = [released] {
                if (released) {
                    ++*released;
                }
            },
        };
    }

private:
    int width_;
    int height_;
    std::size_t stride_;
    std::size_t size_ = 0;
    int memfd_ = -1;
    int dmabuf_ = -1;
    std::uint8_t* pixels_ = nullptr;
};

std::array<int, 3> dmabuf_pixel(const aqr::pixel_image& image, int x, int y) {
    const auto* found = image.rgba.data() + (std::ptrdiff_t{y} * image.width + x) * 4;
    return {found[0], found[1], found[2]};
}

aqr::graphics_device dmabuf_device() {
    auto device = test_device();
    const aqr::dmabuf_format wanted{aqr::detail::drm_argb8888, aqr::detail::drm_mod_linear};

    if (!std::ranges::contains(device.dmabuf_formats(), wanted)) {
        SKIP("The device can't draw linear ARGB8888 DMA-BUFs.");
    }

    return device;
}

}

TEST_CASE("gfx.dmabuf_frames_abort_when_invalid", "[gfx]") {
    const aqr::external_image shown;
    const aqr::dmabuf_frame valid{.width = 2, .height = 2, .fourcc = aqr::detail::drm_argb8888, .planes = {{.fd = 0, .stride = 8}}};
    CHECK_ABORTS(shown.update(aqr::dmabuf_frame{.width = 2, .height = 2, .fourcc = 0, .planes = {{.fd = 0, .stride = 8}}}));
    CHECK_ABORTS(shown.update(aqr::dmabuf_frame{.width = 2, .height = 2, .fourcc = valid.fourcc}));
    CHECK_ABORTS(shown.update(aqr::dmabuf_frame{.width = 2, .height = 2, .fourcc = valid.fourcc, .planes = {{.fd = -1, .stride = 8}}}));
    CHECK_ABORTS(shown.update(aqr::dmabuf_frame{.width = 2, .height = 2, .fourcc = valid.fourcc, .planes = {{.fd = 0, .stride = 4}}}));
    CHECK_ABORTS(shown.update(aqr::dmabuf_frame{.width = 0, .height = 2, .fourcc = valid.fourcc, .planes = {{.fd = 0, .stride = 8}}}));
}

TEST_CASE("gfx.dmabuf_formats", "[display][gfx]") {
    const auto device = test_device();

    for (const aqr::dmabuf_format& format : device.dmabuf_formats()) {
        CHECK(aqr::detail::pixel_format_of(format.fourcc).has_value());
    }

    if (device.backend() == aqr::graphics_backend::software) {
        CHECK(std::ranges::contains(device.dmabuf_formats(), aqr::dmabuf_format{aqr::detail::drm_xbgr8888, aqr::detail::drm_mod_linear}));
    }
}

TEST_CASE("gfx.render_dmabuf", "[display][gfx]") {
    const auto device = dmabuf_device();
    dmabuf_test_buffer argb(4, 4);
    dmabuf_test_buffer xbgr(4, 4);

    if (!argb.valid() || !xbgr.valid()) {
        SKIP("udmabuf isn't available.");
    }

    int released = 0;
    argb.fill({0, 0, 255, 255});
    xbgr.fill({0, 255, 0, 0});
    const aqr::external_image first;
    const aqr::external_image second;
    first.update(argb.frame(aqr::detail::drm_argb8888, &released));
    second.update(xbgr.frame(aqr::detail::drm_xbgr8888));

    {
        aqr::canvas frame(device.atlas(), 1);
        frame.draw_external({0, 0, 4, 4}, first);
        frame.draw_external({4, 0, 4, 4}, second);
        const auto image = device.render_to_image(frame, 8, 4);
        REQUIRE(image.has_value());
        CHECK(dmabuf_pixel(*image, 1, 1) == std::array{255, 0, 0});
        CHECK(dmabuf_pixel(*image, 5, 1) == std::array{0, 255, 0});
    }

    CHECK(released == 0);
    argb.fill({255, 0, 0, 255});
    first.update(argb.frame(aqr::detail::drm_argb8888, &released));
    CHECK(released == 1);

    aqr::canvas frame(device.atlas(), 1);
    frame.draw_external({0, 0, 4, 4}, first);
    const auto image = device.render_to_image(frame, 4, 4);
    REQUIRE(image.has_value());
    CHECK(dmabuf_pixel(*image, 1, 1) == std::array{0, 0, 255});
}

TEST_CASE("gfx.dmabuf_imports_follow_buffers", "[display][vulkan][gfx]") {
    auto device = test_device(aqr::graphics_backend::vulkan);

    if (!std::ranges::contains(device.dmabuf_formats(), aqr::dmabuf_format{aqr::detail::drm_argb8888, aqr::detail::drm_mod_linear})) {
        SKIP("The device can't draw linear ARGB8888 DMA-BUFs.");
    }

    std::array<dmabuf_test_buffer, 2> buffers{dmabuf_test_buffer(8, 8), dmabuf_test_buffer(8, 8)};

    if (!buffers[0].valid() || !buffers[1].valid()) {
        SKIP("udmabuf isn't available.");
    }

    const aqr::canvas empty(device.atlas(), 1);
    CHECK(device.render_to_image(empty, 1, 1).has_value());
    const std::size_t before = aqr::detail::texture_count(device);
    int released = 0;
    {
        const aqr::external_image shown;

        for (int index = 0; index < 10; ++index) {
            auto& buffer = buffers[static_cast<std::size_t>(index % 2)];
            buffer.fill({0, 0, static_cast<std::uint8_t>(100 + index * 10), 255});
            shown.update(buffer.frame(aqr::detail::drm_argb8888, &released));
            aqr::canvas frame(device.atlas(), 1);
            frame.draw_external({0, 0, 8, 8}, shown);
            const auto image = device.render_to_image(frame, 8, 8);
            REQUIRE(image.has_value());
            CHECK(dmabuf_pixel(*image, 4, 4)[0] == 100 + index * 10);
            CHECK(aqr::detail::texture_count(device) == before + std::min(index + 1, 2));
        }

        CHECK(released == 9);
    }
    CHECK(released == 10);
    CHECK(device.render_to_image(empty, 1, 1).has_value());
    CHECK(aqr::detail::texture_count(device) == before);
}

TEST_CASE("gfx.drm_nodes", "[display][gfx]") {
    const auto device = test_device();
    const auto nodes = device.drm_nodes();

    if (device.backend() == aqr::graphics_backend::software) {
        CHECK_FALSE(nodes.has_value());
        return;
    }

    if (!nodes) {
        SKIP("The Vulkan driver doesn't report its DRM device.");
    }

    CHECK(std::filesystem::exists(nodes->primary));
    CHECK(nodes->render.filename().string().starts_with("renderD"));
}
