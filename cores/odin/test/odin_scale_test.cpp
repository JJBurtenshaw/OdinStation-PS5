/*
 * OdinStation - the internal resolution (cores/odin/odin_libretro.cpp, Look), checked on this PC's Vulkan (Mesa's
 * software GPU will do) without a game: made-up scenes of the four kinds of boards at 1x to 4x, and blank boards run
 * through retro_run while the option changes.
 *
 * The core's file is taken in whole, so that its own classes are what is tested; built with -fno-access-control
 * (tools/test-odin.sh). An argument: a folder for the pictures as PPM files.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "../odin_libretro.cpp"

#include <dlfcn.h>

namespace {

std::string option_scale = "1", option_flat = "raw";
bool options_changed;
retro_hw_render_interface_vulkan iface{};
retro_vulkan_image given{};
bool have_image;
unsigned given_w, given_h, seen_w, seen_h, hw_frames, cpu_frames;
int failures;
std::string pictures_to;

#define CHECK(what, ...)                                                                                               \
	do {                                                                                                           \
		if (!(what)) {                                                                                         \
			failures++;                                                                                    \
			std::printf("FAIL line %d: ", __LINE__);                                                       \
			std::printf(__VA_ARGS__);                                                                      \
			std::printf("\n");                                                                             \
		}                                                                                                      \
	} while (0)

void log_to_stderr(enum retro_log_level, const char *format, ...)
{
	va_list args;
	va_start(args, format);
	std::vfprintf(stderr, format, args);
	va_end(args);
}

bool environment(unsigned command, void *data)
{
	switch (command) {
	case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
		static_cast<retro_log_callback *>(data)->log = log_to_stderr;
		return true;
	case RETRO_ENVIRONMENT_GET_VARIABLE: {
		auto *const v = static_cast<retro_variable *>(data);
		v->value = !std::strcmp(v->key, "odin_internal_resolution") ? option_scale.c_str()
		           : !std::strcmp(v->key, "odin_flat_2d")           ? option_flat.c_str()
		                                                            : nullptr;
		return v->value != nullptr;
	}
	case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:
		*static_cast<bool *>(data) = options_changed;
		options_changed = false;
		return true;
	case RETRO_ENVIRONMENT_GET_HW_RENDER_INTERFACE:
		*static_cast<const retro_hw_render_interface_vulkan **>(data) = &iface;
		return true;
	default:
		return false;
	}
}

void set_image(void *, const retro_vulkan_image *image, uint32_t, const VkSemaphore *, uint32_t)
{
	have_image = image != nullptr;
	if (image)
		given = *image;
	given_w = image ? vk_card->window_image().w : 0;
	given_h = image ? vk_card->window_image().h : 0;
}

void video(const void *data, unsigned w, unsigned h, size_t)
{
	seen_w = w;
	seen_h = h;
	if (data == RETRO_HW_FRAME_BUFFER_VALID) {
		hw_frames++;
		CHECK(have_image, "a frame on the card without its image");
	} else if (data) {
		cpu_frames++;
	}
}

/* The host: a Vulkan instance of its own, no window */
void make_card()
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

void write_ppm(const Pixels &p, const std::string &name)
{
	if (pictures_to.empty())
		return;
	if (FILE *f = std::fopen((pictures_to + "/" + name + ".ppm").c_str(), "wb")) {
		std::fprintf(f, "P6\n%u %u\n255\n", p.w, p.h);
		for (size_t i = 0; i < p.rgba.size(); i += 4)
			std::fwrite(&p.rgba[i], 1, 3, f);
		std::fclose(f);
	}
}

/* The picture back at 640 x 480, each pixel the mean of those over it */
Pixels shrunk(const Pixels &p)
{
	const unsigned s = p.w / odin::SCREEN_WIDTH;
	Pixels out{ odin::SCREEN_WIDTH, odin::SCREEN_HEIGHT,
		    std::vector<uint8_t>(size_t{ odin::SCREEN_WIDTH } * odin::SCREEN_HEIGHT * 4) };
	for (unsigned y = 0; y < out.h; y++)
		for (unsigned x = 0; x < out.w; x++)
			for (unsigned c = 0; c < 4; c++) {
				unsigned sum = 0;
				for (unsigned j = 0; j < s; j++)
					for (unsigned i = 0; i < s; i++)
						sum += p.at(x * s + i, y * s + j)[c];
				out.rgba[(size_t{ y } * out.w + x) * 4 + c] = static_cast<uint8_t>(sum / (s * s));
			}
	return out;
}

