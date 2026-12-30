/*
 * NaomiStation - a PC test of the Flycast archive tools/build-flycast.sh makes (tools/test-flycast.sh builds and runs
 * it): a Naomi game loaded through fc_retro_*, rendered through Vulkan as the app's host (src/core/host.c) has the
 * core do it (the core makes its own device through the negotiation interface and hands over a finished image each
 * frame), its frames run, pictures of the screen written along the way, a save state written and read back.
 *
 *   flycast-core-test <game.zip> <system folder> [frames] [picture every N frames]
 *
 * The system folder holds dc/naomi.zip (and dc/naomi2.zip, dc/awbios.zip), as the app's BIOS folder does. Pictures
 * go to frame-<n>.ppm in the current folder. On a PC without a GPU, Mesa's lavapipe (mesa-vulkan-drivers) draws.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "libretro.h"
#include "libretro_vulkan.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#define WALL_TEST 1
#include "../../../src/platform/vk/vk_wall.c" /* the app's three-screen picture, drawn here too */

void fc_retro_set_environment(retro_environment_t);
void fc_retro_set_video_refresh(retro_video_refresh_t);
void fc_retro_set_audio_sample(retro_audio_sample_t);
void fc_retro_set_audio_sample_batch(retro_audio_sample_batch_t);
void fc_retro_set_input_poll(retro_input_poll_t);
void fc_retro_set_input_state(retro_input_state_t);
void fc_retro_init(void);
void fc_retro_deinit(void);
bool fc_retro_load_game(const struct retro_game_info *);
void fc_retro_unload_game(void);
void fc_retro_get_system_av_info(struct retro_system_av_info *);
void fc_retro_get_system_info(struct retro_system_info *);
void fc_retro_set_controller_port_device(unsigned, unsigned);
void fc_retro_run(void);
void fc_retro_reset(void);
size_t fc_retro_serialize_size(void);
bool fc_retro_serialize(void *, size_t);
bool fc_retro_unserialize(const void *, size_t);
void *fc_retro_get_memory_data(unsigned);
size_t fc_retro_get_memory_size(unsigned);
/* the other copies of the core (a multiboard game's slave boards) and NaomiStation's own functions */
#define SLAVE_COPY(n)                                                                                                  \
    void fc##n##_retro_set_environment(retro_environment_t);                                                           \
    void fc##n##_retro_set_video_refresh(retro_video_refresh_t);                                                       \
    void fc##n##_retro_set_audio_sample(retro_audio_sample_t);                                                         \
    void fc##n##_retro_set_audio_sample_batch(retro_audio_sample_batch_t);                                             \
    void fc##n##_retro_set_input_poll(retro_input_poll_t);                                                             \
    void fc##n##_retro_set_input_state(retro_input_state_t);                                                           \
    void fc##n##_retro_init(void);                                                                                     \
    void fc##n##_retro_deinit(void);                                                                                   \
    bool fc##n##_retro_load_game(const struct retro_game_info *);                                                      \
    void fc##n##_retro_unload_game(void);                                                                              \
    void fc##n##_retro_run(void);                                                                                      \
    void fc##n##_retro_reset(void);                                                                                    \
    void fc##n##_flycast_multiboard_setup(void *(*shared)(size_t), int board, int slaves);                             \
    void fc##n##_flycast_multiboard_stop(void);                                                                        \
    void fc##n##_flycast_link_setup(void *(*shared)(size_t), int node);                                                \
    void fc##n##_flycast_link_stop(void);                                                                              \
    void fc##n##_flycast_multiboard_service(void);                                                                     \
    void fc##n##_flycast_multiboard_idle(void (*idle)(void));                                                          \
    void fc##n##_flycast_vulkan_share(PFN_vkGetInstanceProcAddr, VkInstance, VkDevice);
SLAVE_COPY(2)
SLAVE_COPY(3)
SLAVE_COPY(4)
void flycast_multiboard_setup(void *(*shared)(size_t), int board, int slaves);
void flycast_multiboard_stop(void);
void flycast_link_setup(void *(*shared)(size_t), int node);
void flycast_link_stop(void);
void flycast_multiboard_service(void);
void flycast_multiboard_idle(void (*idle)(void));
bool flycast_booting(void);

static const char *sysdir = ".", *savedir = ".";
static unsigned frames, hw_frames, dupes, fw, fh;
static size_t samples;
static bool quiet_log;

/* ---------------------------------------------------------------- Vulkan, as the host does it */

static struct retro_hw_render_callback hw;
static const struct retro_hw_render_context_negotiation_interface_vulkan *negotiation;
static struct retro_hw_render_interface_vulkan hw_interface;
static VkInstance instance;
static VkPhysicalDevice gpu;
static struct retro_vulkan_context vk;
typedef struct
{
    VkImage image;
    VkImageLayout layout;
    VkFormat format;
    uint32_t width, height;
    struct retro_vulkan_image whole;
} Shown;
static Shown shown, slave_shown[3]; /* the master's (the core's), and the multiboard slaves' */

