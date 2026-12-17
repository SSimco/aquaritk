module;

#include <cstddef>

#if defined(__linux__)
#include <linux/dma-buf.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>
#endif

module aqr.gfx;

import std;
import vulkan;
import vk_mem_alloc;
import :wsi;
import :backend;

namespace aqr {

namespace detail {

constexpr std::uint32_t shader_code[] = {
#include "shaders/ui.spv.inc"
};

constexpr std::size_t frames_in_flight = 2;
constexpr vk::Format offscreen_format = vk::Format::eR8G8B8A8Unorm;
constexpr vk::Format atlas_format = vk::Format::eR8Unorm;
// Unorm formats blend sRGB values, as GUI toolkits expect.
constexpr vk::Format image_format = vk::Format::eR8G8B8A8Unorm;
constexpr std::uint32_t max_image_slots = 4096;
constexpr vk::ImageSubresourceRange color_range = {vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1};
constexpr std::uint64_t no_timeout = std::numeric_limits<std::uint64_t>::max();

std::string vulkan_error(std::string_view action, vk::Result result) {
    return std::format("Vulkan failed to {}: {}", action, vk::to_string(result));
}

using void_result = std::expected<void, std::string>;

template <class T>
void_result store(T& target, std::expected<T, vk::Result> created, std::string_view action) {
    if (!created) {
        return std::unexpected(vulkan_error(action, created.error()));
    }

    target = std::move(*created);
    return {};
}

void_result check(std::expected<void, vk::Result> done, std::string_view action) {
    if (!done) {
        return std::unexpected(vulkan_error(action, done.error()));
    }

    return {};
}

void_result check(vk::Result result, std::string_view action) {
    if (result != vk::Result::eSuccess) {
        return std::unexpected(vulkan_error(action, result));
    }

    return {};
}

struct push_constants {
    float viewport[2];
    float atlas_size[2];
};

struct gpu_buffer {
    vma::raii::Buffer buffer = nullptr;
    void* mapped = nullptr;
    vk::DeviceSize size = 0;
};

std::expected<vma::raii::Image, std::string> create_image(const vma::raii::Allocator& allocator, const vk::ImageCreateInfo& info) {
    auto created = allocator.createImage(info, {.usage = vma::MemoryUsage::eAuto});

    if (!created) {
        return std::unexpected(vulkan_error("create an image", created.error()));
    }

    return *std::move(created);
}

struct frame_state {
    vk::raii::CommandBuffer commands = nullptr;
    vk::raii::Fence finished = nullptr;
    vk::raii::Semaphore image_available = nullptr;
    gpu_buffer instances;
    gpu_buffer paths;
    bool paths_bound = false;
    gpu_buffer layers;
    bool layers_bound = false;
    gpu_buffer rounded_clips;
    bool rounded_clips_bound = false;
    gpu_buffer staging;
    vk::raii::DescriptorSet descriptors = nullptr;
    std::vector<std::uint64_t> written;
    std::uint64_t serial = 0;
    std::vector<std::shared_ptr<const void>> held;
    std::vector<vk::raii::Semaphore> sync_semaphores;
    std::size_t sync_semaphores_used = 0;
    std::vector<vk::SemaphoreSubmitInfo> waits;
    std::vector<vk::Image> foreign_images;
};

struct texture {
    std::weak_ptr<const void> source;
    vma::raii::Image image = nullptr;
    vk::raii::DeviceMemory imported_memory = nullptr;
    vk::raii::Image imported = nullptr;
    vk::raii::ImageView view = nullptr;
    std::uint32_t slot = 0;
    std::uint32_t levels = 1;
    // The Vulkan driver can reuse an image view handle.
    std::uint64_t id = 0;
    std::uint64_t last_used = 0;
    bool uploaded = false;
    std::uint64_t generation = 0;
    int width = 0;
    int height = 0;
    pixel_format format = pixel_format::rgba8_premultiplied;
    std::uint64_t modifier = 0;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> planes;
};

vk::Format external_format(pixel_format format) {
    return format == pixel_format::rgba8_premultiplied || format == pixel_format::rgbx8 ? vk::Format::eR8G8B8A8Unorm : vk::Format::eB8G8R8A8Unorm;
}

vk::ComponentMapping external_components(pixel_format format) {
    return {.a = format == pixel_format::bgrx8 || format == pixel_format::rgbx8 ? vk::ComponentSwizzle::eOne : vk::ComponentSwizzle::eIdentity};
}

struct dmabuf_support {
    dmabuf_format format;
    std::uint32_t planes = 1;
};

// A buffer's device and inode identify it while it's open.
using dmabuf_key = std::tuple<const void*, std::uint64_t, std::uint64_t>;

constexpr std::uint64_t dmabuf_idle_frames = 16;

#if defined(__linux__)
constexpr std::array dmabuf_fourccs = {drm_argb8888, drm_xrgb8888, drm_abgr8888, drm_xbgr8888};
#endif

void image_barrier(const vk::raii::CommandBuffer& commands, vk::Image image, vk::ImageLayout from, vk::ImageLayout to, vk::PipelineStageFlags2 source_stage, vk::AccessFlags2 source_access, vk::PipelineStageFlags2 target_stage, vk::AccessFlags2 target_access, const vk::ImageSubresourceRange& range = color_range) {
    const vk::ImageMemoryBarrier2 barrier = {
        .srcStageMask = source_stage,
        .srcAccessMask = source_access,
        .dstStageMask = target_stage,
        .dstAccessMask = target_access,
        .oldLayout = from,
        .newLayout = to,
        .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
        .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
        .image = image,
        .subresourceRange = range,
    };
    commands.pipelineBarrier2({.imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &barrier});
}

bool has_extension(const std::vector<vk::ExtensionProperties>& offered, std::string_view wanted) {
    return std::ranges::any_of(offered, [&](const vk::ExtensionProperties& extension) {
        return std::string_view(extension.extensionName.data()) == wanted;
    });
}

constexpr log_category vulkan_log{"aqr.gfx.vulkan"};

log_level vulkan_log_level(vk::DebugUtilsMessageSeverityFlagBitsEXT severity) {
    switch (severity) {
    case vk::DebugUtilsMessageSeverityFlagBitsEXT::eError:
        return log_level::error;
    case vk::DebugUtilsMessageSeverityFlagBitsEXT::eWarning:
        return log_level::warning;
    case vk::DebugUtilsMessageSeverityFlagBitsEXT::eInfo:
        return log_level::debug;
    default:
        return log_level::trace;
    }
}

vk::DebugUtilsMessageSeverityFlagsEXT vulkan_message_severities() {
    vk::DebugUtilsMessageSeverityFlagsEXT severities;

    for (const auto severity : {
             vk::DebugUtilsMessageSeverityFlagBitsEXT::eVerbose,
             vk::DebugUtilsMessageSeverityFlagBitsEXT::eInfo,
             vk::DebugUtilsMessageSeverityFlagBitsEXT::eWarning,
             vk::DebugUtilsMessageSeverityFlagBitsEXT::eError,
         }) {
        if (log_enabled(vulkan_log, vulkan_log_level(severity))) {
            severities |= severity;
        }
    }

    return severities;
}

vk::Bool32 log_vulkan_message(
    vk::DebugUtilsMessageSeverityFlagBitsEXT severity,
    vk::DebugUtilsMessageTypeFlagsEXT,
    const vk::DebugUtilsMessengerCallbackDataEXT* data,
    void*
) noexcept {
    log_message(vulkan_log_level(severity), vulkan_log, "{}", data->pMessage ? data->pMessage : "");
    return vk::False;
}

struct vulkan_device_state : renderer_backend {
    std::expected<pixel_image, std::string> render_to_image(const canvas&, int, int) override;
    std::expected<std::unique_ptr<presentation_backend>, std::string> create_surface(const native_surface&, surface_alpha) override;
    std::size_t texture_count() const override { return textures.size() + dmabuf_textures.size() + retired.size(); }
    std::vector<dmabuf_format> dmabuf_formats() const override {
        return dmabuf_formats_supported | std::views::transform(&dmabuf_support::format) | std::ranges::to<std::vector>();
    }
    std::optional<aqr::drm_nodes> drm_nodes() const override { return drm_device; }
    std::size_t staging_size() const override {
        std::size_t result = 0;
        for (const auto& frame : frames) {
            result += frame.staging.size;
        }
        return result;
    }

    std::optional<vk::raii::Context> context;
    vk::raii::Instance instance = nullptr;
    vk::raii::DebugUtilsMessengerEXT messenger = nullptr;
    vk::raii::PhysicalDevice physical_device = nullptr;
    vk::raii::Device device = nullptr;
    vk::raii::Queue queue = nullptr;
    std::uint32_t queue_family = 0;
    vma::raii::Allocator allocator = nullptr;

    vk::raii::CommandPool command_pool = nullptr;
    std::array<vk::raii::Sampler, 2> image_samplers = {nullptr, nullptr};
    vk::raii::DescriptorSetLayout descriptor_layout = nullptr;
    vk::raii::DescriptorPool descriptor_pool = nullptr;
    vk::raii::PipelineLayout pipeline_layout = nullptr;
    vk::raii::ShaderModule shader = nullptr;
    vk::raii::Sampler sampler = nullptr;
    std::uint32_t image_slots = 0;
    std::uint32_t max_image_size = 0;
    std::map<vk::Format, vk::raii::Pipeline> pipelines;

    std::array<frame_state, frames_in_flight> frames;
    std::size_t frame_index = 0;

    glyph_atlas& atlas;
    glyph_atlas magnified_atlas{magnified_atlas_style};
    std::vector<magnified_glyph> magnified_glyphs;
    vma::raii::Image atlas_image = nullptr;
    vk::raii::ImageView atlas_view = nullptr;
    vk::ImageLayout atlas_layout = vk::ImageLayout::eUndefined;
    vk::Extent2D atlas_extent;

    std::unordered_map<const void*, texture> textures;
    std::map<dmabuf_key, texture> dmabuf_textures;
    std::vector<dmabuf_support> dmabuf_formats_supported;
    bool sync_file_import = false;
    std::optional<aqr::drm_nodes> drm_device;
    std::uint32_t foreign_family = vk::QueueFamilyExternal;
    std::vector<texture> retired;
    std::vector<std::uint32_t> free_slots;
    std::uint32_t next_slot = 0;
    std::uint64_t next_texture_id = 1;
    std::uint64_t serial = 0;
    std::uint64_t completed = 0;

    explicit vulkan_device_state(glyph_atlas& shared) : atlas(shared) {}
    vulkan_device_state(const vulkan_device_state&) = delete;
    vulkan_device_state& operator=(const vulkan_device_state&) = delete;

    ~vulkan_device_state() override { wait_idle(); }

    // Device loss leaves no work that requires a wait.
    void wait_idle() const {
        if (*device) {
            std::ignore = device.waitIdle();
        }
    }

