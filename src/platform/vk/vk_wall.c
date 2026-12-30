/*
 * NaomiStation - a cabinet's three screens in one picture (vk_wall.h).
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#if !defined(WALL_TEST) /* (cores/flycast/test/flycast_core_test.c includes this file alone) */
#include "../../SwanStationPS5.h"
#endif

#if defined(WALL_TEST) || (defined(STATION_NAOMI) && defined(SwanStationPS5_VULKAN))
#include "vk_wall.h"
#include "shaders_wall_spv.h"
#include <math.h>
#include <string.h>

/* ---------------------------------------------------------------- where the screens stand
 * In screen heights, seen from the driver's seat: the middle screen is flat ahead, its middle straight ahead. A
 * side screen starts a gap past its edge and is turned towards the seat, so its far edge is nearer and looks taller. */

typedef struct
{
    float turn;     /* the side screens' angle, in degrees */
    float gap;      /* between two screens' pictures */
    float distance; /* from the seat to the middle screen */
    float middle;   /* the middle screen's width as a share of the picture's; 0: all three screens fit */
} WallView;

static const WallView VIEWS[WALL_VIEWS] = {
    [WALL_CABINET] = {45.0f, 0.10f, 5.0f, 0.0f},
    [WALL_CLOSE] = {45.0f, 0.10f, 5.0f, 0.5f},
    [WALL_ROW_GAPS] = {0.0f, 0.10f, 5.0f, 0.0f},
    [WALL_ROW] = {0.0f, 0.0f, 5.0f, 0.0f},
};

static bool invert(const float m[9], float out[9])
{
    const float a = m[4] * m[8] - m[5] * m[7], b = m[5] * m[6] - m[3] * m[8], c = m[3] * m[7] - m[4] * m[6];
    const float det = m[0] * a + m[1] * b + m[2] * c;
    if (fabsf(det) < 1e-12f)
        return false;
    const float k = 1.0f / det;
    const float r[9] = {a * k, (m[2] * m[7] - m[1] * m[8]) * k, (m[1] * m[5] - m[2] * m[4]) * k,
                        b * k, (m[0] * m[8] - m[2] * m[6]) * k, (m[2] * m[3] - m[0] * m[5]) * k,
                        c * k, (m[1] * m[6] - m[0] * m[7]) * k, (m[0] * m[4] - m[1] * m[3]) * k};
    memcpy(out, r, sizeof(r));
    return true;
}

/* Two screens side by side, as large as they fit, a thin gap between */
static void two_layout(float aspect, int w, int h, float to_screen[27])
{
    const float gap = 0.02f, across = 2.0f * aspect + gap;
    const float scale = fminf((float)w / across, (float)h); /* a screen's height */
    memset(to_screen, 0, 27 * sizeof(float));               /* (the third's q is 0: not drawn) */
    for (int i = 0; i < 2; ++i)
    {
        const float x = (float)w * 0.5f + scale * (i ? gap * 0.5f : -gap * 0.5f - aspect);
        const float y = ((float)h - scale) * 0.5f;
        float *m = to_screen + i * 9;
        m[0] = 1.0f / (aspect * scale), m[2] = -x / (aspect * scale);
        m[4] = 1.0f / scale, m[5] = -y / scale;
        m[8] = 1.0f;
    }
}