static void hw_set_image(void *handle, const struct retro_vulkan_image *image, uint32_t n, const VkSemaphore *s,
                         uint32_t family)
{
    (void)n, (void)s, (void)family;
    Shown *to = handle ? (Shown *)handle : &shown;
    to->image = image ? image->create_info.image : VK_NULL_HANDLE;
    to->layout = image ? image->image_layout : VK_IMAGE_LAYOUT_UNDEFINED;
    to->format = image ? image->create_info.format : VK_FORMAT_UNDEFINED;
    if (image)
        to->whole = *image;
    else
        memset(&to->whole, 0, sizeof(to->whole));
}
static uint32_t hw_get_sync_index(void *handle) { (void)handle; return 0; }
static uint32_t hw_get_sync_index_mask(void *handle) { (void)handle; return 1; }
static void hw_wait_sync_index(void *handle) { (void)handle; vkQueueWaitIdle(vk.queue); }
static void hw_set_command_buffers(void *handle, uint32_t n, const VkCommandBuffer *c) { (void)handle, (void)n, (void)c; }
static void hw_noop(void *handle) { (void)handle; }
static void hw_set_signal_semaphore(void *handle, VkSemaphore s) { (void)handle, (void)s; }

static bool vk_start(void)
{
    VkApplicationInfo app = {VK_STRUCTURE_TYPE_APPLICATION_INFO, NULL, "flycast-core-test", 1, "NaomiStation", 1,
                             VK_API_VERSION_1_1};
    if (negotiation && negotiation->get_application_info && negotiation->get_application_info())
        app.apiVersion = negotiation->get_application_info()->apiVersion > app.apiVersion
                             ? negotiation->get_application_info()->apiVersion
                             : app.apiVersion;
    VkInstanceCreateInfo ici = {VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, NULL, 0, &app, 0, NULL, 0, NULL};
    if (vkCreateInstance(&ici, NULL, &instance) != VK_SUCCESS)
    {
        printf("FAIL: no Vulkan instance (install mesa-vulkan-drivers for lavapipe)\n");
        return false;
    }
    uint32_t count = 1;
    vkEnumeratePhysicalDevices(instance, &count, &gpu);
    if (!count)
    {
        printf("FAIL: no Vulkan device\n");
        return false;
    }
    VkPhysicalDeviceProperties props;
    vkGetPhysicalDeviceProperties(gpu, &props);
    printf("Vulkan device: %s\n", props.deviceName);
    if (!negotiation || !negotiation->create_device ||
        !negotiation->create_device(&vk, instance, gpu, VK_NULL_HANDLE, vkGetInstanceProcAddr, NULL, 0, NULL, 0, NULL))
    {
        printf("FAIL: the core could not create its Vulkan device\n");
        return false;
    }
    hw_interface = (struct retro_hw_render_interface_vulkan){
        .interface_type = RETRO_HW_RENDER_INTERFACE_VULKAN,
        .interface_version = RETRO_HW_RENDER_INTERFACE_VULKAN_VERSION,
        .instance = instance,
        .gpu = vk.gpu ? vk.gpu : gpu,
        .device = vk.device,
        .get_device_proc_addr = vkGetDeviceProcAddr,
        .get_instance_proc_addr = vkGetInstanceProcAddr,
        .queue = vk.queue,
        .queue_index = vk.queue_family_index,
        .set_image = hw_set_image,
        .get_sync_index = hw_get_sync_index,
        .get_sync_index_mask = hw_get_sync_index_mask,
        .set_command_buffers = hw_set_command_buffers,
        .wait_sync_index = hw_wait_sync_index,
        .lock_queue = hw_noop,
        .unlock_queue = hw_noop,
        .set_signal_semaphore = hw_set_signal_semaphore,
    };
    if (hw.context_reset)
        hw.context_reset();
    return true;
}

static uint32_t memory_type(uint32_t bits, VkMemoryPropertyFlags want)
{
    VkPhysicalDeviceMemoryProperties mp;
    vkGetPhysicalDeviceMemoryProperties(hw_interface.gpu, &mp);
    for (uint32_t i = 0; i < mp.memoryTypeCount; ++i)
        if ((bits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & want) == want)
            return i;
    return 0;
}