    void_result create_instance() {
        // Vulkan-Hpp Context calls a null function pointer when the Vulkan library is unavailable.
        if (!vk::detail::DynamicLoader().success()) {
            return std::unexpected("Can't load the Vulkan library");
        }

        context.emplace();

        const auto available = context->enumerateInstanceExtensionProperties();

        if (!available) {
            return std::unexpected(vulkan_error("list instance extensions", available.error()));
        }

        std::vector<const char*> extensions;

        for (const char* wanted : presentation_extensions()) {
            if (has_extension(*available, wanted)) {
                extensions.push_back(wanted);
            }
        }

        const auto severities = vulkan_message_severities();
        const bool report_messages = severities && has_extension(*available, vk::EXTDebugUtilsExtensionName);

        if (report_messages) {
            extensions.push_back(vk::EXTDebugUtilsExtensionName);
        }

        const vk::ApplicationInfo application = {
            .pEngineName = "AquariTK",
            .apiVersion = vk::ApiVersion13,
        };

        if (auto done = store(
                instance,
                context->createInstance({
                    .pApplicationInfo = &application,
                    .enabledExtensionCount = static_cast<std::uint32_t>(extensions.size()),
                    .ppEnabledExtensionNames = extensions.data(),
                }),
                "create an instance"
            );
            !done) {
            return done;
        }

        if (report_messages) {
            using enum vk::DebugUtilsMessageTypeFlagBitsEXT;

            if (auto done = store(
                    messenger,
                    instance.createDebugUtilsMessengerEXT({
                        .messageSeverity = severities,
                        .messageType = eGeneral | eValidation | ePerformance,
                        .pfnUserCallback = log_vulkan_message,
                    }),
                    "create a debug messenger"
                );
                !done) {
                log_warning(vulkan_log, "{}", done.error());
            }
        }

        return {};
    }
    void_result create_device() {
        auto devices = instance.enumeratePhysicalDevices();

        if (!devices) {
            return std::unexpected(vulkan_error("list GPUs", devices.error()));
        }

        bool can_present = false;

        for (const vk::raii::PhysicalDevice& candidate : *devices) {
            if (candidate.getProperties().apiVersion < vk::ApiVersion13) {
                continue;
            }

            const auto features = candidate.getFeatures2<vk::PhysicalDeviceFeatures2, vk::PhysicalDeviceVulkan11Features, vk::PhysicalDeviceVulkan12Features, vk::PhysicalDeviceVulkan13Features>();
            const auto& features11 = features.get<vk::PhysicalDeviceVulkan11Features>();
            const auto& features12 = features.get<vk::PhysicalDeviceVulkan12Features>();
            const auto& features13 = features.get<vk::PhysicalDeviceVulkan13Features>();

            if (!features11.shaderDrawParameters || !features13.dynamicRendering || !features13.synchronization2) {
                continue;
            }

            if (!features12.runtimeDescriptorArray || !features12.descriptorBindingPartiallyBound || !features12.shaderSampledImageArrayNonUniformIndexing) {
                continue;
            }

            const auto families = candidate.getQueueFamilyProperties();
            const auto graphics = std::ranges::find_if(families, [](const vk::QueueFamilyProperties& family) {
                return static_cast<bool>(family.queueFlags & vk::QueueFlagBits::eGraphics);
            });

            if (graphics == families.end()) {
                continue;
            }

            const auto extensions = candidate.enumerateDeviceExtensionProperties();
            const bool presents = extensions && has_extension(*extensions, vk::KHRSwapchainExtensionName);

            if (*physical_device && (can_present || !presents)) {
                continue;
            }

            physical_device = candidate;
            can_present = presents;
            queue_family = static_cast<std::uint32_t>(graphics - families.begin());
        }

        if (!*physical_device) {
            return std::unexpected("No GPU supports Vulkan 1.3 with the features this library needs");
        }

        const float priority = 1.0f;
        const vk::DeviceQueueCreateInfo queue_info = {
            .queueFamilyIndex = queue_family,
            .queueCount = 1,
            .pQueuePriorities = &priority,
        };
        vk::PhysicalDeviceVulkan13Features enabled13 = {
            .synchronization2 = vk::True,
            .dynamicRendering = vk::True,
        };
        vk::PhysicalDeviceVulkan12Features enabled12 = {
            .pNext = &enabled13,
            .shaderSampledImageArrayNonUniformIndexing = vk::True,
            .descriptorBindingPartiallyBound = vk::True,
            .runtimeDescriptorArray = vk::True,
        };
        vk::PhysicalDeviceVulkan11Features enabled11 = {
            .pNext = &enabled12,
            .shaderDrawParameters = vk::True,
        };
        std::vector<const char*> extensions;

        if (can_present) {
            extensions.push_back(vk::KHRSwapchainExtensionName);
        }

        const auto offered = physical_device.enumerateDeviceExtensionProperties();
        const auto offers = [&](const char* name) { return offered && has_extension(*offered, name); };
        const bool dmabuf = offers(vk::KHRExternalMemoryFdExtensionName) && offers(vk::EXTExternalMemoryDmaBufExtensionName) && offers(vk::EXTImageDrmFormatModifierExtensionName);

        if (dmabuf) {
            extensions.append_range(std::array{vk::KHRExternalMemoryFdExtensionName, vk::EXTExternalMemoryDmaBufExtensionName, vk::EXTImageDrmFormatModifierExtensionName});

            if (offers(vk::EXTQueueFamilyForeignExtensionName)) {
                extensions.push_back(vk::EXTQueueFamilyForeignExtensionName);
                foreign_family = vk::QueueFamilyForeignEXT;
            }

            if (offers(vk::KHRExternalSemaphoreFdExtensionName)) {
                extensions.push_back(vk::KHRExternalSemaphoreFdExtensionName);
                const auto semaphore = physical_device.getExternalSemaphoreProperties({.handleType = vk::ExternalSemaphoreHandleTypeFlagBits::eSyncFd});
                sync_file_import = static_cast<bool>(semaphore.externalSemaphoreFeatures & vk::ExternalSemaphoreFeatureFlagBits::eImportable);
            }
        }

        if (auto done = store(device, physical_device.createDevice({
                                          .pNext = &enabled11,
                                          .queueCreateInfoCount = 1,
                                          .pQueueCreateInfos = &queue_info,
                                          .enabledExtensionCount = static_cast<std::uint32_t>(extensions.size()),
                                          .ppEnabledExtensionNames = extensions.data(),
                                      }),
                              "create a device");
            !done) {
            return done;
        }

        if (dmabuf) {
            find_dmabuf_formats();

            if (offers(vk::EXTPhysicalDeviceDrmExtensionName)) {
                find_drm_nodes();
            }
        }

        queue = device.getQueue(queue_family, 0);

        const vk::PhysicalDeviceLimits limits = physical_device.getProperties().limits;
        image_slots = std::min({max_image_slots, limits.maxPerStageDescriptorSampledImages - 1, limits.maxDescriptorSetSampledImages - 1});
        max_image_size = limits.maxImageDimension2D;

        return store(
            allocator,
            vma::raii::createAllocator(instance, device, {.physicalDevice = *physical_device, .vulkanApiVersion = vk::ApiVersion13}),
            "create an allocator"
        );
    }
    void find_dmabuf_formats() {
#if defined(__linux__)
        const vk::PhysicalDevice handle = *physical_device;
        const auto& dispatch = *physical_device.getDispatcher();

        for (const std::uint32_t fourcc : dmabuf_fourccs) {
            const vk::Format format = external_format(*pixel_format_of(fourcc));
            vk::DrmFormatModifierPropertiesListEXT list;
            vk::FormatProperties2 properties = {.pNext = &list};
            handle.getFormatProperties2(format, &properties, dispatch);
            std::vector<vk::DrmFormatModifierPropertiesEXT> modifiers(list.drmFormatModifierCount);
            list.pDrmFormatModifierProperties = modifiers.data();
            handle.getFormatProperties2(format, &properties, dispatch);
            modifiers.resize(list.drmFormatModifierCount);

            for (const auto& modifier : modifiers) {
                if (!(modifier.drmFormatModifierTilingFeatures & vk::FormatFeatureFlagBits::eSampledImage)) {
                    continue;
                }

                vk::PhysicalDeviceImageDrmFormatModifierInfoEXT modifier_info = {.drmFormatModifier = modifier.drmFormatModifier, .sharingMode = vk::SharingMode::eExclusive};
                vk::PhysicalDeviceExternalImageFormatInfo external_info = {.pNext = &modifier_info, .handleType = vk::ExternalMemoryHandleTypeFlagBits::eDmaBufEXT};
                const vk::PhysicalDeviceImageFormatInfo2 info = {
                    .pNext = &external_info,
                    .format = format,
                    .type = vk::ImageType::e2D,
                    .tiling = vk::ImageTiling::eDrmFormatModifierEXT,
                    .usage = vk::ImageUsageFlagBits::eSampled,
                };
                vk::ExternalImageFormatProperties external;
                vk::ImageFormatProperties2 supported = {.pNext = &external};

                if (handle.getImageFormatProperties2(&info, &supported, dispatch) != vk::Result::eSuccess) {
                    continue;
                }

                if (external.externalMemoryProperties.externalMemoryFeatures & vk::ExternalMemoryFeatureFlagBits::eImportable) {
                    dmabuf_formats_supported.push_back({.format = {.fourcc = fourcc, .modifier = modifier.drmFormatModifier}, .planes = modifier.drmFormatModifierPlaneCount});
                }
            }
        }
#endif
    }

    void find_drm_nodes() {
#if defined(__linux__)
        vk::PhysicalDeviceDrmPropertiesEXT drm;
        vk::PhysicalDeviceProperties2 properties = {.pNext = &drm};
        static_cast<vk::PhysicalDevice>(*physical_device).getProperties2(&properties, *physical_device.getDispatcher());

        if (!drm.hasPrimary || !drm.hasRender) {
            return;
        }

        const auto find = [](std::int64_t major, std::int64_t minor) -> std::optional<std::filesystem::path> {
            std::error_code error;

            for (const auto& entry : std::filesystem::directory_iterator("/dev/dri", error)) {
                struct stat status = {};

                if (stat(entry.path().c_str(), &status) == 0 && S_ISCHR(status.st_mode) && status.st_rdev == makedev(major, minor)) {
                    return entry.path();
                }
            }

            return std::nullopt;
        };
        auto primary = find(drm.primaryMajor, drm.primaryMinor);
        auto render = find(drm.renderMajor, drm.renderMinor);

        if (primary && render) {
            drm_device = aqr::drm_nodes{.primary = *std::move(primary), .render = *std::move(render)};
        }
#endif
    }

    std::optional<std::uint32_t> take_slot() {
        if (!free_slots.empty()) {
            const std::uint32_t slot = free_slots.back();
            free_slots.pop_back();
            return slot;
        }

        if (next_slot < image_slots) {
            return next_slot++;
        }

        return std::nullopt;
    }