void wall_layout(int view, float aspect, int w, int h, float to_screen[27])
{
    if (view == WALL_TWO)
    {
        two_layout(aspect, w, h, to_screen);
        return;
    }
    const WallView *v = &VIEWS[view >= 0 && view < WALL_VIEWS ? view : WALL_CABINET];
    const float width = aspect, turn = v->turn * 3.14159265f / 180.0f;
    const float inner = width * 0.5f + v->gap, across = width * cosf(turn), nearer = width * sinf(turn);
    /* the far edge of a side screen, as wide and as tall as it looks at the middle screen's distance */
    const float edge = v->distance / (v->distance - nearer);
    const float half_w = (inner + across) * edge, half_h = 0.5f * edge;
    const float margin = 0.985f; /* room for the screens' frames */
    float scale = v->middle > 0.0f ? v->middle * (float)w / width
                                   : fminf((float)w * 0.5f / half_w, (float)h * 0.5f / half_h);
    if (v->gap > 0.0f || v->turn > 0.0f)
        scale *= margin;
    const float f = scale * v->distance, cx = (float)w * 0.5f, cy = (float)h * 0.5f;
    for (int i = 0; i < 3; ++i)
    {
        /* the screen's top left corner, and from there its top edge (all of it) and its left edge */
        const float side = i == 1 ? -1.0f : 1.0f;
        float corner[3], along[3];
        if (i == 0)
        {
            corner[0] = -width * 0.5f, corner[2] = v->distance;
            along[0] = width, along[2] = 0.0f;
        }
        else if (i == 1)
        {
            corner[0] = side * (inner + across), corner[2] = v->distance - nearer;
            along[0] = across, along[2] = nearer;
        }
        else
        {
            corner[0] = inner, corner[2] = v->distance;
            along[0] = across, along[2] = -nearer;
        }
        corner[1] = -0.5f, along[1] = 0.0f;
        /* (u, v, 1) to the picture's (x z, y z, z) */
        const float m[9] = {f * along[0] + cx * along[2], 0.0f, f * corner[0] + cx * corner[2],
                            cy * along[2],                f,    f * corner[1] + cy * corner[2],
                            along[2],                     0.0f, corner[2]};
        if (!invert(m, to_screen + i * 9))
            memset(to_screen + i * 9, 0, 9 * sizeof(float)); /* (q 0: not drawn) */
    }
}

/* ---------------------------------------------------------------- drawing them */

#define RING 4 /* pictures: the one being drawn, and those the presenter may still be reading */

#define FUNCTIONS(X)                                                                                                   \
    X(CreateImage) X(DestroyImage) X(GetImageMemoryRequirements) X(AllocateMemory) X(FreeMemory) X(BindImageMemory)    \
    X(CreateImageView) X(DestroyImageView) X(CreateRenderPass) X(DestroyRenderPass) X(CreateFramebuffer)               \
    X(DestroyFramebuffer) X(CreateShaderModule) X(DestroyShaderModule) X(CreateSampler) X(DestroySampler)              \
    X(CreateDescriptorSetLayout) X(DestroyDescriptorSetLayout) X(CreateDescriptorPool) X(DestroyDescriptorPool)        \
    X(AllocateDescriptorSets) X(UpdateDescriptorSets) X(CreatePipelineLayout) X(DestroyPipelineLayout)                 \
    X(CreateGraphicsPipelines) X(DestroyPipeline) X(CreateCommandPool) X(DestroyCommandPool)                           \
    X(AllocateCommandBuffers) X(BeginCommandBuffer) X(EndCommandBuffer) X(CmdPipelineBarrier) X(CmdBeginRenderPass)    \
    X(CmdEndRenderPass) X(CmdBindPipeline) X(CmdBindDescriptorSets) X(CmdPushConstants) X(CmdSetViewport)              \
    X(CmdSetScissor) X(CmdDraw) X(QueueSubmit) X(QueueWaitIdle) X(CreateFence) X(DestroyFence) X(WaitForFences)        \
    X(ResetFences)

typedef struct
{
#define X(name) PFN_vk##name name;
    FUNCTIONS(X)
#undef X
} Functions;

typedef struct
{
    VkImage image;
    VkDeviceMemory memory;
    VkImageView view;
    VkFramebuffer framebuffer;
    VkCommandBuffer cmd;
    VkFence fence;
    VkDescriptorSet set;
    struct retro_vulkan_image result;
} Slot;

typedef struct
{
    float to_screen[27];
    float samples, frame_x, frame_y;
} Push;

static struct
{
    Functions vk;
    VkDevice device; /* VK_NULL_HANDLE: closed */
    VkQueue queue;
    bool failed;     /* on this device: not tried again */
    int w, h;
    VkRenderPass pass;
    VkSampler sampler;
    VkDescriptorSetLayout set_layout;
    VkDescriptorPool descriptors;
    VkPipelineLayout layout;
    VkPipeline pipeline;
    VkCommandPool commands;
    Slot slot[RING];
    int next;
} W;