/* The same picture but finer: near the one at 1x once shrunk, some of it lit, and with steps finer than a board pixel
 * where it has slanted edges */
void compare(const std::string &name, unsigned scale, const Pixels &fine, const Pixels &one, bool finer = true)
{
	CHECK(fine.w == odin::SCREEN_WIDTH * scale && fine.h == odin::SCREEN_HEIGHT * scale, "%s: %u x %u at %ux", name.c_str(),
	      fine.w, fine.h, scale);
	write_ppm(fine, name + "-" + std::to_string(scale) + "x");
	const Pixels small = shrunk(fine);
	double off = 0;
	size_t lit = 0, inner = 0;
	for (size_t i = 0; i < small.rgba.size(); i++)
		if (i % 4 != 3) {
			off += std::abs(int{ small.rgba[i] } - int{ one.rgba[i] });
			lit += small.rgba[i] > 16;
		}
	off /= static_cast<double>(small.rgba.size() / 4 * 3);
	for (unsigned y = 0; y < fine.h; y++)
		for (unsigned x = 0; x + 1 < fine.w; x++)
			if ((x + 1) % scale && std::memcmp(fine.at(x, y), fine.at(x + 1, y), 3))
				inner++;
	CHECK(lit > 10000, "%s at %ux: almost black (%zu)", name.c_str(), scale, lit);
	CHECK(off < 4.0, "%s at %ux: %.2f levels away from 1x", name.c_str(), scale, off);
	CHECK(!finer || scale == 1 || inner > 200, "%s at %ux: no detail finer than the board's (%zu)", name.c_str(), scale, inner);
	std::printf("ok   %s %ux: %u x %u, %.2f levels from 1x, %zu steps inside a board pixel\n", name.c_str(), scale, fine.w,
	            fine.h, off, inner);
}

/* The palette of the made-up textures: the texel's own bits as a colour */
std::vector<uint16_t> bright_palette(size_t words)
{
	std::vector<uint16_t> palette(words);
	for (size_t i = 0; i < words; i++)
		palette[i] = static_cast<uint16_t>((i & 0x80 ? 0x7C00 : 0x1000) | (i & 0x40 ? 0x3E0 : 0x80) | ((i & 0x1F) ^ 0x0F));
	return palette;
}

/* A slanted quad of the Gaelco 3D: a texel a board pixel */
odin::Gaelco3dScene gaelco_scene()
{
	odin::Gaelco3dScene scene;
	auto roms = std::make_shared<odin::Gaelco3dRoms>();
	roms->texture.resize(size_t{ 4096 } * 4096);
	for (size_t y = 0; y < 4096; y++)
		for (size_t x = 0; x < 4096; x++)
			roms->texture[y * 4096 + x] = static_cast<uint8_t>(((x / 24 + y / 24) % 2 ? 0xC0 : 0x40) | (y / 24 & 0x1F));
	roms->mask.resize(size_t{ 4096 } * 1024);
	roms->texture_end = static_cast<uint32_t>(roms->texture.size());
	scene.roms = roms;
	scene.palette = bright_palette(0x8000);
	const float at[6][2] = { { 60, 40 }, { 500, 90 }, { 90, 400 }, { 500, 90 }, { 530, 380 }, { 90, 400 } };
	for (const auto &p : at) {
		odin::Gaelco3dVertex v{};
		v.x = p[0];
		v.y = p[1];
		v.k[1] = v.k[8] = 0;
		v.k[2] = 0;
		v.k[1] = 1.0f; /* u by x */
		v.k[8] = 1.0f; /* v by y */
		v.k[6] = 1.0f; /* the divisor */
		scene.vertices.push_back(v);
	}
	scene.runs.push_back({ 0, 6, false, true });
	return scene;
}