    std::expected<texture*, std::string> dmabuf_texture_for(const external_frame& source) {
#if defined(__linux__)
        struct stat first = {};

        if (fstat(source.planes.front().fd, &first) != 0) {
            return nullptr;
        }

        for (const dmabuf_plane& plane : source.planes | std::views::drop(1)) {
            struct stat other = {};

            if (fstat(plane.fd, &other) != 0 || other.st_dev != first.st_dev || other.st_ino != first.st_ino) {
                return nullptr;
            }
        }

        const dmabuf_key key{source.identity.get(), first.st_dev, first.st_ino};
        const auto layout = source.planes | std::views::transform([](const dmabuf_plane& plane) { return std::pair{plane.offset, plane.stride}; }) | std::ranges::to<std::vector>();

        if (const auto found = dmabuf_textures.find(key); found != dmabuf_textures.end()) {
            const texture& known = found->second;

            if (known.width == source.width && known.height == source.height && known.format == source.format && known.modifier == source.modifier && known.planes == layout) {
                return &found->second;
            }

            retired.push_back(std::move(found->second));
            dmabuf_textures.erase(found);
        }

        const auto supported = std::ranges::find_if(dmabuf_formats_supported, [&](const dmabuf_support& entry) {
            return entry.format == dmabuf_format{source.fourcc, source.modifier} && entry.planes == source.planes.size();
        });

        if (supported == dmabuf_formats_supported.end() || static_cast<std::uint32_t>(source.width) > max_image_size || static_cast<std::uint32_t>(source.height) > max_image_size) {
            return nullptr;
        }

        const vk::Format format = external_format(source.format);
        std::vector<vk::SubresourceLayout> planes;

        for (const auto& [offset, stride] : layout) {
            planes.push_back({.offset = offset, .rowPitch = stride});
        }

        const vk::ImageDrmFormatModifierExplicitCreateInfoEXT explicit_layout = {
            .drmFormatModifier = source.modifier,
            .drmFormatModifierPlaneCount = static_cast<std::uint32_t>(planes.size()),
            .pPlaneLayouts = planes.data(),
        };
        const vk::ExternalMemoryImageCreateInfo external = {.pNext = &explicit_layout, .handleTypes = vk::ExternalMemoryHandleTypeFlagBits::eDmaBufEXT};
        texture made;

        if (auto done = store(made.imported, device.createImage({
                                                 .pNext = &external,
                                                 .imageType = vk::ImageType::e2D,
                                                 .format = format,
                                                 .extent = {static_cast<std::uint32_t>(source.width), static_cast<std::uint32_t>(source.height), 1},
                                                 .mipLevels = 1,
                                                 .arrayLayers = 1,
                                                 .samples = vk::SampleCountFlagBits::e1,
                                                 .tiling = vk::ImageTiling::eDrmFormatModifierEXT,
                                                 .usage = vk::ImageUsageFlagBits::eSampled,
                                                 .sharingMode = vk::SharingMode::eExclusive,
                                                 .initialLayout = vk::ImageLayout::eUndefined,
                                             }),
                              "create a DMA-BUF image");
            !done) {
            return nullptr;
        }

        const auto fd_properties = device.getMemoryFdPropertiesKHR(vk::ExternalMemoryHandleTypeFlagBits::eDmaBufEXT, source.planes.front().fd);

        if (!fd_properties) {
            return nullptr;
        }

        const vk::MemoryRequirements requirements = made.imported.getMemoryRequirements();
        const std::uint32_t types = requirements.memoryTypeBits & fd_properties->memoryTypeBits;

        if (types == 0) {
            return nullptr;
        }

        // Vulkan takes ownership of the descriptor on a successful import.
        const int owned = dup(source.planes.front().fd);

        if (owned < 0) {
            return nullptr;
        }

        const vk::MemoryDedicatedAllocateInfo dedicated = {.image = *made.imported};
        const vk::ImportMemoryFdInfoKHR import = {.pNext = &dedicated, .handleType = vk::ExternalMemoryHandleTypeFlagBits::eDmaBufEXT, .fd = owned};

        if (auto done = store(made.imported_memory, device.allocateMemory({.pNext = &import, .allocationSize = requirements.size, .memoryTypeIndex = static_cast<std::uint32_t>(std::countr_zero(types))}), "import a DMA-BUF"); !done) {
            close(owned);
            return nullptr;
        }

        if (auto done = check(made.imported.bindMemory(*made.imported_memory, 0), "bind a DMA-BUF"); !done) {
            return nullptr;
        }

        if (auto done = store(made.view, device.createImageView({
                                             .image = *made.imported,
                                             .viewType = vk::ImageViewType::e2D,
                                             .format = format,
                                             .components = external_components(source.format),
                                             .subresourceRange = color_range,
                                         }),
                              "create an image view");
            !done) {
            return std::unexpected(std::move(done).error());
        }

        const auto slot = take_slot();

        if (!slot) {
            return nullptr;
        }

        made.source = source.identity;
        made.slot = *slot;
        made.id = next_texture_id++;
        made.uploaded = true;
        made.width = source.width;
        made.height = source.height;
        made.format = source.format;
        made.modifier = source.modifier;
        made.planes = layout;
        return &dmabuf_textures.emplace(key, std::move(made)).first->second;
#else
        std::ignore = source;
        return nullptr;
#endif
    }

    void_result wait_for_producer(frame_state& frame, const external_frame& source) {
#if defined(__linux__)
        if (!sync_file_import) {
            return {};
        }

        dma_buf_export_sync_file request = {.flags = DMA_BUF_SYNC_READ, .fd = -1};

        if (ioctl(source.planes.front().fd, DMA_BUF_IOCTL_EXPORT_SYNC_FILE, &request) != 0) {
            return {};
        }

        if (frame.sync_semaphores_used == frame.sync_semaphores.size()) {
            vk::raii::Semaphore made = nullptr;

            if (auto done = store(made, device.createSemaphore({}), "create a semaphore"); !done) {
                close(request.fd);
                return done;
            }

            frame.sync_semaphores.push_back(std::move(made));
        }

        const vk::Semaphore semaphore = *frame.sync_semaphores[frame.sync_semaphores_used];

        if (auto done = check(device.importSemaphoreFdKHR({.semaphore = semaphore, .flags = vk::SemaphoreImportFlagBits::eTemporary, .handleType = vk::ExternalSemaphoreHandleTypeFlagBits::eSyncFd, .fd = request.fd}), "import a sync file"); !done) {
            close(request.fd);
            return {};
        }

        ++frame.sync_semaphores_used;
        frame.waits.push_back({.semaphore = semaphore, .stageMask = vk::PipelineStageFlagBits2::eFragmentShader});
#else
        std::ignore = frame;
        std::ignore = source;
#endif
        return {};
    }

    void foreign_barrier(const frame_state& frame, vk::Image image, bool acquire) const {
        const vk::ImageMemoryBarrier2 barrier = {
            .srcStageMask = acquire ? vk::PipelineStageFlagBits2::eNone : vk::PipelineStageFlagBits2::eFragmentShader,
            .dstStageMask = acquire ? vk::PipelineStageFlagBits2::eFragmentShader : vk::PipelineStageFlagBits2::eNone,
            .dstAccessMask = acquire ? vk::AccessFlagBits2::eShaderSampledRead : vk::AccessFlagBits2::eNone,
            .oldLayout = acquire ? vk::ImageLayout::eGeneral : vk::ImageLayout::eShaderReadOnlyOptimal,
            .newLayout = acquire ? vk::ImageLayout::eShaderReadOnlyOptimal : vk::ImageLayout::eGeneral,
            .srcQueueFamilyIndex = acquire ? foreign_family : queue_family,
            .dstQueueFamilyIndex = acquire ? queue_family : foreign_family,
            .image = image,
            .subresourceRange = color_range,
        };
        frame.commands.pipelineBarrier2({.imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &barrier});
    }

    void end_frame(const frame_state& frame) const {
        for (const vk::Image image : frame.foreign_images) {
            foreign_barrier(frame, image, false);
        }
    }

