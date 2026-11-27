#include "vulkan-backend.hpp"
#include "deco-theme.hpp"
#include "shaders/shader-params.hpp"
#include "gtk-compute.h"
#include "present.vert.h"
#include "present.frag.h"

#include <wayfire/core.hpp>
#include <wayfire/debug.hpp>
#include <wayfire/vulkan.hpp>
#include <wlr/render/vulkan.h>

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

namespace wf::pixdecor
{

namespace
{

namespace pvk = wf::pixdecor::vk;

bool check_vk(VkResult result, const char *operation)
{
    if (result == VK_SUCCESS)
    {
        return true;
    }

    LOGE("pixdecor Vulkan: ", operation, " failed with VkResult ", int(result));
    return false;
}

uint32_t find_memory_type(VkPhysicalDevice physical_device, uint32_t type_filter,
    VkMemoryPropertyFlags properties)
{
    VkPhysicalDeviceMemoryProperties memory_properties{};
    vkGetPhysicalDeviceMemoryProperties(physical_device, &memory_properties);

    for (uint32_t i = 0; i < memory_properties.memoryTypeCount; ++i)
    {
        if ((type_filter & (1u << i)) &&
            ((memory_properties.memoryTypes[i].propertyFlags & properties) == properties))
        {
            return i;
        }
    }

    return std::numeric_limits<uint32_t>::max();
}

glm::vec4 to_vec4(const wf::color_t& color)
{
    return {
        float(color.r), float(color.g), float(color.b), float(color.a)
    };
}

glm::vec4 sides_to_vec4(const css::sides_t& sides)
{
    return {
        float(sides.top), float(sides.right), float(sides.bottom), float(sides.left)
    };
}

glm::vec4 corners_to_vec4(const css::corners_t& corners)
{
    return {
        float(corners.top_left), float(corners.top_right),
        float(corners.bottom_right), float(corners.bottom_left)
    };
}

glm::vec4 shadow_geometry(const css::shadow_t& shadow)
{
    constexpr double pi = 3.14159265358979323846;
    const double sigma = (shadow.blur_radius * 3.0 * std::sqrt(2.0 * pi) / 4.0) * 0.5;
    return {
        float(shadow.x_offset), float(shadow.y_offset),
        float(sigma), float(shadow.spread_radius)
    };
}

void fill_shadow_set(pvk::ShadowSet& set, const std::vector<css::shadow_t>& shadows)
{
    set = {};
    for (const auto& shadow : shadows)
    {
        if ((shadow.color.a <= 0.0) || (set.count >= pvk::max_shadows))
        {
            continue;
        }

        set.shadow_geom[set.count] = shadow_geometry(shadow);
        set.shadow_color[set.count] = to_vec4(shadow.color);
        ++set.count;
    }
}

pvk::ShaderParams make_shader_params(uint32_t width, uint32_t height, float scale,
    bool active, double title_height, bool render_decorations)
{
    pvk::ShaderParams params{};
    params.titlebar_height = float(title_height);
    params.width = int32_t(width);
    params.height = int32_t(height);
    params.scale = scale;
    params.is_active = active ? 1u : 0u;

    const auto& titlebar = theme_t::titlebar;
    const auto& titlebar_border = active ? titlebar.border : titlebar.border_backdrop;
    const auto& background = active ? titlebar.background : titlebar.background_backdrop;

    params.titlebar_border = sides_to_vec4(titlebar.border.width);
    if ((titlebar.shadows.size() == 1) && titlebar.shadows[0].is_inset)
    {
        params.titlebar_shadow = shadow_geometry(titlebar.shadows[0]);
        params.titlebar_shadow_color = to_vec4(titlebar.shadows[0].color);
    }

    params.titlebar_color = to_vec4(background.color);
    params.titlebar_border_color = to_vec4(titlebar_border.color);

    if (background.with_gradient && (background.stops.size() == 2))
    {
        if (background.direction == css::gradient_direction_t::to_top)
        {
            params.titlebar_grad_bottom = to_vec4(background.stops[0].color);
            params.titlebar_grad_top = to_vec4(background.stops[1].color);
        } else
        {
            params.titlebar_grad_bottom = to_vec4(background.stops[1].color);
            params.titlebar_grad_top = to_vec4(background.stops[0].color);
        }
    }

    const auto& decoration = active ? theme_t::decoration : theme_t::decoration_backdrop;
    if (render_decorations)
    {
        params.frame_border = sides_to_vec4(decoration.border.width);
        params.frame_radius = corners_to_vec4(decoration.border.radius);
        params.frame_border_color = to_vec4(decoration.border.color);
    }

    params.margins = {
        float(theme_t::gtk_margins.left),
        float(theme_t::gtk_margins.right),
        float(theme_t::gtk_margins.bottom),
        float(theme_t::gtk_margins.top)
    };
    return params;
}

} // namespace

struct vulkan_backend_t::impl_t
{
    std::shared_ptr<wf::vk::context_t> context;
    VkDevice device = VK_NULL_HANDLE;
    VkPhysicalDevice physical_device = VK_NULL_HANDLE;
    VkQueue queue = VK_NULL_HANDLE;
    uint32_t queue_family = std::numeric_limits<uint32_t>::max();