odin::D3plusScene rollext_scene()
{
	odin::D3plusScene scene;
	auto sheet = std::make_shared<std::vector<uint8_t>>(size_t{ odin::D3plusScene::SHEET_W } * odin::D3plusScene::SHEET_H);
	for (size_t y = 0; y < 512; y++)
		for (size_t x = 0; x < odin::D3plusScene::SHEET_W; x++)
			(*sheet)[y * odin::D3plusScene::SHEET_W + x] =
			    static_cast<uint8_t>(((x % 2048 / 24 + y / 12) % 2 ? 0xC0 : 0x40) | (y / 12 & 0x1F));
	scene.sheet = sheet;
	scene.table = std::make_shared<std::vector<uint8_t>>(size_t{ 256 } * 2048);
	scene.palettes.push_back(std::make_shared<std::vector<uint16_t>>(bright_palette(32768)));
	const float at[6][2] = { { -200, 150 }, { 180, 120 }, { -170, -140 }, { 180, 120 }, { 210, -160 }, { -170, -140 } };
	for (const auto &p : at) {
		odin::D3plusVertex v{};
		v.x = p[0];
		v.y = p[1];
		v.q[2] = 1.0f;
		v.depth = 100.0f;
		v.u[0] = 1.0f;
		v.u[2] = 256.0f;
		v.v[1] = -1.0f;
		v.v[2] = 192.0f;
		v.mode = 7u << 20;
		v.rect[0] = -256;
		v.rect[1] = 255;
		v.rect[2] = -192;
		v.rect[3] = 191;
		scene.vertices.push_back(v);
	}
	scene.runs.push_back({ 0, 6, false, true });
	return scene;
}

odin::PmxScene pmx_scene()
{
	odin::PmxScene scene;
	scene.rendered = true;
	const auto add = [&](std::initializer_list<std::array<float, 2>> at, uint32_t colour, float w) {
		odin::PmxDraw d{};
		d.first = static_cast<uint32_t>(scene.vertices.size());
		d.count = static_cast<uint32_t>(at.size());
		d.compare = 7;
		d.src = 1;
		d.shading = 1;
		d.fog = 2;
		d.write_z = d.smooth = true;
		scene.draws.push_back(d);
		for (const auto &p : at)
			scene.vertices.push_back({ p[0], p[1], w, 0, 0, colour, 0 });
	};
	add({ { 70, 50 }, { 580, 130 }, { 120, 430 } }, 0xFF2080F0, 0.5f);
	add({ { 300, 200 }, { 620, 260 }, { 380, 460 } }, 0xFFE0C040, 0.8f);
	return scene;
}

template <class Draw> void check_scene(const std::string &name, Draw draw)
{
	SceneScreen screen;
	screen.attach(vk_graphics.get());
	look = Look{};
	screen.show(false); /* before any scene: black, and no crash */
	vk_hand_over();
	Pixels one;
	for (const unsigned scale : { 1u, 2u, 3u, 4u, 2u, 1u }) {
		look.scale = scale;
		gpu_clock.begin();
		screen.size();
		draw(*screen.drawing);
		screen.show(false);
		CHECK(vk_hand_over(), "%s: not handed over", name.c_str());
		CHECK(given_w == odin::SCREEN_WIDTH * scale, "%s: an image %u wide at %ux", name.c_str(), given_w, scale);
		const Pixels p = read_window();
		if (one.rgba.empty())
			one = p;
		compare(name, scale, p, one);
	}
	/* The picture kept at the old size until the next scene */
	look.scale = 3;
	screen.show(false);
	vk_hand_over();
	CHECK(vk_card->window_image().w == odin::SCREEN_WIDTH, "%s: the kept picture changed size", name.c_str());
}

/* ---- the boards, with blank ROMs ---- */

void start(std::unique_ptr<Board> board, Game &&game)
{
	auto r = std::make_unique<Running>();
	r->game = std::move(game);
	r->board = std::move(board);
	r->frame.assign(size_t{ r->board->width } * r->board->height, 0);
	const bool gpu = r->board->draws_on_gpu();
	running = std::move(r);
	have_image = false;
	hw_frames = cpu_frames = 0;
	if (gpu)
		vk_context_reset();
}

void set_scale(unsigned scale, const char *flat = "raw")
{
	option_scale = std::to_string(scale);
	option_flat = flat;
	options_changed = true;
}