    void_result create_shared_objects() {
        if (auto done = store(
                command_pool,
                device.createCommandPool({
                    .flags = vk::CommandPoolCreateFlagBits::eResetCommandBuffer,
                    .queueFamilyIndex = queue_family,
                }),
                "create a command pool"
            );
            !done) {
            return done;
        }

        auto command_buffers = device.allocateCommandBuffers({
            .commandPool = *command_pool,
            .level = vk::CommandBufferLevel::ePrimary,
            .commandBufferCount = frames_in_flight,
        });

        if (!command_buffers) {
            return std::unexpected(vulkan_error("allocate command buffers", command_buffers.error()));
        }

        for (auto&& [frame, commands] : std::views::zip(frames, *command_buffers)) {
            frame.commands = std::move(commands);

            if (auto done = store(frame.finished, device.createFence({.flags = vk::FenceCreateFlagBits::eSignaled}), "create a fence"); !done) {
                return done;
            }

            if (auto done = store(frame.image_available, device.createSemaphore({}), "create a semaphore"); !done) {
                return done;
            }
        }

        for (const auto [index, filter] : std::views::enumerate(std::array{vk::Filter::eLinear, vk::Filter::eNearest})) {
            if (auto done = store(
                    image_samplers[static_cast<std::size_t>(index)],
                    device.createSampler({
                        .magFilter = filter,
                        .minFilter = filter,
                        .mipmapMode = filter == vk::Filter::eLinear ? vk::SamplerMipmapMode::eLinear : vk::SamplerMipmapMode::eNearest,
                        .addressModeU = vk::SamplerAddressMode::eClampToEdge,
                        .addressModeV = vk::SamplerAddressMode::eClampToEdge,
                        .addressModeW = vk::SamplerAddressMode::eClampToEdge,
                        .maxLod = vk::LodClampNone,
                    }),
                    "create a sampler"
                );
                !done) {
                return done;
            }
        }

        const std::array immutable_samplers = {*image_samplers[0], *image_samplers[1]};

        const std::array bindings = {
            vk::DescriptorSetLayoutBinding{
                .binding = 0,
                .descriptorType = vk::DescriptorType::eCombinedImageSampler,
                .descriptorCount = 1,
                .stageFlags = vk::ShaderStageFlagBits::eFragment,
            },
            vk::DescriptorSetLayoutBinding{
                .binding = 1,
                .descriptorType = vk::DescriptorType::eSampledImage,
                .descriptorCount = image_slots,
                .stageFlags = vk::ShaderStageFlagBits::eFragment,
            },
            vk::DescriptorSetLayoutBinding{
                .binding = 2,
                .descriptorType = vk::DescriptorType::eSampler,
                .descriptorCount = static_cast<std::uint32_t>(immutable_samplers.size()),
                .stageFlags = vk::ShaderStageFlagBits::eFragment,
                .pImmutableSamplers = immutable_samplers.data(),
            },
            vk::DescriptorSetLayoutBinding{
                .binding = 3,
                .descriptorType = vk::DescriptorType::eStorageBuffer,
                .descriptorCount = 1,
                .stageFlags = vk::ShaderStageFlagBits::eFragment,
            },
            vk::DescriptorSetLayoutBinding{
                .binding = 4,
                .descriptorType = vk::DescriptorType::eStorageBuffer,
                .descriptorCount = 1,
                .stageFlags = vk::ShaderStageFlagBits::eVertex,
            },
            vk::DescriptorSetLayoutBinding{
                .binding = 5,
                .descriptorType = vk::DescriptorType::eStorageBuffer,
                .descriptorCount = 1,
                .stageFlags = vk::ShaderStageFlagBits::eFragment,
            },
        };
        const std::array<vk::DescriptorBindingFlags, bindings.size()> binding_flags = {{{}, vk::DescriptorBindingFlagBits::ePartiallyBound, {}, {}, {}, {}}};
        const vk::DescriptorSetLayoutBindingFlagsCreateInfo flags_info = {
            .bindingCount = static_cast<std::uint32_t>(binding_flags.size()),
            .pBindingFlags = binding_flags.data(),
        };

        if (auto done = store(
                descriptor_layout,
                device.createDescriptorSetLayout({
                    .pNext = &flags_info,
                    .bindingCount = static_cast<std::uint32_t>(bindings.size()),
                    .pBindings = bindings.data(),
                }),
                "create a descriptor set layout"
            );
            !done) {
            return done;
        }

        const std::array pool_sizes = {
            vk::DescriptorPoolSize{vk::DescriptorType::eCombinedImageSampler, frames_in_flight},
            vk::DescriptorPoolSize{vk::DescriptorType::eSampledImage, static_cast<std::uint32_t>(image_slots * frames_in_flight)},
            vk::DescriptorPoolSize{vk::DescriptorType::eSampler, static_cast<std::uint32_t>(immutable_samplers.size() * frames_in_flight)},
            vk::DescriptorPoolSize{vk::DescriptorType::eStorageBuffer, 3 * frames_in_flight},
        };

        // vk::raii::DescriptorSet frees itself, which the pool must allow.
        if (auto done = store(
                descriptor_pool,
                device.createDescriptorPool({
                    .flags = vk::DescriptorPoolCreateFlagBits::eFreeDescriptorSet,
                    .maxSets = frames_in_flight,
                    .poolSizeCount = static_cast<std::uint32_t>(pool_sizes.size()),
                    .pPoolSizes = pool_sizes.data(),
                }),
                "create a descriptor pool"
            );
            !done) {
            return done;
        }

        const vk::DescriptorSetLayout set_layout = *descriptor_layout;
        const std::array<vk::DescriptorSetLayout, frames_in_flight> set_layouts = {set_layout, set_layout};
        auto sets = device.allocateDescriptorSets({
            .descriptorPool = *descriptor_pool,
            .descriptorSetCount = frames_in_flight,
            .pSetLayouts = set_layouts.data(),
        });

        if (!sets) {
            return std::unexpected(vulkan_error("allocate descriptor sets", sets.error()));
        }

        for (auto&& [frame, set] : std::views::zip(frames, *sets)) {
            frame.descriptors = std::move(set);
            frame.written.assign(image_slots, 0);
        }

        const vk::PushConstantRange push_range = {
            .stageFlags = vk::ShaderStageFlagBits::eVertex,
            .offset = 0,
            .size = sizeof(push_constants),
        };

        if (auto done = store(
                pipeline_layout,
                device.createPipelineLayout({
                    .setLayoutCount = 1,
                    .pSetLayouts = &set_layout,
                    .pushConstantRangeCount = 1,
                    .pPushConstantRanges = &push_range,
                }),
                "create a pipeline layout"
            );
            !done) {
            return done;
        }

        if (auto done = store(shader, device.createShaderModule({.codeSize = sizeof(shader_code), .pCode = shader_code}), "create a shader module");
            !done) {
            return done;
        }

        return store(
            sampler,
            device.createSampler({
                .magFilter = vk::Filter::eNearest,
                .minFilter = vk::Filter::eNearest,
                .addressModeU = vk::SamplerAddressMode::eClampToEdge,
                .addressModeV = vk::SamplerAddressMode::eClampToEdge,
                .addressModeW = vk::SamplerAddressMode::eClampToEdge,
            }),
            "create a sampler"
        );
    }
    std::expected<vk::Pipeline, std::string> pipeline_for(vk::Format format) {
        if (const auto found = pipelines.find(format); found != pipelines.end()) {
            return *found->second;
        }

        const std::array stages = {
            vk::PipelineShaderStageCreateInfo{
                .stage = vk::ShaderStageFlagBits::eVertex,
                .module = *shader,
                .pName = "vs_main",
            },
            vk::PipelineShaderStageCreateInfo{
                .stage = vk::ShaderStageFlagBits::eFragment,
                .module = *shader,
                .pName = "fs_main",
            },
        };
        const vk::VertexInputBindingDescription binding = {
            .binding = 0,
            .stride = sizeof(draw_instance),
            .inputRate = vk::VertexInputRate::eInstance,
        };
        const std::array attributes = {
            vk::VertexInputAttributeDescription{0, 0, vk::Format::eR32G32B32A32Sfloat, offsetof(draw_instance, rect)},
            vk::VertexInputAttributeDescription{1, 0, vk::Format::eR32G32B32A32Sfloat, offsetof(draw_instance, data)},
            vk::VertexInputAttributeDescription{2, 0, vk::Format::eR32G32B32A32Sfloat, offsetof(draw_instance, color)},
            vk::VertexInputAttributeDescription{3, 0, vk::Format::eR32G32B32A32Sfloat, offsetof(draw_instance, shape)},
            vk::VertexInputAttributeDescription{4, 0, vk::Format::eR32G32B32A32Sfloat, offsetof(draw_instance, axes)},
            vk::VertexInputAttributeDescription{5, 0, vk::Format::eR32G32B32A32Sfloat, offsetof(draw_instance, offset)},
        };
        const vk::PipelineVertexInputStateCreateInfo vertex_input = {
            .vertexBindingDescriptionCount = 1,
            .pVertexBindingDescriptions = &binding,
            .vertexAttributeDescriptionCount = static_cast<std::uint32_t>(attributes.size()),
            .pVertexAttributeDescriptions = attributes.data(),
        };
        const vk::PipelineInputAssemblyStateCreateInfo input_assembly = {.topology = vk::PrimitiveTopology::eTriangleStrip};
        const vk::PipelineViewportStateCreateInfo viewport = {.viewportCount = 1, .scissorCount = 1};
        const vk::PipelineRasterizationStateCreateInfo rasterization = {
            .polygonMode = vk::PolygonMode::eFill,
            .cullMode = vk::CullModeFlagBits::eNone,
            .lineWidth = 1.0f,
        };
        const vk::PipelineMultisampleStateCreateInfo multisample = {.rasterizationSamples = vk::SampleCountFlagBits::e1};
        const vk::PipelineColorBlendAttachmentState blend_attachment = {
            .blendEnable = vk::True,
            .srcColorBlendFactor = vk::BlendFactor::eOne,
            .dstColorBlendFactor = vk::BlendFactor::eOneMinusSrcAlpha,
            .colorBlendOp = vk::BlendOp::eAdd,
            .srcAlphaBlendFactor = vk::BlendFactor::eOne,
            .dstAlphaBlendFactor = vk::BlendFactor::eOneMinusSrcAlpha,
            .alphaBlendOp = vk::BlendOp::eAdd,
            .colorWriteMask = vk::ColorComponentFlagBits::eR | vk::ColorComponentFlagBits::eG |
                              vk::ColorComponentFlagBits::eB | vk::ColorComponentFlagBits::eA,
        };
        const vk::PipelineColorBlendStateCreateInfo blend = {.attachmentCount = 1, .pAttachments = &blend_attachment};
        const std::array dynamic_states = {vk::DynamicState::eViewport, vk::DynamicState::eScissor};
        const vk::PipelineDynamicStateCreateInfo dynamic = {
            .dynamicStateCount = static_cast<std::uint32_t>(dynamic_states.size()),
            .pDynamicStates = dynamic_states.data(),
        };
        const vk::PipelineRenderingCreateInfo rendering = {
            .colorAttachmentCount = 1,
            .pColorAttachmentFormats = &format,
        };
        auto created = device.createGraphicsPipeline(nullptr, {
                                                                  .pNext = &rendering,
                                                                  .stageCount = static_cast<std::uint32_t>(stages.size()),
                                                                  .pStages = stages.data(),
                                                                  .pVertexInputState = &vertex_input,
                                                                  .pInputAssemblyState = &input_assembly,
                                                                  .pViewportState = &viewport,
                                                                  .pRasterizationState = &rasterization,
                                                                  .pMultisampleState = &multisample,
                                                                  .pColorBlendState = &blend,
                                                                  .pDynamicState = &dynamic,
                                                                  .layout = *pipeline_layout,
                                                              });

        if (!created) {
            return std::unexpected(vulkan_error("create a pipeline", created.error()));
        }

        const vk::Pipeline pipeline = **created;
        pipelines.emplace(format, *std::move(created));
        return pipeline;
    }
    void_result ensure_buffer(gpu_buffer& target, vk::DeviceSize size, vk::BufferUsageFlags usage) {
        if (target.size >= size) {
            return {};
        }

        const vk::DeviceSize capacity = std::max<vk::DeviceSize>(size * 2, 4096);
        const vk::BufferCreateInfo buffer_info = vk::BufferCreateInfo{.size = capacity, .usage = usage};
        const vma::AllocationCreateInfo allocation_info = {
            .flags = vma::AllocationCreateFlagBits::eHostAccessRandom | vma::AllocationCreateFlagBits::eMapped,
            .usage = vma::MemoryUsage::eAuto,
        };
        vma::AllocationInfo allocated;
        auto created = allocator.createBuffer(buffer_info, allocation_info, allocated);

        if (!created) {
            return std::unexpected(vulkan_error("create a buffer", created.error()));
        }

        target = {.buffer = *std::move(created), .mapped = allocated.pMappedData, .size = capacity};
        return {};
    }
    void_result ensure_atlas_image(vk::Extent2D extent) {
        if (atlas_extent == extent) {
            return {};
        }

        auto image = create_image(allocator, {
                                                 .imageType = vk::ImageType::e2D,
                                                 .format = atlas_format,
                                                 .extent = {extent.width, extent.height, 1},
                                                 .mipLevels = 1,
                                                 .arrayLayers = 1,
                                                 .samples = vk::SampleCountFlagBits::e1,
                                                 .tiling = vk::ImageTiling::eOptimal,
                                                 .usage = vk::ImageUsageFlagBits::eTransferDst | vk::ImageUsageFlagBits::eSampled,
                                                 .initialLayout = vk::ImageLayout::eUndefined,
                                             });

        if (!image) {
            return std::unexpected(std::move(image).error());
        }

        auto view = device.createImageView({
            .image = **image,
            .viewType = vk::ImageViewType::e2D,
            .format = atlas_format,
            .subresourceRange = color_range,
        });

        if (!view) {
            return std::unexpected(vulkan_error("create the glyph atlas", view.error()));
        }

        wait_idle();
        atlas_view = *std::move(view);
        atlas_image = *std::move(image);
        atlas_layout = vk::ImageLayout::eUndefined;
        atlas_extent = extent;

        const vk::DescriptorImageInfo image_descriptor = {*sampler, *atlas_view, vk::ImageLayout::eShaderReadOnlyOptimal};

        for (const frame_state& frame : frames) {
            const vk::WriteDescriptorSet write = {
                .dstSet = *frame.descriptors,
                .dstBinding = 0,
                .descriptorCount = 1,
                .descriptorType = vk::DescriptorType::eCombinedImageSampler,
                .pImageInfo = &image_descriptor,
            };
            device.updateDescriptorSets(write, {});
        }

        return {};
    }