static uint32_t wall_memory_type(const struct retro_hw_render_interface_vulkan *vulkan, uint32_t bits)
{
    PFN_vkGetPhysicalDeviceMemoryProperties get = (PFN_vkGetPhysicalDeviceMemoryProperties)
        vulkan->get_instance_proc_addr(vulkan->instance, "vkGetPhysicalDeviceMemoryProperties");
    VkPhysicalDeviceMemoryProperties p;
    if (!get)
        return UINT32_MAX;
    get(vulkan->gpu, &p);
    for (int pass = 0; pass < 2; ++pass)
        for (uint32_t i = 0; i < p.memoryTypeCount; ++i)
            if ((bits & (1u << i)) &&
                (pass || (p.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)))
                return i;
    return UINT32_MAX;
}

static void pictures_free(void)
{
    for (int i = 0; i < RING; ++i)
    {
        Slot *s = &W.slot[i];
        if (s->framebuffer)
            W.vk.DestroyFramebuffer(W.device, s->framebuffer, NULL);
        if (s->view)
            W.vk.DestroyImageView(W.device, s->view, NULL);
        if (s->image)
            W.vk.DestroyImage(W.device, s->image, NULL);
        if (s->memory)
            W.vk.FreeMemory(W.device, s->memory, NULL);
        s->framebuffer = VK_NULL_HANDLE, s->view = VK_NULL_HANDLE;
        s->image = VK_NULL_HANDLE, s->memory = VK_NULL_HANDLE;
    }
    W.w = W.h = 0;
}

static bool pictures_make(const struct retro_hw_render_interface_vulkan *vulkan, int w, int h)
{
    for (int i = 0; i < RING; ++i)
    {
        Slot *s = &W.slot[i];
        const VkImageCreateInfo ici = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
            .imageType = VK_IMAGE_TYPE_2D,
            .format = VK_FORMAT_R8G8B8A8_UNORM,
            .extent = {(uint32_t)w, (uint32_t)h, 1},
            .mipLevels = 1,
            .arrayLayers = 1,
            .samples = VK_SAMPLE_COUNT_1_BIT,
            .tiling = VK_IMAGE_TILING_OPTIMAL,
            /* read by the presenter's shaders, and copied for screenshots and states' pictures */
            .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
        };
        if (W.vk.CreateImage(W.device, &ici, NULL, &s->image) != VK_SUCCESS)
            return false;
        VkMemoryRequirements need;
        W.vk.GetImageMemoryRequirements(W.device, s->image, &need);
        const VkMemoryAllocateInfo mai = {.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
                                          .allocationSize = need.size,
                                          .memoryTypeIndex = wall_memory_type(vulkan, need.memoryTypeBits)};
        if (mai.memoryTypeIndex == UINT32_MAX || W.vk.AllocateMemory(W.device, &mai, NULL, &s->memory) != VK_SUCCESS ||
            W.vk.BindImageMemory(W.device, s->image, s->memory, 0) != VK_SUCCESS)
            return false;
        const VkImageViewCreateInfo vci = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
            .image = s->image,
            .viewType = VK_IMAGE_VIEW_TYPE_2D,
            .format = ici.format,
            .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
        };
        if (W.vk.CreateImageView(W.device, &vci, NULL, &s->view) != VK_SUCCESS)
            return false;
        const VkFramebufferCreateInfo fci = {.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
                                             .renderPass = W.pass,
                                             .attachmentCount = 1,
                                             .pAttachments = &s->view,
                                             .width = (uint32_t)w,
                                             .height = (uint32_t)h,
                                             .layers = 1};
        if (W.vk.CreateFramebuffer(W.device, &fci, NULL, &s->framebuffer) != VK_SUCCESS)
            return false;
        s->result.image_view = s->view;
        s->result.image_layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        s->result.create_info = vci;
    }
    W.w = w, W.h = h;
    return true;
}

static VkShaderModule shader(const uint32_t *code, size_t size)
{
    const VkShaderModuleCreateInfo info = {
        .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = size, .pCode = code};
    VkShaderModule module = VK_NULL_HANDLE;
    return W.vk.CreateShaderModule(W.device, &info, NULL, &module) == VK_SUCCESS ? module : VK_NULL_HANDLE;
}

