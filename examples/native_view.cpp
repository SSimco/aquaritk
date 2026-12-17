import aqr;
import std;
import vulkan;

using result = std::expected<void, std::string>;

using surface_result = std::expected<vk::raii::SurfaceKHR, vk::Result>;

#ifdef _WIN32
const char* surface_extension(const aqr::native_handles&) {
    return vk::KHRWin32SurfaceExtensionName;
}

surface_result create_surface(const vk::raii::Instance& instance, const aqr::native_handles& handles) {
    const auto& win32 = std::get<aqr::win32_handles>(handles);
    using create_info = vk::Win32SurfaceCreateInfoKHR;
    return instance.createWin32SurfaceKHR({
        .hinstance = static_cast<decltype(create_info::hinstance)>(win32.instance),
        .hwnd = static_cast<decltype(create_info::hwnd)>(win32.window),
    });
}
#else
const char* surface_extension(const aqr::native_handles& handles) {
    if (std::holds_alternative<aqr::x11_handles>(handles)) {
        return "VK_KHR_xcb_surface";
    }

    return "VK_KHR_wayland_surface";
}

surface_result create_surface(const vk::raii::Instance& instance, const aqr::native_handles& handles) {
#ifdef VK_USE_PLATFORM_XCB_KHR
    if (const auto* x11 = std::get_if<aqr::x11_handles>(&handles)) {
        return instance.createXcbSurfaceKHR({
            .connection = x11->connection,
            .window = x11->window,
        });
    }
#endif
#ifdef VK_USE_PLATFORM_WAYLAND_KHR
    if (const auto* wayland = std::get_if<aqr::wayland_handles>(&handles)) {
        return instance.createWaylandSurfaceKHR({
            .display = wayland->display,
            .surface = wayland->surface,
        });
    }
#endif
    return std::unexpected(vk::Result::eErrorExtensionNotPresent);
}
#endif

result check(vk::Result value, std::string_view action) {
    if (value == vk::Result::eSuccess) {
        return {};
    }

    return std::unexpected(std::format("Vulkan failed to {}: {}", action, vk::to_string(value)));
}

result check(std::expected<void, vk::Result> value, std::string_view action) {
    return value ? result{} : check(value.error(), action);
}

template <class T>
result store(T& target, std::expected<T, vk::Result> created, std::string_view action) {
    if (!created) {
        return check(created.error(), action);
    }

    target = *std::move(created);
    return {};
}

class renderer {
public:
    renderer() = default;
    renderer(const renderer&) = delete;
    renderer& operator=(const renderer&) = delete;
    ~renderer() { stop(); }

    result start(const aqr::native_handles& handles, aqr::native_view_size size) {
        resize(size);

        if (auto done = create_device(handles); !done) {
            stop();
            return done;
        }

        thread_ = std::jthread([this](std::stop_token stop) { run(stop); });
        return {};
    }

    void resize(aqr::native_view_size size) {
        const std::scoped_lock lock(mutex_);
        wanted_ = vk::Extent2D{.width = static_cast<std::uint32_t>(size.width), .height = static_cast<std::uint32_t>(size.height)};
    }

    void stop() {
        thread_ = {};
        visible_ = false;

        if (*device_) {
            std::ignore = device_.waitIdle();
        }

        rendered_.clear();
        swapchain_ = nullptr;
        acquired_ = nullptr;
        fence_ = nullptr;
        commands_ = nullptr;
        pool_ = nullptr;
        queue_ = nullptr;
        device_ = nullptr;
        surface_ = nullptr;
        instance_ = nullptr;
        context_.reset();
    }

    void toggle_pause() { paused_ = !paused_; }