    void atlas_submitted() {
        std::ignore = atlas.take_dirty();

        if (atlas_extent.width > atlas_extent.height) {
            std::ignore = magnified_atlas.take_dirty();
        }

        atlas_layout = vk::ImageLayout::eShaderReadOnlyOptimal;
    }

    void retire_textures() {
        for (auto it = textures.begin(); it != textures.end();) {
            if (it->second.source.expired()) {
                retired.push_back(std::move(it->second));
                it = textures.erase(it);
            } else {
                ++it;
            }
        }

        for (auto it = dmabuf_textures.begin(); it != dmabuf_textures.end();) {
            if (it->second.source.expired() || it->second.last_used + dmabuf_idle_frames < serial) {
                retired.push_back(std::move(it->second));
                it = dmabuf_textures.erase(it);
            } else {
                ++it;
            }
        }

        std::erase_if(retired, [&](const texture& old) {
            if (old.last_used > completed) {
                return false;
            }

            free_slots.push_back(old.slot);
            return true;
        });
    }
    std::expected<texture*, std::string> texture_for(const image& source) {
        if (const auto found = textures.find(source.state().get()); found != textures.end()) {
            return &found->second;
        }

        const auto width = static_cast<std::uint32_t>(source.width());
        const auto height = static_cast<std::uint32_t>(source.height());
        return create_texture(source.state(), width, height, static_cast<std::uint32_t>(std::bit_width(std::max(width, height))), image_format, {});
    }

    std::expected<texture*, std::string> texture_for(const external_frame& source) {
        const auto found = textures.find(source.identity.get());

        if (found != textures.end()) {
            if (found->second.width == source.width && found->second.height == source.height && found->second.format == source.format) {
                return &found->second;
            }

            retired.push_back(std::move(found->second));
            textures.erase(found);
        }

        auto made = create_texture(source.identity, static_cast<std::uint32_t>(source.width), static_cast<std::uint32_t>(source.height), 1, external_format(source.format), external_components(source.format));

        if (made && *made) {
            (*made)->width = source.width;
            (*made)->height = source.height;
            (*made)->format = source.format;
        }

        return made;
    }

    std::expected<texture*, std::string> create_texture(std::weak_ptr<const void> source, std::uint32_t width, std::uint32_t height, std::uint32_t levels, vk::Format format, vk::ComponentMapping components) {
        if (width > max_image_size || height > max_image_size) {
            return nullptr;
        }

        const void* key = source.lock().get();
        const auto taken = take_slot();

        if (!taken) {
            return nullptr;
        }

        const std::uint32_t slot = *taken;

        texture made;
        made.source = std::move(source);
        made.slot = slot;
        made.levels = levels;
        made.id = next_texture_id++;
        auto image = create_image(allocator, {
                                                 .imageType = vk::ImageType::e2D,
                                                 .format = format,
                                                 .extent = {width, height, 1},
                                                 .mipLevels = made.levels,
                                                 .arrayLayers = 1,
                                                 .samples = vk::SampleCountFlagBits::e1,
                                                 .tiling = vk::ImageTiling::eOptimal,
                                                 .usage = vk::ImageUsageFlagBits::eTransferSrc | vk::ImageUsageFlagBits::eTransferDst | vk::ImageUsageFlagBits::eSampled,
                                                 .initialLayout = vk::ImageLayout::eUndefined,
                                             });

        if (!image) {
            free_slots.push_back(slot);
            return std::unexpected(std::move(image).error());
        }

        made.image = *std::move(image);

        if (auto done = store(
                made.view,
                device.createImageView({
                    .image = *made.image,
                    .viewType = vk::ImageViewType::e2D,
                    .format = format,
                    .components = components,
                    .subresourceRange = {vk::ImageAspectFlagBits::eColor, 0, made.levels, 0, 1},
                }),
                "create an image view"
            );
            !done) {
            free_slots.push_back(slot);
            return std::unexpected(std::move(done).error());
        }

        return &textures.emplace(key, std::move(made)).first->second;
    }
    void record_upload(const frame_state& frame, texture& target, vk::DeviceSize offset, int width, int height) {
        const vk::Image image = *target.image;
        const vk::ImageSubresourceRange all_levels = {vk::ImageAspectFlagBits::eColor, 0, target.levels, 0, 1};
        image_barrier(frame.commands, image, vk::ImageLayout::eUndefined, vk::ImageLayout::eTransferDstOptimal, vk::PipelineStageFlagBits2::eNone, {}, vk::PipelineStageFlagBits2::eCopy | vk::PipelineStageFlagBits2::eBlit, vk::AccessFlagBits2::eTransferWrite, all_levels);
        const vk::BufferImageCopy region = {
            .bufferOffset = offset,
            .imageSubresource = {vk::ImageAspectFlagBits::eColor, 0, 0, 1},
            .imageExtent = {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height), 1},
        };
        frame.commands.copyBufferToImage(*frame.staging.buffer, image, vk::ImageLayout::eTransferDstOptimal, region);

        for (std::uint32_t level = 1; level < target.levels; ++level) {
            image_barrier(frame.commands, image, vk::ImageLayout::eTransferDstOptimal, vk::ImageLayout::eTransferSrcOptimal, vk::PipelineStageFlagBits2::eCopy | vk::PipelineStageFlagBits2::eBlit, vk::AccessFlagBits2::eTransferWrite, vk::PipelineStageFlagBits2::eBlit, vk::AccessFlagBits2::eTransferRead, {vk::ImageAspectFlagBits::eColor, level - 1, 1, 0, 1});
            const int next_width = std::max(width / 2, 1);
            const int next_height = std::max(height / 2, 1);
            const vk::ImageBlit2 blit = {
                .srcSubresource = {vk::ImageAspectFlagBits::eColor, level - 1, 0, 1},
                .srcOffsets = std::array{vk::Offset3D{0, 0, 0}, vk::Offset3D{width, height, 1}},
                .dstSubresource = {vk::ImageAspectFlagBits::eColor, level, 0, 1},
                .dstOffsets = std::array{vk::Offset3D{0, 0, 0}, vk::Offset3D{next_width, next_height, 1}},
            };
            frame.commands.blitImage2({
                .srcImage = image,
                .srcImageLayout = vk::ImageLayout::eTransferSrcOptimal,
                .dstImage = image,
                .dstImageLayout = vk::ImageLayout::eTransferDstOptimal,
                .regionCount = 1,
                .pRegions = &blit,
                .filter = vk::Filter::eLinear,
            });
            width = next_width;
            height = next_height;
        }

        const std::uint32_t last = target.levels - 1;

        if (last > 0) {
            image_barrier(frame.commands, image, vk::ImageLayout::eTransferSrcOptimal, vk::ImageLayout::eShaderReadOnlyOptimal, vk::PipelineStageFlagBits2::eBlit, vk::AccessFlagBits2::eTransferRead, vk::PipelineStageFlagBits2::eFragmentShader, vk::AccessFlagBits2::eShaderSampledRead, {vk::ImageAspectFlagBits::eColor, 0, last, 0, 1});
        }

        image_barrier(frame.commands, image, vk::ImageLayout::eTransferDstOptimal, vk::ImageLayout::eShaderReadOnlyOptimal, vk::PipelineStageFlagBits2::eCopy | vk::PipelineStageFlagBits2::eBlit, vk::AccessFlagBits2::eTransferWrite, vk::PipelineStageFlagBits2::eFragmentShader, vk::AccessFlagBits2::eShaderSampledRead, {vk::ImageAspectFlagBits::eColor, last, 1, 0, 1});
        target.uploaded = true;
    }

    struct external_upload {
        const external_frame* source = nullptr;
        texture* target = nullptr;
        std::vector<pixel_rect> regions{};
        std::vector<vk::DeviceSize> offsets{};
    };

    void record_external_upload(const frame_state& frame, const external_upload& upload, std::uint8_t* staged) {
        const external_frame& source = *upload.source;
        texture& target = *upload.target;
        std::vector<vk::BufferImageCopy> copies;

        for (const auto [region, offset] : std::views::zip(upload.regions, upload.offsets)) {
            const auto row = static_cast<std::size_t>(region.width) * 4;
            const auto* from = reinterpret_cast<const std::uint8_t*>(source.pixels.data()) + static_cast<std::size_t>(region.y) * source.stride + static_cast<std::size_t>(region.x) * 4;

            for (int line = 0; line < region.height; ++line) {
                std::copy_n(from + static_cast<std::size_t>(line) * source.stride, row, staged + offset + static_cast<std::size_t>(line) * row);
            }

            copies.push_back({
                .bufferOffset = offset,
                .imageSubresource = {vk::ImageAspectFlagBits::eColor, 0, 0, 1},
                .imageOffset = {region.x, region.y, 0},
                .imageExtent = {static_cast<std::uint32_t>(region.width), static_cast<std::uint32_t>(region.height), 1},
            });
        }

        const vk::ImageLayout before = target.uploaded ? vk::ImageLayout::eShaderReadOnlyOptimal : vk::ImageLayout::eUndefined;
        image_barrier(frame.commands, *target.image, before, vk::ImageLayout::eTransferDstOptimal, vk::PipelineStageFlagBits2::eFragmentShader, {}, vk::PipelineStageFlagBits2::eCopy, vk::AccessFlagBits2::eTransferWrite);

        if (!copies.empty()) {
            frame.commands.copyBufferToImage(*frame.staging.buffer, *target.image, vk::ImageLayout::eTransferDstOptimal, copies);
        }

        image_barrier(frame.commands, *target.image, vk::ImageLayout::eTransferDstOptimal, vk::ImageLayout::eShaderReadOnlyOptimal, vk::PipelineStageFlagBits2::eCopy, vk::AccessFlagBits2::eTransferWrite, vk::PipelineStageFlagBits2::eFragmentShader, vk::AccessFlagBits2::eShaderSampledRead);
        target.uploaded = true;
    }

    void_result wait_for_frame(frame_state& frame) {
        if (auto done = check(device.waitForFences(*frame.finished, vk::True, no_timeout), "wait for a frame"); !done) {
            return done;
        }

        completed = std::max(completed, frame.serial);
        frame.held.clear();
        frame.sync_semaphores_used = 0;
        frame.waits.clear();
        frame.foreign_images.clear();
        return {};
    }