/* The image the core last showed, read back and written as a PPM; false when it is black */
static bool write_picture_of(const Shown *s, const char *path)
{
    const Shown shown = *s;
    if (!shown.image || !fw || !fh)
    {
        printf("  %s: no image shown yet\n", path);
        return false;
    }
    vkDeviceWaitIdle(vk.device);
    const uint32_t w = fw, h = fh;
    VkBuffer buffer;
    VkDeviceMemory memory;
    VkBufferCreateInfo bci = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, NULL, 0, (VkDeviceSize)w * h * 4,
                              VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_SHARING_MODE_EXCLUSIVE, 0, NULL};
    vkCreateBuffer(vk.device, &bci, NULL, &buffer);
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(vk.device, buffer, &req);
    VkMemoryAllocateInfo mai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, NULL, req.size,
                                memory_type(req.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                                                    VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)};
    vkAllocateMemory(vk.device, &mai, NULL, &memory);
    vkBindBufferMemory(vk.device, buffer, memory, 0);

    VkCommandPool pool;
    VkCommandPoolCreateInfo pci = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, NULL, 0, vk.queue_family_index};
    vkCreateCommandPool(vk.device, &pci, NULL, &pool);
    VkCommandBuffer cmd;
    VkCommandBufferAllocateInfo cai = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, NULL, pool,
                                       VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
    vkAllocateCommandBuffers(vk.device, &cai, &cmd);
    VkCommandBufferBeginInfo begin = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, NULL,
                                      VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, NULL};
    vkBeginCommandBuffer(cmd, &begin);
    VkImageMemoryBarrier to = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, NULL, VK_ACCESS_MEMORY_WRITE_BIT,
                               VK_ACCESS_TRANSFER_READ_BIT, shown.layout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                               VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, shown.image,
                               {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL,
                         1, &to);
    VkBufferImageCopy copy = {0, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {0, 0, 0}, {w, h, 1}};
    vkCmdCopyImageToBuffer(cmd, shown.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer, 1, &copy);
    VkImageMemoryBarrier back = to;
    back.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    back.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    back.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    back.newLayout = shown.layout;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, NULL, 0, NULL,
                         1, &back);
    vkEndCommandBuffer(cmd);
    VkSubmitInfo submit = {VK_STRUCTURE_TYPE_SUBMIT_INFO, NULL, 0, NULL, NULL, 1, &cmd, 0, NULL};
    vkQueueSubmit(vk.queue, 1, &submit, VK_NULL_HANDLE);
    vkQueueWaitIdle(vk.queue);

    const uint8_t *px;
    vkMapMemory(vk.device, memory, 0, VK_WHOLE_SIZE, 0, (void **)&px);
    const bool bgra = shown.format == VK_FORMAT_B8G8R8A8_UNORM || shown.format == VK_FORMAT_B8G8R8A8_SRGB;
    FILE *f = fopen(path, "wb");
    fprintf(f, "P6\n%u %u\n255\n", w, h);
    unsigned long lit = 0;
    for (uint32_t i = 0; i < w * h; ++i)
    {
        const uint8_t rgb[3] = {px[i * 4 + (bgra ? 2 : 0)], px[i * 4 + 1], px[i * 4 + (bgra ? 0 : 2)]};
        lit += rgb[0] + rgb[1] + rgb[2] > 48;
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
    vkUnmapMemory(vk.device, memory);
    vkDestroyCommandPool(vk.device, pool, NULL);
    vkDestroyBuffer(vk.device, buffer, NULL);
    vkFreeMemory(vk.device, memory, NULL);
    printf("  %s: %ux%u (format %d), %.1f%% of it lit\n", path, w, h, shown.format, 100.0 * lit / (w * h));
    return lit > (unsigned long)w * h / 100;
}

static bool write_picture(const char *path) { return write_picture_of(&shown, path); }

/* ---------------------------------------------------------------- the frontend's callbacks */

static void lg(enum retro_log_level l, const char *fmt, ...)
{
    if (quiet_log && l < RETRO_LOG_WARN)
        return;
    va_list a;
    va_start(a, fmt);
    printf("  core[%d]: ", l);
    vprintf(fmt, a);
    va_end(a);
}

/* The options the app will set (Flycast's defaults otherwise) */
static const char *option(const char *key)
{
    static const struct
    {
        const char *key, *value;
    } set[] = {
        {"reicast_internal_resolution", "640x480"},
        {"reicast_threaded_rendering", "enabled"},
        {"reicast_enable_purupuru", "disabled"},
        {"reicast_allow_service_buttons", "enabled"},
        {"reicast_vblank_pacing", "enabled"},
    };
    for (size_t i = 0; i < sizeof(set) / sizeof(set[0]); ++i)
        if (!strcmp(key, set[i].key))
            return set[i].value;
    return NULL;
}

