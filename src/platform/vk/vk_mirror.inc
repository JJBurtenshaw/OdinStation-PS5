/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The screen's picture for the PS VR2 headset (RedStation: the interface in the headset, src/platform/vr/vr.cpp).
 *
 * While it's wanted (vkp_mirror_want), every other frame makes a picture for each eye, side by side in one image of
 * 2 x MIRROR_W x MIRROR_H (the left eye's on the left), copied to a host-visible buffer (one per frame in flight):
 *
 * - The screen's finished picture, scaled down on the GPU (a blit with linear filtering), the same in both eyes.
 * - Or, with the 3D shelf (vkp_mirror_stereo) and nothing but the interface on the screen: the interface drawn again
 *   for each eye, into an image of its own (the screen's format, MIRROR_W x MIRROR_H), with what everyone sees and
 *   that eye's own batches (vk_ui.inc's views: the shelf's boxes, drawn from each eye by case3d.c), then blitted into
 *   its half.
 *
 * When that frame's fence is next waited on (vkp_begin_frame), its picture is copied out for the headset's thread,
 * which takes it with vkp_mirror_copy. The screen's images are made with TRANSFER_SRC where the display offers it
 * (create_swapchain); where it doesn't, there is no mirror and the headset shows its plain screen. */
#define MIRROR_W 960
#define MIRROR_H 540
#define MIRROR_ROW (2 * MIRROR_W) /* both eyes */

static struct
{
    bool supported; /* the screen's images can be copied from */
    bool wanted, stereo;
    VkImage image[FRAMES];
    VkDeviceMemory image_memory[FRAMES];
    VkBuffer buffer[FRAMES];
    VkDeviceMemory buffer_memory[FRAMES];
    void *map[FRAMES];
    bool recorded[FRAMES];
    bool created, failed;
    unsigned tick;
    /* the eyes' own pictures of the interface (the 3D shelf), in the screen's format */
    VkRenderPass eye_pass;
    VkFormat eye_format;
    VkImage eye_image[FRAMES][2];
    VkDeviceMemory eye_memory[FRAMES][2];
    VkImageView eye_view[FRAMES][2];
    VkFramebuffer eye_fb[FRAMES][2];
    bool eyes_created, eyes_failed;
} M;

/* the interface's (vk_ui.inc, further on) */
static void ui_record_view(VkCommandBuffer cb, int f, int from, int to, int eye, VkExtent2D extent);
static bool ui_ready_now(void);
static int ui_batch_count(void);
static void ui_clear_colour(float rgba[4]);

static pthread_mutex_t mirror_lock = PTHREAD_MUTEX_INITIALIZER;
static uint8_t *mirror_latest; /* the newest picture, RGBA, for vkp_mirror_copy */
static uint32_t mirror_serial; /* counts the pictures (0: none yet) */

static void mirror_eyes_destroy(void)
{
    for (int f = 0; f < FRAMES; ++f)
        for (int e = 0; e < 2; ++e)
        {
            if (M.eye_fb[f][e])
                vkDestroyFramebuffer(V.device, M.eye_fb[f][e], NULL);
            if (M.eye_view[f][e])
                vkDestroyImageView(V.device, M.eye_view[f][e], NULL);
            if (M.eye_image[f][e])
                vkDestroyImage(V.device, M.eye_image[f][e], NULL);
            if (M.eye_memory[f][e])
                vkFreeMemory(V.device, M.eye_memory[f][e], NULL);
            M.eye_fb[f][e] = VK_NULL_HANDLE;
            M.eye_view[f][e] = VK_NULL_HANDLE;
            M.eye_image[f][e] = VK_NULL_HANDLE;
            M.eye_memory[f][e] = VK_NULL_HANDLE;
        }
    if (M.eye_pass)
        vkDestroyRenderPass(V.device, M.eye_pass, NULL);
    M.eye_pass = VK_NULL_HANDLE;
    M.eyes_created = false;
}

static void mirror_destroy(void)
{
    mirror_eyes_destroy();
    M.eyes_failed = false;
    for (int f = 0; f < FRAMES; ++f)
    {
        if (M.buffer[f])
            vkDestroyBuffer(V.device, M.buffer[f], NULL);
        if (M.buffer_memory[f])
            vkFreeMemory(V.device, M.buffer_memory[f], NULL);
        if (M.image[f])
            vkDestroyImage(V.device, M.image[f], NULL);
        if (M.image_memory[f])
            vkFreeMemory(V.device, M.image_memory[f], NULL);
        M.buffer[f] = VK_NULL_HANDLE;
        M.buffer_memory[f] = M.image_memory[f] = VK_NULL_HANDLE;
        M.image[f] = VK_NULL_HANDLE;
        M.map[f] = NULL;
        M.recorded[f] = false;
    }
    M.created = false;
}

static bool mirror_create(void)
{
    if (M.created)
        return true;
    if (M.failed)
        return false;
    for (int f = 0; f < FRAMES; ++f)
    {
        VkImageCreateInfo image = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        image.imageType = VK_IMAGE_TYPE_2D;
        image.format = VK_FORMAT_R8G8B8A8_UNORM;
        image.extent = (VkExtent3D){MIRROR_ROW, MIRROR_H, 1};
        image.mipLevels = image.arrayLayers = 1;
        image.samples = VK_SAMPLE_COUNT_1_BIT;
        image.tiling = VK_IMAGE_TILING_OPTIMAL;
        image.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        VkBufferCreateInfo buffer = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        buffer.size = (VkDeviceSize)MIRROR_ROW * MIRROR_H * 4;
        buffer.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        VkMemoryRequirements req;
        if (vkCreateImage(V.device, &image, NULL, &M.image[f]) != VK_SUCCESS)
            goto fail;
        vkGetImageMemoryRequirements(V.device, M.image[f], &req);
        if (!allocate(req, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, &M.image_memory[f]) ||
            vkBindImageMemory(V.device, M.image[f], M.image_memory[f], 0) != VK_SUCCESS ||
            vkCreateBuffer(V.device, &buffer, NULL, &M.buffer[f]) != VK_SUCCESS)
            goto fail;
        vkGetBufferMemoryRequirements(V.device, M.buffer[f], &req);
        if (!allocate(req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                      &M.buffer_memory[f]) ||
            vkBindBufferMemory(V.device, M.buffer[f], M.buffer_memory[f], 0) != VK_SUCCESS ||
            vkMapMemory(V.device, M.buffer_memory[f], 0, VK_WHOLE_SIZE, 0, &M.map[f]) != VK_SUCCESS)
            goto fail;
    }
    if (!mirror_latest)
        mirror_latest = malloc((size_t)MIRROR_ROW * MIRROR_H * 4);
    if (!mirror_latest)
        goto fail;
    M.created = true;
    SwanStationPS5_log("vulkan: the screen mirrored for the headset (%dx%d an eye)", MIRROR_W, MIRROR_H);
    return true;
fail:
    mirror_destroy();
    M.failed = true;
    SwanStationPS5_log("vulkan: no mirror of the screen for the headset (out of memory)");
    return false;
}

/* The eyes' images and their render pass: like the screen's (its format, cleared, one subpass), so the interface's
 * pipelines draw in it; it ends ready to be blitted from */
static bool mirror_eyes_create(void)
{
    if (M.eyes_created && M.eye_format == V.format)
        return true;
    if (M.eyes_created)
        mirror_eyes_destroy(); /* (the screen's format changed) */
    if (M.eyes_failed)
        return false;
    VkAttachmentDescription color = {0};
    color.format = V.format;
    color.samples = VK_SAMPLE_COUNT_1_BIT;
    color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    color.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    color.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    color.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    color.finalLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    VkAttachmentReference ref = {0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription subpass = {0};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &ref;
    VkSubpassDependency deps[2] = {{0}, {0}};
    deps[0].srcSubpass = VK_SUBPASS_EXTERNAL;
    deps[0].dstSubpass = 0;
    deps[0].srcStageMask = VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    deps[0].dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    deps[0].srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    deps[0].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    deps[1].srcSubpass = 0;
    deps[1].dstSubpass = VK_SUBPASS_EXTERNAL;
    deps[1].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    deps[1].dstStageMask = VK_PIPELINE_STAGE_TRANSFER_BIT;
    deps[1].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    deps[1].dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    VkRenderPassCreateInfo rp = {VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    rp.attachmentCount = 1;
    rp.pAttachments = &color;
    rp.subpassCount = 1;
    rp.pSubpasses = &subpass;
    rp.dependencyCount = 2;
    rp.pDependencies = deps;
    if (vkCreateRenderPass(V.device, &rp, NULL, &M.eye_pass) != VK_SUCCESS)
    {
        M.eye_pass = VK_NULL_HANDLE;
        goto fail;
    }
    for (int f = 0; f < FRAMES; ++f)
        for (int e = 0; e < 2; ++e)
        {
            VkImageCreateInfo image = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
            image.imageType = VK_IMAGE_TYPE_2D;
            image.format = V.format;
            image.extent = (VkExtent3D){MIRROR_W, MIRROR_H, 1};
            image.mipLevels = image.arrayLayers = 1;
            image.samples = VK_SAMPLE_COUNT_1_BIT;
            image.tiling = VK_IMAGE_TILING_OPTIMAL;
            image.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
            VkMemoryRequirements req;
            if (vkCreateImage(V.device, &image, NULL, &M.eye_image[f][e]) != VK_SUCCESS)
                goto fail;
            vkGetImageMemoryRequirements(V.device, M.eye_image[f][e], &req);
            if (!allocate(req, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, &M.eye_memory[f][e]) ||
                vkBindImageMemory(V.device, M.eye_image[f][e], M.eye_memory[f][e], 0) != VK_SUCCESS)
                goto fail;
            VkImageViewCreateInfo view = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
            view.image = M.eye_image[f][e];
            view.viewType = VK_IMAGE_VIEW_TYPE_2D;
            view.format = V.format;
            view.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            view.subresourceRange.levelCount = view.subresourceRange.layerCount = 1;
            if (vkCreateImageView(V.device, &view, NULL, &M.eye_view[f][e]) != VK_SUCCESS)
                goto fail;
            VkFramebufferCreateInfo fb = {VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
            fb.renderPass = M.eye_pass;
            fb.attachmentCount = 1;
            fb.pAttachments = &M.eye_view[f][e];
            fb.width = MIRROR_W;
            fb.height = MIRROR_H;
            fb.layers = 1;
            if (vkCreateFramebuffer(V.device, &fb, NULL, &M.eye_fb[f][e]) != VK_SUCCESS)
                goto fail;
        }
    M.eye_format = V.format;
    M.eyes_created = true;
    SwanStationPS5_log("vulkan: the interface drawn from each eye for the headset (the 3D shelf)");
    return true;
fail:
    mirror_eyes_destroy();
    M.eyes_failed = true;
    SwanStationPS5_log("vulkan: no 3D shelf for the headset (could not make its images): the flat picture instead");
    return false;
}

/* this frame's interface is drawn from each eye too (asked while the frame's list is made: case3d.c draws its boxes
 * for the eyes only then): only on the frames that make a picture for the headset (mirror_record: every other one,
 * when its tick, counted up there, goes even) */
bool vkp_ui_stereo(void)
{
    return M.wanted && M.stereo && M.supported && ui_ready_now() && !M.eyes_failed && !M.failed && (M.tick & 1) != 0;
}

/* After the frame's render pass, in its command buffer: this frame's pictures for the headset, into the mirror image
 * and its buffer. `interface_only`: the screen is the interface alone (no game picture), so the eyes may have their
 * own. */
static void mirror_record(VkCommandBuffer cb, int f, VkImage screen, bool interface_only)
{
    M.recorded[f] = false;
    if (!M.wanted || !M.supported || (++M.tick & 1) || !mirror_create())
        return;
    const int batches = ui_batch_count();
    const bool eyes = M.stereo && interface_only && ui_ready_now() && batches > 0 && mirror_eyes_create();
    barrier(cb, M.image[f], VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0,
            VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
    VkImageBlit blit = {0};
    blit.srcSubresource.aspectMask = blit.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    blit.srcSubresource.layerCount = blit.dstSubresource.layerCount = 1;
    if (eyes)
    {
        /* each eye's interface: what everyone sees and its own boxes (the list's vertices are this frame's: ui_prepare) */
        VkClearValue clear = {{{0.0f, 0.0f, 0.0f, 1.0f}}};
        ui_clear_colour(clear.color.float32);
        const VkExtent2D extent = {MIRROR_W, MIRROR_H};
        for (int e = 0; e < 2; ++e)
        {
            VkRenderPassBeginInfo rp = {VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
            rp.renderPass = M.eye_pass;
            rp.framebuffer = M.eye_fb[f][e];
            rp.renderArea.extent = extent;
            rp.clearValueCount = 1;
            rp.pClearValues = &clear;
            vkCmdBeginRenderPass(cb, &rp, VK_SUBPASS_CONTENTS_INLINE);
            VkViewport viewport = {0, 0, (float)MIRROR_W, (float)MIRROR_H, 0, 1};
            vkCmdSetViewport(cb, 0, 1, &viewport);
            ui_record_view(cb, f, 0, batches, e, extent);
            vkCmdEndRenderPass(cb);
            blit.srcOffsets[1] = (VkOffset3D){MIRROR_W, MIRROR_H, 1};
            blit.dstOffsets[0] = (VkOffset3D){e * MIRROR_W, 0, 0};
            blit.dstOffsets[1] = (VkOffset3D){(e + 1) * MIRROR_W, MIRROR_H, 1};
            vkCmdBlitImage(cb, M.eye_image[f][e], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, M.image[f],
                           VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_NEAREST);
        }
    }
    else
    {
        /* the screen's picture, the same for both eyes */
        barrier(cb, screen, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT,
                VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
        blit.srcOffsets[1] = (VkOffset3D){(int32_t)V.extent.width, (int32_t)V.extent.height, 1};
        for (int e = 0; e < 2; ++e)
        {
            blit.dstOffsets[0] = (VkOffset3D){e * MIRROR_W, 0, 0};
            blit.dstOffsets[1] = (VkOffset3D){(e + 1) * MIRROR_W, MIRROR_H, 1};
            vkCmdBlitImage(cb, screen, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, M.image[f],
                           VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);
        }
        barrier(cb, screen, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
                VK_ACCESS_TRANSFER_READ_BIT, 0, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
    }
    barrier(cb, M.image[f], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
            VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
            VK_PIPELINE_STAGE_TRANSFER_BIT);
    VkBufferImageCopy copy = {0};
    copy.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    copy.imageSubresource.layerCount = 1;
    copy.imageExtent = (VkExtent3D){MIRROR_ROW, MIRROR_H, 1};
    vkCmdCopyImageToBuffer(cb, M.image[f], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, M.buffer[f], 1, &copy);
    VkMemoryBarrier host = {VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    host.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    host.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
    vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &host, 0, NULL, 0, NULL);
    M.recorded[f] = true;
}

/* That frame's fence has signalled (vkp_begin_frame): its picture, if it made one, to the headset */
static void mirror_collect(int f)
{
    if (!M.recorded[f] || !M.map[f])
        return;
    M.recorded[f] = false;
    pthread_mutex_lock(&mirror_lock);
    memcpy(mirror_latest, M.map[f], (size_t)MIRROR_ROW * MIRROR_H * 4);
    if (++mirror_serial == 0)
        mirror_serial = 1;
    pthread_mutex_unlock(&mirror_lock);
}

void vkp_mirror_want(bool on)
{
    M.wanted = on;
}

void vkp_mirror_stereo(bool on)
{
    M.stereo = on;
}

uint32_t vkp_mirror_copy(uint8_t *rgba, int *w, int *h, uint32_t known)
{
    pthread_mutex_lock(&mirror_lock);
    const uint32_t serial = mirror_latest ? mirror_serial : 0;
    if (serial && serial != known)
        memcpy(rgba, mirror_latest, (size_t)MIRROR_ROW * MIRROR_H * 4);
    pthread_mutex_unlock(&mirror_lock);
    *w = MIRROR_ROW;
    *h = MIRROR_H;
    return serial;
}
