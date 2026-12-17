if(AQR_WITH_VULKAN)
    add_library(VulkanCppModule OBJECT)
    add_library(Vulkan::cppm ALIAS VulkanCppModule)

    target_compile_definitions(VulkanCppModule PUBLIC
        VK_NO_PROTOTYPES
        ${AQR_VULKAN_PLATFORM_DEFINITIONS}
        VULKAN_HPP_NO_EXCEPTIONS
        VULKAN_HPP_USE_STD_EXPECTED
        # Vulkan-Hpp asserts on failed results in debug builds even when it returns std::expected.
        VULKAN_HPP_ASSERT_ON_RESULT=static_cast<void>
        VULKAN_HPP_NO_CONSTRUCTORS
    )

    target_compile_options(VulkanCppModule PUBLIC ${AQR_MODULE_COMPILE_OPTIONS})

    target_include_directories(VulkanCppModule PRIVATE "${AQR_VULKAN_INCLUDE_DIR}")

    target_link_libraries(VulkanCppModule PUBLIC ${AQR_VULKAN_LIBRARY})

    set_target_properties(VulkanCppModule PROPERTIES CXX_STANDARD 23)

    target_sources(VulkanCppModule
        PUBLIC
        FILE_SET cxx_modules TYPE CXX_MODULES
        BASE_DIRS "${AQR_VULKAN_INCLUDE_DIR}"
        FILES "${AQR_VULKAN_INCLUDE_DIR}/vulkan/vulkan.cppm"
    )

    add_library(Vulkan::HppModule ALIAS VulkanCppModule)
    add_subdirectory(VulkanMemoryAllocator-Hpp EXCLUDE_FROM_ALL)

    set(AQR_VMA_HPP_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/VulkanMemoryAllocator-Hpp/include")
    add_library(aqr_vma_module OBJECT)
    target_sources(aqr_vma_module PUBLIC
        FILE_SET CXX_MODULES BASE_DIRS "${AQR_VMA_HPP_INCLUDE_DIR}" FILES "${AQR_VMA_HPP_INCLUDE_DIR}/vk_mem_alloc.cppm")
    target_compile_features(aqr_vma_module PUBLIC cxx_std_23)
    target_link_libraries(aqr_vma_module PUBLIC VulkanMemoryAllocator-Hpp GPUOpen::VulkanMemoryAllocator VulkanCppModule)

    # GCC module linkage can refer to private module symbols through VMA allocation helpers.
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND UNIX)
        target_compile_options(aqr_vma_module PRIVATE
            "-DVMA_SYSTEM_ALIGNED_MALLOC(size,alignment)=aligned_alloc((alignment),(size))"
            "-DVMA_SYSTEM_ALIGNED_FREE(ptr)=free(ptr)")
    endif()

endif()

set(AQR_SHEENBIDI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/SheenBidi")
add_library(SheenBidi OBJECT EXCLUDE_FROM_ALL "${AQR_SHEENBIDI_DIR}/Source/SheenBidi.c")
add_library(SheenBidi::SheenBidi ALIAS SheenBidi)
target_compile_definitions(SheenBidi PRIVATE SB_CONFIG_UNITY)
target_include_directories(SheenBidi SYSTEM PUBLIC "${AQR_SHEENBIDI_DIR}/Headers")
target_include_directories(SheenBidi PRIVATE "${AQR_SHEENBIDI_DIR}/Source")
set_target_properties(SheenBidi PROPERTIES POSITION_INDEPENDENT_CODE ON)

if(AQR_WITH_SERVO)
    add_subdirectory(servo)
endif()