static bool env(unsigned cmd, void *data)
{
    switch (cmd)
    {
    case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
        ((struct retro_log_callback *)data)->log = lg;
        return true;
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
        *(const char **)data = sysdir;
        return true;
    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
        *(const char **)data = savedir;
        return true;
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
        return true;
    case RETRO_ENVIRONMENT_GET_VARIABLE:
    {
        struct retro_variable *v = data;
        v->value = option(v->key);
        return v->value != NULL;
    }
    case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:
        *(bool *)data = false;
        return true;
    case RETRO_ENVIRONMENT_SET_MESSAGE:
        printf("  message: %s\n", ((struct retro_message *)data)->msg);
        return true;
    case RETRO_ENVIRONMENT_GET_PREFERRED_HW_RENDER:
        *(unsigned *)data = RETRO_HW_CONTEXT_VULKAN;
        return true;
    case RETRO_ENVIRONMENT_SET_HW_RENDER:
    {
        struct retro_hw_render_callback *cb = data;
        if (cb->context_type != RETRO_HW_CONTEXT_VULKAN)
            return false;
        hw = *cb;
        return true;
    }
    case RETRO_ENVIRONMENT_SET_HW_RENDER_CONTEXT_NEGOTIATION_INTERFACE:
        negotiation = data;
        return true;
    case RETRO_ENVIRONMENT_GET_HW_RENDER_INTERFACE:
        *(const struct retro_hw_render_interface **)data = (const struct retro_hw_render_interface *)&hw_interface;
        return true;
    case RETRO_ENVIRONMENT_GET_JIT_CAPABLE:
        *(bool *)data = true;
        return true;
    case RETRO_ENVIRONMENT_GET_INPUT_BITMASKS:
        return true;
    case RETRO_ENVIRONMENT_SET_GEOMETRY:
    case RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO:
    case RETRO_ENVIRONMENT_SET_ROTATION:
        return true;
    default:
        return false;
    }
}

/* A multiboard game's slave boards (FC_MULTIBOARD=1, a twin cabinet's one, or 3, a deluxe one's): each another copy of
 * the core, its "game" its BIOS set beside the game (f355bios). They draw with the master's device (the app has one
 * screen); each one's own environment keeps its renderer's callbacks apart and gives it an interface whose set_image
 * is its own. */
static struct retro_hw_render_callback slave_hw[3];
static struct retro_hw_render_interface_vulkan slave_interface[3];
static void *shared_block;
static void *shared_memory(size_t size)
{
    if (!shared_block)
        shared_block = calloc(1, size);
    return shared_block;
}
/* FC_LINK=1: two linked Twin cabinets, each a master and its slave: this one's boards, then the other's master (copy 3)
 * and slave (copy 4), with a block of their own, and one for the link between the cabinets.
 * FC_LINK=2: two linked cabinets of one board each (Virtual-On, SlashOut): the second is copy 2 */
static int linked;
static void *shared_block2, *link_block;
static void *shared_memory2(size_t size)
{
    if (!shared_block2)
        shared_block2 = calloc(1, size);
    return shared_block2;
}
static void *link_memory(size_t size)
{
    if (!link_block)
        link_block = calloc(1, size);
    return link_block;
}
static bool slave_env(int slave, unsigned cmd, void *data)
{
    switch (cmd)
    {
    case RETRO_ENVIRONMENT_SET_HW_RENDER:
        slave_hw[slave] = *(struct retro_hw_render_callback *)data;
        return true;
    case RETRO_ENVIRONMENT_SET_HW_RENDER_CONTEXT_NEGOTIATION_INTERFACE:
        return true;
    case RETRO_ENVIRONMENT_GET_HW_RENDER_INTERFACE:
        *(const struct retro_hw_render_interface **)data =
            (const struct retro_hw_render_interface *)&slave_interface[slave];
        return true;
    default:
        return env(cmd, data);
    }
}
static bool slave_env0(unsigned cmd, void *data) { return slave_env(0, cmd, data); }
static bool slave_env1(unsigned cmd, void *data) { return slave_env(1, cmd, data); }
static bool slave_env2(unsigned cmd, void *data) { return slave_env(2, cmd, data); }
static void video2(const void *d, unsigned w, unsigned h, size_t pitch) { (void)d, (void)w, (void)h, (void)pitch; }
/* FC_AUDIO=1: each board's sound to board<0-3>.raw (16-bit stereo, 44100 Hz) */
static void board_sound(int board, const int16_t *data, size_t count)
{
    static FILE *file[4];
    if (!getenv("FC_AUDIO"))
        return;
    char name[32];
    snprintf(name, sizeof(name), "board%d.raw", board);
    if (file[board] || (file[board] = fopen(name, "wb")))
        fwrite(data, 4, count, file[board]);
}
static void sample2(int16_t l, int16_t r) { (void)l, (void)r; }
static size_t slave_batch0(const int16_t *d, size_t n) { board_sound(1, d, n); return n; }
static size_t slave_batch1(const int16_t *d, size_t n) { board_sound(2, d, n); return n; }
static size_t slave_batch2(const int16_t *d, size_t n) { board_sound(3, d, n); return n; }
static size_t (*const slave_batch[3])(const int16_t *, size_t) = {slave_batch0, slave_batch1, slave_batch2};
static int16_t state2(unsigned port, unsigned dev, unsigned idx, unsigned id) { (void)port, (void)dev, (void)idx, (void)id; return 0; }