    void_result upload_storage(vk::DescriptorSet set, gpu_buffer& target, bool& bound, std::uint32_t binding, std::span<const std::byte> data) {
        const vk::Buffer old = *target.buffer;

        if (auto ready = ensure_buffer(target, std::max<std::size_t>(data.size(), 16), vk::BufferUsageFlagBits::eStorageBuffer); !ready) {
            return ready;
        }

        if (!data.empty()) {
            std::ranges::copy(data, static_cast<std::byte*>(target.mapped));
            std::ignore = target.buffer.getAllocation().flush(0, vk::WholeSize);
        }

        if (!bound || *target.buffer != old) {
            const vk::DescriptorBufferInfo buffer_info = {*target.buffer, 0, vk::WholeSize};
            device.updateDescriptorSets(
                vk::WriteDescriptorSet{
                    .dstSet = set,
                    .dstBinding = binding,
                    .descriptorCount = 1,
                    .descriptorType = vk::DescriptorType::eStorageBuffer,
                    .pBufferInfo = &buffer_info,
                },
                {}
            );
            bound = true;
        }

        return {};
    }

    void_result begin_frame(frame_state& frame, const canvas& scene) {
        const auto layers = scene.layer_table();
        const auto base_size = static_cast<std::uint32_t>(atlas.size());
        magnified_glyphs.clear();
        bool packed_atlas = false;

        if (base_size + magnified_atlas.size() <= max_image_size) {
            canvas_access::magnify_glyphs(scene, layers, magnified_atlas, magnified_glyphs);
            const auto magnified_size = static_cast<std::uint32_t>(magnified_atlas.size());

            if (base_size + magnified_size <= max_image_size && (!magnified_glyphs.empty() || atlas_extent.width > atlas_extent.height)) {
                packed_atlas = ensure_atlas_image({base_size + magnified_size, std::max(base_size, magnified_size)}).has_value();
            }
        }

        if (!packed_atlas) {
            magnified_glyphs.clear();

            if (auto ready = ensure_atlas_image({base_size, base_size}); !ready) {
                return ready;
            }
        }

        frame.serial = ++serial;
        retire_textures();

        const auto images = scene.images();
        std::vector<texture*> used(images.size(), nullptr);
        std::vector<std::size_t> uploads;

        for (std::size_t index = 0; index < images.size(); ++index) {
            auto found = texture_for(images[index]);

            if (!found) {
                return std::unexpected(std::move(found).error());
            }

            used[index] = *found;

            if (!*found) {
                continue;
            }

            (*found)->last_used = serial;

            if (!(*found)->uploaded) {
                uploads.push_back(index);
            }
        }

        const auto externals = scene.externals();
        std::vector<texture*> external_used(externals.size(), nullptr);
        std::vector<external_upload> external_uploads;

        std::vector<vk::Image> acquires;

        for (std::size_t index = 0; index < externals.size(); ++index) {
            const external_frame& source = *externals[index];

            if (!source.planes.empty()) {
                auto imported = dmabuf_texture_for(source);

                if (!imported) {
                    return std::unexpected(std::move(imported).error());
                }

                external_used[index] = *imported;

                if (!*imported) {
                    continue;
                }

                (*imported)->last_used = serial;
                frame.held.push_back(externals[index]);
                const vk::Image image = *(*imported)->imported;

                if (!std::ranges::contains(acquires, image)) {
                    acquires.push_back(image);

                    if (auto waited = wait_for_producer(frame, source); !waited) {
                        return waited;
                    }
                }

                continue;
            }

            auto found = texture_for(source);

            if (!found) {
                return std::unexpected(std::move(found).error());
            }

            external_used[index] = *found;

            if (!*found) {
                continue;
            }

            texture& target = **found;
            target.last_used = serial;

            if (target.generation == source.generation) {
                continue;
            }

            external_upload upload{.source = &source, .target = &target};

            if (target.uploaded && !source.whole && target.generation + 1 == source.generation) {
                upload.regions = source.damage;
            } else {
                upload.regions.push_back({0, 0, source.width, source.height});
            }

            target.generation = source.generation;
            external_uploads.push_back(std::move(upload));
        }

        const std::size_t instances_size = scene.instances().size_bytes();

        if (auto ready = ensure_buffer(frame.instances, std::max<std::size_t>(instances_size, 1), vk::BufferUsageFlagBits::eVertexBuffer); !ready) {
            return ready;
        }

        if (instances_size > 0) {
            auto* instances = static_cast<draw_instance*>(frame.instances.mapped);
            auto* out = instances;

            for (const draw_instance& drawn : scene.instances()) {
                *out = drawn;

                if (std::get<2>(drawn.shape) == kind_image) {
                    const auto index = static_cast<std::size_t>(std::get<3>(drawn.shape));
                    const bool external = (static_cast<unsigned>(std::get<1>(drawn.shape)) & image_external) != 0;

                    if (const texture* found = external ? external_used[index] : used[index]) {
                        std::get<3>(out->shape) = static_cast<float>(found->slot);
                    } else {
                        out->color = {};
                        out->shape = {0, 0, kind_rounded_rect, 0};
                    }
                }

                ++out;
            }

            for (const auto& glyph : magnified_glyphs) {
                auto& magnified = instances[glyph.index];
                magnified = glyph.instance;
                magnified.data[0] += static_cast<float>(base_size);
            }

            std::ignore = frame.instances.buffer.getAllocation().flush(0, vk::WholeSize);
        }

        if (auto ready = upload_storage(*frame.descriptors, frame.paths, frame.paths_bound, 3, std::as_bytes(scene.path_data())); !ready) {
            return ready;
        }

        if (auto ready = upload_storage(*frame.descriptors, frame.layers, frame.layers_bound, 4, std::as_bytes(std::span(layers))); !ready) {
            return ready;
        }

        const auto rounded_clips = scene.rounded_clip_table(layers);

        if (auto ready = upload_storage(*frame.descriptors, frame.rounded_clips, frame.rounded_clips_bound, 5, std::as_bytes(std::span(rounded_clips))); !ready) {
            return ready;
        }

        const auto dirty_area = [this](const glyph_atlas& source) -> std::optional<rect> {
            const auto size = static_cast<float>(source.size());
            return atlas_layout == vk::ImageLayout::eUndefined ? std::optional(rect{0, 0, size, size}) : canvas_access::atlas_dirty(source);
        };
        struct atlas_upload {
            const glyph_atlas& source;
            std::optional<rect> area;
            int x_offset;
            vk::DeviceSize offset = 0;
        };
        std::array atlas_uploads{
            atlas_upload{atlas, dirty_area(atlas), 0},
            atlas_upload{magnified_atlas, packed_atlas ? dirty_area(magnified_atlas) : std::nullopt, atlas.size()},
        };
        vk::DeviceSize staging_size = 0;

        for (auto& upload : atlas_uploads) {
            if (upload.area) {
                upload.offset = (staging_size + 15) & ~vk::DeviceSize{15};
                staging_size = upload.offset + static_cast<vk::DeviceSize>(upload.area->width) * static_cast<vk::DeviceSize>(upload.area->height);
            }
        }

        std::vector<vk::DeviceSize> upload_offsets;

        for (const std::size_t index : uploads) {
            // Copies from a buffer must start at a multiple of the texel size.
            staging_size = (staging_size + 15) & ~vk::DeviceSize{15};
            upload_offsets.push_back(staging_size);
            staging_size += images[index].rgba().size();
        }

        for (external_upload& upload : external_uploads) {
            for (const pixel_rect& region : upload.regions) {
                staging_size = (staging_size + 15) & ~vk::DeviceSize{15};
                upload.offsets.push_back(staging_size);
                staging_size += static_cast<vk::DeviceSize>(region.width) * static_cast<vk::DeviceSize>(region.height) * 4;
            }
        }

        constexpr vk::DeviceSize kept_staging_size = vk::DeviceSize{1} << 20;

        if (frame.staging.size > std::max(staging_size * 4, kept_staging_size)) {
            frame.staging = {};
        }

        if (staging_size > 0) {
            if (auto ready = ensure_buffer(frame.staging, staging_size, vk::BufferUsageFlagBits::eTransferSrc); !ready) {
                return ready;
            }
        }

        if (auto done = check(frame.commands.reset({}), "reset a command buffer"); !done) {
            return done;
        }

        if (auto done = check(frame.commands.begin({.flags = vk::CommandBufferUsageFlagBits::eOneTimeSubmit}), "begin a command buffer"); !done) {
            return done;
        }

        auto* staged = static_cast<std::uint8_t*>(frame.staging.mapped);

        if (std::ranges::any_of(atlas_uploads, [](const auto& upload) { return upload.area.has_value(); })) {
            image_barrier(frame.commands, *atlas_image, atlas_layout, vk::ImageLayout::eTransferDstOptimal, vk::PipelineStageFlagBits2::eFragmentShader, {}, vk::PipelineStageFlagBits2::eCopy, vk::AccessFlagBits2::eTransferWrite);

            for (const auto& upload : atlas_uploads) {
                if (!upload.area) {
                    continue;
                }

                const auto x = static_cast<int>(upload.area->x);
                const auto y = static_cast<int>(upload.area->y);
                const auto width = static_cast<int>(upload.area->width);
                const auto height = static_cast<int>(upload.area->height);

                for (int row = 0; row < height; ++row) {
                    std::copy_n(upload.source.pixels().data() + std::ptrdiff_t{y + row} * upload.source.size() + x, width, staged + upload.offset + std::ptrdiff_t{row} * width);
                }

                const vk::BufferImageCopy region = {
                    .bufferOffset = upload.offset,
                    .imageSubresource = {vk::ImageAspectFlagBits::eColor, 0, 0, 1},
                    .imageOffset = {upload.x_offset + x, y, 0},
                    .imageExtent = {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height), 1},
                };
                frame.commands.copyBufferToImage(*frame.staging.buffer, *atlas_image, vk::ImageLayout::eTransferDstOptimal, region);
            }

            image_barrier(frame.commands, *atlas_image, vk::ImageLayout::eTransferDstOptimal, vk::ImageLayout::eShaderReadOnlyOptimal, vk::PipelineStageFlagBits2::eCopy, vk::AccessFlagBits2::eTransferWrite, vk::PipelineStageFlagBits2::eFragmentShader, vk::AccessFlagBits2::eShaderSampledRead);
        }

        for (const auto [index, offset] : std::views::zip(uploads, upload_offsets)) {
            const image& source = images[index];
            std::ranges::copy(source.rgba(), staged + offset);
            record_upload(frame, *used[index], offset, source.width(), source.height());
        }

        for (const external_upload& upload : external_uploads) {
            record_external_upload(frame, upload, staged);
        }

        for (const vk::Image image : acquires) {
            foreign_barrier(frame, image, true);
        }

        frame.foreign_images = std::move(acquires);

        if (staging_size > 0) {
            std::ignore = frame.staging.buffer.getAllocation().flush(0, vk::WholeSize);
        }