    VkSampler sampler = VK_NULL_HANDLE;
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory image_memory = VK_NULL_HANDLE;
    VkImageView image_view = VK_NULL_HANDLE;
    uint32_t width = 0;
    uint32_t height = 0;
    bool image_initialized = false;

    VkDescriptorSetLayout compute_descriptor_layout = VK_NULL_HANDLE;
    VkDescriptorSetLayout present_descriptor_layout = VK_NULL_HANDLE;
    VkDescriptorPool descriptor_pool = VK_NULL_HANDLE;
    VkDescriptorSet compute_descriptor_set = VK_NULL_HANDLE;
    VkDescriptorSet present_descriptor_set = VK_NULL_HANDLE;

    VkShaderModule compute_shader_module = VK_NULL_HANDLE;
    VkPipelineLayout compute_pipeline_layout = VK_NULL_HANDLE;
    VkPipeline compute_pipeline = VK_NULL_HANDLE;
    std::shared_ptr<wf::vk::graphics_pipeline_t> present_pipeline;

    std::shared_ptr<wf::vk::gpu_buffer_t> shadow_buffer;
    VkCommandPool command_pool = VK_NULL_HANDLE;
    VkCommandBuffer command_buffer = VK_NULL_HANDLE;
    VkFence fence = VK_NULL_HANDLE;

    bool available = false;
    bool reported_active = false;

    impl_t()
    {
        context = wf::vulkan_render_state_t::get().get_context();
        if (context)
        {
            device = context->get_device();
            physical_device = context->get_physical_device();
            queue = context->get_queue();
            if (auto renderer = context->get_renderer())
            {
                queue_family = wlr_vk_renderer_get_queue_family(renderer);
            }
        }

        available = initialize();
        if (!available)
        {
            LOGE("pixdecor Vulkan: compute backend is unavailable");
        }
    }

    ~impl_t()
    {
        if (device == VK_NULL_HANDLE)
        {
            return;
        }

        vkDeviceWaitIdle(device);

        present_pipeline.reset();
        shadow_buffer.reset();

        if (fence != VK_NULL_HANDLE)
        {
            vkDestroyFence(device, fence, nullptr);
        }
        if (command_pool != VK_NULL_HANDLE)
        {
            vkDestroyCommandPool(device, command_pool, nullptr);
        }
        if (compute_pipeline != VK_NULL_HANDLE)
        {
            vkDestroyPipeline(device, compute_pipeline, nullptr);
        }
        if (compute_pipeline_layout != VK_NULL_HANDLE)
        {
            vkDestroyPipelineLayout(device, compute_pipeline_layout, nullptr);
        }
        if (compute_shader_module != VK_NULL_HANDLE)
        {
            vkDestroyShaderModule(device, compute_shader_module, nullptr);
        }
        if (descriptor_pool != VK_NULL_HANDLE)
        {
            vkDestroyDescriptorPool(device, descriptor_pool, nullptr);
        }
        if (compute_descriptor_layout != VK_NULL_HANDLE)
        {
            vkDestroyDescriptorSetLayout(device, compute_descriptor_layout, nullptr);
        }
        if (present_descriptor_layout != VK_NULL_HANDLE)
        {
            vkDestroyDescriptorSetLayout(device, present_descriptor_layout, nullptr);
        }
        if (image_view != VK_NULL_HANDLE)
        {
            vkDestroyImageView(device, image_view, nullptr);
        }
        if (image != VK_NULL_HANDLE)
        {
            vkDestroyImage(device, image, nullptr);
        }
        if (image_memory != VK_NULL_HANDLE)
        {
            vkFreeMemory(device, image_memory, nullptr);
        }
        if (sampler != VK_NULL_HANDLE)
        {
            vkDestroySampler(device, sampler, nullptr);
        }

        context.reset();
    }