    void set_visible(bool visible) {
        std::println("renderer: set_visible({})", visible);

        {
            const std::scoped_lock lock(mutex_);
            visible_ = visible;
        }

        shown_.notify_all();
    }

private:
    result create_device(const aqr::native_handles& handles) {
        context_.emplace();
        const std::array extensions = {vk::KHRSurfaceExtensionName, surface_extension(handles)};
        const vk::ApplicationInfo application = {.pApplicationName = "Native view", .apiVersion = vk::ApiVersion11};

        if (auto done = store(
                instance_,
                context_->createInstance({
                    .pApplicationInfo = &application,
                    .enabledExtensionCount = static_cast<std::uint32_t>(extensions.size()),
                    .ppEnabledExtensionNames = extensions.data(),
                }),
                "create an instance"
            );
            !done) {
            return done;
        }

        if (auto done = store(surface_, create_surface(instance_, handles), "create a surface"); !done) {
            return done;
        }

        auto devices = instance_.enumeratePhysicalDevices();

        if (!devices) {
            return check(devices.error(), "list GPUs");
        }

        for (const vk::raii::PhysicalDevice& candidate : *devices) {
            const auto families = candidate.getQueueFamilyProperties();

            for (std::uint32_t family = 0; family < families.size(); ++family) {
                const auto presents = candidate.getSurfaceSupportKHR(family, *surface_);

                if (!(families[family].queueFlags & vk::QueueFlagBits::eGraphics) || !presents || !*presents) {
                    continue;
                }

                physical_ = candidate;
                family_ = family;
                break;
            }

            if (*physical_) {
                break;
            }
        }

        if (!*physical_) {
            return std::unexpected("No GPU can present to the view");
        }

        const float priority = 1;
        const vk::DeviceQueueCreateInfo queue_info = {.queueFamilyIndex = family_, .queueCount = 1, .pQueuePriorities = &priority};
        const char* const swapchain_extension = vk::KHRSwapchainExtensionName;

        if (auto done = store(
                device_,
                physical_.createDevice({
                    .queueCreateInfoCount = 1,
                    .pQueueCreateInfos = &queue_info,
                    .enabledExtensionCount = 1,
                    .ppEnabledExtensionNames = &swapchain_extension,
                }),
                "create a device"
            );
            !done) {
            return done;
        }

        queue_ = device_.getQueue(family_, 0);

        if (auto done = store(pool_, device_.createCommandPool({.flags = vk::CommandPoolCreateFlagBits::eResetCommandBuffer, .queueFamilyIndex = family_}), "create a command pool"); !done) {
            return done;
        }

        auto buffers = device_.allocateCommandBuffers({.commandPool = *pool_, .level = vk::CommandBufferLevel::ePrimary, .commandBufferCount = 1});

        if (!buffers) {
            return check(buffers.error(), "allocate a command buffer");
        }

        commands_ = std::move(buffers->front());

        if (auto done = store(fence_, device_.createFence({.flags = vk::FenceCreateFlagBits::eSignaled}), "create a fence"); !done) {
            return done;
        }

        return store(acquired_, device_.createSemaphore({}), "create a semaphore");
    }

    result recreate(vk::Extent2D wanted) {
        std::ignore = device_.waitIdle();
        rendered_.clear();
        const auto capabilities = physical_.getSurfaceCapabilitiesKHR(*surface_);

        if (!capabilities) {
            return check(capabilities.error(), "read the surface's capabilities");
        }

        if (!(capabilities->supportedUsageFlags & vk::ImageUsageFlagBits::eTransferDst)) {
            return std::unexpected("The surface can't be cleared");
        }

        const auto formats = physical_.getSurfaceFormatsKHR(*surface_);

        if (!formats || formats->empty()) {
            return std::unexpected("The surface offers no formats");
        }

        // Windows sizes the swapchain to the child window. Wayland takes the size of the buffers it
        // receives.
        if (capabilities->currentExtent.width != std::numeric_limits<std::uint32_t>::max()) {
            wanted = capabilities->currentExtent;
        }

        std::uint32_t count = capabilities->minImageCount + 1;

        if (capabilities->maxImageCount != 0) {
            count = std::min(count, capabilities->maxImageCount);
        }

        auto alpha = vk::CompositeAlphaFlagBitsKHR::eOpaque;

        if (!(capabilities->supportedCompositeAlpha & alpha)) {
            alpha = vk::CompositeAlphaFlagBitsKHR::eInherit;
        }

        auto created = device_.createSwapchainKHR({
            .surface = *surface_,
            .minImageCount = count,
            .imageFormat = formats->front().format,
            .imageColorSpace = formats->front().colorSpace,
            .imageExtent = wanted,
            .imageArrayLayers = 1,
            .imageUsage = vk::ImageUsageFlagBits::eTransferDst,
            .imageSharingMode = vk::SharingMode::eExclusive,
            .preTransform = capabilities->currentTransform,
            .compositeAlpha = alpha,
            .presentMode = vk::PresentModeKHR::eFifo,
            .clipped = vk::True,
            .oldSwapchain = *swapchain_,
        });
        swapchain_ = nullptr;

        if (!created) {
            return check(created.error(), "create a swapchain");
        }

        swapchain_ = *std::move(created);
        extent_ = wanted;
        auto images = swapchain_.getImages();

        if (!images) {
            return check(images.error(), "list swapchain images");
        }

        images_ = *std::move(images);

        for (std::size_t index = 0; index < images_.size(); ++index) {
            auto semaphore = device_.createSemaphore({});

            if (!semaphore) {
                return check(semaphore.error(), "create a semaphore");
            }

            rendered_.push_back(*std::move(semaphore));
        }

        return {};
    }