        std::vector<vk::DescriptorImageInfo> infos;
        infos.reserve(used.size() + external_used.size());
        std::vector<vk::WriteDescriptorSet> writes;

        used.insert(used.end(), external_used.begin(), external_used.end());

        for (const texture* found : used) {
            if (!found || frame.written[found->slot] == found->id) {
                continue;
            }

            frame.written[found->slot] = found->id;
            infos.push_back({nullptr, *found->view, vk::ImageLayout::eShaderReadOnlyOptimal});
            writes.push_back({
                .dstSet = *frame.descriptors,
                .dstBinding = 1,
                .dstArrayElement = found->slot,
                .descriptorCount = 1,
                .descriptorType = vk::DescriptorType::eSampledImage,
                .pImageInfo = &infos.back(),
            });
        }

        if (!writes.empty()) {
            device.updateDescriptorSets(writes, {});
        }

        return {};
    }
    void draw_scene(const frame_state& frame, const canvas& scene, vk::Pipeline pipeline, vk::ImageView target, vk::Extent2D extent, bool transparent = false) const {
        const color clear = scene.clear_color();
        const float alpha = transparent ? clear.a : 1.0f;
        const vk::RenderingAttachmentInfo attachment = {
            .imageView = target,
            .imageLayout = vk::ImageLayout::eColorAttachmentOptimal,
            .loadOp = vk::AttachmentLoadOp::eClear,
            .storeOp = vk::AttachmentStoreOp::eStore,
            .clearValue = {.color = {.float32 = {{clear.r * alpha, clear.g * alpha, clear.b * alpha, alpha}}}},
        };
        frame.commands.beginRendering({
            .renderArea = {{0, 0}, extent},
            .layerCount = 1,
            .colorAttachmentCount = 1,
            .pColorAttachments = &attachment,
        });

        if (!scene.instances().empty()) {
            const auto width = static_cast<float>(extent.width);
            const auto height = static_cast<float>(extent.height);
            const push_constants push = {
                .viewport = {width, height},
                .atlas_size = {static_cast<float>(atlas_extent.width), static_cast<float>(atlas_extent.height)},
            };
            frame.commands.bindPipeline(vk::PipelineBindPoint::eGraphics, pipeline);
            frame.commands.setViewport(0, vk::Viewport{.x = 0, .y = 0, .width = width, .height = height, .minDepth = 0, .maxDepth = 1});
            frame.commands.bindDescriptorSets(vk::PipelineBindPoint::eGraphics, *pipeline_layout, 0, *frame.descriptors, {});
            frame.commands.pushConstants<push_constants>(*pipeline_layout, vk::ShaderStageFlagBits::eVertex, 0, push);
            frame.commands.bindVertexBuffers(0, *frame.instances.buffer, vk::DeviceSize{0});

            const auto layers = scene.layer_table();

            for (const auto& batch : scene.batches()) {
                vk::Rect2D scissor{{0, 0}, extent};

                if (const auto shown = scene.device_clip(batch, layers)) {
                    const rect clip = *shown;
                    const auto left = static_cast<std::uint32_t>(std::clamp(std::floor(clip.x), 0.0f, width));
                    const auto top = static_cast<std::uint32_t>(std::clamp(std::floor(clip.y), 0.0f, height));
                    const auto right = static_cast<std::uint32_t>(std::clamp(std::ceil(clip.x + clip.width), 0.0f, width));
                    const auto bottom = static_cast<std::uint32_t>(std::clamp(std::ceil(clip.y + clip.height), 0.0f, height));

                    if (right <= left || bottom <= top) {
                        continue;
                    }

                    scissor = vk::Rect2D{{static_cast<std::int32_t>(left), static_cast<std::int32_t>(top)}, {right - left, bottom - top}};
                }

                frame.commands.setScissor(0, scissor);
                frame.commands.draw(4, static_cast<std::uint32_t>(batch.instance_count), 0, static_cast<std::uint32_t>(batch.first_instance));
            }
        }

        frame.commands.endRendering();
    }
};

struct vulkan_surface_state : presentation_backend {
    std::expected<presentation_result, std::string> present(native_surface&, const canvas&) override;
    vulkan_device_state* owner = nullptr;
    vk::raii::SurfaceKHR surface = nullptr;
    vk::raii::SwapchainKHR swapchain = nullptr;
    vk::Format format = vk::Format::eUndefined;
    vk::ColorSpaceKHR color_space = vk::ColorSpaceKHR::eSrgbNonlinear;
    vk::PresentModeKHR present_mode = vk::PresentModeKHR::eFifo;
    vk::CompositeAlphaFlagBitsKHR composite_alpha = vk::CompositeAlphaFlagBitsKHR::eOpaque;
    vk::Extent2D extent;
    std::vector<vk::Image> images;
    std::vector<vk::raii::ImageView> views;
    // Presentation can retain a semaphore until the same swapchain image is acquired again.
    std::vector<vk::raii::Semaphore> render_finished;
    bool out_of_date = true;

    vulkan_surface_state() = default;
    vulkan_surface_state(const vulkan_surface_state&) = delete;
    vulkan_surface_state& operator=(const vulkan_surface_state&) = delete;

    ~vulkan_surface_state() override {
        if (owner) {
            owner->wait_idle();
        }
    }

    void_result choose_formats(surface_alpha alpha) {
        const vk::raii::PhysicalDevice& physical = owner->physical_device;

        const auto supported = physical.getSurfaceSupportKHR(owner->queue_family, *surface);

        if (!supported) {
            return std::unexpected(vulkan_error("check for window support", supported.error()));
        }

        if (!*supported) {
            return std::unexpected("The GPU's graphics queue can't present to this window");
        }

        const auto formats = physical.getSurfaceFormatsKHR(*surface);

        if (!formats) {
            return std::unexpected(vulkan_error("list window formats", formats.error()));
        }

        for (const vk::Format wanted : {vk::Format::eB8G8R8A8Unorm, vk::Format::eR8G8B8A8Unorm}) {
            const auto found = std::ranges::find_if(*formats, [&](const vk::SurfaceFormatKHR& offered) {
                return offered.format == wanted && offered.colorSpace == vk::ColorSpaceKHR::eSrgbNonlinear;
            });

            if (found != formats->end()) {
                format = found->format;
                color_space = found->colorSpace;
                break;
            }
        }

        if (format == vk::Format::eUndefined) {
            return std::unexpected("The window offers no 8-bit RGBA format");
        }

        const auto modes = physical.getSurfacePresentModesKHR(*surface);

        if (!modes) {
            return std::unexpected(vulkan_error("list present modes", modes.error()));
        }

        // FIFO presentation can block while a window is hidden.
        if (std::ranges::contains(*modes, vk::PresentModeKHR::eMailbox)) {
            present_mode = vk::PresentModeKHR::eMailbox;
        }

        const auto capabilities = physical.getSurfaceCapabilitiesKHR(*surface);

        if (!capabilities) {
            return std::unexpected(vulkan_error("read window capabilities", capabilities.error()));
        }

        const auto preferred = alpha == surface_alpha::transparent ? vk::CompositeAlphaFlagBitsKHR::ePreMultiplied
                                                                   : vk::CompositeAlphaFlagBitsKHR::eOpaque;

        for (const vk::CompositeAlphaFlagBitsKHR wanted :
             {preferred, vk::CompositeAlphaFlagBitsKHR::eOpaque, vk::CompositeAlphaFlagBitsKHR::ePreMultiplied,
              vk::CompositeAlphaFlagBitsKHR::eInherit, vk::CompositeAlphaFlagBitsKHR::ePostMultiplied}) {
            if (capabilities->supportedCompositeAlpha & wanted) {
                composite_alpha = wanted;
                break;
            }
        }

        return {};
    }
    std::expected<bool, std::string> recreate(vk::Extent2D wanted) {
        const auto capabilities = owner->physical_device.getSurfaceCapabilitiesKHR(*surface);

        if (!capabilities) {
            return std::unexpected(vulkan_error("read window capabilities", capabilities.error()));
        }

        const auto selected = choose_swapchain_extent(
            {wanted.width, wanted.height},
            {capabilities->currentExtent.width, capabilities->currentExtent.height},
            {capabilities->minImageExtent.width, capabilities->minImageExtent.height},
            {capabilities->maxImageExtent.width, capabilities->maxImageExtent.height}
        );

        if (!selected) {
            out_of_date = true;
            return false;
        }

        wanted = vk::Extent2D{.width = selected->width, .height = selected->height};
        owner->wait_idle();
        views.clear();
        render_finished.clear();
        images.clear();

        std::uint32_t image_count = capabilities->minImageCount + 1;

        if (capabilities->maxImageCount != 0) {
            image_count = std::min(image_count, capabilities->maxImageCount);
        }

        auto created = owner->device.createSwapchainKHR({
            .surface = *surface,
            .minImageCount = image_count,
            .imageFormat = format,
            .imageColorSpace = color_space,
            .imageExtent = wanted,
            .imageArrayLayers = 1,
            .imageUsage = vk::ImageUsageFlagBits::eColorAttachment,
            .imageSharingMode = vk::SharingMode::eExclusive,
            .preTransform = capabilities->currentTransform,
            .compositeAlpha = composite_alpha,
            .presentMode = present_mode,
            .clipped = vk::True,
            .oldSwapchain = *swapchain,
        });

        if (!created) {
            swapchain = nullptr;
            return std::unexpected(vulkan_error("create a swapchain", created.error()));
        }

        swapchain = *std::move(created);
        extent = wanted;

        auto swapchain_images = swapchain.getImages();

        if (!swapchain_images) {
            return std::unexpected(vulkan_error("list swapchain images", swapchain_images.error()));
        }

        images = *std::move(swapchain_images);

        for (const vk::Image image : images) {
            auto view = owner->device.createImageView({
                .image = image,
                .viewType = vk::ImageViewType::e2D,
                .format = format,
                .subresourceRange = color_range,
            });

            if (!view) {
                return std::unexpected(vulkan_error("create a swapchain image view", view.error()));
            }

            views.push_back(*std::move(view));

            auto semaphore = owner->device.createSemaphore({});

            if (!semaphore) {
                return std::unexpected(vulkan_error("create a semaphore", semaphore.error()));
            }

            render_finished.push_back(*std::move(semaphore));
        }

        out_of_date = false;
        return true;
    }
};

}

std::expected<std::unique_ptr<detail::renderer_backend>, std::string> detail::create_vulkan_renderer(glyph_atlas& atlas) {
    auto state = std::make_unique<detail::vulkan_device_state>(atlas);

    if (auto done = state->create_instance(); !done) {
        return std::unexpected(std::move(done).error());
    }

    if (auto done = state->create_device(); !done) {
        return std::unexpected(std::move(done).error());
    }

    if (auto done = state->create_shared_objects(); !done) {
        return std::unexpected(std::move(done).error());
    }

    return state;
}