void run(unsigned frames)
{
	while (frames--)
		retro_run();
}

void end()
{
	/* as retro_unload_game, the card kept for the next board */
	if (vk_card)
		running->board->attach_renderer(nullptr);
	running.reset();
	gpu_clock.stop();
	vk_graphics = std::make_unique<LibretroGraphics>(*vk_card);
}

/* A boot ROM that waits for ever: bra to itself, nop */
std::vector<uint8_t> idle_sh4(size_t size)
{
	std::vector<uint8_t> rom(size);
	for (size_t i = 0; i + 4 <= size; i += 4) {
		rom[i] = 0xFE;
		rom[i + 1] = 0xAF;
		rom[i + 2] = 0x09;
	}
	return rom;
}

/* The Hikaru's own display list, made up: a slanted triangle, and a flat piece of the HUD off the pixels' grid */
void hikaru_list(odin::Antarctic::List &list)
{
	odin_display_list_t &l = list.view;
	list.verts.resize(16);
	list.indices.resize(32);
	l.verts.all = list.verts.data();
	l.indices.all = list.indices.data();
	odin_viewport_t &vp = l.vp_list[l.num_vps++];
	vp = {};
	vp.clip.r = 640;
	vp.clip.t = 480;
	vp.clip.n = 1;
	vp.clip.f = vp.clip.f2 = 500;
	vp.offset.x = 320;
	vp.offset.y = 240;
	vp.depth.func = 0;
	std::memcpy(l.mv_list[l.num_mvs++].mtx, odin::Drawing::IDENTITY.mtx, sizeof(odin_modelview_t));
	l.mat_list[l.num_mats++] = {};
	l.tex_list[l.num_texs++] = {};
	l.ls_list[l.num_lss++] = {};
	const auto add = [&](std::initializer_list<std::array<float, 3>> at, uint8_t r, uint8_t g, uint8_t b) {
		odin_mesh_t &m = l.mesh_list[0][ODIN_POLYTYPE_OPAQUE][l.num_meshes[0][ODIN_POLYTYPE_OPAQUE]++];
		m = {};
		m.first_index = l.indices.num;
		m.num_tris = static_cast<uint32_t>(at.size() / 3 * 2);
		m.num_instances = 1;
		m.poly_alpha = 1.0f;
		m.num = l.total_meshes++;
		m.polytype = ODIN_POLYTYPE_OPAQUE;
		for (const auto &p : at) {
			odin_vertex_body_t &v = l.verts.all[l.verts.num];
			v = {};
			std::copy(p.begin(), p.end(), v.position);
			v.diffuse[0] = v.color1[0] = r;
			v.diffuse[1] = v.color1[1] = g;
			v.diffuse[2] = v.color1[2] = b;
			v.alpha = 255;
			v.normal[2] = 1;
			v.ambient[0] = v.ambient[1] = v.ambient[2] = 1;
			l.verts.num++;
		}
		/* both ways round: whichever the view shows */
		const uint32_t first = l.verts.num - static_cast<uint32_t>(at.size());
		for (uint32_t i = 0; i < at.size(); i++)
			l.indices.all[l.indices.num++] = first + i;
		for (uint32_t i = 0; i < at.size(); i++)
			l.indices.all[l.indices.num++] = first + i / 3 * 3 + 2 - i % 3;
	};
	/* 500 pixels a unit at depth 1: a depth of 10 is 50 pixels */
	add({ { -5, 4, -10 }, { 5.5f, 2, -12 }, { -4, -4, -10 } }, 240, 128, 32);
	add({ { 0.013f, -1.027f, -5 }, { 2.017f, -1.027f, -5 }, { 0.013f, -2.031f, -5 }, { 2.017f, -1.027f, -5 },
	      { 2.017f, -2.031f, -5 }, { 0.013f, -2.031f, -5 } }, 64, 192, 240);
}