    bool initialize()
    {
        if (!context || (device == VK_NULL_HANDLE) || (physical_device == VK_NULL_HANDLE) ||
            (queue == VK_NULL_HANDLE) || (queue_family == std::numeric_limits<uint32_t>::max()))
        {
            return false;
        }

        uint32_t queue_family_count = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(physical_device, &queue_family_count, nullptr);
        std::vector<VkQueueFamilyProperties> queue_families(queue_family_count);
        vkGetPhysicalDeviceQueueFamilyProperties(physical_device, &queue_family_count,
            queue_families.data());
        if ((queue_family >= queue_family_count) ||
            !(queue_families[queue_family].queueFlags & VK_QUEUE_COMPUTE_BIT))
        {
            LOGE("pixdecor Vulkan: the renderer queue does not support compute");
            return false;
        }

        VkPhysicalDeviceProperties properties{};
        vkGetPhysicalDeviceProperties(physical_device, &properties);
        const auto& limits = properties.limits;
        if (limits.maxPushConstantsSize < sizeof(pvk::ShaderParams))
        {
            LOGE("pixdecor Vulkan: push-constant limit is too small");
            return false;
        }
        if ((limits.maxComputeWorkGroupInvocations < 16u * 16u) ||
            (limits.maxStorageBufferRange < sizeof(pvk::ShadowBuffer)))
        {
            LOGE("pixdecor Vulkan: compute limits are too small");
            return false;
        }

        VkImageFormatProperties image_format_properties{};
        if (!check_vk(vkGetPhysicalDeviceImageFormatProperties(physical_device,
                VK_FORMAT_R32G32B32A32_SFLOAT, VK_IMAGE_TYPE_2D, VK_IMAGE_TILING_OPTIMAL,
                VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, 0,
                &image_format_properties),
            "query RGBA32F image format") ||
            (image_format_properties.sampleCounts & VK_SAMPLE_COUNT_1_BIT) == 0)
        {
            return false;
        }

        if (!create_sampler() || !create_descriptor_layouts() || !create_descriptor_sets())
        {
            return false;
        }

        shadow_buffer = context->create_buffer(sizeof(pvk::ShadowBuffer),
            VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
        if (!shadow_buffer)
        {
            LOGE("pixdecor Vulkan: failed to allocate shadow storage buffer");
            return false;
        }

        VkDescriptorBufferInfo buffer_info{};
        buffer_info.buffer = shadow_buffer->get_buffer();
        buffer_info.offset = 0;
        buffer_info.range = sizeof(pvk::ShadowBuffer);

        VkWriteDescriptorSet buffer_write{};
        buffer_write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        buffer_write.dstSet = compute_descriptor_set;
        buffer_write.dstBinding = 1;
        buffer_write.descriptorCount = 1;
        buffer_write.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        buffer_write.pBufferInfo = &buffer_info;
        vkUpdateDescriptorSets(device, 1, &buffer_write, 0, nullptr);

        if (!create_command_resources() || !create_compute_pipeline() || !create_present_pipeline())
        {
            return false;
        }

        return true;
    }

    bool create_sampler()
    {
        VkSamplerCreateInfo sampler_info{};
        sampler_info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
        sampler_info.magFilter = VK_FILTER_NEAREST;
        sampler_info.minFilter = VK_FILTER_NEAREST;
        sampler_info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
        sampler_info.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        sampler_info.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        sampler_info.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        sampler_info.maxLod = 0.0f;
        return check_vk(vkCreateSampler(device, &sampler_info, nullptr, &sampler),
            "create sampler");
    }

    bool create_descriptor_layouts()
    {
        VkDescriptorSetLayoutBinding compute_bindings[2]{};
        compute_bindings[0].binding = 0;
        compute_bindings[0].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
        compute_bindings[0].descriptorCount = 1;
        compute_bindings[0].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
        compute_bindings[1].binding = 1;
        compute_bindings[1].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        compute_bindings[1].descriptorCount = 1;
        compute_bindings[1].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;

        VkDescriptorSetLayoutCreateInfo compute_layout_info{};
        compute_layout_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
        compute_layout_info.bindingCount = 2;
        compute_layout_info.pBindings = compute_bindings;
        if (!check_vk(vkCreateDescriptorSetLayout(device, &compute_layout_info, nullptr,
                &compute_descriptor_layout), "create compute descriptor layout"))
        {
            return false;
        }

        VkDescriptorSetLayoutBinding present_binding{};
        present_binding.binding = 0;
        present_binding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        present_binding.descriptorCount = 1;
        present_binding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;

        VkDescriptorSetLayoutCreateInfo present_layout_info{};
        present_layout_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
        present_layout_info.bindingCount = 1;
        present_layout_info.pBindings = &present_binding;
        return check_vk(vkCreateDescriptorSetLayout(device, &present_layout_info, nullptr,
            &present_descriptor_layout), "create presentation descriptor layout");
    }

    bool create_descriptor_sets()
    {
        VkDescriptorPoolSize pool_sizes[] = {
            {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1},
            {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1},
            {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1},
        };

        VkDescriptorPoolCreateInfo pool_info{};
        pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
        pool_info.maxSets = 2;
        pool_info.poolSizeCount = 3;
        pool_info.pPoolSizes = pool_sizes;
        if (!check_vk(vkCreateDescriptorPool(device, &pool_info, nullptr, &descriptor_pool),
            "create descriptor pool"))
        {
            return false;
        }

        VkDescriptorSetLayout layouts[2] = {
            compute_descriptor_layout, present_descriptor_layout
        };
        VkDescriptorSet sets[2] = {};
        VkDescriptorSetAllocateInfo allocate_info{};
        allocate_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        allocate_info.descriptorPool = descriptor_pool;
        allocate_info.descriptorSetCount = 2;
        allocate_info.pSetLayouts = layouts;
        if (!check_vk(vkAllocateDescriptorSets(device, &allocate_info, sets),
            "allocate descriptor sets"))
        {
            return false;
        }

        compute_descriptor_set = sets[0];
        present_descriptor_set = sets[1];
        return true;
    }

    bool create_command_resources()
    {
        VkCommandPoolCreateInfo pool_info{};
        pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
        pool_info.queueFamilyIndex = queue_family;
        pool_info.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        if (!check_vk(vkCreateCommandPool(device, &pool_info, nullptr, &command_pool),
            "create command pool"))
        {
            return false;
        }

        VkCommandBufferAllocateInfo allocate_info{};
        allocate_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        allocate_info.commandPool = command_pool;
        allocate_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        allocate_info.commandBufferCount = 1;
        if (!check_vk(vkAllocateCommandBuffers(device, &allocate_info, &command_buffer),
            "allocate command buffer"))
        {
            return false;
        }

        VkFenceCreateInfo fence_info{};
        fence_info.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
        fence_info.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        return check_vk(vkCreateFence(device, &fence_info, nullptr, &fence), "create fence");
    }

    bool create_compute_pipeline()
    {
        compute_shader_module = context->load_shader_module(
            gtk_compute_data, sizeof(gtk_compute_data));
        if (compute_shader_module == VK_NULL_HANDLE)
        {
            return false;
        }

        VkPushConstantRange push_range{};
        push_range.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
        push_range.offset = 0;
        push_range.size = sizeof(pvk::ShaderParams);

        VkPipelineLayoutCreateInfo layout_info{};
        layout_info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
        layout_info.setLayoutCount = 1;
        layout_info.pSetLayouts = &compute_descriptor_layout;
        layout_info.pushConstantRangeCount = 1;
        layout_info.pPushConstantRanges = &push_range;
        if (!check_vk(vkCreatePipelineLayout(device, &layout_info, nullptr,
                &compute_pipeline_layout), "create compute pipeline layout"))
        {
            return false;
        }

        VkComputePipelineCreateInfo pipeline_info{};
        pipeline_info.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
        pipeline_info.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        pipeline_info.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
        pipeline_info.stage.module = compute_shader_module;
        pipeline_info.stage.pName = "main";
        pipeline_info.layout = compute_pipeline_layout;
        return check_vk(vkCreateComputePipelines(device, VK_NULL_HANDLE, 1,
            &pipeline_info, nullptr, &compute_pipeline), "create compute pipeline");
    }

    bool create_present_pipeline()
    {
        auto vertex_shader = context->load_shader_module(
            present_vert_data, sizeof(present_vert_data));
        auto fragment_shader = context->load_shader_module(
            present_frag_data, sizeof(present_frag_data));
        if ((vertex_shader == VK_NULL_HANDLE) || (fragment_shader == VK_NULL_HANDLE))
        {
            if (vertex_shader != VK_NULL_HANDLE)
            {
                vkDestroyShaderModule(device, vertex_shader, nullptr);
            }
            if (fragment_shader != VK_NULL_HANDLE)
            {
                vkDestroyShaderModule(device, fragment_shader, nullptr);
            }
            return false;
        }

        wf::vk::pipeline_params_t params;
        params.shaders = {
            {VK_SHADER_STAGE_VERTEX_BIT, vertex_shader},
            {VK_SHADER_STAGE_FRAGMENT_BIT, fragment_shader},
        };
        params.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN;
        params.descriptor_set_layouts = {present_descriptor_layout};
        params.push_constants = {
            VkPushConstantRange{
                VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                0, sizeof(pvk::PresentParams)
            }
        };
        params.blending.src_factor = VK_BLEND_FACTOR_ONE;
        params.blending.dst_factor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;

        present_pipeline = std::make_shared<wf::vk::graphics_pipeline_t>(context, params);
        return true;
    }

    bool ensure_size(uint32_t new_width, uint32_t new_height)
    {
        if ((new_width == width) && (new_height == height) && (image != VK_NULL_HANDLE))
        {
            return true;
        }

        VkPhysicalDeviceProperties properties{};
        vkGetPhysicalDeviceProperties(physical_device, &properties);
        const auto& limits = properties.limits;
        const uint32_t groups_x = (new_width + 15u) / 16u;
        const uint32_t groups_y = (new_height + 15u) / 16u;
        if ((new_width == 0) || (new_height == 0) ||
            (new_width > limits.maxImageDimension2D) ||
            (new_height > limits.maxImageDimension2D) ||
            (groups_x > limits.maxComputeWorkGroupCount[0]) ||
            (groups_y > limits.maxComputeWorkGroupCount[1]))
        {
            LOGE("pixdecor Vulkan: decoration texture exceeds device limits");
            return false;
        }

        if (!check_vk(vkDeviceWaitIdle(device), "wait before decoration resize"))
        {
            return false;
        }
        if (image_view != VK_NULL_HANDLE)
        {
            vkDestroyImageView(device, image_view, nullptr);
            image_view = VK_NULL_HANDLE;
        }
        if (image != VK_NULL_HANDLE)
        {
            vkDestroyImage(device, image, nullptr);
            image = VK_NULL_HANDLE;
        }
        if (image_memory != VK_NULL_HANDLE)
        {
            vkFreeMemory(device, image_memory, nullptr);
            image_memory = VK_NULL_HANDLE;
        }

        VkImageCreateInfo image_info{};
        image_info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        image_info.imageType = VK_IMAGE_TYPE_2D;
        image_info.format = VK_FORMAT_R32G32B32A32_SFLOAT;
        image_info.extent = {new_width, new_height, 1};
        image_info.mipLevels = 1;
        image_info.arrayLayers = 1;
        image_info.samples = VK_SAMPLE_COUNT_1_BIT;
        image_info.tiling = VK_IMAGE_TILING_OPTIMAL;
        image_info.usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        image_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        image_info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        if (!check_vk(vkCreateImage(device, &image_info, nullptr, &image), "create image"))
        {
            return false;
        }

        VkMemoryRequirements memory_requirements{};
        vkGetImageMemoryRequirements(device, image, &memory_requirements);
        const uint32_t memory_type = find_memory_type(physical_device,
            memory_requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        if (memory_type == std::numeric_limits<uint32_t>::max())
        {
            LOGE("pixdecor Vulkan: no device-local image memory type");
            return false;
        }

        VkMemoryAllocateInfo allocate_info{};
        allocate_info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        allocate_info.allocationSize = memory_requirements.size;
        allocate_info.memoryTypeIndex = memory_type;
        if (!check_vk(vkAllocateMemory(device, &allocate_info, nullptr, &image_memory),
            "allocate image memory") ||
            !check_vk(vkBindImageMemory(device, image, image_memory, 0), "bind image memory"))
        {
            return false;
        }

        VkImageViewCreateInfo view_info{};
        view_info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        view_info.image = image;
        view_info.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view_info.format = VK_FORMAT_R32G32B32A32_SFLOAT;
        view_info.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        view_info.subresourceRange.levelCount = 1;
        view_info.subresourceRange.layerCount = 1;
        if (!check_vk(vkCreateImageView(device, &view_info, nullptr, &image_view),
            "create image view"))
        {
            return false;
        }

        VkDescriptorImageInfo compute_image_info{};
        compute_image_info.imageView = image_view;
        compute_image_info.imageLayout = VK_IMAGE_LAYOUT_GENERAL;

        VkWriteDescriptorSet compute_write{};
        compute_write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        compute_write.dstSet = compute_descriptor_set;
        compute_write.dstBinding = 0;
        compute_write.descriptorCount = 1;
        compute_write.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
        compute_write.pImageInfo = &compute_image_info;

        VkDescriptorImageInfo present_image_info{};
        present_image_info.imageView = image_view;
        present_image_info.imageLayout = VK_IMAGE_LAYOUT_GENERAL;
        present_image_info.sampler = sampler;

        VkWriteDescriptorSet present_write{};
        present_write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        present_write.dstSet = present_descriptor_set;
        present_write.dstBinding = 0;
        present_write.descriptorCount = 1;
        present_write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        present_write.pImageInfo = &present_image_info;

        VkWriteDescriptorSet writes[2] = {compute_write, present_write};
        vkUpdateDescriptorSets(device, 2, writes, 0, nullptr);

        width = new_width;
        height = new_height;
        image_initialized = false;
        return true;
    }

    bool dispatch(const pvk::ShaderParams& params)
    {
        if (!check_vk(vkWaitForFences(device, 1, &fence, VK_TRUE, UINT64_MAX),
            "wait for compute fence") ||
            !check_vk(vkResetFences(device, 1, &fence), "reset compute fence") ||
            !check_vk(vkResetCommandBuffer(command_buffer, 0), "reset command buffer"))
        {
            return false;
        }

        VkCommandBufferBeginInfo begin_info{};
        begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        if (!check_vk(vkBeginCommandBuffer(command_buffer, &begin_info), "begin command buffer"))
        {
            return false;
        }

        VkImageMemoryBarrier barrier{};
        barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        barrier.oldLayout = image_initialized ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_UNDEFINED;
        barrier.newLayout = VK_IMAGE_LAYOUT_GENERAL;
        barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.image = image;
        barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        barrier.subresourceRange.levelCount = 1;
        barrier.subresourceRange.layerCount = 1;
        barrier.srcAccessMask = image_initialized ? VK_ACCESS_SHADER_READ_BIT : 0;
        barrier.dstAccessMask = VK_ACCESS_SHADER_WRITE_BIT;

        vkCmdPipelineBarrier(command_buffer,
            image_initialized ? VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT : VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
            VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier);

        vkCmdBindPipeline(command_buffer, VK_PIPELINE_BIND_POINT_COMPUTE, compute_pipeline);
        vkCmdBindDescriptorSets(command_buffer, VK_PIPELINE_BIND_POINT_COMPUTE,
            compute_pipeline_layout, 0, 1, &compute_descriptor_set, 0, nullptr);
        vkCmdPushConstants(command_buffer, compute_pipeline_layout, VK_SHADER_STAGE_COMPUTE_BIT,
            0, sizeof(params), &params);
        vkCmdDispatch(command_buffer, (width + 15u) / 16u, (height + 15u) / 16u, 1);

        barrier.oldLayout = VK_IMAGE_LAYOUT_GENERAL;
        barrier.newLayout = VK_IMAGE_LAYOUT_GENERAL;
        barrier.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        vkCmdPipelineBarrier(command_buffer, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
            VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier);

        if (!check_vk(vkEndCommandBuffer(command_buffer), "end command buffer"))
        {
            return false;
        }

        VkSubmitInfo submit_info{};
        submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        submit_info.commandBufferCount = 1;
        submit_info.pCommandBuffers = &command_buffer;
        if (!check_vk(vkQueueSubmit(queue, 1, &submit_info, fence), "submit compute commands"))
        {
            vkResetFences(device, 1, &fence);
            return false;
        }
        if (!check_vk(vkWaitForFences(device, 1, &fence, VK_TRUE, UINT64_MAX),
            "wait for compute completion"))
        {
            available = false;
            return false;
        }

        image_initialized = true;
        if (!reported_active)
        {
            VkPhysicalDeviceProperties properties{};
            vkGetPhysicalDeviceProperties(physical_device, &properties);
            LOGI("pixdecor: Vulkan compute backend active on ", properties.deviceName);
            reported_active = true;
        }
        return true;
    }

    bool update(const wf::geometry_t& rectangle, float scale, bool active,
        double title_height, bool render_decorations)
    {
        if (!available || (rectangle.width <= 0) || (rectangle.height <= 0))
        {
            return false;
        }

        const uint32_t new_width = px_round<uint32_t>(rectangle.width * scale);
        const uint32_t new_height = px_round<uint32_t>(rectangle.height * scale);
        if (!ensure_size(new_width, new_height))
        {
            return false;
        }

        const auto params = make_shader_params(new_width, new_height, scale, active,
            title_height, render_decorations);

        pvk::ShadowBuffer shadows{};
        fill_shadow_set(shadows.sets[0], theme_t::decoration.shadows);
        fill_shadow_set(shadows.sets[1], theme_t::decoration_backdrop.shadows);
        if (!render_decorations)
        {
            shadows.sets[0].count = 0;
            shadows.sets[1].count = 0;
        }

        if (!shadow_buffer->write(&shadows, sizeof(shadows)))
        {
            return false;
        }

        return dispatch(params);
    }

    bool render(const wf::scene::render_instruction_t& data,
        const wf::geometry_t& rectangle)
    {
        if (!available || !image_initialized || (image_view == VK_NULL_HANDLE) ||
            !present_pipeline)
        {
            return false;
        }

        bool drew = false;
        const bool rendered = data.pass->custom_vulkan_subpass(
            [&](wf::vulkan_render_state_t&, wf::vk::command_buffer_t& command_buffer)
        {
            auto [layout, pipeline] = command_buffer.bind_pipeline(
                present_pipeline, data.target);
            if ((layout == VK_NULL_HANDLE) || (pipeline == VK_NULL_HANDLE))
            {
                return;
            }

            command_buffer.set_full_viewport(data.target);
            vkCmdBindDescriptorSets(command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
                layout, 0, 1, &present_descriptor_set, 0, nullptr);

            pvk::PresentParams present_params{};
            const glm::mat4 scale = glm::scale(glm::mat4(1.0f),
                glm::vec3(float(rectangle.width), float(rectangle.height), 1.0f));
            const glm::mat4 translate = glm::translate(glm::mat4(1.0f),
                glm::vec3(float(rectangle.x), float(rectangle.y), 0.0f));
            present_params.transform = wf::vk::render_target_transform(data.target) *
                translate * scale;
            present_params.uv_scale = {1.0f, 1.0f};
            present_params.uv_offset = {0.0f, 0.0f};
            present_params.alpha = 1.0f;
            present_params.luminance_multiplier = wf::compute_luminance_multiplier(
                WLR_COLOR_TRANSFER_FUNCTION_SRGB, data.target.get_output_transfer_function());

            vkCmdPushConstants(command_buffer, layout,
                VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                0, sizeof(present_params), &present_params);

            command_buffer.for_each_scissor_rect(data.target,
                data.damage & data.target.geometry, [&]
            {
                vkCmdDraw(command_buffer, 4, 1, 0, 0);
                drew = true;
            });
        });

        return rendered && drew;
    }
};

vulkan_backend_t::vulkan_backend_t() = default;

vulkan_backend_t::~vulkan_backend_t() = default;

vulkan_backend_t::impl_t& vulkan_backend_t::ensure_impl()
{
    if (!impl)
    {
        impl = std::make_unique<impl_t>();
    }
    return *impl;
}

bool vulkan_backend_t::update_gtk(const wf::scene::render_instruction_t&,
    const wf::geometry_t& rectangle, float scale, bool active,
    double title_height, bool render_decorations)
{
    return ensure_impl().update(rectangle, scale, active,
        title_height, render_decorations);
}

bool vulkan_backend_t::update_effects(const wf::scene::render_instruction_t&,
    const wf::geometry_t&, float, bool, std::optional<wf::pointf_t>, int, int, int)
{
    return false;
}

void vulkan_backend_t::render(const wf::scene::render_instruction_t& data,
    const wf::geometry_t& rectangle, float)
{
    if (impl)
    {
        impl->render(data, rectangle);
    }
}

void vulkan_backend_t::effect_changed()
{
    impl.reset();
}

} // namespace wf::pixdecor