    void run(const std::stop_token& stop) {
        float hue = 0;
        bool out_of_date = false;
        while (!stop.stop_requested()) {
            vk::Extent2D wanted;
            {
                std::unique_lock lock(mutex_);

                if (!shown_.wait(lock, stop, [this] { return visible_; })) {
                    return;
                }

                wanted = wanted_;
            }

            if (out_of_date || !*swapchain_ || wanted != extent_) {
                if (auto done = recreate(wanted); !done) {
                    std::println(std::cerr, "{}", done.error());
                    return;
                }
            }

            if (!paused_) {
                hue = std::fmod(hue + 0.005f, 1.0f);
            }

            auto drawn = draw(hue);

            if (!drawn) {
                std::println(std::cerr, "{}", drawn.error());
                return;
            }

            out_of_date = !*drawn;
        }
    }

    std::expected<bool, std::string> draw(float hue) {
        constexpr std::uint64_t no_timeout = std::numeric_limits<std::uint64_t>::max();

        if (auto done = check(device_.waitForFences(*fence_, vk::True, no_timeout), "wait for a frame"); !done) {
            return std::unexpected(done.error());
        }

        // A compositor can retain every buffer of a hidden surface.
        const auto acquired = swapchain_.acquireNextImage(100'000'000, *acquired_);

        if (acquired.result == vk::Result::eTimeout || acquired.result == vk::Result::eNotReady) {
            return true;
        }

        if (acquired.result == vk::Result::eErrorOutOfDateKHR) {
            return false;
        }

        if (acquired.result != vk::Result::eSuccess && acquired.result != vk::Result::eSuboptimalKHR) {
            return std::unexpected(check(acquired.result, "acquire an image").error());
        }

        const std::uint32_t index = acquired.value;
        const vk::Image image = images_[index];

        std::ignore = device_.resetFences(*fence_);
        std::ignore = commands_.reset();
        std::ignore = commands_.begin({.flags = vk::CommandBufferUsageFlagBits::eOneTimeSubmit});
        const vk::ImageSubresourceRange range = {vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1};
        const auto barrier = [&](vk::ImageLayout from, vk::ImageLayout to, vk::AccessFlags source, vk::AccessFlags target) {
            const vk::ImageMemoryBarrier info = {
                .srcAccessMask = source,
                .dstAccessMask = target,
                .oldLayout = from,
                .newLayout = to,
                .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
                .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
                .image = image,
                .subresourceRange = range,
            };
            commands_.pipelineBarrier(vk::PipelineStageFlagBits::eTransfer, vk::PipelineStageFlagBits::eTransfer, {}, {}, {}, info);
        };
        barrier(vk::ImageLayout::eUndefined, vk::ImageLayout::eTransferDstOptimal, {}, vk::AccessFlagBits::eTransferWrite);
        const auto channel = [&](float offset) { return 0.5f + 0.5f * std::cos(2 * std::numbers::pi_v<float> * (hue + offset)); };
        const vk::ClearColorValue color(std::array{channel(0), channel(1.0f / 3), channel(2.0f / 3), 1.0f});
        commands_.clearColorImage(image, vk::ImageLayout::eTransferDstOptimal, color, range);
        barrier(vk::ImageLayout::eTransferDstOptimal, vk::ImageLayout::ePresentSrcKHR, vk::AccessFlagBits::eTransferWrite, {});

        if (auto done = check(commands_.end(), "record a frame"); !done) {
            return std::unexpected(done.error());
        }

        const vk::PipelineStageFlags stage = vk::PipelineStageFlagBits::eTransfer;
        const vk::CommandBuffer buffer = *commands_;
        const vk::Semaphore wait = *acquired_;
        const vk::Semaphore signal = *rendered_[index];
        const vk::SubmitInfo submit = {
            .waitSemaphoreCount = 1,
            .pWaitSemaphores = &wait,
            .pWaitDstStageMask = &stage,
            .commandBufferCount = 1,
            .pCommandBuffers = &buffer,
            .signalSemaphoreCount = 1,
            .pSignalSemaphores = &signal,
        };

        if (auto done = check(queue_.submit(submit, *fence_), "submit a frame"); !done) {
            return std::unexpected(done.error());
        }

        const vk::SwapchainKHR swapchain = *swapchain_;
        const vk::Result presented = queue_.presentKHR({
            .waitSemaphoreCount = 1,
            .pWaitSemaphores = &signal,
            .swapchainCount = 1,
            .pSwapchains = &swapchain,
            .pImageIndices = &index,
        });

        if (presented == vk::Result::eErrorOutOfDateKHR || presented == vk::Result::eSuboptimalKHR) {
            return false;
        }

        if (auto done = check(presented, "present a frame"); !done) {
            return std::unexpected(done.error());
        }

        return acquired.result == vk::Result::eSuccess;
    }