void check_hikaru()
{
	Game game;
	game.name = "blank";
	game.machine = "hikaru";
	game.io_board = "837-13551";
	game.sections.emplace_back("bootrom", idle_sh4(2 * 1024 * 1024));
	game.sections.emplace_back("mie", std::vector<uint8_t>(odin::Mie::ROM_SIZE));
	std::unique_ptr<Hikaru> made = Hikaru::make(game, false);
	CHECK(made != nullptr, "no blank Hikaru");
	if (!made)
		return;
	set_scale(1);
	read_look();
	auto board = std::make_unique<HikaruBoard>(std::move(made), game, "");
	HikaruBoard &hikaru = *board;
	start(std::move(board), std::move(game));
	CHECK(hikaru.renderer != nullptr, "no renderer");

	/* The renderer alone, the way run_frame drives it, with the made-up list */
	Pixels one, raw;
	const auto frame = [&](unsigned scale, odin::DisplayUpscaleMode flat, bool list) {
		hikaru.renderer->set_upscale_mode(flat);
		hikaru.renderer->set_scale(scale);
		hikaru.renderer->begin_frame();
		if (list) {
			hikaru_list(*hikaru.board->gpu().antarctic().m_list);
			hikaru.renderer->launch();
		}
		hikaru.renderer->take_frame(1, odin::Renderer::WIDTH * scale, odin::Renderer::HEIGHT * scale);
		gpu_clock.begin();
		hikaru.renderer->draw_frame();
		vk_send_frame();
		vk_set_image();
		hikaru.renderer->frame_shown();
	};
	for (const unsigned scale : { 1u, 2u, 3u, 4u }) {
		for (unsigned i = 0; i < 4; i++)
			frame(scale, odin::DisplayUpscaleMode::RAW, true);
		const Pixels p = read_window();
		if (one.rgba.empty())
			one = p;
		compare("hikaru", scale, p, one);
		if (scale == 1)
			continue;
		raw = p;
		for (const auto &[mode, name] : { std::pair{ odin::DisplayUpscaleMode::SNAP, "hikaru-aligned" },
		                                  std::pair{ odin::DisplayUpscaleMode::NATIVE, "hikaru-original" } }) {
			for (unsigned i = 0; i < 4; i++)
				frame(scale, mode, true);
			compare(name, scale, read_window(), one);
		}
	}
	/* A frame without a new list after a change: the kept pictures carried over, not black */
	for (const unsigned scale : { 1u, 4u, 2u }) {
		frame(scale, odin::DisplayUpscaleMode::RAW, false);
		compare("hikaru-kept", scale, read_window(), one, false);
	}

	/* The board itself, while the option changes, and a state at one resolution loaded at another */
	run(3);
	const std::string state = (std::filesystem::temp_directory_path() / "odin-scale-test.state").string();
	for (const unsigned scale : { 2u, 3u, 4u, 1u, 4u }) {
		set_scale(scale, scale == 3 ? "native" : scale == 2 ? "snap" : "raw");
		CHECK(hikaru.save_state(state), "the state wasn't saved");
		run(4);
		CHECK(seen_w == 640 * scale && seen_h == 480 * scale && given_w == seen_w && given_h == seen_h,
		      "hikaru: %u x %u at %ux", seen_w, seen_h, scale);
		CHECK(hikaru.load_state(state), "the state wasn't loaded");
		run(3);
		std::printf("ok   hikaru board %ux: %u x %u\n", scale, seen_w, seen_h);
	}
	std::filesystem::remove(state);
	CHECK(hw_frames > 20, "hikaru: %u frames on the card", hw_frames);
	CHECK(retro_odinstation_lines() == 480, "the Hikaru's lines");
	end();
}

/* ROMs of zeros, which the CPUs run through */
Game blank_gaelco3d()
{
	Game game;
	game.name = "blank";
	game.machine = "gaelco3d";
	for (const char *const section : { "program0", "program1", "program2", "program3", "tms", "adsp", "boot" })
		game.sections.emplace_back(section, std::vector<uint8_t>(0x200000));
	return game;
}

