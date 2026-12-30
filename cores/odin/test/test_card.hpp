/*
 * OdinStation - a Vulkan card of the test's own for the core's tests, without a window (included after
 * odin_libretro.cpp, by odin_scale_test.cpp and odin_link_test.cpp).
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once
#include <dlfcn.h>

namespace {

retro_hw_render_interface_vulkan iface{};

/* The host: a Vulkan instance of its own, no window */
void make_card(retro_vulkan_set_image_t set_image)
{
	void *const lib = dlopen("libvulkan.so.1", RTLD_NOW);
	const auto proc = lib ? reinterpret_cast<PFN_vkGetInstanceProcAddr>(dlsym(lib, "vkGetInstanceProcAddr")) : nullptr;
	if (!proc) {
		std::puts("no Vulkan on this PC (apt install mesa-vulkan-drivers)");
		std::exit(77);
	}
	VkApplicationInfo app{};
	app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
	app.apiVersion = VK_API_VERSION_1_3;
	VkInstanceCreateInfo info{};
	info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
	info.pApplicationInfo = &app;
	VkInstance instance = VK_NULL_HANDLE;
	reinterpret_cast<PFN_vkCreateInstance>(proc(nullptr, "vkCreateInstance"))(&info, nullptr, &instance);
	uint32_t count = 1;
	VkPhysicalDevice gpu = VK_NULL_HANDLE;
	if (instance)
		reinterpret_cast<PFN_vkEnumeratePhysicalDevices>(proc(instance, "vkEnumeratePhysicalDevices"))(instance, &count, &gpu);
	retro_vulkan_context context{};
	if (!gpu || !vk_create_device(&context, instance, gpu, VK_NULL_HANDLE, proc, nullptr, 0, nullptr, 0, nullptr)) {
		std::puts("no Vulkan card on this PC that Odin draws on");
		std::exit(77);
	}
	iface.interface_type = RETRO_HW_RENDER_INTERFACE_VULKAN;
	iface.interface_version = RETRO_HW_RENDER_INTERFACE_VULKAN_VERSION;
	iface.instance = instance;
	iface.gpu = context.gpu;
	iface.device = context.device;
	iface.queue = context.queue;
	iface.get_instance_proc_addr = proc;
	iface.get_device_proc_addr = vk_card->fn().vkGetDeviceProcAddr;
	iface.set_image = set_image;
}

struct Pixels {
	unsigned w = 0, h = 0;
	std::vector<uint8_t> rgba;
	const uint8_t *at(unsigned x, unsigned y) const { return &rgba[(size_t{ y } * w + x) * 4]; }
};

/* The window image, as the host would show it */
Pixels read_window()
{
	odin::vk::Image &window = vk_card->window_image();
	Pixels out{ window.w, window.h, std::vector<uint8_t>(size_t{ window.w } * window.h * 4) };
	const VkCommandBuffer cb = vk_card->commands();
	vk_card->barrier(cb, window, odin::vk::COPIED_FROM);
	odin::vk::Buffer &to = vk_card->staging(out.rgba.size());
	VkBufferImageCopy copy{};
	copy.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
	copy.imageExtent = { window.w, window.h, 1 };
	vk_card->fn().vkCmdCopyImageToBuffer(cb, window.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, to.buffer, 1, &copy);
	const uint8_t *const bytes = to.bytes;
	vk_card->barrier(cb, window, odin::vk::SAMPLED);
	vk_card->send_and_wait();
	std::copy_n(bytes, out.rgba.size(), out.rgba.begin());
	return out;
}

} /* namespace */