    std::optional<vk::raii::Context> context_;
    vk::raii::Instance instance_ = nullptr;
    vk::raii::SurfaceKHR surface_ = nullptr;
    vk::raii::PhysicalDevice physical_ = nullptr;
    std::uint32_t family_ = 0;
    vk::raii::Device device_ = nullptr;
    vk::raii::Queue queue_ = nullptr;
    vk::raii::CommandPool pool_ = nullptr;
    vk::raii::CommandBuffer commands_ = nullptr;
    vk::raii::Fence fence_ = nullptr;
    vk::raii::Semaphore acquired_ = nullptr;
    vk::raii::SwapchainKHR swapchain_ = nullptr;
    std::vector<vk::Image> images_;
    std::vector<vk::raii::Semaphore> rendered_;
    vk::Extent2D extent_;
    std::mutex mutex_;
    vk::Extent2D wanted_;
    bool visible_ = false;
    std::condition_variable_any shown_;
    std::atomic<bool> paused_ = false;
    std::jthread thread_;
};

int main(int, char**) {
    const auto drawing = std::make_shared<renderer>();
    const aqr::signal<std::string> status("Click the view to pause it.");
    const auto view =
        aqr::native_view()
            .preferred_size(aqr::size{320, 200})
            .on_attach([=](const aqr::native_handles& handles, aqr::native_view_size size) {
                if (auto started = drawing->start(handles, size); !started) {
                    status.set(started.error());
                }
            })
            .on_resize([=](aqr::native_view_size size) { drawing->resize(size); })
            .on_visible([=](bool visible) { drawing->set_visible(visible); })
            .on_detach([=] { drawing->stop(); })
            .on_error([=](const std::string& message) { status.set(message); })
            .on_mouse([=](const aqr::mouse_event& event) {
                const bool left_press =
                    event.type == aqr::mouse_event_type::press &&
                    event.button == aqr::mouse_button::left;

                if (!left_press) {
                    return false;
                }

                drawing->toggle_pause();
                return true;
            })
            .cursor(aqr::cursor_shape::pointer);
    const auto content =
        aqr::column()
            .spacing(8)
            .children({
                aqr::label(status),
                aqr::layout_item(view).stretch(1),
                aqr::button("A button below the view"),
            });
    const auto shown =
        aqr::window(content)
            .title("Native view");
    return aqr::run(shown);
}