static bool pipeline_make(void)
{
    const VkAttachmentDescription colour = {.format = VK_FORMAT_R8G8B8A8_UNORM,
                                            .samples = VK_SAMPLE_COUNT_1_BIT,
                                            .loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE, /* every pixel is drawn */
                                            .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
                                            .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
                                            .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
                                            .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
                                            .finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkAttachmentReference ref = {0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    const VkSubpassDescription subpass = {
        .pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS, .colorAttachmentCount = 1, .pColorAttachments = &ref};
    const VkSubpassDependency depends[2] = {
        {.srcSubpass = VK_SUBPASS_EXTERNAL,
         .dstSubpass = 0,
         .srcStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
         .dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
         .srcAccessMask = 0,
         .dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT},
        {.srcSubpass = 0,
         .dstSubpass = VK_SUBPASS_EXTERNAL,
         .srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
         .dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
         .srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
         .dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_READ_BIT}};
    const VkRenderPassCreateInfo rpci = {.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO,
                                         .attachmentCount = 1,
                                         .pAttachments = &colour,
                                         .subpassCount = 1,
                                         .pSubpasses = &subpass,
                                         .dependencyCount = 2,
                                         .pDependencies = depends};
    if (W.vk.CreateRenderPass(W.device, &rpci, NULL, &W.pass) != VK_SUCCESS)
        return false;

    const VkSamplerCreateInfo sci = {.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
                                     .magFilter = VK_FILTER_LINEAR,
                                     .minFilter = VK_FILTER_LINEAR,
                                     .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
                                     .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
                                     .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE};
    const VkDescriptorSetLayoutBinding binding = {.binding = 0,
                                                  .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                                                  .descriptorCount = 3,
                                                  .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT};
    const VkDescriptorSetLayoutCreateInfo dlci = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 1, .pBindings = &binding};
    const VkDescriptorPoolSize pool_size = {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 3 * RING};
    const VkDescriptorPoolCreateInfo dpci = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
                                             .maxSets = RING,
                                             .poolSizeCount = 1,
                                             .pPoolSizes = &pool_size};
    if (W.vk.CreateSampler(W.device, &sci, NULL, &W.sampler) != VK_SUCCESS ||
        W.vk.CreateDescriptorSetLayout(W.device, &dlci, NULL, &W.set_layout) != VK_SUCCESS ||
        W.vk.CreateDescriptorPool(W.device, &dpci, NULL, &W.descriptors) != VK_SUCCESS)
        return false;

    const VkPushConstantRange range = {VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(Push)};
    const VkPipelineLayoutCreateInfo plci = {.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
                                             .setLayoutCount = 1,
                                             .pSetLayouts = &W.set_layout,
                                             .pushConstantRangeCount = 1,
                                             .pPushConstantRanges = &range};
    if (W.vk.CreatePipelineLayout(W.device, &plci, NULL, &W.layout) != VK_SUCCESS)
        return false;

    const VkShaderModule vert = shader(SPV_WALL_VERT, sizeof(SPV_WALL_VERT));
    const VkShaderModule frag = shader(SPV_WALL_FRAG, sizeof(SPV_WALL_FRAG));
    const VkPipelineShaderStageCreateInfo stages[2] = {
        {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
         .stage = VK_SHADER_STAGE_VERTEX_BIT,
         .module = vert,
         .pName = "main"},
        {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
         .stage = VK_SHADER_STAGE_FRAGMENT_BIT,
         .module = frag,
         .pName = "main"}};
    const VkPipelineVertexInputStateCreateInfo vertex = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    const VkPipelineInputAssemblyStateCreateInfo assembly = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
        .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST};
    const VkPipelineViewportStateCreateInfo viewport = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, .viewportCount = 1, .scissorCount = 1};
    const VkPipelineRasterizationStateCreateInfo raster = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
        .polygonMode = VK_POLYGON_MODE_FILL,
        .cullMode = VK_CULL_MODE_NONE,
        .lineWidth = 1.0f};
    const VkPipelineMultisampleStateCreateInfo multisample = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
        .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT};
    const VkPipelineColorBlendAttachmentState write = {.colorWriteMask = 0xf};
    const VkPipelineColorBlendStateCreateInfo blend = {.sType =
                                                           VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
                                                       .attachmentCount = 1,
                                                       .pAttachments = &write};
    const VkDynamicState dynamic[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    const VkPipelineDynamicStateCreateInfo dynamics = {.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
                                                       .dynamicStateCount = 2,
                                                       .pDynamicStates = dynamic};
    const VkGraphicsPipelineCreateInfo gpci = {.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
                                               .stageCount = 2,
                                               .pStages = stages,
                                               .pVertexInputState = &vertex,
                                               .pInputAssemblyState = &assembly,
                                               .pViewportState = &viewport,
                                               .pRasterizationState = &raster,
                                               .pMultisampleState = &multisample,
                                               .pColorBlendState = &blend,
                                               .pDynamicState = &dynamics,
                                               .layout = W.layout,
                                               .renderPass = W.pass};
    const bool made = vert && frag && W.vk.CreateGraphicsPipelines(W.device, VK_NULL_HANDLE, 1, &gpci, NULL,
                                                                   &W.pipeline) == VK_SUCCESS;
    if (vert)
        W.vk.DestroyShaderModule(W.device, vert, NULL);
    if (frag)
        W.vk.DestroyShaderModule(W.device, frag, NULL);
    return made;
}