static void video(const void *d, unsigned w, unsigned h, size_t pitch)
{
    (void)pitch;
    ++frames;
    if (!d)
    {
        ++dupes;
        return;
    }
    fw = w, fh = h;
    if (d == RETRO_HW_FRAME_BUFFER_VALID)
        ++hw_frames;
}
static void sample(int16_t l, int16_t r) { (void)l, (void)r; ++samples; }
static size_t batch(const int16_t *d, size_t n) { board_sound(0, d, n); samples += n; return n; }
static void poll(void) {}
static const struct
{
    retro_environment_t environment;
    void (*set_environment)(retro_environment_t);
    void (*set_video_refresh)(retro_video_refresh_t);
    void (*set_audio_sample)(retro_audio_sample_t);
    void (*set_audio_sample_batch)(retro_audio_sample_batch_t);
    void (*set_input_poll)(retro_input_poll_t);
    void (*set_input_state)(retro_input_state_t);
    void (*init)(void);
    void (*deinit)(void);
    bool (*load_game)(const struct retro_game_info *);
    void (*unload_game)(void);
    void (*run)(void);
    void (*multiboard_setup)(void *(*shared)(size_t), int board, int slaves);
    void (*vulkan_share)(PFN_vkGetInstanceProcAddr, VkInstance, VkDevice);
} slave_core[3] = {
#define SLAVE_API(env, n)                                                                                              \
    {env, fc##n##_retro_set_environment, fc##n##_retro_set_video_refresh, fc##n##_retro_set_audio_sample,              \
     fc##n##_retro_set_audio_sample_batch, fc##n##_retro_set_input_poll, fc##n##_retro_set_input_state,                \
     fc##n##_retro_init, fc##n##_retro_deinit, fc##n##_retro_load_game, fc##n##_retro_unload_game, fc##n##_retro_run,  \
     fc##n##_flycast_multiboard_setup, fc##n##_flycast_vulkan_share}
    SLAVE_API(slave_env0, 2), SLAVE_API(slave_env1, 3), SLAVE_API(slave_env2, 4)};

/* while one board's frame is waited for, what the others have to draw is drawn, as in the app (mb_idle) */
static int slaves_running;
static void idle(void)
{
    flycast_multiboard_service();
    if (slaves_running > 0)
        fc2_flycast_multiboard_service();
    if (slaves_running > 1) /* (three) */
    {
        fc3_flycast_multiboard_service();
        fc4_flycast_multiboard_service();
    }
}

static int16_t state_seat2(unsigned port, unsigned dev, unsigned idx, unsigned id);
static bool slave_start(int slave, int slaves, const char *game)
{
    slave_interface[slave] = hw_interface;
    slave_interface[slave].handle = &slave_shown[slave];
    slave_core[slave].set_environment(slave_core[slave].environment);
    slave_core[slave].set_video_refresh(video2);
    slave_core[slave].set_audio_sample(sample2);
    slave_core[slave].set_audio_sample_batch(slave_batch[slave]);
    slave_core[slave].set_input_poll(poll);
    const bool master2 = linked && slave == 2 - linked;
    slave_core[slave].set_input_state(master2 ? state_seat2 : state2);
    if (linked == 2)
        slave_core[slave].multiboard_setup(NULL, 0, 1);
    else if (linked && slave > 0)
        slave_core[slave].multiboard_setup(shared_memory2, slave - 1, 1);
    else
        slave_core[slave].multiboard_setup(shared_memory, slave + 1, linked ? 1 : slaves);
    if (master2)
        (linked == 2 ? fc2_flycast_link_setup : fc3_flycast_link_setup)(link_memory, 1);
    slave_core[slave].init();
    static char path[1024];
    snprintf(path, sizeof(path), "%s", game);
    char *slash = strrchr(path, '/');
    char *name = slash ? slash + 1 : path;
    const bool deluxe = !strcmp(name, "f355.zip"); /* (its BIOS set is its own) */
    snprintf(name, sizeof(path) - (size_t)(name - path), "%s",
             getenv("FC_SLAVE_BIOS") ? getenv("FC_SLAVE_BIOS") : deluxe ? "f355dlx" : "f355bios");
    struct retro_game_info gi = {master2 ? game : path, NULL, 0, NULL};
    if (!slave_core[slave].load_game(&gi))
    {
        printf("FAIL: slave board %d's load (%s)\n", slave + 1, path);
        return false;
    }
    slave_core[slave].vulkan_share(vkGetInstanceProcAddr, instance, vk.device);
    if (!slave_hw[slave].context_reset)
    {
        printf("FAIL: slave board %d has no renderer\n", slave + 1);
        return false;
    }
    slave_hw[slave].context_reset();
    printf("slave board %d started (%s)\n", slave + 1, path);
    return true;
}
static unsigned frame_now;
/* FC_WHEEL=1: a driving game's force feedback (flycast_haptic_callback), as the steering wheel gets it: each change
 * printed, the first 60 */
void flycast_haptic_callback(void (*callback)(int effect, float a, float b, unsigned ms));
static void haptic(int effect, float a, float b, unsigned ms)
{
    static const char *const names[] = {"stop", "torque", "damper", "spring", "vibration"};
    static unsigned count;
    static float last[5][2];
    if (effect < 0 || effect > 4 || (effect && last[effect][0] == a && last[effect][1] == b) || ++count > 60)
        return;
    last[effect][0] = a, last[effect][1] = b;
    printf("frame %u: force feedback: %s %.3f %.3f %u ms\n", frame_now, names[effect], a, b, ms);
}
/* After 20 s, a coin; from 30 s, Start pressed every 2 s, as a player would, so the game leaves its title screen */
static int16_t state_of(int seat, unsigned port, unsigned dev, unsigned idx, unsigned id)
{
    /* FC_GAS="<from>:<to>" (FC_GAS2, the second seat's): the accelerator held between these frames (before them,
     * pressed now and then as below);
     * FC_STEER, FC_STEER2="<from>:<to>:<-32767 to 32767>,...": the wheel turned */
    const char *gas = getenv(seat ? "FC_GAS2" : "FC_GAS"), *steer = getenv(seat ? "FC_STEER2" : "FC_STEER");
    if (port == 0 && dev == RETRO_DEVICE_ANALOG && idx == RETRO_DEVICE_INDEX_ANALOG_BUTTON && gas)
    {
        unsigned from = 0, to = 0;
        if (sscanf(gas, "%u:%u", &from, &to) == 2 && frame_now >= from)
            return id == RETRO_DEVICE_ID_JOYPAD_R2 && frame_now < to ? 0x7fff : 0;
    }
    if (port == 0 && dev == RETRO_DEVICE_ANALOG && idx == RETRO_DEVICE_INDEX_ANALOG_LEFT && id == RETRO_DEVICE_ID_ANALOG_X)
        for (const char *k = steer; k && *k; k = strchr(k, ','), k = k ? k + 1 : NULL)
        {
            unsigned from = 0, to = 0;
            int x = 0;
            if (sscanf(k, "%u:%u:%d", &from, &to, &x) == 3 && frame_now >= from && frame_now < to)
                return (int16_t)x;
        }
    /* a racing game's pedal (R2's analog side): pressed now and then, as Start is, to get through its menus */
    if (port == 0 && dev == RETRO_DEVICE_ANALOG && idx == RETRO_DEVICE_INDEX_ANALOG_BUTTON && id == RETRO_DEVICE_ID_JOYPAD_R2)
        return frame_now >= 1800 && frame_now % 240 >= 60 && frame_now % 240 < 72 ? 0x7fff : 0;
    /* FC_BALL, FC_BALL2="<from>:<to>:<x>:<y>,...": a trackball rolled that far each frame */
    if (port == 0 && dev == RETRO_DEVICE_MOUSE && (id == RETRO_DEVICE_ID_MOUSE_X || id == RETRO_DEVICE_ID_MOUSE_Y))
        for (const char *k = getenv(seat ? "FC_BALL2" : "FC_BALL"); k && *k; k = strchr(k, ','), k = k ? k + 1 : NULL)
        {
            unsigned from = 0, to = 0;
            int x = 0, y = 0;
            if (sscanf(k, "%u:%u:%d:%d", &from, &to, &x, &y) == 4 && frame_now >= from && frame_now < to)
                return (int16_t)(id == RETRO_DEVICE_ID_MOUSE_X ? x : y);
        }
    if (port != 0 || dev != RETRO_DEVICE_JOYPAD)
        return 0;
    /* FC_KEYS="<frame>:<button id>,...": a button pressed for 6 frames from each frame (the test menu: L3 14 test,
     * R3 15 service), the coin and Start presses off */
    const char *keys = getenv(seat ? "FC_KEYS2" : "FC_KEYS");
    if (keys)
    {
        int mask = 0;
        for (const char *k = keys; k && *k; k = strchr(k, ','), k = k ? k + 1 : NULL)
        {
            unsigned f = 0, b = 0;
            if (sscanf(k, "%u:%u", &f, &b) == 2 && frame_now >= f && frame_now < f + (getenv("FC_HOLD") ? (unsigned)atoi(getenv("FC_HOLD")) : 6))
                mask |= 1 << b;
        }
        return id == RETRO_DEVICE_ID_JOYPAD_MASK ? (int16_t)mask : (int16_t)((mask >> id) & 1);
    }
    const bool coin = frame_now >= 1200 && frame_now < 1206, start = frame_now >= 1800 && frame_now % 120 < 6;
    if (id == RETRO_DEVICE_ID_JOYPAD_MASK)
        return (int16_t)((coin ? 1 << RETRO_DEVICE_ID_JOYPAD_SELECT : 0) | (start ? 1 << RETRO_DEVICE_ID_JOYPAD_START : 0));
    return (id == RETRO_DEVICE_ID_JOYPAD_SELECT && coin) || (id == RETRO_DEVICE_ID_JOYPAD_START && start);
}
static int16_t state(unsigned port, unsigned dev, unsigned idx, unsigned id) { return state_of(0, port, dev, idx, id); }
static int16_t state_seat2(unsigned port, unsigned dev, unsigned idx, unsigned id)
{
    return state_of(1, port, dev, idx, id);
}

static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

int main(int argc, char **argv)
{
    if (argc < 3)
    {
        printf("usage: %s <game.zip> <system folder> [frames] [picture every N frames]\n", argv[0]);
        return 2;
    }
    setvbuf(stdout, NULL, _IOLBF, 0);
    const char *game = argv[1];
    sysdir = argv[2];
    const unsigned total = argc > 3 ? (unsigned)atoi(argv[3]) : 1800, every = argc > 4 ? (unsigned)atoi(argv[4]) : 600;
    quiet_log = getenv("FLYCAST_VERBOSE") == NULL;

    struct retro_system_info si;
    fc_retro_get_system_info(&si);
    printf("core %s %s, need_fullpath %d, exts %s\n", si.library_name, si.library_version, si.need_fullpath,
           si.valid_extensions);
    fc_retro_set_environment(env);
    fc_retro_set_video_refresh(video);
    fc_retro_set_audio_sample(sample);
    fc_retro_set_audio_sample_batch(batch);
    fc_retro_set_input_poll(poll);
    fc_retro_set_input_state(state);
    fc_retro_init();
    if (getenv("FC_WHEEL"))
        flycast_haptic_callback(haptic);
    linked = getenv("FC_LINK") ? atoi(getenv("FC_LINK")) >= 2 ? 2 : 1 : 0;
    const int multiboard = linked ? linked == 2 ? 1 : 3 : getenv("FC_MULTIBOARD") ? atoi(getenv("FC_MULTIBOARD")) >= 3 ? 3 : 1 : 0; /* slaves */
    if (multiboard)
        flycast_multiboard_setup(linked == 2 ? NULL : shared_memory, 0, linked ? 1 : multiboard);
    if (linked)
        flycast_link_setup(link_memory, 0);
    struct retro_game_info gi = {game, NULL, 0, NULL};
    if (!fc_retro_load_game(&gi))
    {
        printf("FAIL: load\n");
        return 1;
    }
    if (!hw.context_reset || !vk_start())
    {
        printf("FAIL: no Vulkan renderer\n");
        return 1;
    }
    for (int i = 0; i < multiboard; ++i)
        if (!slave_start(i, multiboard, game))
            return 1;
    slaves_running = multiboard;
    if (multiboard && !getenv("FC_NOIDLE")) /* (FC_NOIDLE=1: each board served in its own turn only) */
    {
        flycast_multiboard_idle(idle);
        fc2_flycast_multiboard_idle(idle);
        fc3_flycast_multiboard_idle(idle);
        fc4_flycast_multiboard_idle(idle);
    }
    fc_retro_set_controller_port_device(0, RETRO_DEVICE_JOYPAD);
    struct retro_system_av_info av;
    fc_retro_get_system_av_info(&av);
    printf("av: %ux%u (max %ux%u, aspect %.3f) %.3f fps %.0f Hz\n", av.geometry.base_width, av.geometry.base_height,
           av.geometry.max_width, av.geometry.max_height, av.geometry.aspect_ratio, av.timing.fps,
           av.timing.sample_rate);

    const double start = now();
    bool picture = false;
    for (frame_now = 1; frame_now <= total; ++frame_now)
    {
        /* FC_RESET=<frame>: Reset, as the app does it: player 2's seat after player 1's */
        if (getenv("FC_RESET") && frame_now == (unsigned)atoi(getenv("FC_RESET")))
        {
            printf("frame %u: reset\n", frame_now);
            if (multiboard)
                flycast_multiboard_stop();
            if (linked)
            {
                if (linked == 1)
                    fc3_flycast_multiboard_stop();
                flycast_link_stop();
            }
            fc_retro_reset();
            if (linked)
                (linked == 2 ? fc2_retro_reset : fc3_retro_reset)();
        }
        const bool booting = flycast_booting();
        fc_retro_run();
        if (booting && !flycast_booting())
            printf("GD-ROM: the game had started after %u frames, %.1f s in\n", frame_now, now() - start);
        for (int i = 0; i < multiboard; ++i)
            slave_core[i].run();
        if (frame_now % every == 0 || frame_now == total)
        {
            char path[64];
            snprintf(path, sizeof(path), "frame-%05u.ppm", frame_now);
            printf("frame %u, %.1f s in, %.0f fps%s", frame_now, now() - start, frame_now / (now() - start),
                   multiboard ? "" : "\n");
            if (multiboard)
                printf(", boards' status %04x\n", shared_block ? *(volatile uint16_t *)shared_block : 0);
            picture = write_picture(path) || picture;
            for (int i = 0; i < multiboard; ++i)
            {
                snprintf(path, sizeof(path), "slave%d-%05u.ppm", i + 1, frame_now);
                picture = write_picture_of(&slave_shown[i], path) || picture;
            }
            /* two linked seats' screens side by side, as the app shows them */
            const Shown *const seat1 = linked == 2 ? &shown : &slave_shown[0];
            const Shown *const seat2 = linked == 2 ? &slave_shown[0] : &slave_shown[2];
            if (linked && seat1->whole.image_view && seat2->whole.image_view)
            {
                const struct retro_vulkan_image screens[3] = {seat1->whole, seat2->whole, seat1->whole};
                const struct retro_vulkan_image *two =
                    wall_draw(&hw_interface, screens, (int)fw, (int)fh, WALL_TWO, 1920, 1080);
                if (two)
                {
                    const Shown both = {.image = two->create_info.image,
                                        .layout = two->image_layout,
                                        .format = two->create_info.format};
                    const unsigned w = fw, h = fh;
                    snprintf(path, sizeof(path), "two-%05u.ppm", frame_now);
                    fw = 1920, fh = 1080;
                    write_picture_of(&both, path);
                    fw = w, fh = h;
                }
            }
            /* a deluxe cabinet's three screens in one picture, each view of the app's (wall<view>-<n>.ppm) */
            for (int view = 0; multiboard == 3 && !linked && view < WALL_VIEWS; ++view)
            {
                struct retro_vulkan_image screens[3];
                bool ready = true;
                for (int i = 0; i < 3; ++i)
                {
                    screens[i] = slave_shown[i].whole;
                    ready = ready && screens[i].image_view;
                }
                const struct retro_vulkan_image *wall =
                    ready ? wall_draw(&hw_interface, screens, (int)fw, (int)fh, view, 1920, 1080) : NULL;
                if (!wall)
                    break;
                const Shown all = {.image = wall->create_info.image,
                                   .layout = wall->image_layout,
                                   .format = wall->create_info.format};
                const unsigned w = fw, h = fh;
                snprintf(path, sizeof(path), "wall%d-%05u.ppm", view, frame_now);
                fw = 1920, fh = 1080;
                write_picture_of(&all, path);
                fw = w, fh = h;
            }
        }
    }
    const double took = now() - start;
    printf("frames %u (%u drawn by the GPU, %u repeated) in %.1f s: %.0f fps, last %ux%u, audio %zu (%.0f per "
           "frame)\n",
           frames, hw_frames, dupes, took, total / took, fw, fh, samples, samples / (double)total);

    size_t ss = fc_retro_serialize_size();
    void *st = malloc(ss);
    /* (a game on linked boards has no states in the app: one board stopped alone may wait for another for ever) */
    bool ok = multiboard || (ss && fc_retro_serialize(st, ss) && fc_retro_unserialize(st, ss));
    printf("state %zu bytes: %s\n", ss, multiboard ? "not for linked boards" : ok ? "saved and restored" : "FAIL");
    for (unsigned i = 0; i < 10; ++i)
    {
        fc_retro_run();
        for (int j = 0; j < multiboard; ++j)
            slave_core[j].run();
    }
    printf("save RAM %zu bytes\n", fc_retro_get_memory_size(RETRO_MEMORY_SAVE_RAM));
    wall_close();
    if (multiboard)
    {
        if (linked)
        {
            flycast_link_stop();
            if (linked == 1)
                fc3_flycast_multiboard_stop();
        }
        flycast_multiboard_stop();
        flycast_multiboard_idle(NULL);
        fc2_flycast_multiboard_idle(NULL);
        fc3_flycast_multiboard_idle(NULL);
        fc4_flycast_multiboard_idle(NULL);
    }
    /* the last made first: each copy's fault handler passes on to the one made before it */
    for (int i = multiboard - 1; i >= 0; --i)
    {
        slave_core[i].unload_game();
        if (slave_hw[i].context_destroy)
            slave_hw[i].context_destroy();
        slave_core[i].deinit();
    }
    fc_retro_unload_game();
    fc_retro_deinit();
    /* (with Vblank Pacing a frame the game didn't draw is repeated: a 30 fps game draws half of them, a loading
     * screen fewer) */
    const bool pass = frames >= total && hw_frames > total / 10 && samples > total * 500 && ok && picture;
    printf("%s\n", pass ? "PASS" : "FAIL");
    return pass ? 0 : 1;
}