template <class Make> void check_cpu_board(const char *name, Make make, int lines)
{
	/* Started at 1x: no card asked for, and none used when the option changes */
	set_scale(1);
	read_look();
	start(make(), Game{});
	CHECK(!running->board->draws_on_gpu(), "%s: the card asked for at 1x", name);
	run(3);
	set_scale(4);
	run(3);
	CHECK(hw_frames == 0 && cpu_frames == 6 && seen_h == static_cast<unsigned>(lines), "%s started at 1x: %u, %u, %u lines", name,
	      hw_frames, cpu_frames, seen_h);
	end();

	/* Started above it: each resolution, down to 1x (the CPU's picture) and up again */
	set_scale(2);
	read_look();
	start(make(), Game{});
	CHECK(running->board->draws_on_gpu(), "%s: no card asked for at 2x", name);
	for (const unsigned scale : { 2u, 3u, 4u, 1u, 4u, 2u }) {
		set_scale(scale, scale == 3 ? "native" : "raw");
		hw_frames = cpu_frames = 0;
		run(4);
		if (scale == 1)
			CHECK(cpu_frames == 4 && !have_image && seen_h == static_cast<unsigned>(lines), "%s at 1x: %u, %u lines", name,
			      cpu_frames, seen_h);
		else
			CHECK(hw_frames == 4 && seen_h == given_h && (seen_h == 480 * scale || seen_h == 480), "%s at %ux: %u, %u lines",
			      name, scale, hw_frames, seen_h);
		CHECK(retro_odinstation_lines() == lines, "%s: %d lines", name, retro_odinstation_lines());
		std::printf("ok   %s board %ux: %u x %u\n", name, scale, seen_w, seen_h);
	}
	end();
}

} // namespace

/* ATV Track's platform at full: half of what another game's sends to the pad */
void check_rumble()
{
	static uint16_t strong;
	const auto felt = [](const char *set) {
		Game game;
		game.name = set;
		odin::GameOutput output{};
		output.output = 19;
		output.role = odin::GameOutput::Role::RUMBLE;
		game.outputs.push_back(output);
		Rumble rumble;
		rumble.start(game);
		const std::array<uint8_t, 3> outputs{ 0, 0, 0x20 };
		std::array<uint8_t, 20> levels{};
		levels[18] = 255;
		strong = 0;
		rumble.frame({ outputs, levels, std::nullopt, std::nullopt, {} }, 32768);
		return strong;
	};
	rumble_if.set_rumble_state = [](unsigned port, enum retro_rumble_effect effect, uint16_t strength) {
		if (port == 0 && effect == RETRO_RUMBLE_STRONG)
			strong = strength;
		return true;
	};
	const unsigned other = felt("smashdrv"), atv = felt("atvtrack");
	CHECK(other == 0xC000 && atv == 0x6000, "the vibration: %X, ATV Track's %X", other, atv);
	rumble_if = {};
}

int main(int argc, char **argv)
{
	setvbuf(stdout, nullptr, _IOLBF, 0);
	if (argc > 1)
		pictures_to = argv[1];
	retro_set_environment(environment);
	retro_set_video_refresh(video);
	retro_set_audio_sample_batch([](const int16_t *, size_t frames) { return frames; });
	retro_set_input_poll([] {});
	retro_set_input_state([](unsigned, unsigned, unsigned, unsigned) -> int16_t { return 0; });
	check_rumble();
	make_card();
	vk_context_reset();
	CHECK(gpu_clock.pool != VK_NULL_HANDLE, "no clock on the card");

	const odin::Gaelco3dScene gaelco = gaelco_scene();
	check_scene("gaelco3d", [&](odin::Drawing &d) { d.draw_gaelco3d(gaelco); });
	const odin::D3plusScene rollext = rollext_scene();
	check_scene("rollext", [&](odin::Drawing &d) { d.draw_d3plus(rollext); });
	const odin::PmxScene pmx = pmx_scene();
	check_scene("powervr", [&](odin::Drawing &d) { d.draw_pmx(pmx, 1); });
	CHECK(gpu_clock.frames > 5 && gpu_clock.total_ms > 0, "the GPU's times: %u, %.2f ms", gpu_clock.frames, gpu_clock.total_ms);

	check_hikaru();
	check_cpu_board("gaelco3d", [] { return std::make_unique<Gaelco3dBoard>(blank_gaelco3d(), ""); }, Gaelco3d::HEIGHT);
	check_cpu_board("rollext", [] { return std::make_unique<RollextBoard>(Game{}, ""); }, Rollext::HEIGHT);

	vk_context_destroy();
	std::printf(failures ? "%d checks FAILED\n" : "all resolution checks passed\n", failures);
	return failures ? 1 : 0;
}