static bool slots_make(uint32_t family)
{
    const VkCommandPoolCreateInfo cpci = {.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
                                          .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT,
                                          .queueFamilyIndex = family};
    if (W.vk.CreateCommandPool(W.device, &cpci, NULL, &W.commands) != VK_SUCCESS)
        return false;
    for (int i = 0; i < RING; ++i)
    {
        Slot *s = &W.slot[i];
        const VkCommandBufferAllocateInfo cbai = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
                                                  .commandPool = W.commands,
                                                  .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
                                                  .commandBufferCount = 1};
        const VkFenceCreateInfo fci = {.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO,
                                       .flags = VK_FENCE_CREATE_SIGNALED_BIT};
        const VkDescriptorSetAllocateInfo dsai = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
                                                  .descriptorPool = W.descriptors,
                                                  .descriptorSetCount = 1,
                                                  .pSetLayouts = &W.set_layout};
        if (W.vk.AllocateCommandBuffers(W.device, &cbai, &s->cmd) != VK_SUCCESS ||
            W.vk.CreateFence(W.device, &fci, NULL, &s->fence) != VK_SUCCESS ||
            W.vk.AllocateDescriptorSets(W.device, &dsai, &s->set) != VK_SUCCESS)
            return false;
    }
    return true;
}

void wall_close(void)
{
    if (!W.device)
    {
        memset(&W, 0, sizeof(W));
        return;
    }
    W.vk.QueueWaitIdle(W.queue);
    pictures_free();
    for (int i = 0; i < RING; ++i)
        if (W.slot[i].fence)
            W.vk.DestroyFence(W.device, W.slot[i].fence, NULL);
    if (W.commands)
        W.vk.DestroyCommandPool(W.device, W.commands, NULL);
    if (W.pipeline)
        W.vk.DestroyPipeline(W.device, W.pipeline, NULL);
    if (W.layout)
        W.vk.DestroyPipelineLayout(W.device, W.layout, NULL);
    if (W.descriptors)
        W.vk.DestroyDescriptorPool(W.device, W.descriptors, NULL);
    if (W.set_layout)
        W.vk.DestroyDescriptorSetLayout(W.device, W.set_layout, NULL);
    if (W.sampler)
        W.vk.DestroySampler(W.device, W.sampler, NULL);
    if (W.pass)
        W.vk.DestroyRenderPass(W.device, W.pass, NULL);
    memset(&W, 0, sizeof(W));
}