std::expected<pixel_image, std::string> detail::vulkan_device_state::render_to_image(const canvas& frame, int width, int height) {
    detail::vulkan_device_state& gpu = *this;
    const auto pipeline = gpu.pipeline_for(detail::offscreen_format);

    if (!pipeline) {
        return std::unexpected(pipeline.error());
    }

    const vk::Extent2D extent = {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height)};
    auto image = detail::create_image(gpu.allocator, {
                                                         .imageType = vk::ImageType::e2D,
                                                         .format = detail::offscreen_format,
                                                         .extent = {extent.width, extent.height, 1},
                                                         .mipLevels = 1,
                                                         .arrayLayers = 1,
                                                         .samples = vk::SampleCountFlagBits::e1,
                                                         .tiling = vk::ImageTiling::eOptimal,
                                                         .usage = vk::ImageUsageFlagBits::eColorAttachment | vk::ImageUsageFlagBits::eTransferSrc,
                                                         .initialLayout = vk::ImageLayout::eUndefined,
                                                     });

    if (!image) {
        return std::unexpected(std::move(image).error());
    }

    vk::raii::ImageView view = nullptr;

    if (auto done = detail::store(
            view,
            gpu.device.createImageView({
                .image = **image,
                .viewType = vk::ImageViewType::e2D,
                .format = detail::offscreen_format,
                .subresourceRange = detail::color_range,
            }),
            "create an image view"
        );
        !done) {
        return std::unexpected(std::move(done).error());
    }

    detail::gpu_buffer readback;
    const auto byte_count = static_cast<vk::DeviceSize>(width) * static_cast<vk::DeviceSize>(height) * 4;

    if (auto ready = gpu.ensure_buffer(readback, byte_count, vk::BufferUsageFlagBits::eTransferDst); !ready) {
        return std::unexpected(std::move(ready).error());
    }

    struct wait_on_exit {
        const detail::vulkan_device_state& gpu;
        ~wait_on_exit() { gpu.wait_idle(); }
    } waiter{gpu};

    detail::frame_state& current = gpu.frames[gpu.frame_index];

    if (auto ready = gpu.wait_for_frame(current); !ready) {
        return std::unexpected(std::move(ready).error());
    }

    if (auto ready = gpu.begin_frame(current, frame); !ready) {
        return std::unexpected(std::move(ready).error());
    }

    detail::image_barrier(current.commands, **image, vk::ImageLayout::eUndefined, vk::ImageLayout::eColorAttachmentOptimal, vk::PipelineStageFlagBits2::eColorAttachmentOutput, {}, vk::PipelineStageFlagBits2::eColorAttachmentOutput, vk::AccessFlagBits2::eColorAttachmentWrite);
    gpu.draw_scene(current, frame, *pipeline, *view, extent);
    gpu.end_frame(current);
    detail::image_barrier(current.commands, **image, vk::ImageLayout::eColorAttachmentOptimal, vk::ImageLayout::eTransferSrcOptimal, vk::PipelineStageFlagBits2::eColorAttachmentOutput, vk::AccessFlagBits2::eColorAttachmentWrite, vk::PipelineStageFlagBits2::eCopy, vk::AccessFlagBits2::eTransferRead);
    const vk::BufferImageCopy region = {
        .imageSubresource = {vk::ImageAspectFlagBits::eColor, 0, 0, 1},
        .imageExtent = {extent.width, extent.height, 1},
    };
    current.commands.copyImageToBuffer(**image, vk::ImageLayout::eTransferSrcOptimal, *readback.buffer, region);
    const vk::MemoryBarrier2 host_read = {
        .srcStageMask = vk::PipelineStageFlagBits2::eCopy,
        .srcAccessMask = vk::AccessFlagBits2::eTransferWrite,
        .dstStageMask = vk::PipelineStageFlagBits2::eHost,
        .dstAccessMask = vk::AccessFlagBits2::eHostRead,
    };
    current.commands.pipelineBarrier2({.memoryBarrierCount = 1, .pMemoryBarriers = &host_read});

    if (auto done = detail::check(current.commands.end(), "end a command buffer"); !done) {
        return std::unexpected(std::move(done).error());
    }

    if (auto done = detail::check(gpu.device.resetFences(*current.finished), "reset a fence"); !done) {
        return std::unexpected(std::move(done).error());
    }

    const vk::CommandBufferSubmitInfo commands_info = {.commandBuffer = *current.commands};
    const vk::SubmitInfo2 submit = {
        .waitSemaphoreInfoCount = static_cast<std::uint32_t>(current.waits.size()),
        .pWaitSemaphoreInfos = current.waits.data(),
        .commandBufferInfoCount = 1,
        .pCommandBufferInfos = &commands_info,
    };

    if (auto done = detail::check(gpu.queue.submit2(submit, *current.finished), "submit a frame"); !done) {
        return std::unexpected(std::move(done).error());
    }

    gpu.atlas_submitted();

    if (auto done = gpu.wait_for_frame(current); !done) {
        return std::unexpected(std::move(done).error());
    }

    std::ignore = readback.buffer.getAllocation().invalidate(0, vk::WholeSize);
    pixel_image result{.width = width, .height = height, .rgba = {}};
    const auto* pixels = static_cast<const std::uint8_t*>(readback.mapped);
    result.rgba.assign(pixels, pixels + byte_count);
    return result;
}

std::expected<std::unique_ptr<detail::presentation_backend>, std::string> detail::vulkan_device_state::create_surface(
    const native_surface& window, surface_alpha alpha
) {
    auto state = std::make_unique<detail::vulkan_surface_state>();
    state->owner = this;

    const vk::raii::Instance& vulkan = state->owner->instance;

    auto created = detail::create_presentation_surface(vulkan, window.handles());

    if (!created) {
        return std::unexpected(std::move(created).error());
    }

    state->surface = *std::move(created);

    if (auto done = state->choose_formats(alpha); !done) {
        return std::unexpected(std::move(done).error());
    }

    return state;
}

std::expected<presentation_result, std::string> detail::vulkan_surface_state::present(native_surface& window, const canvas& frame) {
    detail::vulkan_surface_state& target = *this;
    detail::vulkan_device_state& gpu = *target.owner;

    const auto pipeline = gpu.pipeline_for(target.format);

    if (!pipeline) {
        return std::unexpected(pipeline.error());
    }

    const float scale = window.scale();
    const aqr::size logical = window.size();
    const auto pixels = [scale](float length) {
        return length > 0 ? static_cast<std::uint32_t>(std::max(1L, std::lround(length * scale))) : 0u;
    };
    const vk::Extent2D wanted = {pixels(logical.width), pixels(logical.height)};

    if (wanted.width == 0 || wanted.height == 0) {
        target.out_of_date = true;
        return presentation_result::deferred;
    }

    // A present can report that the swapchain is out of date, which loses that frame.
    for (int attempt = 0; attempt < 2; ++attempt) {
        detail::frame_state& current = gpu.frames[gpu.frame_index];

        if (auto ready = gpu.wait_for_frame(current); !ready) {
            return std::unexpected(std::move(ready).error());
        }

        if (target.out_of_date || wanted != target.extent) {
            const auto ready = target.recreate(wanted);

            if (!ready) {
                return std::unexpected(ready.error());
            }

            if (!*ready) {
                return presentation_result::deferred;
            }
        }

        window.set_buffer_scale(scale);

        const auto acquired = target.swapchain.acquireNextImage(detail::no_timeout, *current.image_available);

        if (acquired.result == vk::Result::eErrorOutOfDateKHR) {
            target.out_of_date = true;
            continue;
        }

        if (acquired.result != vk::Result::eSuccess && acquired.result != vk::Result::eSuboptimalKHR) {
            return std::unexpected(detail::vulkan_error("acquire an image", acquired.result));
        }

        const std::uint32_t image_index = acquired.value;

        if (auto ready = gpu.begin_frame(current, frame); !ready) {
            return std::unexpected(std::move(ready).error());
        }

        const vk::Image image = target.images[image_index];
        detail::image_barrier(current.commands, image, vk::ImageLayout::eUndefined, vk::ImageLayout::eColorAttachmentOptimal, vk::PipelineStageFlagBits2::eColorAttachmentOutput, {}, vk::PipelineStageFlagBits2::eColorAttachmentOutput, vk::AccessFlagBits2::eColorAttachmentWrite);
        gpu.draw_scene(
            current, frame, *pipeline, *target.views[image_index], target.extent,
            target.composite_alpha == vk::CompositeAlphaFlagBitsKHR::ePreMultiplied
        );
        gpu.end_frame(current);
        detail::image_barrier(current.commands, image, vk::ImageLayout::eColorAttachmentOptimal, vk::ImageLayout::ePresentSrcKHR, vk::PipelineStageFlagBits2::eColorAttachmentOutput, vk::AccessFlagBits2::eColorAttachmentWrite, vk::PipelineStageFlagBits2::eNone, {});

        if (auto done = detail::check(current.commands.end(), "end a command buffer"); !done) {
            return std::unexpected(std::move(done).error());
        }

        if (auto done = detail::check(gpu.device.resetFences(*current.finished), "reset a fence"); !done) {
            return std::unexpected(std::move(done).error());
        }

        std::vector<vk::SemaphoreSubmitInfo> waits = current.waits;
        waits.push_back({
            .semaphore = *current.image_available,
            .stageMask = vk::PipelineStageFlagBits2::eColorAttachmentOutput,
        });
        const vk::SemaphoreSubmitInfo signal = {
            .semaphore = *target.render_finished[image_index],
            .stageMask = vk::PipelineStageFlagBits2::eAllCommands,
        };
        const vk::CommandBufferSubmitInfo commands_info = {.commandBuffer = *current.commands};
        const vk::SubmitInfo2 submit = {
            .waitSemaphoreInfoCount = static_cast<std::uint32_t>(waits.size()),
            .pWaitSemaphoreInfos = waits.data(),
            .commandBufferInfoCount = 1,
            .pCommandBufferInfos = &commands_info,
            .signalSemaphoreInfoCount = 1,
            .pSignalSemaphoreInfos = &signal,
        };

        if (auto done = detail::check(gpu.queue.submit2(submit, *current.finished), "submit a frame"); !done) {
            return std::unexpected(std::move(done).error());
        }

        gpu.atlas_submitted();
        gpu.frame_index = (gpu.frame_index + 1) % detail::frames_in_flight;

        const vk::Semaphore finished = *target.render_finished[image_index];
        const vk::SwapchainKHR presented_swapchain = *target.swapchain;
        const vk::Result presented = gpu.queue.presentKHR({
            .waitSemaphoreCount = 1,
            .pWaitSemaphores = &finished,
            .swapchainCount = 1,
            .pSwapchains = &presented_swapchain,
            .pImageIndices = &image_index,
        });

        if (presented == vk::Result::eSuccess) {
            return presentation_result::presented;
        }

        if (presented == vk::Result::eSuboptimalKHR) {
            target.out_of_date = true;
            return presentation_result::presented;
        }

        if (presented != vk::Result::eErrorOutOfDateKHR) {
            return std::unexpected(detail::vulkan_error("present a frame", presented));
        }

        target.out_of_date = true;
    }

    return presentation_result::retry;
}

}