static bool wall_open(const struct retro_hw_render_interface_vulkan *vulkan, int w, int h)
{
    if (W.failed)
        return false;
    if (!W.device)
    {
        bool found = true;
#define X(name)                                                                                                        \
    W.vk.name = (PFN_vk##name)vulkan->get_device_proc_addr(vulkan->device, "vk" #name);                                \
    found = found && W.vk.name;
        FUNCTIONS(X)
#undef X
        if (!found)
        {
            W.failed = true;
            return false;
        }
        W.device = vulkan->device, W.queue = vulkan->queue;
        if (!pipeline_make() || !slots_make(vulkan->queue_index))
        {
            wall_close();
            W.failed = true;
            return false;
        }
    }
    if (W.w == w && W.h == h)
        return true;
    W.vk.QueueWaitIdle(W.queue);
    pictures_free();
    if (pictures_make(vulkan, w, h))
        return true;
    wall_close();
    W.failed = true;
    return false;
}

const struct retro_vulkan_image *wall_draw(const struct retro_hw_render_interface_vulkan *vulkan,
                                           const struct retro_vulkan_image screens[3], int screen_w, int screen_h,
                                           int view, int w, int h)
{
    if (screen_w <= 0 || screen_h <= 0 || w <= 0 || h <= 0 || !wall_open(vulkan, w, h))
        return NULL;
    Slot *s = &W.slot[W.next];
    W.next = (W.next + 1) % RING;
    W.vk.WaitForFences(W.device, 1, &s->fence, VK_TRUE, UINT64_MAX);

    VkDescriptorImageInfo images[3];
    for (int i = 0; i < 3; ++i)
        images[i] = (VkDescriptorImageInfo){W.sampler, screens[i].image_view, screens[i].image_layout};
    const VkWriteDescriptorSet update = {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                                         .dstSet = s->set,
                                         .descriptorCount = 3,
                                         .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                                         .pImageInfo = images};
    W.vk.UpdateDescriptorSets(W.device, 1, &update, 0, NULL);

    Push push;
    wall_layout(view, (float)screen_w / (float)screen_h, w, h, push.to_screen);
    /* how tall the middle screen comes out: a larger picture than that is averaged down, two of its pixels apart at
     * the most (the sampler takes two), and never under 2 x 2 for the turned screens' edges */
    const float tall = push.to_screen[4] > 0.0f ? push.to_screen[8] / push.to_screen[4] : (float)h;
    const float samples = ceilf((float)screen_h / (tall > 1.0f ? tall : 1.0f) * 0.5f);
    push.samples = samples < 2.0f ? 2.0f : samples > 4.0f ? 4.0f : samples;
    const bool framed = view != WALL_ROW && view != WALL_TWO;
    push.frame_x = framed ? 0.0225f : 0.0f, push.frame_y = framed ? 0.03f : 0.0f;

    const VkCommandBufferBeginInfo begin = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
                                            .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    const VkRenderPassBeginInfo pass = {.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
                                        .renderPass = W.pass,
                                        .framebuffer = s->framebuffer,
                                        .renderArea = {{0, 0}, {(uint32_t)w, (uint32_t)h}}};
    const VkViewport viewport = {0.0f, 0.0f, (float)w, (float)h, 0.0f, 1.0f};
    const VkMemoryBarrier drawn = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
                                   .srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT,
                                   .dstAccessMask = VK_ACCESS_SHADER_READ_BIT};
    if (W.vk.BeginCommandBuffer(s->cmd, &begin) != VK_SUCCESS)
        return NULL;
    /* the boards' pictures, drawn by submits before this one */
    W.vk.CmdPipelineBarrier(s->cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 1,
                            &drawn, 0, NULL, 0, NULL);
    W.vk.CmdBeginRenderPass(s->cmd, &pass, VK_SUBPASS_CONTENTS_INLINE);
    W.vk.CmdBindPipeline(s->cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, W.pipeline);
    W.vk.CmdBindDescriptorSets(s->cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, W.layout, 0, 1, &s->set, 0, NULL);
    W.vk.CmdPushConstants(s->cmd, W.layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push), &push);
    W.vk.CmdSetViewport(s->cmd, 0, 1, &viewport);
    W.vk.CmdSetScissor(s->cmd, 0, 1, &pass.renderArea);
    W.vk.CmdDraw(s->cmd, 3, 1, 0, 0);
    W.vk.CmdEndRenderPass(s->cmd);
    if (W.vk.EndCommandBuffer(s->cmd) != VK_SUCCESS)
        return NULL;
    const VkSubmitInfo submit = {
        .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &s->cmd};
    W.vk.ResetFences(W.device, 1, &s->fence);
    vulkan->lock_queue(vulkan->handle);
    const VkResult sent = W.vk.QueueSubmit(W.queue, 1, &submit, s->fence);
    vulkan->unlock_queue(vulkan->handle);
    if (sent != VK_SUCCESS)
    {
        wall_close();
        W.failed = true;
        return NULL;
    }
    return &s->result;
}
#endif
