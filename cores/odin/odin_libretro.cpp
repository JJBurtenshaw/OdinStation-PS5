/*
 * OdinStation - Odin's Gaelco 3D board (Radikal Bikers, Speed Up, Surf Planet, Football Power) and Gaelco's C82 board
 * (Rolling Extreme) as a libretro core, so
 * the Station host (src/core/host.c) runs it as it runs every other app's emulator. tools/build-odin.sh builds it
 * with Odin's machine code into one archive and renames the retro_* functions odin_retro_*.
 *
 * Odin is by Reda Cherif-Touil (https://github.com/Tovarichtch/Odin, GPL-3.0-or-later), in third_party/odin. This
 * file only calls its board (machine/boards/gaelco3d), its game list (odin-games.json) and its ROM loader; the
 * desktop program's host (SDL, its menus, its OpenGL renderer) is left out. The Gaelco boards draw their own picture
 * on the CPU (576 x 432, 512 x 384), as Odin does at 1x. The Hikaru is drawn by Odin's Vulkan renderer on the Station
 * host's GPU, through libretro's Vulkan hardware rendering (vk_create_device, vk_hand_over).
 *
 * The PowerVR board (ATV Track, Smashing Drive, Gaelco Football) is drawn the same way (PmxBoard).
 *
 * The internal resolution (Look, the host's option odin_internal_resolution): the GPU's pictures 1 to 4 times 640 x 480
 * each way. Above 1x the two boards drawn on the CPU go to the GPU too, as in Odin (SceneScreen).
 *
 * Football Power's and Gaelco Football's balls are kicked with the right stick (Odin's BallKick, read_controls).
 * The cabinets shake the DualSense as Odin shakes a gamepad (Rumble). A racing wheel drives the games with a steering
 * wheel or a handlebar, turned by their own motor (Wheel). Linked cabinets share the screen (LinkedBoard).
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <algorithm>
#include <cctype>
#include <atomic>
#include <chrono>
#include <array>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <filesystem>

#include <miniz.h>

#include "libretro.h"

#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include "libretro_vulkan.h"

#include "odin/host/app/ball_kick.hpp"
#include "odin/host/app/games.hpp"
#include "odin/host/app/rom_files.hpp"
#include "odin/host/audio/dac_stage.hpp"
#include "odin/host/app/user_files.hpp"
#include "odin/machine/boards/gaelco3d/gaelco3d.hpp"
#include "odin/machine/boards/hikaru/hikaru.hpp"
#include "odin/machine/boards/hikaru/hikaru_gpu.hpp"
#include "odin/machine/boards/hikaru/hikaru_draw.hpp"
#include "odin/machine/boards/rollext/rollext.hpp"
#include "odin/machine/boards/atvtrack/atvtrack.hpp"
#include "odin/machine/cabinet/drive_board.hpp"
#include "odin/host/renderer/hikaru/renderer_programs.hpp"
#include "odin/host/video/display_options.hpp"
#include "odin/machine/core/state_file.hpp"
#include "odin/host/gfx/host_graphics.hpp"
#include "odin/host/gfx/vk_common.hpp"
#include "odin/host/renderer/hikaru/drawing.hpp"
#include "odin/host/renderer/hikaru/renderer.hpp"
#include "odin/machine/core/worker.hpp"

namespace odin {
std::vector<uint8_t> &state_memory(); /* machine/core/state_file.cpp, as cores/odin/patches/state-in-memory.patch has it */
}

namespace {

using odin::Game;
using odin::GameControl;
using odin::Gaelco3d;
using odin::Rollext;
using odin::Hikaru;
using odin::PortSwitch;
using odin::Role;

retro_environment_t environ_cb;
retro_video_refresh_t video_cb;
retro_audio_sample_batch_t audio_batch_cb;
retro_input_poll_t input_poll_cb;
retro_input_state_t input_state_cb;
retro_log_printf_t log_cb;

void say(enum retro_log_level level, const char *format, ...)
{
	char text[512];
	va_list args;

	va_start(args, format);
	std::vsnprintf(text, sizeof(text), format, args);
	va_end(args);
	if (log_cb)
		log_cb(level, "[odin] %s\n", text);
	else
		std::fprintf(stderr, "[odin] %s\n", text);
	/* an error also goes on screen: the Station host shows the first one as the reason a game didn't start */
	if (level == RETRO_LOG_ERROR && environ_cb) {
		retro_message message{ text, 300 };
		environ_cb(RETRO_ENVIRONMENT_SET_MESSAGE, &message);
	}
}

constexpr unsigned COIN_FRAMES = 6; /* a coin pulse, as Odin's */
constexpr int START_FRAMES = 4; /* a linked cabinet's Start, at the least */

/* How the 3D is drawn, from the host's options (Settings > Display): so many times finer than the board, and how the
 * pieces flat to the screen (the HUD, its text) are drawn then (Odin's upscale_mode) */
struct Look {
	static constexpr unsigned MOST = 4;
	unsigned scale = 1;
	odin::DisplayUpscaleMode flat = odin::DisplayUpscaleMode::RAW;
	bool operator==(const Look &) const = default;
};
Look look;

void read_look()
{
	Look now;
	retro_variable scale{ "odin_internal_resolution", nullptr }, flat{ "odin_flat_2d", nullptr };
	if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &scale) && scale.value)
		now.scale = static_cast<unsigned>(std::clamp(std::atoi(scale.value), 1, static_cast<int>(Look::MOST)));
	if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &flat) && flat.value)
		now.flat = !std::strcmp(flat.value, "native") ? odin::DisplayUpscaleMode::NATIVE
		           : !std::strcmp(flat.value, "snap") ? odin::DisplayUpscaleMode::SNAP
		                                              : odin::DisplayUpscaleMode::RAW;
	if (now == look)
		return;
	look = now;
	say(RETRO_LOG_INFO, "internal resolution %ux, 2D %s", look.scale,
	    look.flat == odin::DisplayUpscaleMode::NATIVE ? "native" : look.flat == odin::DisplayUpscaleMode::SNAP ? "snap" : "raw");
}

struct SceneScreen; /* below, with the card */

struct Running; /* below */

/* A board of Odin's, as the core drives it: the same few calls whichever it is */
struct Board {
	virtual ~Board() = default;
	virtual void reset() = 0;
	virtual void run_frame() = 0;
	virtual const std::vector<uint32_t> &picture() const = 0; /* RGBA bytes, R first */
	virtual const std::vector<int16_t> &sound() const = 0;    /* left, right */
	virtual bool save_state(const std::string &path) = 0;
	virtual bool load_state(const std::string &path) = 0;
	virtual void set_switches(const std::array<uint16_t, 4> &switches) = 0;
	virtual void set_analog(const std::array<uint8_t, 4> &analog) = 0;
	/* A football cabinet's ball (Football Power, Gaelco Football): its sensors as each player's kick leaves them */
	virtual odin::BallKick make_kick() const { return odin::BallKick({ 0x80, 0x80, 0x80 }, 0.0f); }
	virtual void set_balls(const std::array<odin::BallKick::Sensors, 2> &, const std::array<bool, 2> &) {}
	/* The lines of the board's own picture, whatever the internal resolution */
	unsigned lines() const { return height; }
	/* A board drawn on the GPU (Hikaru): its renderer, made on the host's card (context_reset) and gone with it */
	virtual bool draws_on_gpu() const { return false; }
	virtual void attach_renderer(odin::HostGraphics *) {}
	virtual bool drew() const { return false; } /* the last frame went to the card's window image */
	/* The picture of the frame is handed to the host (vk_hand_over), the board's own way: the Hikaru hands its
	 * picture over in run_frame */
	virtual bool handed_over();
	/* What the cabinet shakes with this frame, as Odin's boards give it to its Controls::show (Rumble): its outputs
	 * (JVS order, output n at bit 7 - (n - 1) % 8 of byte (n - 1) / 8) and how hard each drives, the torque asked of
	 * its wheel's motor (-DriveBoard::MOST to MOST, right positive), the pad's own shake the board works out, and
	 * the sound of the vibration device of its optional board. Called once after each frame. */
	struct Feel {
		std::span<const uint8_t> outputs, levels;
		std::optional<int> torque;
		std::optional<odin::Board::PadShake> shake;
		std::span<const int16_t> shaker;
	};
	virtual Feel feel() { return {}; }
	/* The machines behind the board: linked cabinets on a split screen are several, each with a player's controls and
	 * shakes of its own (LinkedBoard) */
	virtual unsigned machines() const { return 1; }
	virtual Board &machine(unsigned) { return *this; }
	double aspect = 4.0 / 3.0;
	unsigned width = 0, height = 0;
	double fps = 60, sample_rate = 44100;
	/* The cabinet's own pins: the coin, SERVICE and TEST */
	PortSwitch coin{}, service{}, test{};
};

/* A board that can be one of several linked cabinets on a split screen (LinkedBoard) */
struct Cabinet : Board {
	/* A link's cable of its own to the next cabinet, in memory. `number`: 1 the first */
	virtual void link_in_memory(unsigned number, odin::LinkStep &step) = 0;
	virtual void join(Cabinet &next) = 0;
	/* What it sent goes on to the next cabinet: with none running */
	virtual void pass_on() = 0;
	virtual uint64_t passed() const = 0; /* words or frames, for the tests and the log */
	/* Its place in the link, in the settings it keeps; false when the game has kept none yet */
	virtual bool take_place(const Game::Link &, unsigned) { return true; }
	virtual void load_kept(const std::string &) {}
	virtual void save_kept(const std::string &) {}
	/* A frame: before and after it on the caller's thread with none running, the frame itself on a thread of its own */
	virtual void before_frame() {}
	virtual void run_machine() = 0;
	virtual void after_frame(unsigned, unsigned) {} /* the window's size */
	/* The scene drawn and put there in the window, on one thread at a time; whether the card can draw it */
	virtual bool on_the_card() const = 0;
	virtual void draw_at(odin::PictureRect place, unsigned window_w, unsigned window_h) = 0;
	/* The picture of a frame is drawn while the next one runs (the Hikaru) */
	virtual bool draws_behind() const { return false; }
	virtual void read_pads(Running &, unsigned) {}
	virtual bool reads_pads() const { return false; }
};

/* Odin's gaelco3d_play.cpp: Radikal Bikers, Speed Up, Surf Planet, Football Power. Its picture is drawn on the CPU */
struct Gaelco3dBoard final : Cabinet {
	Gaelco3dBoard(const Game &game, const std::string &saves);
	~Gaelco3dBoard() override;
	void reset() override { board->reset(); }
	void run_frame() override;
	/* run_frame's two halves: the board's frame (true: the card is to draw it), which any thread may run, and its scene
	 * on the card */
	void run_machine() override;
	void draw_scene();
	bool fine() const { return look.scale > 1 && screen; } /* (the card draws the field) */
	void link_in_memory(unsigned number, odin::LinkStep &) override { cable = &board->set_memory_link(number); }
	void join(Cabinet &next) override { cable->join(*static_cast<Gaelco3dBoard &>(next).cable); }
	void pass_on() override { words += cable->pass_on(); }
	uint64_t passed() const override { return words; }
	bool take_place(const Game::Link &link, unsigned value) override
	{
		return board->set_eeprom_setting(link.seat_byte, link.seat_shift, link.seat_bits, static_cast<uint8_t>(value));
	}
	void load_kept(const std::string &path) override { board->load_kept(path); }
	void save_kept(const std::string &path) override { board->save_kept(path); }
	bool on_the_card() const override { return fine(); }
	void draw_at(odin::PictureRect place, unsigned window_w, unsigned window_h) override;
	odin::GaelcoLink *cable = nullptr;
	uint64_t words = 0;
	/* Above 1x the card draws the fields (Odin's gaelco3d_play.cpp); a game started at 1x asks for no card */
	bool draws_on_gpu() const override { return look.scale > 1; }
	void attach_renderer(odin::HostGraphics *graphics) override;
	bool drew() const override { return on_card; }
	std::unique_ptr<SceneScreen> screen;
	unsigned texture_rows = 0; /* the texture ROMs in rows of 4096 texels, as the card takes them */
	bool on_card = false;      /* the last frame was drawn on the card */
	const std::vector<uint32_t> &picture() const override { return board->picture(); }
	const std::vector<int16_t> &sound() const override { return board->sound(); }
	bool save_state(const std::string &path) override { return board->save_state(path); }
	bool load_state(const std::string &path) override { return board->load_state(path); }
	void set_switches(const std::array<uint16_t, 4> &switches) override { board->set_switches(switches); }
	void set_analog(const std::array<uint8_t, 4> &analog) override { board->set_analog(analog); }
	/* Football Power's ball, as Odin's gaelco3d_play.cpp kicks it (its BALL_LIFT and BALL_SOFT) */
	odin::BallKick make_kick() const override { return odin::BallKick(Gaelco3d::BALL_AT_REST, 120.0f, 21.0f); }
	void set_balls(const std::array<odin::BallKick::Sensors, 2> &sensors, const std::array<bool, 2> &) override
	{
		/* a kick holds the accelerometers at these levels while it lasts (gaelco3d_play.cpp) */
		const auto levels = [](const odin::BallKick::Sensors &s) {
			return std::array<uint8_t, 3>{ static_cast<uint8_t>(0x80 + (s[0] - 0x80) / 2), s[1], s[2] };
		};
		board->set_ball_sensors({ levels(sensors[0]), levels(sensors[1]) });
	}
	Feel feel() override;
	std::unique_ptr<Gaelco3d> board;
	std::string kept; /* the game's EEPROM (its settings, records), as Odin keeps it: <saves>/<set>/kept.bin */
	/* Speed Up's wheel motor (gaelco3d_play.cpp: drive_torque, shake_pad) */
	bool wheel_motor = false;
	std::array<uint8_t, 1> outputs{};
	std::array<uint8_t, 8> levels{};
	std::optional<odin::Board::PadShake> pad;
	unsigned let_go = 0;
	int let_go_hit = 0;
};

/* Odin's rollext_play.cpp: Rolling Extreme. Its D3PLUS-4 is drawn on the CPU; its TMS320C82 runs through Odin's code
 * generation. Its sound goes through the board's analog stages (DacStage), as Odin plays it */
struct RollextBoard final : Cabinet {
	RollextBoard(const Game &game, const std::string &saves);
	~RollextBoard() override;
	/* As the Gaelco 3D's (Odin's rollext_play.cpp) */
	bool draws_on_gpu() const override { return look.scale > 1; }
	void attach_renderer(odin::HostGraphics *graphics) override;
	bool drew() const override { return on_card; }
	std::unique_ptr<SceneScreen> screen;
	bool on_card = false;
	void reset() override { board->reset(); }
	void run_frame() override;
	const std::vector<uint32_t> &picture() const override { return board->picture(); }
	const std::vector<int16_t> &sound() const override { return front; }
	bool save_state(const std::string &path) override { return board->save_state(path); }
	bool load_state(const std::string &path) override { return board->load_state(path); }
	void set_switches(const std::array<uint16_t, 4> &switches) override { board->set_switches(switches); }
	void set_analog(const std::array<uint8_t, 4> &analog) override { board->set_analog({ analog[0], analog[1] }); }
	void run_machine() override;
	void draw_scene();
	bool fine() const { return look.scale > 1 && screen; } /* (the card draws the picture) */
	/* Its link, which Odin leaves unplugged: cores/odin/patches/linked-rollext.patch */
	void link_in_memory(unsigned, odin::LinkStep &step) override { cable = &board->set_memory_link(step); }
	void join(Cabinet &next) override { cable->next = static_cast<RollextBoard &>(next).cable; }
	void pass_on() override { words += cable->pass_on(); }
	uint64_t passed() const override { return words; }
	bool take_place(const Game::Link &link, unsigned value) override
	{
		return board->set_eeprom_setting(link.seat_byte, static_cast<uint8_t>(value));
	}
	void load_kept(const std::string &path) override { board->load_kept(path); }
	void save_kept(const std::string &path) override { board->save_kept(path); }
	bool on_the_card() const override { return fine(); }
	void draw_at(odin::PictureRect place, unsigned window_w, unsigned window_h) override;
	odin::RollextCable *cable = nullptr;
	uint64_t words = 0;
	std::shared_ptr<const odin::D3plusScene> scene; /* of the last frame; null: nothing to draw */
	Feel feel() override;
	std::unique_ptr<Rollext> board;
	std::string kept; /* the game's EEPROM (its settings), as Odin keeps it: <saves>/<set>/kept.bin */
	/* its handlebar's motor (rollext_play.cpp: drive_torque, shake_pad) */
	bool wheel_motor = false;
	std::array<uint8_t, 1> outputs{};
	std::array<uint8_t, 4> levels{};
	std::optional<odin::Board::PadShake> pad;
	/* left and right through the board's front stages (rollext_play.cpp: 3.3 k, 56 k... about 8 kHz), into the
	 * amplifiers' coupling */
	static constexpr odin::DacStage::Parts FRONT{ 3300, 1e-9, 56e3, 330e-12, 56e3, 680e-12, 56e3, 100e-12 };
	static constexpr double DAC_RATE = static_cast<double>(Rollext::SOUND_CLOCK_HZ) / Rollext::SOUND_DIVIDER;
	static constexpr double COUPLING = 220e-9 * (2200.0 * 2200.0 / (2200.0 + 2200.0) + 60e3);
	odin::DacStage left{ FRONT, DAC_RATE, FRONT.r_iv, COUPLING }, right{ FRONT, DAC_RATE, FRONT.r_iv, COUPLING };
	std::vector<int16_t> front;
};

/* The host's Vulkan (libretro's hardware rendering, src/core/host.c): the core asks for a Vulkan context when a board
 * draws on the GPU, makes its device on the host's card through the negotiation (create_device: Odin's own features
 * and extensions, vk::Context::make_on), and hands the window image of Odin's drawing over each frame (set_image).
 * The device is the host's once made: its screen moves onto it and keeps it after the game. */
std::unique_ptr<odin::vk::Context> vk_card;
const retro_hw_render_interface_vulkan *vk_host;
bool hw_asked;

bool vk_create_device(retro_vulkan_context *context, VkInstance instance, VkPhysicalDevice gpu, VkSurfaceKHR surface,
                      PFN_vkGetInstanceProcAddr get_instance_proc_addr, const char **extensions, unsigned extension_count,
                      const char **, unsigned, const VkPhysicalDeviceFeatures *)
{
	std::string why;
	vk_card = odin::vk::Context::make_on(get_instance_proc_addr, instance, gpu, surface, extensions, extension_count, why);
	if (!vk_card) {
		say(RETRO_LOG_ERROR, "Odin can't draw on this GPU: %s", why.c_str());
		return false;
	}
	context->gpu = vk_card->gpu();
	context->device = vk_card->device();
	context->queue = vk_card->queue();
	context->queue_family_index = vk_card->queue_family();
	context->presentation_queue = vk_card->queue();
	context->presentation_queue_family_index = vk_card->queue_family();
	say(RETRO_LOG_INFO, "Vulkan: %s, Vulkan %u.%u, geometry shaders %s, depth format %d", vk_card->name().c_str(),
	    VK_API_VERSION_MAJOR(vk_card->api_version()), VK_API_VERSION_MINOR(vk_card->api_version()),
	    vk_card->geometry_shaders() ? "yes" : "no", static_cast<int>(vk_card->depth_format()));
	return true;
}

const retro_hw_render_context_negotiation_interface_vulkan vk_negotiation = {
	RETRO_HW_RENDER_CONTEXT_NEGOTIATION_INTERFACE_VULKAN,
	RETRO_HW_RENDER_CONTEXT_NEGOTIATION_INTERFACE_VULKAN_VERSION,
	nullptr,
	vk_create_device,
	nullptr,
};

/* Odin's HostGraphics, the door between its renderer and the card, with only what the renderer uses: its Drawing.
 * The window, the bezel, the menus and the blurs are the Station host's. */
struct LibretroGraphics final : odin::HostGraphics {
	explicit LibretroGraphics(odin::vk::Context &card) : card(card) {}
	odin::vk::Context &card;
	std::string card_name = card.name();
	const std::string &name() const override { return card_name; }
	bool vulkan() const override { return true; }
	const char *api() const override { return "Vulkan"; }
	void take_thread() override {}
	void leave_thread() override {}
	void clear_window(unsigned, unsigned) override {}
	void show_window() override {}
	bool set_waits(bool) override { return false; }
	void read(odin::HostPicture, unsigned, unsigned, uint8_t *) override {}
	odin::HostImage make_image(const SDL_Surface &, bool) override { return {}; }
	void forget_image(odin::HostImage) override {}
	void draw_bezel(odin::HostImage, unsigned, unsigned) override {}
	void draw_blurred_sides(odin::HostPicture, odin::PictureRect, unsigned, unsigned) override {}
	void draw_white_border(odin::PictureRect, unsigned, unsigned, unsigned) override {}
	void blur_background(odin::HostPicture) override {}
	void blur_window(unsigned, unsigned) override {}
	void draw_background(unsigned, unsigned, unsigned, unsigned, float) override {}
	void start_ui() override {}
	void draw_ui(ImDrawData *, unsigned, unsigned, const char *) override {}
	void stop_ui() override {}
	uint64_t ui_image(odin::HostImage) const override { return 0; }
	void ui_blocks(ImDrawList *, bool) const override {}
	void ui_levels(ImDrawList *, bool) const override {}
	std::unique_ptr<odin::Drawing> make_drawing() override { return odin::Drawing::make_vk(card); }
};
std::unique_ptr<LibretroGraphics> vk_graphics;

/* How long the GPU takes to draw a frame, for the log (retro_run): a time written as its commands begin and one as they
 * end, read back once the frame is long done. */
struct GpuClock {
	static constexpr unsigned SLOTS = 4; /* more than the frames on their way (vk::Context::FRAMES) */
	VkQueryPool pool = VK_NULL_HANDLE;
	double tick_ns = 0;
	unsigned next = 0, slot = 0, frames = 0;
	bool open = false, written[SLOTS] = {};
	double total_ms = 0, worst_ms = 0;
	PFN_vkCreateQueryPool create = nullptr;
	PFN_vkDestroyQueryPool destroy = nullptr;
	PFN_vkGetQueryPoolResults results = nullptr;
	PFN_vkCmdResetQueryPool reset = nullptr;
	PFN_vkCmdWriteTimestamp stamp = nullptr;
	PFN_vkDeviceWaitIdle idle = nullptr;
	void start();
	void stop();
	void begin();
	void end();
};
GpuClock gpu_clock;

/* A board whose scenes are drawn by Odin's Drawing on the card (the PowerVR's always, the Gaelco 3D's and Rolling
 * Extreme's above 1x): the picture's size, and the picture into the card's window image */
struct SceneScreen {
	std::unique_ptr<odin::Drawing> drawing;
	unsigned scale = 1;   /* of the picture drawn last */
	bool drawn = false;   /* a scene was drawn: until then there is no picture */
	void attach(odin::HostGraphics *graphics)
	{
		drawing.reset();
		drawn = false;
		scale = 1;
		if (graphics)
			drawing = graphics->make_drawing();
	}
	/* Before a scene is drawn, never without one: a new size empties the picture */
	void size()
	{
		scale = look.scale;
		drawing->set_size(scale, 0);
		drawn = true;
	}
	void show(bool blank);
	/* in a part of the window (a split screen), the rest left as it is */
	void show_at(odin::PictureRect place, unsigned window_w, unsigned window_h)
	{
		drawing->keep_window = true;
		if (drawn)
			drawing->present(place, window_w, window_h);
	}
};

std::string assets_folder, saves_folder; /* the core's assets (the game list, Odin's shader lists), the saves */

/* SEGA Hikaru (main.cpp's play loop, without its Display): the board's CPUs, sound and JVS cabinet run, but its
 * 3D and 2D are drawn by Odin's renderer, which isn't in the core yet: the picture stays black. Its controls come
 * through the panel the board reads (HikaruPad), not through switches and ADC channels. */
bool vk_hand_over();
bool vk_send_frame();
bool vk_set_image();
/* The time of the last retro_run, for the Hikaru's log lines */
uint64_t retro_run_us, retro_controls_us, retro_out_us;

struct HikaruBoard final : Cabinet {
	/* `number` and `step`: one of linked cabinets (1 the master), which keeps its settings in a folder of its own */
	HikaruBoard(std::unique_ptr<Hikaru> board, const Game &game, const std::string &saves, unsigned number = 0,
	            odin::LinkStep *step = nullptr);
	void link_in_memory(unsigned, odin::LinkStep &) override {} /* (as it is made: its settings hang on it) */
	void join(Cabinet &next) override { cable->join(*static_cast<HikaruBoard &>(next).cable); }
	void pass_on() override { cable->pass_on(); }
	uint64_t passed() const override { return cable->sent(); }
	/* The game's place is set by Odin once it has made its settings, and the machine is then to start again */
	bool take_place(const Game::Link &, unsigned) override { return !board->seat_owed(); }
	void save_kept(const std::string &) override { board->power_off(); }
	void before_frame() override;
	void run_machine() override;
	void after_frame(unsigned window_w, unsigned window_h) override;
	bool on_the_card() const override { return renderer != nullptr; }
	void draw_at(odin::PictureRect place, unsigned window_w, unsigned window_h) override;
	bool draws_behind() const override { return true; }
	bool reads_pads() const override { return true; }
	void read_pads(Running &r, unsigned machine) override;
	odin::NetMemoryCable *cable = nullptr;
	void reset() override { board->reset(); }
	/* As Odin's renderer does around each frame (Renderer::begin_frame, take_frame): the GPU's display list starts
	 * over. Without it the list only grows, by every frame's vertices, until memory runs out (Air Trix: a crash in
	 * operator new about a minute in). */
	void run_frame() override;
	const std::vector<uint32_t> &picture() const override { return black; }
	bool draws_on_gpu() const override { return true; }
	void attach_renderer(odin::HostGraphics *graphics) override;
	bool drew() const override { return renderer != nullptr; }
	bool handed_over() override { return handed; }
	~HikaruBoard() override { finish(); }
	/* What the board tells its screen, for Odin's renderer (Odin's Display): the texture RAM and the memories are
	 * written only once the frame being drawn is (finish) */
	struct Screen final : odin::HikaruScreen {
		HikaruBoard *owner = nullptr;
		odin::Renderer *renderer = nullptr;
		void list_launched() override
		{
			if (renderer)
				renderer->launch();
		}
		void before_texture_write(unsigned bank, uint32_t x, uint32_t y, uint32_t w, uint32_t h) override
		{
			owner->finish();
			if (renderer)
				renderer->invalidate_textures(bank, x, y, w, h);
		}
		void before_memory_changes() override { owner->finish(); }
		void memory_changed() override
		{
			owner->finish();
			/* A state or a reset: the frame taken last is not to be drawn over what came back */
			owner->taken = false;
			if (renderer)
				renderer->invalidate_textures(-1);
		}
		bool save_pictures(odin::StateFile &state) override;
		bool load_pictures(odin::StateFile &state) override;
	} screen;
	std::unique_ptr<odin::Renderer> renderer;
	/* As Odin's Display: a frame is drawn on this thread while the board runs the next one; the picture reaches the
	 * host a frame later. The drawing runs only inside retro_run, the queue being the host's outside it. */
	std::unique_ptr<odin::Worker> drawing;
	bool posted = false; /* a drawing given to the thread and not waited for */
	bool taken = false;  /* a frame taken from the board (take_frame), to be drawn */
	bool handed = false; /* this run's picture handed to the host */
	std::atomic<bool> sent{ false }; /* the drawing's commands sent (vk_send_frame) */
	/* Linked, another thread draws every machine's picture, one after the other: this one's is to be waited for */
	std::atomic<bool> to_draw{ false };
	std::mutex draw_lock;
	std::condition_variable draw_done;
	void drawn_now()
	{
		const std::lock_guard<std::mutex> hold(draw_lock);
		to_draw = false;
		draw_done.notify_all();
	}
	void finish()
	{
		if (to_draw) {
			std::unique_lock<std::mutex> hold(draw_lock);
			draw_done.wait(hold, [this] { return !to_draw; });
		}
		if (posted) {
			drawing->wait();
			posted = false;
		}
	}
	/* For the log, every 240 frames: the board's time, the drawing's, the wait for it, and the parts of the board */
	struct Times {
		unsigned frames = 0, compiled = 0;
		uint64_t board = 0, board_worst = 0, wait = 0, wait_worst = 0, parts[5] = {}, parts_at[5] = {};
		uint64_t run = 0, run_worst = 0, rest = 0, rest_worst = 0, begin = 0, hand = 0, take = 0, unshown = 0;
		std::atomic<uint64_t> draw{ 0 }, draw_worst{ 0 }, send{ 0 }, send_worst{ 0 };
	} times;
	uint64_t last_board_us = 0;
	void tell_times();
	const std::vector<int16_t> &sound() const override { return board->sound(false); }
	bool save_state(const std::string &path) override { return board->save_state(path); }
	bool load_state(const std::string &path) override { return board->load_state(path); }
	void set_switches(const std::array<uint16_t, 4> &) override {}
	void set_analog(const std::array<uint8_t, 4> &) override {}
	struct Pad final : odin::HikaruPanel {
		std::vector<GameControl> controls;
		bool coin_was = false;
		/* one of linked cabinets: its player's controls, read before the frame (read_pads) */
		bool linked = false;
		odin::CabinetInputs read{};
		void read_inputs(odin::CabinetInputs &inputs) override;
		void take(odin::CabinetInputs &inputs, Running *r, unsigned machine);
	} pad;
	Feel feel() override
	{
		return { board->io_outputs(), board->output_levels(), board->drive_torque(), board->pad_shake(),
			 board->sound(true) };
	}
	std::unique_ptr<Hikaru> board;
	std::vector<uint32_t> black;
};

/* Player 1's racing wheel, as the frontend reads it (src/wheel.c, retro_odinstation_wheel), and what its motor is to do
 * after each frame (retro_odinstation_wheel_feel). `on` while the player drives with it: the steering and the pedals
 * then come from it, at its own resolution, and the shakes go to it. Its buttons and paddles come with the pad's. */
struct Wheel {
	std::atomic<bool> on{ false }, steers{ false }; /* steers: not while the pad's stick does */
	std::atomic<int> steer{ 0 };             /* -32767 (left) to 32767 */
	std::atomic<int> gas{ 0 }, brake{ 0 };   /* 0 to 0xFFFF */
	std::atomic<bool> paddle_left{ false }, paddle_right{ false };
	/* a pedal worked as a button (Smashing Drive's, Rolling Extreme's brakes): a quarter down */
	static constexpr int PRESSED = 0x4000;
	/* The motor: the force (-1000 to 1000, right positive), the shake (0 to 1000), and whether the game has a motor */
	std::atomic<int> force{ 0 }, shake{ 0 };
	std::atomic<bool> motor{ false };
	/* The cabinet's shakes that aren't its wheel's (a seat, a platform) on the wheel: HEURISTIC, a third of its force */
	static constexpr int SHAKE_MOST = 330;
	void rest()
	{
		force = shake = 0;
		motor = false;
	}
	/* As Odin's Controls::turn_wheel: the torque of the board's motor, else the command the game gives its drive board */
	void frame(const Game &game, const Board::Feel &feel)
	{
		if (!on)
			return rest();
		motor = game.drive_first_output || game.wheel_motor;
		int torque = 0;
		if (motor)
			torque = feel.torque.value_or(game.drive_first_output
			                                  ? odin::DriveBoard::force_of(odin::DriveBoard::command(
			                                        feel.outputs, game.drive_first_output))
			                                  : 0);
		/* a steering read the other way (its low end on the right) has its motor the other way too */
		for (const GameControl &control : game.controls)
			if (control.role == Role::STEER && control.player == 0 && control.low == GameControl::Low::RIGHT)
				torque = -torque;
		force = std::clamp(torque * 1000 / odin::DriveBoard::MOST, -1000, 1000);
		unsigned level = 0;
		for (const odin::GameOutput &output : game.outputs)
			if (output.role == odin::GameOutput::Role::RUMBLE && output.player == 0 &&
			    odin::jvs::output_on(feel.outputs, output.output - 1))
				level = std::max<unsigned>(
				    level, output.output <= feel.levels.size() ? feel.levels[output.output - 1] : 255u);
		shake = static_cast<int>(level) * SHAKE_MOST / 255;
	}
} wheel;

/* A shake follows what drives it over about four frames, as a motor speeds up and slows down (Odin's
 * AudioOut::smoothed, HEURISTIC) */
static uint16_t smoothed(uint16_t was, uint16_t now) { return static_cast<uint16_t>((3 * was + now) / 4); }

/* The DualSense's two motors as the cabinet shakes, as Odin's Controls::show shakes a gamepad (controls.cpp): each
 * player's rumble outputs that are on, as hard as they drive (Brave Firefighters' nozzles, ATV Track's platform,
 * Smashing Drive's seat); for player 1, the sound of the optional board's vibration device (Star Wars Racer), and the
 * shocks among the forces of the wheel's motor: the drive board's command on its outputs (NASCAR Arcade), or a motor
 * the board drives itself (Speed Up, Rolling Extreme, ATV Track, Smashing Drive), unless the board works out the pad's
 * shake itself. A mute output (NASCAR's bass shaker) stills the vibration device. */
retro_rumble_interface rumble_if;

struct Rumble {
	static constexpr uint16_t RUMBLE = 0xC000, FELT_STEP = 0x1000;
	std::vector<odin::GameOutput> outputs;
	bool option_vibration = false, wheel_motor = false;
	unsigned drive_output = 0;
	uint16_t felt_level = 0, drive_level = 0;
	int force_was = 0, force_before = 0, wheel_was = -1;
	std::array<double, 4> wheel_moves{};
	unsigned wheel_move = 0;
	std::array<std::array<uint16_t, 2>, 2> sent{};
	bool any = false;
	unsigned first = 0; /* the pad of the cabinet's first player: linked cabinets have one each */
	unsigned seats = 2;
	unsigned percent = 100; /* how much of the shake reaches the pad, before the host's own setting (Vibration) */

	void start(const Game &game)
	{
		/* ATV Track's platform and wheel motors: half, all of it being too strong on the DualSense */
		percent = game.family() == "atvtrack" ? 50 : 100;
		outputs = game.outputs;
		option_vibration = game.option_vibration;
		wheel_motor = game.wheel_motor;
		drive_output = game.drive_first_output;
		any = game.shakes();
	}
	/* How hard a vibration device fed by a sound shakes (AudioOut::shake_of, HEURISTIC) */
	static uint16_t shake_of(std::span<const int16_t> stereo)
	{
		const size_t frames = stereo.size() / 2;
		double sum = 0;
		for (size_t i = 0; i < frames; i++) {
			const double both = (stereo[2 * i] + stereo[2 * i + 1]) / 2.0;
			sum += both * both;
		}
		const double level = frames ? std::sqrt(sum / static_cast<double>(frames)) / 32768.0 : 0;
		return level < 1.0 / 32 ? 0 : static_cast<uint16_t>(std::lround(std::min(1.0, level * 2) * 0xFFFF));
	}
	void set(unsigned port, uint16_t heavy, uint16_t light)
	{
		heavy = static_cast<uint16_t>(heavy * percent / 100);
		light = static_cast<uint16_t>(light * percent / 100);
		/* a shake that lasts is sent again each frame: the host's motors stop by themselves 2 s after the last
		 * word (plat_rumble), so the game menu stills them */
		if (!rumble_if.set_rumble_state || (sent[port][0] == heavy && sent[port][1] == light && !heavy && !light))
			return;
		rumble_if.set_rumble_state(first + port, RETRO_RUMBLE_STRONG, heavy);
		rumble_if.set_rumble_state(first + port, RETRO_RUMBLE_WEAK, light);
		sent[port] = { heavy, light };
	}
	void stop()
	{
		for (unsigned port = 0; port < seats; port++)
			set(port, 0, 0);
	}
	/* steering: player 1's (the left stick across), 0 to 65535. While they drive with a racing wheel, their pad is
	 * still: the wheel shakes instead (Wheel) */
	void frame(const Board::Feel &feel, int steering)
	{
		if (!any)
			return;
		const auto on = [&feel](const odin::GameOutput &output) {
			return odin::jvs::output_on(feel.outputs, output.output - 1);
		};
		bool still = false;
		for (const odin::GameOutput &output : outputs)
			still = still || (output.role == odin::GameOutput::Role::MUTE && on(output));
		felt_level = option_vibration && !still ? smoothed(felt_level, shake_of(feel.shaker)) : 0;

		const int commanded =
		    drive_output ? odin::DriveBoard::force_of(odin::DriveBoard::command(feel.outputs, drive_output)) : 0;
		const bool own_motor = !drive_output && wheel_motor && feel.torque;
		const int force = own_motor ? *feel.torque : commanded;
		if (wheel_was < 0)
			wheel_was = steering;
		wheel_moves[wheel_move++ % wheel_moves.size()] = std::abs(steering - wheel_was) / 65535.0;
		wheel_was = steering;
		const double moved = *std::max_element(wheel_moves.begin(), wheel_moves.end());
		const uint16_t jolt = own_motor ? odin::DriveBoard::jolt_of(force - force_before, moved, 2)
		                                : odin::DriveBoard::jolt_of(force - force_was, moved);
		force_before = force_was;
		force_was = force;
		const std::optional<odin::Board::PadShake> own_shake = wheel_motor ? feel.shake : std::nullopt;
		const uint16_t drive = own_shake ? 0 : jolt;
		drive_level = std::max(drive, smoothed(drive_level, drive));
		const uint16_t felt = std::max(felt_level, drive_level) / FELT_STEP * FELT_STEP;
		const uint16_t felt_heavy = own_shake ? std::max(felt, own_shake->heavy) / FELT_STEP * FELT_STEP : felt;
		const uint16_t felt_light = own_shake ? std::max(felt, own_shake->light) / FELT_STEP * FELT_STEP : felt;

		for (unsigned player = 0; player < seats; player++) {
			unsigned level = 0;
			for (const odin::GameOutput &output : outputs)
				if (output.role == odin::GameOutput::Role::RUMBLE && output.player == player && on(output))
					level = std::max<unsigned>(
					    level, output.output <= feel.levels.size() ? feel.levels[output.output - 1] : 255u);
			const uint16_t driven = static_cast<uint16_t>(RUMBLE * level / 255 / FELT_STEP * FELT_STEP);
			if (!first && !player && wheel.on) {
				set(player, 0, 0);
				continue;
			}
			set(player, std::max<uint16_t>(driven, player ? 0 : felt_heavy),
			    std::max<uint16_t>(driven, player ? 0 : felt_light));
		}
	}
};

struct Running {
	Game game;
	std::unique_ptr<Board> board;
	std::array<unsigned, 4> coin{}; /* of each machine */
	std::array<bool, 4> coin_was{};
	/* linked cabinets' Start, a frame apart from each other's (start_pressed) */
	struct Start {
		bool was = false, waits = false;
		int left = 0;
	};
	std::array<Start, 4> starts{};
	bool start_taken = false; /* a machine was given its Start in this frame */
	std::vector<uint32_t> frame; /* XRGB8888 */
	std::string state_path;      /* the scratch file of earlier builds' states, removed when the game ends */
	/* each player's kick of the ball (a football cabinet's): the right stick, as Odin's gamepad kicks it */
	std::array<std::optional<odin::BallKick>, 2> kicks;
	bool balls = false;
	std::vector<Rumble> rumbles; /* of each machine */
	~Running()
	{
		for (Rumble &rumble : rumbles)
			rumble.stop();
	}
};

std::unique_ptr<Running> running;

/* The board's ROMs from the game list's sections, as Odin's gaelco3d_play.cpp lays them out */
Gaelco3d::Roms gaelco3d_roms(const Game &game)
{
	Gaelco3d::Roms roms;
	const auto take = [&game](const std::string &section) {
		const std::span<const uint8_t> bytes = game.section(section);
		return std::vector<uint8_t>(bytes.begin(), bytes.end());
	};
	unsigned slots = 4;
	for (unsigned slot = 4; slot < 8; slot++)
		if (!game.section("texture" + std::to_string(slot)).empty())
			slots = 8;

	const unsigned lanes = game.section("program2").empty() ? 2 : 4;
	roms.program.assign(0x200000, 0);
	for (unsigned lane = 0; lane < lanes; lane++) {
		const std::span<const uint8_t> bytes = game.section("program" + std::to_string(lane));
		for (size_t i = 0; i < bytes.size() && i * lanes + lane < roms.program.size(); i++)
			roms.program[i * lanes + lane] = bytes[i];
	}
	roms.tms = take("tms");
	roms.adsp = take("adsp");
	roms.texture.assign(slots * 0x400000, 0);
	for (unsigned slot = 0; slot < slots; slot++) {
		const std::span<const uint8_t> bytes = game.section("texture" + std::to_string(slot));
		std::copy_n(bytes.begin(), std::min<size_t>(bytes.size(), 0x400000), roms.texture.begin() + slot * 0x400000);
	}
	roms.texmask = take("texmask");
	roms.texmask.resize(std::max<size_t>(roms.texmask.size(), 0x80000), 0);
	roms.boot = take("boot");
	roms.pic = take("pic");
	roms.kick_sensors = game.machine == "footbpow";
	roms.m68000 = game.machine == "speedup" || game.machine == "surfplnt";
	roms.speed_up = game.machine == "speedup";
	roms.surf_planet = game.machine == "surfplnt";
	return roms;
}

/* where a board keeps its EEPROM between runs, as Odin's play programs do: <saves>/<set>/kept.bin ("" without saves) */
static std::string kept_path(const Game &game, const std::string &saves)
{
	if (saves.empty())
		return {};
	std::error_code error;
	std::filesystem::create_directories(saves + "/" + game.name, error);
	return saves + "/" + game.name + "/kept.bin";
}

Gaelco3dBoard::Gaelco3dBoard(const Game &game, const std::string &saves)
	: board(std::make_unique<Gaelco3d>(gaelco3d_roms(game))), kept(kept_path(game, saves)), wheel_motor(game.wheel_motor)
{
	board->set_name(game.name);
	if (!kept.empty())
		board->load_kept(kept);
	board->reset();
	board->set_gpu(false, false, false); /* the board's own picture, drawn on the CPU, as Odin at 1x (run_frame) */
	board->set_one_picture(true);
	texture_rows = 4 * (0x400000 / 4096);
	for (unsigned slot = 4; slot < 8; slot++)
		if (!game.section("texture" + std::to_string(slot)).empty())
			texture_rows = 8 * (0x400000 / 4096);
	board->set_wide(0);
	width = Gaelco3d::WIDTH;
	height = Gaelco3d::HEIGHT;
	fps = 1e9 * Gaelco3d::HALF_LINES_PER_SECOND / (Gaelco3d::HALF_LINES_PER_FIELD * 1e9); /* 59.98 */
	sample_rate = Gaelco3d::SOUND_RATE;
	/* the pins every Gaelco 3D cabinet has (Odin's gaelco3d_play.cpp), Speed Up's elsewhere */
	const bool speedup = game.machine == "speedup";
	coin = { 2, 0 };
	service = speedup ? PortSwitch{ 3, 8 } : PortSwitch{ 2, 2 };
	test = speedup ? PortSwitch{ 3, 9 } : PortSwitch{ 2, 3 };
}

Rollext::Roms rollext_roms(const Game &game)
{
	const auto take = [&game](const std::string &section) {
		const std::span<const uint8_t> bytes = game.section(section);
		return std::vector<uint8_t>(bytes.begin(), bytes.end());
	};
	Rollext::Roms roms;
	roms.rom0 = take("rom0");
	roms.flash = take("flash");
	for (unsigned n = 0; n < roms.texture.size(); n++)
		roms.texture[n] = take("texture" + std::to_string(n));
	return roms;
}

RollextBoard::RollextBoard(const Game &game, const std::string &saves)
	: board(std::make_unique<Rollext>(rollext_roms(game))), kept(kept_path(game, saves)), wheel_motor(game.wheel_motor)
{
	board->set_name(game.name);
	if (!kept.empty())
		board->load_kept(kept);
	/* the cabinet's mode in its EEPROM (Odin's play_rollext): the standard (upright) cabinet's value, put back only
	 * where another cabinet's was left */
	for (const Game::Cabinet &model : game.cabinets)
		if (model.eeprom_setting)
			board->set_eeprom_setting(model.eeprom_setting->byte, model.eeprom_setting->standard,
			                          model.eeprom_setting->value);
	board->reset();
	board->d3plus().set_gpu(false, false); /* the board's own picture, drawn on the CPU, as Odin at 1x (run_frame) */
	board->set_wide(0);
	width = Rollext::WIDTH;
	height = Rollext::HEIGHT;
	fps = 1e9 / Rollext::FRAME_NANOSECONDS;
	sample_rate = DAC_RATE;
	/* the service panel (JP10): COIN, SERVICE and TEST (rollext_play.cpp) */
	coin = { 3, 0 };
	service = { 0, 1 };
	test = { 0, 3 };
}

/* The picture of the board into the card's window image, at its size on the card (black while there is none) */
void SceneScreen::show(bool blank)
{
	const unsigned w = odin::SCREEN_WIDTH * scale, h = odin::SCREEN_HEIGHT * scale;
	if (blank || !drawn)
		vk_card->clear(vk_card->commands(), vk_card->window_image(w, h), VkClearColorValue{ { 0.0f, 0.0f, 0.0f, 1.0f } });
	else
		drawing->present(odin::picture_rect(w, h), w, h);
}

/* Back to the picture drawn on the CPU: the host lets go of the card's */
static void leave_card(bool &on_card)
{
	if (on_card && vk_host)
		vk_host->set_image(vk_host->handle, nullptr, 0, nullptr, VK_QUEUE_FAMILY_IGNORED);
	on_card = false;
}

/* The card whose textures can't hold the board's: its own picture is shown, as at 1x (said once a game) */
static bool holds_textures(const SceneScreen *screen, unsigned rows)
{
	if (!screen || !screen->drawing)
		return false;
	if (rows <= screen->drawing->largest_texture())
		return true;
	say(RETRO_LOG_WARN, "the GPU's textures are too small for the board's (%u rows): its own picture, as at 1x", rows);
	return false;
}

Gaelco3dBoard::~Gaelco3dBoard()
{
	if (!kept.empty())
		board->save_kept(kept);
}

void Gaelco3dBoard::attach_renderer(odin::HostGraphics *graphics)
{
	screen.reset();
	on_card = false;
	if (!graphics)
		return;
	screen = std::make_unique<SceneScreen>();
	screen->attach(graphics);
	if (!holds_textures(screen.get(), texture_rows))
		screen.reset();
}

/* A frame as gaelco3d_play.cpp runs it: above 1x the card draws the field, else the board its own picture */
void Gaelco3dBoard::run_frame()
{
	run_machine();
	if (!fine()) {
		leave_card(on_card);
		return;
	}
	gpu_clock.begin();
	draw_scene();
	screen->show(false);
	on_card = true;
}

void Gaelco3dBoard::run_machine()
{
	board->set_gpu(fine(), look.flat == odin::DisplayUpscaleMode::NATIVE, false);
	board->run_frame();
}

void Gaelco3dBoard::draw_scene()
{
	const odin::Gaelco3dScene scene = board->take_scene();
	if (scene.roms) {
		screen->size();
		screen->drawing->draw_gaelco3d(scene);
	}
}

void Gaelco3dBoard::draw_at(odin::PictureRect place, unsigned window_w, unsigned window_h)
{
	draw_scene();
	screen->show_at(place, window_w, window_h);
}

/* The most machines on a split screen (LinkedBoard), and the black line between two pictures, in the board's pixels */
constexpr unsigned LINKED_MOST = 4, LINKED_GAP = 4;

/* The most cabinets of a set that are linked on a split screen, 1 for none. Not each game's other versions: their
 * settings may be kept elsewhere */
static unsigned most_linked(const std::string &set)
{
	static const std::pair<const char *, unsigned> sets[] = { { "speedup", LINKED_MOST }, { "radikalb", 2 }, { "surfplnt", 2 },
		                                                      { "smashdrv", 2 }, { "atvtrack", 2 }, { "sgnascar", LINKED_MOST },
		                                                      { "swracer", LINKED_MOST }, { "von4", LINKED_MOST }, { "pharrier", 2 },
		                                                      { "rollext", 2 } };
	for (const auto &[name, most] : sets)
		if (set == name)
			return most;
	return 1;
}

/* The players the host asks for on linked cabinets (Settings > Controls > Split screen): 1 for the game alone */
static unsigned linked_players(const Game &game)
{
	retro_variable asked{ "odin_linked_players", nullptr };
	if (!environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &asked) || !asked.value)
		return 1;
	const unsigned players = static_cast<unsigned>(std::clamp(std::atoi(asked.value), 1, static_cast<int>(LINKED_MOST)));
	if (players < 2 || !game.link.cabinets)
		return 1;
	return std::min({ players, game.link.cabinets, most_linked(game.name) });
}

RollextBoard::~RollextBoard()
{
	if (!kept.empty())
		board->save_kept(kept);
}

void RollextBoard::attach_renderer(odin::HostGraphics *graphics)
{
	screen.reset();
	on_card = false;
	if (!graphics)
		return;
	screen = std::make_unique<SceneScreen>();
	screen->attach(graphics);
	if (!holds_textures(screen.get(), std::max(odin::D3plusScene::SHEET_W, odin::D3plusScene::SHEET_H)))
		screen.reset();
}

/* A frame as rollext_play.cpp runs it: above 1x the card draws the picture, else the chip's emulation */
void RollextBoard::run_frame()
{
	run_machine();
	if (!fine()) {
		leave_card(on_card);
		return;
	}
	gpu_clock.begin();
	draw_scene();
	screen->show(!scene);
	on_card = true;
}

void RollextBoard::run_machine()
{
	board->d3plus().set_gpu(fine(), look.flat == odin::DisplayUpscaleMode::NATIVE);
	board->run_frame();
	scene = fine() ? board->d3plus().scene() : nullptr;
	/* (draw_d3plus draws nothing of a scene without them: the chip's first pictures) */
	if (scene && (!scene->sheet || !scene->table || scene->palettes.empty()))
		scene = nullptr;
	const std::vector<int16_t> &in = board->sound();
	front.resize(in.size());
	for (size_t i = 0; i + 1 < in.size(); i += 2) {
		front[i] = left(in[i]);
		front[i + 1] = right(in[i + 1]);
	}
}

void RollextBoard::draw_scene()
{
	if (scene) {
		screen->size();
		screen->drawing->draw_d3plus(*scene);
	}
}

void RollextBoard::draw_at(odin::PictureRect place, unsigned window_w, unsigned window_h)
{
	draw_scene();
	if (scene)
		screen->show_at(place, window_w, window_h);
}

/* Speed Up's wheel motor, as gaelco3d_play.cpp drives a wheel and a pad with it: its full force (MOTOR_FULL), the buzz
 * its program adds at every frame the wheel's spring is on (BUZZ_MOST), the thud of a hit and of a landing
 * (HIT_THUD, LANDING_*: Odin's HEURISTICs) */
Board::Feel Gaelco3dBoard::feel()
{
	constexpr int MOTOR_FULL = 74, BUZZ_MOST = 5;
	constexpr double HIT_THUD = 0.7, LANDING_LEAST = 0.4, LANDING_FRAMES = 60.0;
	constexpr unsigned LANDING_LONGEST = 120;

	outputs.fill(0);
	levels.fill(0);
	for (unsigned bit = 0; bit < 8; bit++)
		if (board->outputs() & 1u << bit) {
			outputs[0] = static_cast<uint8_t>(outputs[0] | 0x80u >> bit);
			levels[bit] = 255;
		}
	const std::optional<Gaelco3d::MotorParts> parts = board->motor_parts();
	if (!wheel_motor || !parts) {
		pad.reset();
		return { outputs, levels, std::nullopt, std::nullopt, {} };
	}
	const auto level = [](double share) { return static_cast<uint16_t>(std::lround(std::min(1.0, share) * 0xFFFF)); };
	const int felt = std::max(std::abs(board->motor() - std::clamp(parts->spring, -128, 127)) - BUZZ_MOST, 0);
	const uint16_t effects = level(2.0 * felt / MOTOR_FULL);
	uint16_t thud = 0;
	if (!parts->spring_on) {
		if (let_go++ == 0)
			let_go_hit = parts->hit;
	} else if (let_go) {
		if (let_go_hit)
			thud = level(HIT_THUD);
		else if (let_go <= LANDING_LONGEST)
			thud = level(LANDING_LEAST + let_go / LANDING_FRAMES);
		let_go = 0;
	}
	odin::Board::PadShake shake = pad.value_or(odin::Board::PadShake{});
	const uint16_t heavy = std::max(thud, parts->hit ? effects : uint16_t{ 0 });
	const uint16_t light = parts->hit ? uint16_t{ 0 } : effects;
	shake.heavy = std::max(heavy, smoothed(shake.heavy, heavy));
	shake.light = std::max(light, smoothed(shake.light, light));
	pad = shake;
	const int most = odin::DriveBoard::MOST;
	return { outputs, levels, std::clamp(-board->motor() * most / MOTOR_FULL, -most, most), pad, {} };
}

/* Rolling Extreme's handlebar motor, as rollext_play.cpp: the jolts twice over against the motor's whole byte */
Board::Feel RollextBoard::feel()
{
	constexpr double JOLT_FULL = 127.0 / 2.0;
	outputs.fill(0);
	levels.fill(0);
	for (unsigned bit = 0; bit < levels.size(); bit++)
		if (board->outputs() & 1u << bit) {
			outputs[0] = static_cast<uint8_t>(outputs[0] | 0x80u >> bit);
			levels[bit] = 255;
		}
	if (!wheel_motor) {
		pad.reset();
		return { outputs, levels, std::nullopt, std::nullopt, {} };
	}
	const double share = std::min(1.0, std::abs(board->motor_jolt()) / JOLT_FULL);
	const auto level = static_cast<uint16_t>(std::lround(share * 0xFFFF));
	odin::Board::PadShake shake = pad.value_or(odin::Board::PadShake{});
	shake.heavy = std::max(level, smoothed(shake.heavy, level));
	shake.light = shake.heavy;
	pad = shake;
	const int most = odin::DriveBoard::MOST;
	return { outputs, levels, std::clamp(-board->motor() * most / 127, -most, most), pad, {} };
}

/* The RetroPad button a control is pressed with: the gamepad input the game list names for it (SDL's names), else
 * its role's */
std::optional<unsigned> pad_button(const std::string &name)
{
	static const std::pair<const char *, unsigned> names[] = {
		{ "a", RETRO_DEVICE_ID_JOYPAD_B },          { "b", RETRO_DEVICE_ID_JOYPAD_A },
		{ "x", RETRO_DEVICE_ID_JOYPAD_Y },          { "y", RETRO_DEVICE_ID_JOYPAD_X },
		{ "leftshoulder", RETRO_DEVICE_ID_JOYPAD_L }, { "rightshoulder", RETRO_DEVICE_ID_JOYPAD_R },
		{ "lefttrigger", RETRO_DEVICE_ID_JOYPAD_L2 }, { "righttrigger", RETRO_DEVICE_ID_JOYPAD_R2 },
		{ "dpup", RETRO_DEVICE_ID_JOYPAD_UP },      { "dpdown", RETRO_DEVICE_ID_JOYPAD_DOWN },
		{ "dpleft", RETRO_DEVICE_ID_JOYPAD_LEFT },  { "dpright", RETRO_DEVICE_ID_JOYPAD_RIGHT },
		{ "start", RETRO_DEVICE_ID_JOYPAD_START },  { "back", RETRO_DEVICE_ID_JOYPAD_SELECT },
		{ "leftstick", RETRO_DEVICE_ID_JOYPAD_L3 }, { "rightstick", RETRO_DEVICE_ID_JOYPAD_R3 },
	};
	for (const auto &[text, id] : names)
		if (name == text)
			return id;
	return std::nullopt;
}

std::optional<unsigned> role_button(Role role)
{
	/* (a second lever's switches, Role::STICK2_*: the right stick alone, control_pressed; the D-pad is the first's) */
	switch (role) {
	case Role::START: return RETRO_DEVICE_ID_JOYPAD_START;
	case Role::SERVICE: return std::nullopt; /* (SERVICE is D-pad down in the test menu, TestButton: on R3 it was a
	                                          * free credit, and L3 + R3 opens the game menu) */
	case Role::UP: case Role::STICK_UP: return RETRO_DEVICE_ID_JOYPAD_UP;
	case Role::DOWN: case Role::STICK_DOWN: return RETRO_DEVICE_ID_JOYPAD_DOWN;
	case Role::LEFT: case Role::STICK_LEFT: return RETRO_DEVICE_ID_JOYPAD_LEFT;
	case Role::RIGHT: case Role::STICK_RIGHT: return RETRO_DEVICE_ID_JOYPAD_RIGHT;
	case Role::BUTTON1: return RETRO_DEVICE_ID_JOYPAD_B;
	case Role::BUTTON2: return RETRO_DEVICE_ID_JOYPAD_A;
	case Role::BUTTON3: return RETRO_DEVICE_ID_JOYPAD_Y;
	case Role::BUTTON4: return RETRO_DEVICE_ID_JOYPAD_X;
	case Role::BUTTON5: return RETRO_DEVICE_ID_JOYPAD_L;
	case Role::BUTTON6: return RETRO_DEVICE_ID_JOYPAD_R;
	case Role::BUTTON7: return RETRO_DEVICE_ID_JOYPAD_L2;
	case Role::BUTTON8: return RETRO_DEVICE_ID_JOYPAD_R2;
	case Role::GEAR_UP: return RETRO_DEVICE_ID_JOYPAD_R;
	case Role::GEAR_DOWN: return RETRO_DEVICE_ID_JOYPAD_L;
	default: return std::nullopt;
	}
}

/* The device the frontend put in each port: a light gun in port 1 aims Brave Firefighters' nozzle (the DualSense's
 * motion sensor, src/controls.c) */
static unsigned port_device[2] = { RETRO_DEVICE_JOYPAD, RETRO_DEVICE_JOYPAD };

/* The pad of the machine whose controls are read: linked cabinets have a player each (read_controls) */
static unsigned machine_pad;

static unsigned port_of(const GameControl &control) { return machine_pad + (control.player & 1); }

static bool gun_in(unsigned port)
{
	return port < 2 && (port_device[port] & RETRO_DEVICE_MASK) == RETRO_DEVICE_LIGHTGUN;
}

bool pressed(unsigned port, unsigned id)
{
	/* the racing wheel's pedals are R2 and L2 */
	if (port == 0 && wheel.on && ((id == RETRO_DEVICE_ID_JOYPAD_R2 && wheel.gas >= Wheel::PRESSED) ||
	                              (id == RETRO_DEVICE_ID_JOYPAD_L2 && wheel.brake >= Wheel::PRESSED)))
		return true;
	return input_state_cb(port, RETRO_DEVICE_JOYPAD, 0, id) != 0;
}

/* The in-game menu's Buttons (src/ui/menu_screen.c, as Supermodel-PS5's): player 1's buttons of the game, each put on
 * another pad button or on none, kept in <saves>/<set>/buttons.txt ("<control's id>=<libretro button>", -1 for none).
 * Player 2's same button ("2p_..." for "1p_...") follows on player 2's pad. */
struct ButtonChoices {
	std::string file;
	std::vector<GameControl> list;   /* player 1's, as the menu lists them */
	std::vector<std::string> names;  /* their names as the menu shows them */
	std::map<std::string, int> chosen; /* id: the libretro button, -1 for none */
} buttons;

std::string button_family; /* the game's family (its parent set), for BUTTON_HELP */

/* The pad buttons the menu offers, in src/embed.h's EMBED_PAD_BUTTONS order: Cross, Circle, Square, Triangle, L1, R1,
 * L2, R2 (then None) */
constexpr unsigned MENU_PAD[] = { RETRO_DEVICE_ID_JOYPAD_B, RETRO_DEVICE_ID_JOYPAD_A, RETRO_DEVICE_ID_JOYPAD_Y,
	                          RETRO_DEVICE_ID_JOYPAD_X, RETRO_DEVICE_ID_JOYPAD_L, RETRO_DEVICE_ID_JOYPAD_R,
	                          RETRO_DEVICE_ID_JOYPAD_L2, RETRO_DEVICE_ID_JOYPAD_R2 };
constexpr int MENU_NONE = 8;

static std::string player1_id(const GameControl &control)
{
	if (control.player == 1 && control.id.rfind("2p_", 0) == 0)
		return "1p_" + control.id.substr(3);
	return control.id;
}

/* L2 or R2, a control's by its role alone, when the list names it for another one: Rolling Extreme's RIGHT SMASH (on R1)
 * has L2 by its role, which is LEFT BRAKE's, and braking left smashed right */
static bool trigger_of_another(const GameControl &control, unsigned id)
{
	if (control.pad.empty() || !running || (id != RETRO_DEVICE_ID_JOYPAD_L2 && id != RETRO_DEVICE_ID_JOYPAD_R2))
		return false;
	for (const GameControl &other : running->game.controls)
		if (other.id != control.id && other.player == control.player)
			for (const std::string &name : other.pad)
				if (pad_button(name) == id)
					return true;
	return false;
}

bool control_pressed(const GameControl &control)
{
	const unsigned port = port_of(control);
	/* a cabinet's volume buttons are on no pad button: Rolling Extreme's list puts them on the D-pad, which the left
	 * stick presses too, and D-pad up is TEST (with Enable Test Menu on) */
	if (control.id.rfind("volume", 0) == 0)
		return false;
	if (!buttons.chosen.empty())
		if (const auto it = buttons.chosen.find(player1_id(control)); it != buttons.chosen.end())
			return it->second >= 0 && pressed(port, static_cast<unsigned>(it->second));
	if (control.role == Role::GUN_OFFSCREEN && gun_in(port))
		return input_state_cb(port, RETRO_DEVICE_LIGHTGUN, 0, RETRO_DEVICE_ID_LIGHTGUN_IS_OFFSCREEN) != 0;
	for (const std::string &name : control.pad)
		if (const std::optional<unsigned> id = pad_button(name); id && pressed(port, *id))
			return true;
	/* the left stick, when the list names it beside the D-pad ("-leftx"...: the football games' run), whatever Settings >
	 * Controls > Left stick as D-pad says */
	for (const std::string &name : control.pad)
		if (name.size() == 6 && (name[0] == '-' || name[0] == '+') && name.compare(1, 4, "left") == 0 &&
		    input_state_cb(port, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT,
		                   name[5] == 'x' ? RETRO_DEVICE_ID_ANALOG_X : RETRO_DEVICE_ID_ANALOG_Y) *
		            (name[0] == '-' ? -1 : 1) > 0x4000)
			return true;
	/* the racing wheel's paddle the list names for it (ATV Track's brake levers). Not Rolling Extreme's brakes: they
	 * are on the pedals, as on its Sit Down cabinet, the paddles being its SMASH buttons (L1, R1) */
	if (port == 0 && wheel.on && button_family != "rollext" &&
	    ((control.wheel == "paddle_left" && wheel.paddle_left) || (control.wheel == "paddle_right" && wheel.paddle_right)))
		return true;
	/* a lever's switches: the D-pad, and its stick pushed past halfway (Virtual-On Force's twin sticks: the left
	 * lever on the left stick, the right one on the right stick) */
	const auto pushed = [&](unsigned index, unsigned axis, int sign) {
		return input_state_cb(port, RETRO_DEVICE_ANALOG, index, axis) * sign > 0x4000;
	};
	constexpr unsigned L = RETRO_DEVICE_INDEX_ANALOG_LEFT, R = RETRO_DEVICE_INDEX_ANALOG_RIGHT;
	constexpr unsigned X = RETRO_DEVICE_ID_ANALOG_X, Y = RETRO_DEVICE_ID_ANALOG_Y;
	bool stick = false;
	switch (control.role) {
	case Role::STICK_UP: stick = pushed(L, Y, -1); break;
	case Role::STICK_DOWN: stick = pushed(L, Y, 1); break;
	case Role::STICK_LEFT: stick = pushed(L, X, -1); break;
	case Role::STICK_RIGHT: stick = pushed(L, X, 1); break;
	case Role::STICK2_UP: stick = pushed(R, Y, -1); break;
	case Role::STICK2_DOWN: stick = pushed(R, Y, 1); break;
	case Role::STICK2_LEFT: stick = pushed(R, X, -1); break;
	case Role::STICK2_RIGHT: stick = pushed(R, X, 1); break;
	default: break;
	}
	if (stick)
		return true;
	if (const std::optional<unsigned> id = role_button(control.role))
		return !trigger_of_another(control, *id) && pressed(port, *id);
	return false;
}

/* A gear lever (a control of positions: NASCAR Arcade's H shifter, Speed Up's two gears), as Odin's gamepad works it:
 * R1 a gear up, L1 a gear down, from the first position (N, or the low gear). Its position now, once a frame. */
struct GearLever {
	unsigned at = 0;
	bool up_was = false, down_was = false;
};
std::map<std::string, GearLever> gears;

static unsigned gear_position(const GameControl &control)
{
	GearLever &lever = gears[std::to_string(port_of(control)) + control.id];
	const unsigned port = port_of(control);
	const bool up = pressed(port, RETRO_DEVICE_ID_JOYPAD_R), down = pressed(port, RETRO_DEVICE_ID_JOYPAD_L);
	if (down && !lever.down_was && lever.at > 0)
		lever.at--;
	if (up && !lever.up_was && lever.at + 1 < control.positions.size())
		lever.at++;
	if ((up && !lever.up_was) || (down && !lever.down_was))
		say(RETRO_LOG_INFO, "%s: %s", control.id.c_str(), control.positions[lever.at].name.c_str());
	lever.up_was = up;
	lever.down_was = down;
	return lever.at;
}

/* A button's pad button as the game list wires it (its own pad inputs first, then its role's); -1 for none */
static int default_button(const GameControl &control)
{
	for (const std::string &name : control.pad)
		if (const std::optional<unsigned> id = pad_button(name))
			return static_cast<int>(*id);
	if (const std::optional<unsigned> id = role_button(control.role))
		return static_cast<int>(*id);
	return -1;
}

/* "1P WATER" -> "Water", "LEFT" -> "Left" */
static std::string menu_name(const std::string &name)
{
	std::string out = name.rfind("1P ", 0) == 0 ? name.substr(3) : name;
	bool start = true;
	for (char &c : out) {
		const unsigned char u = static_cast<unsigned char>(c);
		c = static_cast<char>(start ? std::toupper(u) : std::tolower(u));
		start = !std::isalnum(u);
	}
	return out;
}

static void buttons_save()
{
	if (buttons.file.empty())
		return;
	if (buttons.chosen.empty()) {
		std::remove(buttons.file.c_str());
		return;
	}
	if (FILE *f = std::fopen(buttons.file.c_str(), "w")) {
		for (const auto &[id, button] : buttons.chosen)
			std::fprintf(f, "%s=%d\n", id.c_str(), button);
		std::fclose(f);
	}
}

/* The game's buttons for the menu, and those chosen in earlier runs */
static void buttons_load(const Game &game, const std::string &saves)
{
	buttons = {};
	gears.clear();
	button_family = game.family();
	for (const GameControl &control : game.controls) {
		if (control.player != 0 || control.type != GameControl::Type::BUTTON || control.id.rfind("volume", 0) == 0)
			continue;
		switch (control.role) {
		case Role::START: case Role::SERVICE: case Role::GUN_OFFSCREEN: case Role::COIN1: case Role::COIN2:
		case Role::TEST: case Role::BOARD_TEST: case Role::BOARD_SERVICE:
		case Role::STICK_UP: case Role::STICK_DOWN: case Role::STICK_LEFT: case Role::STICK_RIGHT:
		case Role::STICK2_UP: case Role::STICK2_DOWN: case Role::STICK2_LEFT: case Role::STICK2_RIGHT:
			continue;
		default: break;
		}
		buttons.list.push_back(control);
		buttons.names.push_back(menu_name(control.name));
	}
	if (saves.empty())
		return;
	std::error_code error;
	std::filesystem::create_directories(saves + "/" + game.name, error);
	buttons.file = saves + "/" + game.name + "/buttons.txt";
	if (FILE *f = std::fopen(buttons.file.c_str(), "r")) {
		char line[256];
		while (std::fgets(line, sizeof(line), f)) {
			char *eq = std::strchr(line, '=');
			if (!eq)
				continue;
			*eq = '\0';
			for (const GameControl &control : buttons.list)
				if (control.id == line)
					buttons.chosen[control.id] = std::atoi(eq + 1);
		}
		std::fclose(f);
	}
	if (!buttons.chosen.empty())
		say(RETRO_LOG_INFO, "%s: %zu buttons as chosen in the menu (%s)", game.name.c_str(), buttons.chosen.size(),
		    buttons.file.c_str());
}

/* What each button does, for the Buttons page: by the game's family (its parent set) and the cabinet's name of the
 * control, from the operator manuals where they say (Air Trix's, Star Wars Racer Arcade's, Radikal Bikers'); "" for the
 * game's sticks, wheel, pedals and gear lever, shown under its name. */
struct ButtonHelp {
	const char *family, *name, *text;
};
constexpr ButtonHelp BUTTON_HELP[] = {
	{ "airtrix", "", "Left stick: curve (lean the board). Right stick: spin (swing the board). If the board won't turn, "
	                 "calibrate it once: Enable Test Menu, then the board's setting in GAME TEST MODE." },
	{ "airtrix", "LEFT", "Select in the menus (the cabinet's left select button)." },
	{ "airtrix", "RIGHT", "Select in the menus (the cabinet's right select button)." },
	{ "airtrix", "UP", "Kick the board's front: kick off a lip to launch into a trick." },
	{ "airtrix", "DOWN", "Kick the board's back." },
	{ "braveff", "", "Aim the hose by tilting the controller (Gyro aiming), or with the left stick. L3 re-centres." },
	{ "braveff", "1P WATER", "Spray water from the hose." },
	{ "braveff", "1P FOG", "Spray a wide fog from the hose." },
	{ "pharrier", "", "Left stick: fly and aim." },
	{ "pharrier", "BULLET", "Rapid shot." },
	{ "pharrier", "MISSILE", "Lock-on: hold to lock onto targets, let go to fire at them." },
	{ "pharrier", "BOMB", "Power bomb (bought in the shop between stages)." },
	{ "pharrier", "VR L", "The cabinet's left VR button (view change)." },
	{ "pharrier", "VR R", "The cabinet's right VR button (view change)." },
	{ "swracer", "", "Left and right sticks, up and down: the two throttle levers. Both forward to speed up, one further "
	                 "than the other to turn." },
	{ "swracer", "BOOST", "A burst of speed for a short time, three a race." },
	{ "swracer", "BRAKE", "The brake lever: slows the pod quickly." },
	{ "swracer", "LEFT BUTTON", "The cabinet's left button (menus)." },
	{ "swracer", "RIGHT BUTTON", "The cabinet's right button (menus)." },
	{ "sgnascar", "", "Left stick: steer. R2: gas, L2: brake. R1 and L1: shift up and down (N, then 1 to 4)." },
	{ "sgnascar", "VIEW CHANGE BUTTON", "Change the camera view." },
	{ "von4", "", "Left and right sticks: the two levers. Both forward to walk, one forward and one back to turn." },
	{ "von4", "LEFT-LEVER TRIGGER", "Fire the left-hand weapon (both triggers: the centre weapon)." },
	{ "von4", "RIGHT-LEVER TRIGGER", "Fire the right-hand weapon (both triggers: the centre weapon)." },
	{ "von4", "LEFT-LEVER TURBO", "Turbo: a dash, and a turbo attack with a trigger." },
	{ "von4", "RIGHT-LEVER TURBO", "Turbo: a dash, and a turbo attack with a trigger." },
	{ "von4", "P.I.B.", "Partner button: signals your teammate." },
	{ "atvtrack", "", "Left stick: the handlebar. R2: throttle." },
	{ "atvtrack", "LEFT BRAKE LEVER", "Brake (the left lever)." },
	{ "atvtrack", "RIGHT BRAKE LEVER", "Brake (the right lever)." },
	{ "gfootbal", "", "Left stick or D-pad: run. Right stick: kick the ball (sideways and forward)." },
	{ "footbpow14", "", "Left stick or D-pad: run. Right stick: kick the ball (sideways and forward)." },
	{ "footbpow14", "1P DRIBBLING", "Dribble." },
	{ "footbpow14", "1P DEFENSE", "Defend: tackle." },
	{ "smashdrv", "", "Left stick: steer." },
	{ "smashdrv", "ACCELERATOR", "Accelerate." },
	{ "smashdrv", "BRAKE", "Brake." },
	{ "smashdrv", "HORN", "Sound the horn." },
	{ "radikalb", "", "Left stick: steer. R2: accelerate, L2: brake." },
	{ "radikalb", "VIEW CHANGE", "Change the camera view." },
	{ "radikalb", "HANDLE UP", "Pull the handlebar back: lift the front wheel." },
	{ "radikalb", "ACCELERATOR", "Accelerate." },
	{ "radikalb", "BRAKE", "Brake." },
	{ "speedup", "", "Left stick: steer. R2: accelerate. R1 and L1: shift up and down (two gears)." },
	{ "speedup", "BRAKE", "Brake." },
	{ "speedup", "VIEW", "Change the camera view." },
	{ "surfplnt", "", "Left stick: the surfboard's joystick." },
	{ "rollext", "", "Left stick: steer." },
	{ "rollext", "LEFT BRAKE", "Brake (left)." },
	{ "rollext", "RIGHT BRAKE", "Brake (right)." },
	{ "rollext", "LEFT SMASH", "Hit a rival skater on your left." },
	{ "rollext", "RIGHT SMASH", "Hit a rival skater on your right." },
	{ "rollext", "VIEW CHANGE", "Change the camera view." },
};


static const char *button_help(const std::string &name)
{
	for (const ButtonHelp &help : BUTTON_HELP)
		if (button_family == help.family && name == help.name)
			return help.text;
	return "";
}

extern "C" const char *retro_odinstation_button_help(int index)
{
	return index >= 0 && index < static_cast<int>(buttons.list.size()) ? button_help(buttons.list[index].name) : "";
}

extern "C" const char *retro_odinstation_controls_help(void)
{
	return button_help("");
}

extern "C" int retro_odinstation_button_count(void)
{
	return static_cast<int>(buttons.list.size());
}

extern "C" const char *retro_odinstation_button_name(int index)
{
	return index >= 0 && index < static_cast<int>(buttons.names.size()) ? buttons.names[index].c_str() : "";
}

/* Which of the menu's choices a button is on: 0 to 7 a pad button, 8 none, -1 another (the D-pad) */
extern "C" int retro_odinstation_button_get(int index)
{
	if (index < 0 || index >= static_cast<int>(buttons.list.size()))
		return -1;
	const GameControl &control = buttons.list[index];
	const auto it = buttons.chosen.find(control.id);
	const int button = it != buttons.chosen.end() ? it->second : default_button(control);
	if (button < 0)
		return MENU_NONE;
	for (int c = 0; c < MENU_NONE; c++)
		if (static_cast<int>(MENU_PAD[c]) == button)
			return c;
	return -1;
}

extern "C" void retro_odinstation_button_set(int index, int choice)
{
	if (index < 0 || index >= static_cast<int>(buttons.list.size()) || choice < 0 || choice > MENU_NONE)
		return;
	const GameControl &control = buttons.list[index];
	buttons.chosen[control.id] = choice == MENU_NONE ? -1 : static_cast<int>(MENU_PAD[choice]);
	say(RETRO_LOG_INFO, "buttons: %s on %d", control.id.c_str(), buttons.chosen[control.id]);
	buttons_save();
}

extern "C" void retro_odinstation_buttons_reset(void)
{
	buttons.chosen.clear();
	buttons_save();
	say(RETRO_LOG_INFO, "buttons: back to the game list's");
}

/* Whether the game reads player 1's left stick as an analog control (a board's yaw, a wheel, a sight): then the
 * frontend leaves the D-pad alone when the stick moves (main.c), so that steering doesn't press the game's buttons
 * wired to the D-pad as well (Air Trix's LEFT and RIGHT) */
extern "C" int retro_odinstation_left_stick_analog(void)
{
	if (!running)
		return 0;
	for (const GameControl &control : running->game.controls)
		if (control.player == 0 && control.type == GameControl::Type::ANALOG)
			switch (control.role) {
			case Role::STEER: case Role::STICK_X: case Role::STICK_Y: case Role::GUN_X: case Role::GUN_Y:
				return 1;
			default: break;
			}
	return 0;
}

/* The most players the game at that path links on a split screen, 1 for none (src/core/host.c, as it loads) */
std::string set_of(const std::string &path);
extern "C" int retro_odinstation_most_linked(const char *path)
{
	return path ? static_cast<int>(most_linked(set_of(path))) : 1;
}

/* Whether the GPU draws three or four of the game's machines well within a frame at 3x: NASCAR Arcade, 3.5 ms at 2x for
 * four on a PS5. The others with so many haven't been timed there */
extern "C" int retro_odinstation_light_in_corners(const char *path)
{
	return path && set_of(path) == "sgnascar";
}

/* Whether the running game is linked cabinets on a split screen, which have no save states (the game menu) */
extern "C" int retro_odinstation_linked(void) { return running && running->board->machines() > 1; }

/* Whether the player on this controller has pedals (a gas or a brake on R2 / L2): Settings > Controls > Trigger
 * effects, Automatic, firms their triggers up like pedals (src/controls.c). Linked cabinets have a driver each */
extern "C" int retro_odinstation_has_pedals(int port)
{
	if (!running || port < 0)
		return 0;
	const int machines = static_cast<int>(running->board->machines());
	if (machines > 1 && port >= machines)
		return 0;
	const int player = machines > 1 ? 0 : port;
	for (const GameControl &control : running->game.controls)
		if (static_cast<int>(control.player) == player && (control.role == Role::ACCEL || control.role == Role::BRAKE))
			return 1;
	return 0;
}

/* Whether a racing wheel drives the game: those with a steering wheel or a handlebar (NASCAR Arcade, ATV Track, Smashing
 * Drive, Radikal Bikers, Speed Up, Rolling Extreme, and Surf Planet's board, steered the same way). Star Wars Racer
 * stays on the two sticks, its two throttle levers. */
static bool takes_wheel(const Game &game)
{
	if (game.family() == "swracer")
		return false;
	for (const GameControl &control : game.controls)
		if (control.player == 0 && control.type == GameControl::Type::ANALOG && control.role == Role::STEER)
			return true;
	return false;
}

extern "C" int retro_odinstation_takes_wheel(void)
{
	return running && takes_wheel(running->game);
}

/* The wheel now, before each frame: on 0 without one, 1 driving, 2 with the pad's stick steering in its place; steer -32767 to 32767, the pedals 0 to 0xFFFF */
extern "C" void retro_odinstation_wheel(int on, int steer, int gas, int brake, int paddle_left, int paddle_right)
{
	wheel.on = on && retro_odinstation_takes_wheel();
	wheel.steers = wheel.on && on == 1;
	wheel.steer = std::clamp(steer, -32767, 32767);
	wheel.gas = std::clamp(gas, 0, 0xFFFF);
	wheel.brake = std::clamp(brake, 0, 0xFFFF);
	wheel.paddle_left = paddle_left != 0;
	wheel.paddle_right = paddle_right != 0;
}

/* What its motor is to do: the force -1000 to 1000, right positive, and the shake 0 to 1000. False when the game has no
 * motor to turn it: the wheel's own spring centres it then */
extern "C" int retro_odinstation_wheel_feel(int *force, int *shake)
{
	*force = wheel.force;
	*shake = wheel.shake;
	return wheel.motor;
}

/* The lines of the board's own picture (480, 432, 384), whatever the internal resolution: the frontend's scanlines and
 * integer scaling go by them (src/main.c, app_draw_game) */
extern "C" int retro_odinstation_lines(void)
{
	return running ? static_cast<int>(running->board->lines()) : 0;
}

/* An analog control's ADC channel, 0 to 0xFFFF, as Odin's ControlPanel::channel makes it from a gamepad: a stick
 * from its centre, a pedal from released, turned over when the control's low end is the axis's far one */
uint16_t channel(const GameControl &control)
{
	const unsigned port = port_of(control);
	const bool over = GameControl::turned_over(control.low);
	const auto stick = [&](unsigned index, unsigned id) {
		const int value = input_state_cb(port, RETRO_DEVICE_ANALOG, index, id);
		return static_cast<uint16_t>(std::clamp(over ? 0x8000 - value : 0x8000 + value, 0, 0xFFFF));
	};
	const auto pedal = [&](unsigned id) {
		int value = input_state_cb(port, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_BUTTON, id);
		if (value == 0 && input_state_cb(port, RETRO_DEVICE_JOYPAD, 0, id)) /* (not the wheel's pedal) */
			value = 0x7FFF;
		const int word = std::max(value, 0) * 0xFFFF / 0x7FFF;
		return static_cast<uint16_t>(over ? 0xFFFF - word : word);
	};
	const auto further = [&](int foot, unsigned id) {
		const uint16_t own = static_cast<uint16_t>(over ? 0xFFFF - foot : foot);
		return over ? std::min(own, pedal(id)) : std::max(own, pedal(id));
	};

	const auto gun = [&](unsigned id) {
		const int value = input_state_cb(port, RETRO_DEVICE_LIGHTGUN, 0, id);
		return static_cast<uint16_t>(std::clamp(over ? 0x8000 - value : 0x8000 + value, 0, 0xFFFF));
	};

	if (port == 0 && wheel.on)
		switch (control.role) {
		case Role::STEER:
			if (!wheel.steers)
				break;
			return static_cast<uint16_t>(std::clamp(over ? 0x8000 - wheel.steer : 0x8000 + wheel.steer, 0, 0xFFFF));
		/* the further pressed of the wheel's pedal and the pad's trigger */
		case Role::ACCEL: return further(wheel.gas, RETRO_DEVICE_ID_JOYPAD_R2);
		case Role::BRAKE: return further(wheel.brake, RETRO_DEVICE_ID_JOYPAD_L2);
		default: break;
		}
	if (control.role == Role::GUN_X && gun_in(port))
		return gun(RETRO_DEVICE_ID_LIGHTGUN_SCREEN_X);
	if (control.role == Role::GUN_Y && gun_in(port))
		return gun(RETRO_DEVICE_ID_LIGHTGUN_SCREEN_Y);
	switch (control.role) {
	case Role::STEER: case Role::STICK_X: case Role::GUN_X:
		return stick(RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_X);
	case Role::STICK_Y: case Role::GUN_Y:
		return stick(RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_Y);
	case Role::STICK2_X: return stick(RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_X);
	case Role::STICK2_Y: return stick(RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_Y);
	case Role::ACCEL: return pedal(RETRO_DEVICE_ID_JOYPAD_R2);
	case Role::BRAKE: return pedal(RETRO_DEVICE_ID_JOYPAD_L2);
	default:
		if (control.low == GameControl::Low::RELEASED)
			return 0x0000;
		return control.low == GameControl::Low::PRESSED ? 0xFFFF : 0x8000;
	}
}

/* Player 1's own D-pad, as the frontend reads it before a stick or a mapping drives it (retro_odinstation_dpad), and
 * only while the game's Enable Test Menu is on (the frontend hands neither otherwise): the TEST and SERVICE buttons',
 * so that a stick pushed up (a lever, a handlebar) never opens the test menu */
static std::atomic<bool> dpad_up{ false }, dpad_down{ false };

extern "C" void retro_odinstation_dpad(int up, int down)
{
	dpad_up = up != 0;
	dpad_down = down != 0;
}

/* The board's TEST and SERVICE buttons, as Supermodel-PS5's: a press of D-pad up presses TEST and a press of D-pad
 * down presses SERVICE, each for a few frames. Called once a frame; `service` true while SERVICE is pressed. */
struct TestButton {
	unsigned test_frames = 0, service_frames = 0;
	bool up_was = false, down_was = false;
	bool frame(bool &service)
	{
		const bool up = dpad_up, down = dpad_down;
		if (up && !up_was) {
			test_frames = 8;
			say(RETRO_LOG_INFO, "D-pad up: TEST");
		}
		if (down && !down_was) {
			service_frames = 8;
			say(RETRO_LOG_INFO, "D-pad down: SERVICE");
		}
		up_was = up;
		down_was = down;
		service = service_frames > 0;
		if (service_frames)
			service_frames--;
		if (!test_frames)
			return false;
		test_frames--;
		return true;
	}
};
static TestButton test_button;

uint8_t adc(const std::array<uint8_t, 2> &span, uint16_t value)
{
	return static_cast<uint8_t>(span[0] + (span[1] - span[0]) * (value / 65535.0) + 0.5);
}

HikaruBoard::HikaruBoard(std::unique_ptr<Hikaru> made, const Game &game, const std::string &saves, unsigned number,
                         odin::LinkStep *step)
	: board(std::move(made))
{
	if (step)
		cable = &board->set_memory_link(number, *step);
	pad.linked = step != nullptr;
	pad.controls = game.controls;
	board->set_panel(&pad);
	screen.owner = this;
	board->set_screen(&screen);
	if (!saves.empty()) {
		std::string folder = saves + "/" + game.name;
		if (step) {
			std::error_code error;
			folder += "/linked-" + std::to_string(number);
			std::filesystem::create_directories(folder, error);
		}
		board->keep_in(odin::SaveFolder(folder));
	}
	board->reset();
	width = odin::SCREEN_WIDTH;
	height = odin::SCREEN_HEIGHT;
	black.assign(size_t{ width } * height, 0xFF000000u);
	fps = 1e9 / static_cast<double>(board->frame_nanoseconds());
	sample_rate = 44100; /* the AICA's */
}

/* A frame as Odin's play loop runs it (session.cpp, Display): the renderer's display list started, the board's frame,
 * then what it left drawn into the card's window image at the hardware's size. Without a renderer the display list
 * still starts over each frame: else it only grows, by every frame's vertices, until memory runs out (Air Trix: a
 * crash in operator new about a minute in). */
void HikaruBoard::run_frame()
{
	if (!renderer) {
		odin::Antarctic &gpu = board->gpu().antarctic();
		gpu.begin_list();
		board->run_frame();
		gpu.end_open_mesh();
		return;
	}
	using clock = std::chrono::steady_clock;
	const auto us = [](clock::duration d) {
		return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(d).count());
	};
	/* A new internal resolution, the drawing thread at rest: the pictures kept are carried over. The frame taken last is
	 * drawn at it already. */
	renderer->set_upscale_mode(look.flat);
	renderer->set_scale(look.scale);
	/* The frame taken last is drawn while the board runs this one. Whether it was is kept now: a texture write
	 * in the board's frame waits for the drawing (finish), which clears `posted` (dev29's black frames). */
	const bool drawn = taken;
	if (taken) {
		taken = false;
		posted = true;
		sent = false;
		drawing->post([this, us] {
			const clock::time_point began = clock::now();
			gpu_clock.begin();
			renderer->draw_frame();
			const clock::time_point drawn = clock::now();
			sent = vk_send_frame();
			const uint64_t took = us(drawn - began), sending = us(clock::now() - drawn);
			times.draw += took;
			if (took > times.draw_worst)
				times.draw_worst = took;
			times.send += sending;
			if (sending > times.send_worst)
				times.send_worst = sending;
		});
	}
	const clock::time_point begin_at = clock::now();
	renderer->begin_frame();
	const clock::time_point began = clock::now();
	board->run_frame();
	const clock::time_point ran = clock::now();
	finish();
	const uint64_t ran_us = us(ran - began), waited_us = us(clock::now() - ran);
	/* Its picture to the host, then this frame taken (the drawing thread at rest) */
	const clock::time_point hand_at = clock::now();
	handed = drawn && sent && vk_set_image();
	if (drawn)
		renderer->frame_shown();
	const clock::time_point take_at = clock::now();
	renderer->take_frame(board->frame(), odin::Renderer::WIDTH * look.scale, odin::Renderer::HEIGHT * look.scale);
	taken = true;
	times.begin += us(began - begin_at);
	times.hand += us(take_at - hand_at);
	times.take += us(clock::now() - take_at);
	if (!handed)
		times.unshown++;

	times.frames++;
	times.board += ran_us;
	times.board_worst = std::max(times.board_worst, ran_us);
	times.wait += waited_us;
	times.wait_worst = std::max(times.wait_worst, waited_us);
	/* The whole retro_run before this one, and what of it was not the board's */
	if (retro_run_us) {
		times.run += retro_run_us;
		times.run_worst = std::max(times.run_worst, retro_run_us);
		const uint64_t rest = retro_run_us > last_board_us ? retro_run_us - last_board_us : 0;
		times.rest += rest;
		times.rest_worst = std::max(times.rest_worst, rest);
	}
	last_board_us = ran_us;
	if (times.frames == 240)
		tell_times();
}

/* One of linked cabinets: LinkedBoard draws the frame taken last while the machines run the next */
void HikaruBoard::before_frame()
{
	if (!renderer) {
		board->gpu().antarctic().begin_list();
		return;
	}
	renderer->begin_frame();
}

void HikaruBoard::run_machine()
{
	board->run_frame();
	finish();
}

void HikaruBoard::after_frame(unsigned window_w, unsigned window_h)
{
	if (!renderer) {
		board->gpu().antarctic().end_open_mesh();
		return;
	}
	if (taken)
		renderer->frame_shown();
	renderer->take_frame(board->frame(), window_w, window_h);
	taken = true;
}

void HikaruBoard::draw_at(odin::PictureRect place, unsigned, unsigned)
{
	renderer->set_place(place);
	renderer->draw_frame();
	drawn_now();
}

/* A line in the log for the last 240 frames: where the time of a frame went, and the mesh programs compiled while
 * the game ran (each a stall of the drawing) */
void HikaruBoard::tell_times()
{
	const double n = times.frames;
	const auto ms = [n](uint64_t total_us) { return static_cast<double>(total_us) / 1000.0 / n; };
	const auto worst = [](uint64_t us) { return static_cast<double>(us) / 1000.0; };
	uint64_t parts[5];
	board->stats_ns(parts);
	char split[160] = "";
	if (parts[0] != times.parts_at[0]) {
		double part_ms[5];
		for (unsigned i = 0; i < 5; i++) {
			part_ms[i] = static_cast<double>(parts[i] - times.parts_at[i]) / 1e6 / n;
			times.parts_at[i] = parts[i];
		}
		std::snprintf(split, sizeof(split), " (master SH-4 %.1f, slave %.1f, chips %.1f, MIE %.1f, sound %.1f)",
		              part_ms[0], part_ms[1], part_ms[2], part_ms[3], part_ms[4]);
	}
	const unsigned compiled = renderer ? renderer->programs_compiled() : 0;
	say(RETRO_LOG_INFO,
	    "frames: the core %.1f ms a frame (worst %.1f), the board %.1f (worst %.1f)%s, the rest %.1f (worst %.1f); "
	    "of it: list %.1f, hand over %.1f, take %.1f, controls %.1f, picture and sound to the host %.1f; "
	    "on the drawing thread: drawing %.1f (worst %.1f), sending %.1f (worst %.1f), waited for %.1f (worst %.1f); "
	    "%u mesh programs compiled, %llu frames with no new picture",
	    ms(times.run), worst(times.run_worst), ms(times.board), worst(times.board_worst), split, ms(times.rest),
	    worst(times.rest_worst), ms(times.begin), ms(times.hand), ms(times.take), ms(retro_controls_us),
	    ms(retro_out_us), ms(times.draw.load()), worst(times.draw_worst.load()), ms(times.send.load()),
	    worst(times.send_worst.load()), ms(times.wait), worst(times.wait_worst), compiled - times.compiled,
	    static_cast<unsigned long long>(times.unshown));
	retro_controls_us = retro_out_us = 0;
	times.begin = times.hand = times.take = times.unshown = 0;
	times.compiled = compiled;
	times.frames = 0;
	times.board = times.board_worst = times.wait = times.wait_worst = 0;
	times.run = times.run_worst = times.rest = times.rest_worst = 0;
	times.draw = 0;
	times.draw_worst = 0;
	times.send = 0;
	times.send_worst = 0;
}

/* The renderer on the host's card (null: none, the card is going); the mesh programs of the game made ready first,
 * from Odin's list for it and the one kept from earlier runs, so that the game does not stutter when it first draws
 * with each */
void HikaruBoard::attach_renderer(odin::HostGraphics *graphics)
{
	finish();
	taken = handed = false;
	screen.renderer = nullptr;
	renderer.reset();
	if (!graphics)
		return;
	if (!drawing)
		drawing = std::make_unique<odin::Worker>();
	odin::Renderer::Memory memory;
	memory.fb = board->framebuffer_ram();
	memory.fb_writes = &board->framebuffer_writes();
	memory.texram[0] = board->texture_ram(0);
	memory.texram[1] = board->texture_ram(1);
	odin::Renderer::Options options{};
	options.list_dump = -1; /* none: 0 has every list hashed for the log, each frame */
	const std::string &game = board->game_name();
	if (!assets_folder.empty())
		if (FILE *f = std::fopen((assets_folder + "/shaders/" + game + ".txt").c_str(), "rb")) {
			std::fclose(f);
			options.programs_seed = assets_folder + "/shaders/" + game + ".txt";
		}
	if (!saves_folder.empty()) {
		std::error_code error;
		std::filesystem::create_directories(saves_folder + "/odin-shaders", error);
		std::filesystem::create_directories(saves_folder + "/odin-programs", error);
		options.programs_kept = saves_folder + "/odin-shaders/" + game + ".txt";
		options.programs_made = saves_folder + "/odin-programs";
	}
	renderer = std::make_unique<odin::Renderer>(*graphics, memory, options);
	renderer->set_gpu(&board->gpu());
	renderer->set_upscale_mode(look.flat);
	renderer->set_scale(look.scale);
	screen.renderer = renderer.get();
	unsigned total = 0;
	renderer->prepare_programs([&](unsigned done, unsigned all) { total = all; (void)done; });
	say(RETRO_LOG_INFO, "the Hikaru renderer is on the GPU (%u mesh programs made ready)", total);
	times.compiled = renderer->programs_compiled();
}

/* The pictures the renderer keeps, one item each, then its four counters (Odin's Display::save_pictures); black
 * ones while there is no renderer, so that a state has the same items either way */
bool HikaruBoard::Screen::save_pictures(odin::StateFile &state)
{
	std::vector<uint8_t> pictures(odin::Renderer::PICTURES * odin::Renderer::PICTURE_SIZE);
	odin::Renderer::Counters counters = {};
	owner->finish();
	if (renderer)
		renderer->save(pictures, counters);
	for (unsigned i = 0; i < odin::Renderer::PICTURES; i++)
		if (!state.put(&pictures[i * odin::Renderer::PICTURE_SIZE], static_cast<uint32_t>(odin::Renderer::PICTURE_SIZE)))
			return false;
	return state.put(counters.num_lists) && state.put(counters.shown) && state.put(counters.next) &&
	       state.put(counters.launched);
}

bool HikaruBoard::Screen::load_pictures(odin::StateFile &state)
{
	std::vector<uint8_t> pictures(odin::Renderer::PICTURES * odin::Renderer::PICTURE_SIZE);
	odin::Renderer::Counters counters = {};
	for (unsigned i = 0; i < odin::Renderer::PICTURES; i++)
		if (!state.get(&pictures[i * odin::Renderer::PICTURE_SIZE], static_cast<uint32_t>(odin::Renderer::PICTURE_SIZE)))
			return false;
	if (!state.get(counters.num_lists) || !state.get(counters.shown) || !state.get(counters.next) ||
	    !state.get(counters.launched))
		return false;
	owner->finish();
	owner->taken = false;
	if (renderer)
		renderer->load(pictures, counters);
	return true;
}

/* libretro's context_reset: the host's card is ready (vk_create_device made the device), the renderer goes on it */
void vk_context_reset()
{
	vk_host = nullptr;
	if (!environ_cb(RETRO_ENVIRONMENT_GET_HW_RENDER_INTERFACE, &vk_host) || !vk_host ||
	    vk_host->interface_type != RETRO_HW_RENDER_INTERFACE_VULKAN || !vk_card) {
		say(RETRO_LOG_WARN, "no Vulkan interface from the host: the picture stays black");
		vk_host = nullptr;
		return;
	}
	vk_graphics = std::make_unique<LibretroGraphics>(*vk_card);
	gpu_clock.start();
	if (running)
		running->board->attach_renderer(vk_graphics.get());
}

void vk_context_destroy()
{
	if (running)
		running->board->attach_renderer(nullptr);
	gpu_clock.stop();
	vk_graphics.reset();
	vk_card.reset();
	vk_host = nullptr;
}

void GpuClock::start()
{
	stop();
	const auto load = [](const char *name) { return vk_host->get_device_proc_addr(vk_host->device, name); };
	create = reinterpret_cast<PFN_vkCreateQueryPool>(load("vkCreateQueryPool"));
	destroy = reinterpret_cast<PFN_vkDestroyQueryPool>(load("vkDestroyQueryPool"));
	results = reinterpret_cast<PFN_vkGetQueryPoolResults>(load("vkGetQueryPoolResults"));
	reset = reinterpret_cast<PFN_vkCmdResetQueryPool>(load("vkCmdResetQueryPool"));
	stamp = reinterpret_cast<PFN_vkCmdWriteTimestamp>(load("vkCmdWriteTimestamp"));
	idle = reinterpret_cast<PFN_vkDeviceWaitIdle>(load("vkDeviceWaitIdle"));
	const VkPhysicalDeviceLimits &limits = vk_card->limits();
	tick_ns = limits.timestampPeriod;
	if (!create || !destroy || !results || !reset || !stamp || !idle || !limits.timestampComputeAndGraphics || tick_ns <= 0)
		return;
	VkQueryPoolCreateInfo info{};
	info.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
	info.queryType = VK_QUERY_TYPE_TIMESTAMP;
	info.queryCount = 2 * SLOTS;
	if (create(vk_host->device, &info, nullptr, &pool) != VK_SUCCESS)
		pool = VK_NULL_HANDLE;
}

void GpuClock::stop()
{
	if (pool && vk_host) {
		idle(vk_host->device);
		destroy(vk_host->device, pool, nullptr);
	}
	*this = {};
}

/* Before the first command of a frame: the slot's last times read, then its first one written */
void GpuClock::begin()
{
	if (!pool)
		return;
	const VkCommandBuffer cb = vk_card->commands();
	uint64_t times[2];
	slot = next++ % SLOTS;
	if (written[slot] && results(vk_host->device, pool, 2 * slot, 2, sizeof(times), times, sizeof(times[0]),
	                             VK_QUERY_RESULT_64_BIT) == VK_SUCCESS && times[1] >= times[0]) {
		const double ms = static_cast<double>(times[1] - times[0]) * tick_ns / 1e6;
		total_ms += ms;
		worst_ms = std::max(worst_ms, ms);
		frames++;
	}
	written[slot] = false;
	reset(cb, pool, 2 * slot, 2);
	stamp(cb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, pool, 2 * slot);
	open = true;
}

void GpuClock::end()
{
	if (!pool || !open)
		return;
	stamp(vk_card->commands(), VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, pool, 2 * slot + 1);
	written[slot] = true;
	open = false;
}

/* The frame Odin drew, in the card's window image, to the host: made readable by its shaders, the commands sent,
 * the image handed over */
bool vk_hand_over()
{
	return vk_send_frame() && vk_set_image();
}

/* The commands of the frame sent, the window image made readable by the host's shaders first (on the drawing thread,
 * inside retro_run: the queue is the host's outside it) */
bool vk_send_frame()
{
	if (!vk_host || !vk_card)
		return false;
	odin::vk::Image &window = vk_card->window_image();
	if (!window.image)
		return false;
	vk_card->barrier(vk_card->commands(), window, odin::vk::SAMPLED);
	gpu_clock.end();
	vk_card->end_frame({});
	return true;
}

/* The window image to the host (set_image), once its commands are sent */
bool vk_set_image()
{
	if (!vk_host || !vk_card)
		return false;
	odin::vk::Image &window = vk_card->window_image();
	if (!window.image)
		return false;
	retro_vulkan_image image{};
	image.image_view = window.view;
	image.image_layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
	image.create_info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
	image.create_info.image = window.image;
	image.create_info.viewType = VK_IMAGE_VIEW_TYPE_2D;
	image.create_info.format = VK_FORMAT_R8G8B8A8_UNORM;
	image.create_info.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
	vk_host->set_image(vk_host->handle, &image, 0, nullptr, vk_card->queue_family());
	return true;
}

bool Board::handed_over() { return vk_hand_over(); }

/* Gaelco's PowerVR board (Odin's atvtrack_play.cpp): ATV Track, Gaelco Football (REF. 020419), Smashing Drive
 * (REF. 010131). Two SH-4s through Odin's code generation; the Neon 250's scenes drawn by Odin's Vulkan drawing
 * (draw_pmx) on the host's GPU, as the Hikaru's. Its sound: the DAC's left and right (the woofer channel is not mixed
 * in yet). Gaelco Football's ball: kicked with the right stick (read_controls). */
struct PmxBoard final : Cabinet {
	PmxBoard(const Game &game, const std::string &saves);
	~PmxBoard() override
	{
		if (!kept.empty())
			board->save_kept(kept);
	}
	void reset() override { board->reset(); }
	void run_frame() override;
	const std::vector<uint32_t> &picture() const override { return black; }
	const std::vector<int16_t> &sound() const override { return board->sound(); }
	bool save_state(const std::string &path) override { return board->save_state(path); }
	bool load_state(const std::string &path) override { return board->load_state(path); }
	void set_switches(const std::array<uint16_t, 4> &switches) override
	{
		std::array<uint8_t, 4> bytes{};
		for (unsigned i = 0; i < 4; i++)
			bytes[i] = static_cast<uint8_t>(switches[i]);
		/* Smashing Drive's volume, set at each power-on as an operator would (Odin's start_volume, standard 75):
		 * VOLUME - held down to 0, then VOLUME + */
		const unsigned frame = board->frame(), up_from = VOLUME_FROM + volume_down + VOLUME_GAP;
		if (volume_down && frame >= VOLUME_FROM && frame < VOLUME_FROM + volume_down)
			bytes[0] |= 1u << 2;
		else if (volume_down && frame >= up_from && frame < up_from + volume_up)
			bytes[0] |= 1u << 0;
		board->set_switches(bytes);
	}
	void set_analog(const std::array<uint8_t, 4> &analog) override { board->set_analog(analog); }
	/* Gaelco Football's ball, as Odin's atvtrack_play.cpp kicks it */
	odin::BallKick make_kick() const override { return odin::BallKick(odin::AtvTrack::BALL_AT_REST, 200.0f); }
	void set_balls(const std::array<odin::BallKick::Sensors, 2> &sensors, const std::array<bool, 2> &kicked) override
	{
		board->set_ball_sensors(sensors, kicked);
	}
	bool draws_on_gpu() const override { return true; }
	void attach_renderer(odin::HostGraphics *graphics) override;
	bool drew() const override { return screen.drawing != nullptr; }
	void link_in_memory(unsigned, odin::LinkStep &step) override { cable = &board->set_memory_link(step); }
	void join(Cabinet &next) override { cable->join(*static_cast<PmxBoard &>(next).cable); }
	void pass_on() override { words += cable->pass_on(); }
	uint64_t passed() const override { return words; }
	bool take_place(const Game::Link &link, unsigned value) override
	{
		return link.seat_in == Game::Link::In::FLASH
		           ? board->set_flash_setting(link.seat_byte, link.seat_shift, link.seat_bits, static_cast<uint8_t>(value))
		           : board->set_nand_setting(link.seat_byte, link.seat_shift, link.seat_bits, static_cast<uint8_t>(value));
	}
	void load_kept(const std::string &path) override { board->load_kept(path); }
	void save_kept(const std::string &path) override { board->save_kept(path); }
	void run_machine() override;
	void draw_scene();
	bool on_the_card() const override { return screen.drawing != nullptr; }
	void draw_at(odin::PictureRect place, unsigned window_w, unsigned window_h) override;
	odin::GaelcoLink *cable = nullptr;
	uint64_t words = 0;
	odin::PmxScene scene; /* of the last frame, until it is drawn */

	static constexpr unsigned VOLUME_FROM = 60, VOLUME_DOWN_FRAMES = 200, VOLUME_GAP = 10, VOLUME_UP_STANDARD = 147;
	Feel feel() override;
	bool wheel_motor = false;
	std::array<uint8_t, 3> outputs{};
	std::array<uint8_t, 20> levels{};
	std::unique_ptr<odin::AtvTrack> board;
	SceneScreen screen;
	std::string kept, game_name;
	unsigned volume_down = 0, volume_up = 0;
	std::vector<uint32_t> black;
};

std::unique_ptr<odin::AtvTrack> make_pmx_board(const Game &game)
{
	if (game.machine == "smashdrv") {
		const std::span<const uint8_t> program = game.section("program");
		return std::make_unique<odin::Ref010131>(
			odin::AtvTrack::rom_of(game.section("sdra"), game.section("sdrb"), game.section("sdrc")),
			std::vector<uint8_t>(program.begin(), program.end()));
	}
	std::array<std::vector<uint8_t>, odin::NandBank::CHIPS> nand;
	for (unsigned c = 0; c < odin::NandBank::CHIPS; c++) {
		const std::span<const uint8_t> chip = game.section("nand" + std::to_string(c));
		nand[c].assign(chip.begin(), chip.end());
	}
	return std::make_unique<odin::Ref020419>(std::move(nand), game.section("fpga"));
}

PmxBoard::PmxBoard(const Game &game, const std::string &saves) : board(make_pmx_board(game)), game_name(game.name)
{
	wheel_motor = game.wheel_motor;
	board->set_name(game.name);
	board->set_verbose(false);
	board->set_motion_platform(game.motion_platform);
	if (!saves.empty()) {
		std::error_code error;
		std::filesystem::create_directories(saves + "/" + game.name, error);
		kept = saves + "/" + game.name + "/kept.bin";
		board->load_kept(kept);
	}
	board->reset();
	board->set_wide(0);
	if (game.machine == "smashdrv") {
		volume_down = VOLUME_DOWN_FRAMES;
		volume_up = VOLUME_UP_STANDARD;
	}
	width = odin::Pmx1::WIDTH;
	height = odin::Pmx1::HEIGHT;
	black.assign(size_t{ width } * height, 0xFF000000u);
	/* a frame is one of the DAC feed's, 59.39 a second in the three games (AtvTrack::run_frame): at 60 the game ran
	 * 1% fast, and its sound came faster than the host played it (ATV Track's queue grew to 200 ms) */
	fps = 59.39;
	sample_rate = odin::AtvTrack::DAC_RATE;
	/* the operator panel, the same pins on every board (atvtrack_play.cpp) */
	coin = { 0, 5 };
	service = { 0, 1 };
	test = { 0, 3 };
}

/* The Neon 250's drawing on the host's card (null: none, the card is going), the programs of the game's lists made
 * ready first (Odin's Display::attach_scenes) */
void PmxBoard::attach_renderer(odin::HostGraphics *graphics)
{
	screen.attach(graphics);
	if (!graphics)
		return;
	const std::unique_ptr<odin::Drawing> &drawing = screen.drawing;
	std::string seed, kept_list;
	if (!assets_folder.empty())
		seed = assets_folder + "/shaders/" + game_name + ".txt";
	if (!saves_folder.empty()) {
		std::error_code error;
		std::filesystem::create_directories(saves_folder + "/odin-shaders", error);
		std::filesystem::create_directories(saves_folder + "/odin-programs", error);
		kept_list = saves_folder + "/odin-shaders/" + game_name + ".txt";
		drawing->keep_programs_in(saves_folder + "/odin-programs");
	}
	std::vector<uint64_t> keys;
	for (const std::string *list : { &seed, &kept_list }) {
		if (list->empty())
			continue;
		if (FILE *f = std::fopen(list->c_str(), "rb"))
			std::fclose(f);
		else
			continue;
		for (const uint64_t key : odin::read_pmx_list(*list))
			if (std::find(keys.begin(), keys.end(), key) == keys.end())
				keys.push_back(key);
	}
	drawing->set_size(look.scale, 0);
	drawing->prepare_pmx(keys, [](unsigned, unsigned) {});
	if (!kept_list.empty())
		drawing->list_pmx_in(kept_list);
	say(RETRO_LOG_INFO, "the PowerVR scenes are drawn on the GPU (%u programs made ready: %u read back, %u compiled)",
	    static_cast<unsigned>(keys.size()), drawing->programs_read_back(), drawing->programs_compiled());
}

/* ATV Track's platform and Smashing Drive's seat and wheel motors, as atvtrack_play.cpp: the system pins, then the
 * motor DAC's four channels as outputs 17 to 20, how hard each drives; the wheel motor's two channels, one each way */
Board::Feel PmxBoard::feel()
{
	outputs.fill(0);
	levels.fill(0);
	for (unsigned bit = 0; bit < 11; bit++)
		if (board->system_pins() & 1u << bit) {
			outputs[bit / 8] = static_cast<uint8_t>(outputs[bit / 8] | 0x80u >> (bit % 8));
			levels[bit] = 255;
		}
	const auto &motors = board->motors();
	for (unsigned channel = 0; channel < 4; channel++) {
		levels[16 + channel] = motors[channel];
		if (motors[channel])
			outputs[2] = static_cast<uint8_t>(outputs[2] | 0x80u >> channel);
	}
	std::optional<int> torque;
	if (wheel_motor)
		torque = (static_cast<int>(motors[0]) - static_cast<int>(motors[1])) * odin::DriveBoard::MOST / 255;
	return { outputs, levels, torque, std::nullopt, {} };
}

/* A frame as atvtrack_play.cpp runs it: the board's frame, then its scene drawn when it rendered one, and the
 * picture into the card's window image at the internal resolution (black while the DAC blanks) */
void PmxBoard::run_machine()
{
	/* Native needs geometry shaders: Snap without them, as Odin's play loop */
	odin::Drawing *const drawing = screen.drawing.get();
	const bool native = look.flat == odin::DisplayUpscaleMode::NATIVE;
	const odin::DisplayUpscaleMode flat = native && !(drawing && drawing->draws_native()) ? odin::DisplayUpscaleMode::SNAP
	                                                                                     : look.flat;
	board->set_look(look.scale, static_cast<unsigned>(flat), drawing && drawing->sorts_per_pixel());
	board->run_frame();
	scene = board->take_scene();
}

void PmxBoard::draw_scene()
{
	if (scene.rendered) {
		screen.size();
		screen.drawing->draw_pmx(scene, 1);
	}
}

void PmxBoard::run_frame()
{
	run_machine();
	if (!screen.drawing || !vk_card)
		return;
	gpu_clock.begin();
	draw_scene();
	screen.show(board->dac_blanked());
}

void PmxBoard::draw_at(odin::PictureRect place, unsigned window_w, unsigned window_h)
{
	draw_scene();
	if (!board->dac_blanked())
		screen.show_at(place, window_w, window_h);
}

/* Linked cabinets on a split screen, two side by side, three or four in two rows: a machine for each player, all running
 * the same game, their link's cables joined in memory (cores/odin/patches/linked-*.patch). A frame runs them side by side,
 * a thread each. The Gaelco 3D machines exchange what they sent between the frames; the others' programs don't wait that
 * long, and meet many times a frame (LinkStep). Their pictures are drawn one after the other, the Hikaru's while the
 * machines run the next frame. As Supermodel-PS5's CLinkedModel3.
 *
 * A cabinet's place in the link is a setting the game keeps (Game::Link). Gaelco's first machine's settings are kept in a
 * file of their own (<saves>/<set>/linked.bin, at first the single machine's), and every machine starts from it with its
 * own place put in; each Hikaru has a folder of its own (<saves>/<set>/linked-<n>). A game that has kept no settings yet
 * writes them first; then the machines start again. */
struct LinkedBoard final : Board {
	static constexpr unsigned SETTLED = 60; /* frames the settings have been there before the machines restart */

	using Make = std::function<std::unique_ptr<Cabinet>(unsigned number, odin::LinkStep &step)>;
	/* `file`: where Gaelco's settings are kept; `make` may give none */
	LinkedBoard(const Game &game, const std::string &file, unsigned players, const Make &make);
	~LinkedBoard() override;
	bool made() const { return !cabinets.empty(); }
	void reset() override;
	void run_frame() override;
	bool draws_on_gpu() const override { return cabinets[0]->draws_on_gpu(); }
	void attach_renderer(odin::HostGraphics *graphics) override;
	bool drew() const override { return on_card; }
	bool handed_over() override { return cabinets[0]->draws_behind() ? handed : Board::handed_over(); }
	const std::vector<uint32_t> &picture() const override { return joined; }
	const std::vector<int16_t> &sound() const override { return mixed; }
	/* what is on its way between the cabinets is in no state */
	bool save_state(const std::string &) override { return false; }
	bool load_state(const std::string &) override { return false; }
	void set_switches(const std::array<uint16_t, 4> &) override {} /* (each machine's own) */
	void set_analog(const std::array<uint8_t, 4> &) override {}
	Feel feel() override { return cabinets[0]->feel(); }
	unsigned machines() const override { return static_cast<unsigned>(cabinets.size()); }
	Board &machine(unsigned n) override { return *cabinets[n]; }

private:
	bool build();
	bool take_places();
	unsigned columns() const { return 2; }
	unsigned rows() const { return machines() > 2 ? 2 : 1; }
	void run_machines();
	void draw(unsigned scale);
	void draw_behind();
	void join_pictures();
	void mix();
	void pass_on()
	{
		for (const auto &cabinet : cabinets)
			cabinet->pass_on();
	}
	unsigned window_w(unsigned scale) const { return (odin::SCREEN_WIDTH * columns() + LINKED_GAP * (columns() - 1)) * scale; }
	unsigned window_h(unsigned scale) const { return (odin::SCREEN_HEIGHT * rows() + LINKED_GAP * (rows() - 1)) * scale; }

	Game::Link link;
	std::string kept;
	Make make;
	unsigned players;
	odin::HostGraphics *card = nullptr;
	/* The Hikaru started again in place, once its game has run, stays black: it is built again, as Odin does */
	bool build_again = false, has_run = false;
	odin::LinkStep step;
	std::vector<std::unique_ptr<Cabinet>> cabinets;
	std::vector<std::unique_ptr<odin::Worker>> threads; /* of the second machine on: the first runs on the caller's */
	std::unique_ptr<odin::Worker> drawing;              /* draws behind the machines */
	std::vector<uint32_t> joined;
	std::vector<std::vector<int16_t>> waiting; /* each machine's sound not mixed yet */
	std::vector<int16_t> mixed;
	bool placed = false, on_card = false;
	unsigned settled = 0;
	unsigned taken_scale = 0; /* of the frames taken, to be drawn behind the next (0: none) */
	bool handed = false;
	std::atomic<bool> sent{ false };
	/* for the log */
	std::vector<uint64_t> board_us;
	uint64_t total_us = 0, worst_us = 0, frames = 0, all_us = 0, draw_us = 0;
};

LinkedBoard::LinkedBoard(const Game &game, const std::string &file, unsigned asked, const Make &maker)
	: link(game.link), make(maker), players(asked), step([this] { pass_on(); })
{
	std::error_code error;
	if (!file.empty()) {
		kept = std::filesystem::path(file).parent_path().string() + "/linked.bin";
		if (!std::filesystem::exists(kept, error))
			std::filesystem::copy_file(file, kept, error);
	}
	if (!build())
		return;
	for (unsigned i = 1; i < players; i++)
		threads.push_back(std::make_unique<odin::Worker>());
	if (cabinets[0]->draws_behind())
		drawing = std::make_unique<odin::Worker>();
	waiting.resize(players);
	board_us.resize(players);
	const Cabinet &first = *cabinets[0];
	width = first.width * columns() + LINKED_GAP * (columns() - 1);
	height = first.height * rows() + LINKED_GAP * (rows() - 1);
	/* each picture 4:3, whatever its pixels */
	aspect = 4.0 / 3.0 * width / first.width * first.height / height;
	fps = first.fps;
	sample_rate = first.sample_rate;
	joined.assign(size_t{ width } * height, 0xFF000000u);
	reset();
	say(RETRO_LOG_INFO, "linked cabinets: %u machines on a split screen, %s", players,
	    placed ? "each with its place in the link" : "their places set once the game has kept its settings");
}

/* The machines, linked in a ring; none when they can't be built */
bool LinkedBoard::build()
{
	for (unsigned i = 0; i < players; i++) {
		std::unique_ptr<Cabinet> cabinet = make(i + 1, step);
		if (!cabinet) {
			cabinets.clear();
			return false;
		}
		if (!kept.empty())
			cabinet->load_kept(kept);
		cabinet->link_in_memory(i + 1, step);
		cabinets.push_back(std::move(cabinet));
	}
	for (unsigned i = 0; i < players; i++)
		cabinets[i]->join(*cabinets[(i + 1) % players]);
	return true;
}

LinkedBoard::~LinkedBoard()
{
	threads.clear();
	drawing.reset();
	if (cabinets.empty())
		return;
	if (cabinets[0]->reads_pads()) /* the Hikaru: a folder each */
		for (const auto &cabinet : cabinets)
			cabinet->save_kept("");
	else if (!kept.empty())
		cabinets[0]->save_kept(kept);
}

/* Each machine's place in the link, in its settings; false when the game has kept none there yet */
bool LinkedBoard::take_places()
{
	if (link.seat_in == Game::Link::In::NONE)
		return true;
	bool all = true;
	for (unsigned i = 0; i < machines(); i++)
		all = cabinets[i]->take_place(link, link.seat_first + i) && all;
	return all;
}

void LinkedBoard::reset()
{
	if (has_run && cabinets[0]->draws_behind()) {
		build_again = true;
		return;
	}
	placed = take_places();
	settled = 0;
	for (auto &cabinet : cabinets)
		cabinet->reset();
}

void LinkedBoard::run_machines()
{
	using clock = std::chrono::steady_clock;
	const auto run = [this](unsigned i) {
		const auto from = clock::now();
		cabinets[i]->run_machine();
		step.leave();
		board_us[i] = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(clock::now() - from).count());
	};
	step.begin(machines());
	for (unsigned i = 1; i < machines(); i++)
		threads[i - 1]->post([&run, i] { run(i); });
	run(0);
	for (auto &thread : threads)
		thread->wait();
	pass_on();
}

void LinkedBoard::run_frame()
{
	using clock = std::chrono::steady_clock;
	const auto us = [](clock::duration d) {
		return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(d).count());
	};
	if (!placed) {
		settled = take_places() ? settled + 1 : 0;
		if (settled >= SETTLED) {
			say(RETRO_LOG_INFO, "linked cabinets: the game has kept its settings, the machines start again linked");
			reset();
		}
	}

	if (build_again) {
		build_again = has_run = false;
		taken_scale = 0;
		for (const auto &cabinet : cabinets) {
			cabinet->save_kept("");
			cabinet->attach_renderer(nullptr);
		}
		/* The old ones go first: two sets of them would ask for twice the memory for their code */
		cabinets.clear();
		if (!build()) { /* (never: the same files made them before) */
			say(RETRO_LOG_ERROR, "linked cabinets: the machines couldn't be built again");
			std::abort();
		}
		for (const auto &cabinet : cabinets)
			cabinet->attach_renderer(card);
		for (auto &sound : waiting)
			sound.clear();
		placed = take_places();
		settled = 0;
	}
	has_run = true;

	const auto began = clock::now();
	bool fine = true;
	for (const auto &cabinet : cabinets)
		fine = fine && cabinet->on_the_card();
	uint64_t took;
	if (fine && cabinets[0]->draws_behind()) {
		draw_behind();
		took = us(clock::now() - began);
		on_card = true;
	} else {
		for (const auto &cabinet : cabinets)
			cabinet->before_frame();
		run_machines();
		took = us(clock::now() - began);
		for (const auto &cabinet : cabinets)
			cabinet->after_frame(0, 0);
		if (fine) {
			draw(look.scale);
			on_card = true;
		} else {
			leave_card(on_card);
			join_pictures();
		}
	}
	mix();

	total_us += took;
	all_us += us(clock::now() - began);
	worst_us = std::max(worst_us, took);
	if (++frames == 240) {
		std::string each;
		for (const uint64_t one : board_us)
			each += (each.empty() ? "" : ", ") + std::to_string(one / 1000) + "." + std::to_string(one / 100 % 10);
		say(RETRO_LOG_INFO, "linked cabinets: %.1f ms a frame for all %u machines (worst %.1f), the last one: %s; with the pictures %.1f%s",
		    static_cast<double>(total_us) / 240e3, machines(), static_cast<double>(worst_us) / 1e3, each.c_str(),
		    static_cast<double>(all_us) / 240e3,
		    drawing ? (", drawing them " + std::to_string(draw_us / 240000) + "." + std::to_string(draw_us / 24000 % 10)).c_str() : "");
		total_us = worst_us = frames = all_us = draw_us = 0;
	}
}

/* Every machine's scene, one after the other into the window's image */
void LinkedBoard::draw(unsigned scale)
{
	const unsigned w = window_w(scale), h = window_h(scale), gap = LINKED_GAP * scale;
	const unsigned across = odin::SCREEN_WIDTH * scale, down = odin::SCREEN_HEIGHT * scale;
	gpu_clock.begin();
	vk_card->clear(vk_card->commands(), vk_card->window_image(w, h), VkClearColorValue{ { 0.0f, 0.0f, 0.0f, 1.0f } });
	for (unsigned i = 0; i < machines(); i++)
		cabinets[i]->draw_at({ i % columns() * (across + gap), i / columns() * (down + gap), across, down }, w, h);
}

/* The Hikaru's frame: the pictures of the last one drawn while the machines run this one, as HikaruBoard::run_frame. A
 * machine that writes its texture RAM waits for its own picture alone (finish) */
void LinkedBoard::draw_behind()
{
	const bool drawn = taken_scale != 0;
	sent = false;
	for (const auto &cabinet : cabinets) {
		auto &hikaru = static_cast<HikaruBoard &>(*cabinet);
		hikaru.renderer->set_upscale_mode(look.flat);
		hikaru.renderer->set_scale(look.scale);
		hikaru.to_draw = drawn;
	}
	if (drawn)
		drawing->post([this] {
			const auto from = std::chrono::steady_clock::now();
			draw(taken_scale);
			sent = vk_send_frame();
			draw_us += static_cast<uint64_t>(
			    std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - from).count());
		});
	for (const auto &cabinet : cabinets)
		cabinet->before_frame();
	run_machines();
	drawing->wait();
	handed = drawn && sent && vk_set_image();
	taken_scale = look.scale;
	for (const auto &cabinet : cabinets)
		cabinet->after_frame(window_w(taken_scale), window_h(taken_scale));
}

void LinkedBoard::attach_renderer(odin::HostGraphics *graphics)
{
	card = graphics;
	on_card = handed = false;
	taken_scale = 0;
	for (auto &cabinet : cabinets)
		cabinet->attach_renderer(graphics);
}

void LinkedBoard::join_pictures()
{
	const unsigned each = cabinets[0]->width, high = cabinets[0]->height;
	for (unsigned i = 0; i < machines(); i++) {
		const std::vector<uint32_t> &from = cabinets[i]->picture();
		if (from.size() < size_t{ each } * high)
			continue;
		const size_t at = size_t{ i / columns() } * (high + LINKED_GAP) * width + i % columns() * (each + LINKED_GAP);
		for (unsigned y = 0; y < high; y++)
			std::copy_n(from.begin() + size_t{ y } * each, each, joined.begin() + static_cast<std::ptrdiff_t>(at + size_t{ y } * width));
	}
}

/* Every machine's sound together, quieter with more of them (Supermodel-PS5's level): in a race they play the same
 * music, which adds up fully, over engines that don't */
void LinkedBoard::mix()
{
	size_t ready = SIZE_MAX;
	for (unsigned i = 0; i < machines(); i++) {
		const std::vector<int16_t> &sound = cabinets[i]->sound();
		waiting[i].insert(waiting[i].end(), sound.begin(), sound.end());
		ready = std::min(ready, waiting[i].size() & ~size_t{ 1 });
	}
	const float level = std::pow(static_cast<float>(machines()), -0.75f);
	mixed.resize(ready);
	for (size_t n = 0; n < ready; n++) {
		int sum = 0;
		for (const auto &sound : waiting)
			sum += sound[n];
		mixed[n] = static_cast<int16_t>(std::clamp(static_cast<int>(std::lround(static_cast<float>(sum) * level)), -32768, 32767));
	}
	for (auto &sound : waiting)
		sound.erase(sound.begin(), sound.begin() + static_cast<std::ptrdiff_t>(ready));
}

/* The JVS cabinet from the pads: a player word's high byte START, SERVICE, UP, DOWN, LEFT, RIGHT, PUSH1, PUSH2 and
 * the rest as the game list wires each control; the analog channels 0x8000 at the centre (hikaru_host.hpp). Select
 * drops a coin, D-pad up is TEST and D-pad down SERVICE (TestButton, with Enable Test Menu on). R3 is nothing: the
 * game took its SERVICE as a free credit. */
void HikaruBoard::Pad::read_inputs(odin::CabinetInputs &in)
{
	if (linked) {
		in = read;
		read.jvs_coin[0] = 0; /* (one coin a drop) */
		return;
	}
	take(in, nullptr, 0);
}

bool start_pressed(Running &r, unsigned machine, bool down);

void HikaruBoard::read_pads(Running &r, unsigned machine)
{
	const int coin = pad.read.jvs_coin[0]; /* dropped, the board has not looked yet */
	pad.take(pad.read, &r, machine);
	pad.read.jvs_coin[0] = pad.read.jvs_coin[0] || coin;
}

/* `r`: a linked cabinet's, from its own player's pad */
void HikaruBoard::Pad::take(odin::CabinetInputs &in, Running *r, unsigned machine)
{
	in = {};
	for (uint16_t &channel : in.jvs_analog)
		channel = 0x8000;
	const bool coin = pressed(machine, RETRO_DEVICE_ID_JOYPAD_SELECT) || (!r && pressed(1, RETRO_DEVICE_ID_JOYPAD_SELECT));
	in.jvs_coin[0] = coin && !coin_was;
	coin_was = coin;
	bool service = false;
	if (machine == 0 && test_button.frame(service))
		in.jvs_system |= 0x80;
	if (service)
		in.jvs_player[0] |= 0x4000;
	for (const GameControl &control : controls) {
		if (control.type == GameControl::Type::ANALOG) {
			if (control.analog < 8)
				in.jvs_analog[control.analog] = channel(control);
			continue;
		}
		if (control.type == GameControl::Type::POSITIONS) {
			if (!control.positions.empty())
				for (const odin::JvsSwitch &sw : control.positions[gear_position(control)].switches)
					in.jvs_player[sw.player & 1] |= sw.mask;
			continue;
		}
		bool down = control.button.mask && control_pressed(control);
		if (r && control.button.mask && control.role == Role::START)
			down = start_pressed(*r, machine, down);
		if (down)
			in.jvs_player[control.button.player & 1] |= control.button.mask;
	}
}

/* A linked cabinet's Start. The machines run in step to the cycle, which real cabinets never do: two that are started in
 * the same frame call each other at the same moment, over and over, and Speed Up stays on its circuit selection for
 * good. So one machine a frame sees a new press; another's waits for the next frame, and is held long enough to be seen. */
bool start_pressed(Running &r, unsigned machine, bool down)
{
	Running::Start &start = r.starts[machine];
	if (down && !start.was)
		start.waits = true;
	start.was = down;
	if (start.waits) {
		if (r.start_taken)
			return false;
		start.waits = false;
		start.left = START_FRAMES;
		r.start_taken = true;
	}
	if (start.left > 0) {
		start.left--;
		return true;
	}
	return down;
}

/* The cabinet's switches and ADC channels from the two pads (Odin's Gaelco3dGame::read_controls, without the balls).
 * Select drops a coin, D-pad up is TEST and D-pad down SERVICE (TestButton, with Enable Test Menu on). */
void read_machine(Running &r, Board &board, unsigned machine)
{
	const bool alone = r.board->machines() == 1;
	std::array<uint16_t, 4> switches{};
	std::array<uint8_t, 4> analog{ 0x80, 0x80, 0x80, 0x80 };
	const auto close = [&](PortSwitch pin) { switches[pin.group] = static_cast<uint16_t>(switches[pin.group] | 1u << pin.bit); };

	const bool coin = pressed(machine, RETRO_DEVICE_ID_JOYPAD_SELECT) ||
	                  (alone && pressed(1, RETRO_DEVICE_ID_JOYPAD_SELECT));
	if (coin && !r.coin_was[machine])
		r.coin[machine] = COIN_FRAMES;
	r.coin_was[machine] = coin;
	if (r.coin[machine] > 0) {
		close(board.coin);
		r.coin[machine]--;
	}
	bool service = false;
	if (machine == 0 && test_button.frame(service)) /* (linked: the first cabinet's, whose settings the others take) */
		close(board.test);
	if (service)
		close(board.service);
	for (const GameControl &control : r.game.controls) {
		/* a gear lever on one pin (Speed Up's): closed in the positions that have a switch */
		if (control.type == GameControl::Type::POSITIONS) {
			if (control.port && !control.positions.empty() &&
			    !control.positions[gear_position(control)].switches.empty())
				close(*control.port);
			continue;
		}
		if (control.port && control.type != GameControl::Type::ANALOG) {
			bool down = control_pressed(control);
			if (!alone && control.role == Role::START)
				down = start_pressed(r, machine, down);
			if (down)
				close(*control.port);
		}
		if (control.span)
			analog[control.analog & 3] = adc(*control.span, channel(control));
	}
	for (const PortSwitch pin : r.game.grounded_pins)
		close(pin);
	/* the ball: each player's kick from their stick (side then forward), as Odin's BallKick reads a gamepad */
	if (r.balls) {
		std::array<float, 2> side{}, forward{};
		std::array<bool, 2> has{};
		for (const GameControl &control : r.game.controls) {
			if (control.ball == GameControl::Ball::NONE)
				continue;
			const float at = (static_cast<float>(channel(control)) - 32768.0f) / 32768.0f;
			if (control.ball == GameControl::Ball::SIDE)
				side[control.player & 1] = at;
			else
				forward[control.player & 1] = -at;
			has[control.player & 1] = true;
		}
		std::array<odin::BallKick::Sensors, 2> sensors{};
		std::array<bool, 2> kicked{};
		for (unsigned p = 0; p < 2; p++) {
			if (!r.kicks[p])
				r.kicks[p].emplace(board.make_kick());
			if (has[p])
				r.kicks[p]->read(side[p], forward[p]);
			sensors[p] = r.kicks[p]->sensors();
			kicked[p] = r.kicks[p]->kicked();
		}
		board.set_balls(sensors, kicked);
	}
	for (const unsigned ch : r.game.grounded_analog)
		analog[ch & 3] = 0;
	board.set_switches(switches);
	board.set_analog(analog);
}

/* Every machine's controls: linked cabinets have a pad each */
void read_controls(Running &r)
{
	input_poll_cb();
	r.start_taken = false;
	for (unsigned i = 0; i < r.board->machines(); i++) {
		machine_pad = i;
		if (auto *const cabinet = r.board->machines() > 1 ? static_cast<Cabinet *>(&r.board->machine(i)) : nullptr;
		    cabinet && cabinet->reads_pads())
			cabinet->read_pads(r, i);
		else
			read_machine(r, r.board->machine(i), i);
	}
	machine_pad = 0;
}

std::string folder_of(const std::string &path)
{
	const size_t slash = path.find_last_of("/\\");
	return slash == std::string::npos ? "." : path.substr(0, slash);
}

std::string set_of(const std::string &path)
{
	std::string name = path.substr(path.find_last_of("/\\") + 1);
	const size_t dot = name.find_last_of('.');
	if (dot != std::string::npos)
		name.resize(dot);
	return name;
}

std::string env_folder(unsigned cmd)
{
	const char *dir = nullptr;
	if (environ_cb && environ_cb(cmd, &dir) && dir && *dir)
		return dir;
	return {};
}

} /* namespace */

/* Odin's switches (common/env.hpp reads them from the environment), for tests on the console without a new build:
 * <data root>/odin-env.txt, a NAME=value a line (ODIN_SH4_TRANSLATE=0: the SH-4s interpreted), set before the board
 * is made. Lines starting with # are left out. */
static void apply_env_file(const std::string &saves)
{
	if (saves.empty())
		return;
	const std::string path = std::filesystem::path(saves).parent_path().string() + "/odin-env.txt";
	FILE *f = std::fopen(path.c_str(), "r");
	if (!f)
		return;
	char line[256];
	while (std::fgets(line, sizeof(line), f)) {
		std::string text(line);
		while (!text.empty() && (text.back() == '\n' || text.back() == '\r' || text.back() == ' '))
			text.pop_back();
		const size_t eq = text.find('=');
		if (text.empty() || text[0] == '#' || eq == std::string::npos || eq == 0)
			continue;
		setenv(text.substr(0, eq).c_str(), text.substr(eq + 1).c_str(), 1);
		say(RETRO_LOG_INFO, "env: %s (from %s)", text.c_str(), path.c_str());
	}
	std::fclose(f);
}

/* The frames run since the game started, for the log lines of Odin's own (odinstation_sh4_drop_note) */
static unsigned long long frames_run;

/* cores/odin/patches/sh4-drop-note.patch: an SH-4 drops all its kept blocks and starts its generated code over */
extern "C" void odinstation_sh4_drop_note(const void *cpu, const void *code, unsigned code_used, unsigned blocks,
                                          unsigned ops, unsigned long long dropped)
{
	say(RETRO_LOG_INFO, "sh4 %p: blocks dropped at frame %llu (drop %llu): %u blocks, %u steps, %u KB of code at %p",
	    cpu, frames_run, dropped, blocks, ops, code_used >> 10, code);
}

extern "C" void odinstation_exec_note(const char *what, void *base, size_t bytes)
{
	const uintptr_t at = reinterpret_cast<uintptr_t>(base);
	say(RETRO_LOG_INFO, "exec: %s, %zu KB at 0x%llx-0x%llx", what, bytes >> 10, static_cast<unsigned long long>(at),
	    static_cast<unsigned long long>(at + bytes));
}

/* The sets a game takes files from (its own first, then its parent's, the BIOS, the shared ones), one per line, for
 * the frontend to copy from an NFS share before the game starts (src/main.c). The count; 0 when the game isn't in
 * the list. */
extern "C" int retro_odinstation_sets_of(const char *list_path, const char *name, char *out, size_t size)
{
	if (size)
		out[0] = '\0';
	odin::GameList list;
	if (!list_path || !name || !list.load(list_path) || !list.has(name))
		return 0;
	std::vector<std::string> sets{ name };
	auto add = [&sets](const std::string &set) {
		if (!set.empty() && std::find(sets.begin(), sets.end(), set) == sets.end())
			sets.push_back(set);
	};
	const std::map<std::string, std::string> parents = list.parents();
	if (auto it = parents.find(name); it != parents.end())
		add(it->second);
	odin::RomFiles none("", ""); /* nothing there: every file is missing, with the set it is kept in */
	for (const odin::RomFiles::File &file : list.missing(none, name)) {
		add(file.set_of(name));
		add(file.parent);
	}
	std::string text;
	for (const std::string &set : sets)
		text += set + "\n";
	std::snprintf(out, size, "%s", text.c_str());
	return static_cast<int>(sets.size());
}

extern "C" {

RETRO_API unsigned retro_api_version(void) { return RETRO_API_VERSION; }

RETRO_API void retro_set_environment(retro_environment_t cb)
{
	environ_cb = cb;
	retro_log_callback log{};
	if (cb(RETRO_ENVIRONMENT_GET_LOG_INTERFACE, &log))
		log_cb = log.log;
	bool no_game = false;
	cb(RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME, &no_game);
}

RETRO_API void retro_set_video_refresh(retro_video_refresh_t cb) { video_cb = cb; }
RETRO_API void retro_set_audio_sample(retro_audio_sample_t) {}
RETRO_API void retro_set_audio_sample_batch(retro_audio_sample_batch_t cb) { audio_batch_cb = cb; }
RETRO_API void retro_set_input_poll(retro_input_poll_t cb) { input_poll_cb = cb; }
RETRO_API void retro_set_input_state(retro_input_state_t cb) { input_state_cb = cb; }
RETRO_API void retro_init(void) {}
RETRO_API void retro_deinit(void) { running.reset(); }
RETRO_API void retro_set_controller_port_device(unsigned port, unsigned device)
{
	if (port < 2)
		port_device[port] = device;
}

RETRO_API void retro_get_system_info(struct retro_system_info *info)
{
	std::memset(info, 0, sizeof(*info));
	info->library_name = "Odin";
	info->library_version = ODIN_CORE_VERSION;
	info->valid_extensions = "zip|7z";
	info->need_fullpath = true; /* Odin opens the set and its shared sets itself */
	info->block_extract = true;
}

RETRO_API void retro_get_system_av_info(struct retro_system_av_info *info)
{
	std::memset(info, 0, sizeof(*info));
	const Board *board = running ? running->board.get() : nullptr;
	info->geometry.base_width = board ? board->width : Gaelco3d::WIDTH;
	info->geometry.base_height = board ? board->height : Gaelco3d::HEIGHT;
	/* room for every internal resolution, so that changing it asks the host for nothing */
	const unsigned machines = board ? board->machines() : 1;
	info->geometry.max_width = (odin::SCREEN_WIDTH * (machines > 1 ? 2 : 1) + (machines > 1 ? LINKED_GAP : 0)) * Look::MOST;
	info->geometry.max_height = (odin::SCREEN_HEIGHT * (machines > 2 ? 2 : 1) + (machines > 2 ? LINKED_GAP : 0)) * Look::MOST;
	info->geometry.aspect_ratio = board ? static_cast<float>(board->aspect) : 4.0f / 3.0f;
	info->timing.fps = board ? board->fps : 60.0;
	info->timing.sample_rate = board ? board->sample_rate : Gaelco3d::SOUND_RATE;
}

/* Rolling Extreme's roe.ic17: Odin wants MAME's current dump (CRC 30f51686); older MAME sets hold an earlier dump
 * (CRC a52bf5a1) with one bit wrong, which the game's own ROM check finds (Odin's INSTALL). The two CRCs differ by
 * that one bit alone, and CRC-32 is linear, so it is found from them: byte 0x2EB439, bit 3 (the check's sum is 8 off,
 * DC65 for DC6D). A set with the old dump is unpacked once into <saves>/odin-repaired/rollext/ with that bit put
 * right, and the game is loaded from there. The repaired file's CRC is checked before it is used. */
constexpr uint32_t ROE_IC17_OLD = 0xA52BF5A1, ROE_IC17_GOOD = 0x30F51686;
constexpr size_t ROE_IC17_SIZE = 8u << 20, ROE_IC17_BYTE = 0x2EB439;
constexpr uint8_t ROE_IC17_BIT = 1u << 3;

/* The folder holding the repaired set, or empty when the set has no old dump (or it can't be repaired) */
static std::string repair_rollext(const std::string &zip_path, const std::string &saves)
{
	mz_zip_archive zip{};
	if (!mz_zip_reader_init_file(&zip, zip_path.c_str(), 0))
		return {};
	const mz_uint count = mz_zip_reader_get_num_files(&zip);
	int old_dump = -1;
	for (mz_uint i = 0; i < count; i++) {
		mz_zip_archive_file_stat st;
		if (mz_zip_reader_file_stat(&zip, i, &st) && st.m_uncomp_size == ROE_IC17_SIZE && st.m_crc32 == ROE_IC17_OLD)
			old_dump = static_cast<int>(i);
	}
	if (old_dump < 0) {
		mz_zip_reader_end(&zip);
		return {};
	}

	const std::string root = (saves.empty() ? std::filesystem::path(zip_path).parent_path().string() : saves) +
	                         "/odin-repaired";
	const std::string folder = root + "/rollext";
	std::error_code error;
	std::filesystem::create_directories(folder, error);
	bool ok = true;
	for (mz_uint i = 0; i < count && ok; i++) {
		mz_zip_archive_file_stat st;
		if (!mz_zip_reader_file_stat(&zip, i, &st) || st.m_is_directory)
			continue;
		std::string name = st.m_filename;
		name = name.substr(name.find_last_of('/') + 1);
		const std::string out = folder + "/" + (static_cast<int>(i) == old_dump ? std::string("roe.ic17") : name);
		if (std::filesystem::file_size(out, error) == st.m_uncomp_size && static_cast<int>(i) != old_dump)
			continue; /* unpacked before */
		if (static_cast<int>(i) != old_dump) {
			ok = mz_zip_reader_extract_to_file(&zip, i, out.c_str(), 0);
			continue;
		}
		std::vector<uint8_t> bytes(ROE_IC17_SIZE);
		ok = mz_zip_reader_extract_to_mem(&zip, i, bytes.data(), bytes.size(), 0);
		if (!ok)
			break;
		bytes[ROE_IC17_BYTE] ^= ROE_IC17_BIT;
		if (mz_crc32(MZ_CRC32_INIT, bytes.data(), bytes.size()) != ROE_IC17_GOOD) {
			say(RETRO_LOG_ERROR, "rollext: roe.ic17 couldn't be repaired");
			ok = false;
			break;
		}
		FILE *f = std::fopen(out.c_str(), "wb");
		ok = f && std::fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
		if (f)
			std::fclose(f);
		if (ok)
			say(RETRO_LOG_INFO, "rollext: the old dump of roe.ic17 (a52bf5a1) repaired, in %s", folder.c_str());
	}
	mz_zip_reader_end(&zip);
	return ok ? root : std::string();
}

/* Odin's game list, odin-games.json: in the core's assets folder (the app's assets, where tools/build-odin.sh's copy
 * goes), else in the system (BIOS) folder, else beside the game */
static std::string games_list(const std::string &game_folder)
{
	const std::string candidates[] = { env_folder(RETRO_ENVIRONMENT_GET_CORE_ASSETS_DIRECTORY),
		                               env_folder(RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY), game_folder };
	for (const std::string &folder : candidates) {
		if (folder.empty())
			continue;
		const std::string path = folder + "/odin-games.json";
		if (FILE *f = std::fopen(path.c_str(), "rb")) {
			std::fclose(f);
			return path;
		}
	}
	return game_folder + "/odin-games.json";
}

/* The game: a MAME set (<folder>/<set>.zip). Its shared sets (tms320c31 for c31boot.bin) are looked for in the same
 * folder, then in the system (BIOS) folder. */
RETRO_API bool retro_load_game(const struct retro_game_info *info)
{
	if (!info || !info->path) {
		say(RETRO_LOG_ERROR, "no game");
		return false;
	}
	const std::string system = env_folder(RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY);
	const std::string saves = env_folder(RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY);
	const std::string list_path = games_list(folder_of(info->path));
	const std::string name = set_of(info->path);

	apply_env_file(saves);
	saves_folder = saves;
	test_button = {};
	assets_folder = env_folder(RETRO_ENVIRONMENT_GET_CORE_ASSETS_DIRECTORY);
	odin::GameList list;
	if (!list.load(list_path)) {
		say(RETRO_LOG_ERROR, "can't read the game list %s", list_path.c_str());
		return false;
	}
	const std::string machine = list.machine(name);
	const bool powervr = machine == "atvtrack" || machine == "smashdrv";
	if (!odin::gaelco3d_machine(machine) && !odin::rollext_machine(machine) && machine != "hikaru" && !powervr) {
		say(RETRO_LOG_ERROR, "%s: %s", name.c_str(),
		    machine.empty() ? "not in Odin's game list" : ("its board (" + machine + ") isn't in OdinStation yet").c_str());
		return false;
	}

	std::string roms = folder_of(info->path);
	if (name == "rollext")
		if (const std::string repaired = repair_rollext(info->path, saves); !repaired.empty())
			roms = repaired;
	odin::RomFiles files(roms, system);
	for (const odin::RomFiles::File &file : list.missing(files, name))
		say(RETRO_LOG_ERROR, "%s is missing %s (from the set %s.zip)", name.c_str(), file.name.c_str(), file.set_of(name).c_str());
	std::optional<Game> game = list.load_game(files, name);
	if (!game) {
		say(RETRO_LOG_ERROR, "%s: its files aren't all there", name.c_str());
		return false;
	}

	retro_pixel_format format = RETRO_PIXEL_FORMAT_XRGB8888;
	if (!environ_cb(RETRO_ENVIRONMENT_SET_PIXEL_FORMAT, &format)) {
		say(RETRO_LOG_ERROR, "the frontend has no XRGB8888");
		return false;
	}

	read_look(); /* before the board: above 1x every board asks the host for Vulkan */

	auto r = std::make_unique<Running>();
	r->game = std::move(*game);
	/* Air Trix: the board's roll (curving, as its manual says) on the left stick and its yaw (spinning) on the right,
	 * as a pad's turning is the left stick's; the list has them the other way round */
	if (r->game.family() == "airtrix")
		for (GameControl &control : r->game.controls)
			if (control.role == Role::STICK_X || control.role == Role::STICK2_X)
				control.role = control.role == Role::STICK_X ? Role::STICK2_X : Role::STICK_X;
	/* Star Wars Racer: both sticks are the levers, so BOOST goes on R2 and BRAKE on L2, where a finger is free (the
	 * list has BOOST on Cross and BRAKE on R2) */
	if (r->game.family() == "swracer")
		for (GameControl &control : r->game.controls) {
			if (control.id == "boost")
				control.pad = { "righttrigger" };
			else if (control.id == "brake")
				control.pad = { "lefttrigger" };
		}
	/* Rolling Extreme: two linked cabinets, which Odin's list doesn't have. Their place is byte 9 of its settings
	 * (0x400D2E39, given to the link's driver at 0x40042278): 0 no link, 1 master, 2 slave */
	if (r->game.name == "rollext") {
		r->game.link.cabinets = 2;
		r->game.link.seat_in = Game::Link::In::EEPROM;
		r->game.link.seat_byte = 9;
		r->game.link.seat_first = 1;
	}
	buttons_load(r->game, saves);
	if (const unsigned players = linked_players(r->game); players > 1) {
		const Game &linked = r->game;
		auto board = std::make_unique<LinkedBoard>(
		    linked, linked.machine == "hikaru" ? std::string{} : kept_path(linked, saves), players,
		    [&linked, saves, powervr](unsigned number, odin::LinkStep &step) -> std::unique_ptr<Cabinet> {
			    if (powervr)
				    return std::make_unique<PmxBoard>(linked, "");
			    if (odin::rollext_machine(linked.machine))
				    return std::make_unique<RollextBoard>(linked, "");
			    if (linked.machine != "hikaru")
				    return std::make_unique<Gaelco3dBoard>(linked, ""); /* (keeps nothing itself) */
			    std::unique_ptr<Hikaru> hikaru = Hikaru::make(linked, false);
			    return hikaru ? std::make_unique<HikaruBoard>(std::move(hikaru), linked, saves, number, &step) : nullptr;
		    });
		if (!board->made()) {
			say(RETRO_LOG_ERROR, "%s: the linked boards couldn't be built from its files", name.c_str());
			return false;
		}
		r->board = std::move(board);
	} else if (r->game.machine == "hikaru") {
		/* ODIN_STATS=1 in odin-env.txt: the host time of each part of the board in the log's frame lines
		 * (HikaruBoard::tell_times). Off by default: it reads the clock several times a slice, ~3 ms a frame. */
		std::unique_ptr<Hikaru> hikaru = Hikaru::make(r->game, false);
		if (!hikaru) {
			say(RETRO_LOG_ERROR, "%s: the Hikaru board couldn't be built from its files", name.c_str());
			return false;
		}
		r->board = std::make_unique<HikaruBoard>(std::move(hikaru), r->game, saves);
	} else if (powervr)
		r->board = std::make_unique<PmxBoard>(r->game, saves);
	else if (odin::rollext_machine(r->game.machine))
		r->board = std::make_unique<RollextBoard>(r->game, saves);
	else
		r->board = std::make_unique<Gaelco3dBoard>(r->game, saves);
	for (const GameControl &control : r->game.controls)
		r->balls = r->balls || control.ball != GameControl::Ball::NONE;
	r->frame.assign(size_t{ r->board->width } * r->board->height, 0);
	/* A board drawn on the GPU asks the host for Vulkan; refused, it runs with a black picture */
	hw_asked = false;
	if (r->board->draws_on_gpu()) {
		retro_hw_render_callback hw{};
		hw.context_type = RETRO_HW_CONTEXT_VULKAN;
		hw.version_major = VK_API_VERSION_1_3;
		hw.context_reset = vk_context_reset;
		hw.context_destroy = vk_context_destroy;
		hw_asked = environ_cb(RETRO_ENVIRONMENT_SET_HW_RENDER, &hw) &&
		           environ_cb(RETRO_ENVIRONMENT_SET_HW_RENDER_CONTEXT_NEGOTIATION_INTERFACE,
		                      const_cast<retro_hw_render_context_negotiation_interface_vulkan *>(&vk_negotiation));
		if (!hw_asked)
			say(RETRO_LOG_WARN, "the host has no Vulkan for the core: the picture stays black");
	}
	r->state_path = (saves.empty() ? folder_of(info->path) : saves) + "/" + name + ".odin-state.tmp";
	frames_run = 0;
	retro_run_us = 0;
	running = std::move(r);
	if (!rumble_if.set_rumble_state)
		environ_cb(RETRO_ENVIRONMENT_GET_RUMBLE_INTERFACE, &rumble_if);
	running->rumbles.resize(running->board->machines());
	for (unsigned i = 0; i < running->rumbles.size(); i++) {
		running->rumbles[i].start(running->game);
		running->rumbles[i].first = i;
		running->rumbles[i].seats = running->rumbles.size() > 1 ? 1 : 2;
	}
	say(RETRO_LOG_INFO, "%s (%s) started", running->game.title.c_str(), running->game.machine.c_str());
	return true;
}

RETRO_API bool retro_load_game_special(unsigned, const struct retro_game_info *, size_t) { return false; }

RETRO_API void retro_unload_game(void)
{
	if (running) {
		std::remove(running->state_path.c_str());
		running->board->attach_renderer(nullptr);
	}
	running.reset();
	wheel.on = false;
	wheel.rest();
	buttons = {};
	gpu_clock.stop();
	vk_graphics.reset();
	vk_card.reset();
	vk_host = nullptr;
}

RETRO_API unsigned retro_get_region(void) { return RETRO_REGION_NTSC; }

RETRO_API void retro_reset(void)
{
	if (running)
		running->board->reset();
}

static void send_picture(Running &r);
static void tell_gpu_times(const Running &r);

RETRO_API void retro_run(void)
{
	if (!running)
		return;
	Running &r = *running;

	using clock = std::chrono::steady_clock;
	const auto us = [](clock::duration d) {
		return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(d).count());
	};
	const auto began = clock::now();
	frames_run++;
	bool changed = false;
	if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE, &changed) && changed)
		read_look();
	read_controls(r);
	retro_controls_us += us(clock::now() - began);
	r.board->run_frame();
	const Board::Feel feel = r.board->feel();
	wheel.frame(r.game, feel);
	for (unsigned i = 0; i < r.rumbles.size(); i++)
		r.rumbles[i].frame(i ? r.board->machine(i).feel() : feel,
		                   input_state_cb(i, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_X) + 32768);
	const auto out_at = clock::now();
	if (r.board->drew() && r.board->handed_over())
		video_cb(RETRO_HW_FRAME_BUFFER_VALID, vk_card->window_image().w, vk_card->window_image().h, 0);
	else if (r.board->drew())
		video_cb(nullptr, odin::Renderer::WIDTH, odin::Renderer::HEIGHT, 0); /* no new picture: the last one again */
	else
		send_picture(r);

	const std::vector<int16_t> &sound = r.board->sound(); /* left, right */
	if (audio_batch_cb && sound.size() >= 2)
		audio_batch_cb(sound.data(), sound.size() / 2);
	const auto ended = clock::now();
	retro_out_us += us(ended - out_at);
	retro_run_us = us(ended - began);
	tell_gpu_times(r);
}

/* A line in the log every 240 frames drawn on the GPU: the size of the picture, and the GPU's time for one beside the
 * time the board's frame has (Settings > Display > Internal resolution costs the GPU alone) */
static void tell_gpu_times(const Running &r)
{
	if (gpu_clock.frames < 240 || !vk_card)
		return;
	const odin::vk::Image &window = vk_card->window_image();
	say(RETRO_LOG_INFO, "GPU: %.2f ms a frame (worst %.2f) of the %.1f ms it has, at %ux (%u x %u)",
	    gpu_clock.total_ms / gpu_clock.frames, gpu_clock.worst_ms, 1000.0 / r.board->fps, look.scale, window.w, window.h);
	gpu_clock.frames = 0;
	gpu_clock.total_ms = gpu_clock.worst_ms = 0;
}

/* A picture drawn on the CPU to the host */
static void send_picture(Running &r)
{
	/* RGBA bytes (R first in memory) to XRGB8888 */
	const std::vector<uint32_t> &picture = r.board->picture();
	const size_t n = std::min(picture.size(), r.frame.size());
	for (size_t i = 0; i < n; i++) {
		const uint32_t p = picture[i];
		r.frame[i] = (p & 0xFFu) << 16 | (p & 0xFF00u) | (p >> 16 & 0xFFu);
	}
	video_cb(r.frame.data(), r.board->width, r.board->height, r.board->width * sizeof(uint32_t));
}

/* Save states: Odin's board writes them as a file would be, into memory (the path "memory:",
 * cores/odin/patches/state-in-memory.patch), not through a scratch file on the disk: the host writes them itself.
 * The size is measured by saving a whole state, so the state saved for the size is kept for a save of the same
 * frame that follows. */
static std::vector<uint8_t> last_state;
static unsigned long long last_state_frame = ~0ull;

static bool save_now()
{
	if (!running)
		return false;
	if (last_state_frame == frames_run && !last_state.empty())
		return true;
	last_state.clear();
	if (!running->board->save_state("memory:"))
		return false;
	last_state.swap(odin::state_memory());
	last_state_frame = frames_run;
	return !last_state.empty();
}

RETRO_API size_t retro_serialize_size(void)
{
	return save_now() ? last_state.size() + sizeof(uint32_t) + 64 * 1024 : 0; /* room for a state that grows a little */
}

RETRO_API bool retro_serialize(void *data, size_t size)
{
	if (!save_now() || last_state.size() + sizeof(uint32_t) > size)
		return false;
	const uint32_t length = static_cast<uint32_t>(last_state.size());
	std::memcpy(data, &length, sizeof(length));
	std::memcpy(static_cast<uint8_t *>(data) + sizeof(length), last_state.data(), last_state.size());
	last_state.clear();
	last_state.shrink_to_fit();
	last_state_frame = ~0ull;
	return true;
}

RETRO_API bool retro_unserialize(const void *data, size_t size)
{
	if (!running || size < sizeof(uint32_t))
		return false;
	uint32_t length;
	std::memcpy(&length, data, sizeof(length));
	if (length == 0 || length > size - sizeof(length))
		return false;
	std::vector<uint8_t> &memory = odin::state_memory();
	const uint8_t *bytes = static_cast<const uint8_t *>(data) + sizeof(length);
	memory.assign(bytes, bytes + length);
	const bool loaded = running->board->load_state("memory:");
	memory.clear();
	memory.shrink_to_fit();
	last_state_frame = ~0ull;
	return loaded;
}

RETRO_API void retro_cheat_reset(void) {}
RETRO_API void retro_cheat_set(unsigned, bool, const char *) {}
RETRO_API void *retro_get_memory_data(unsigned) { return nullptr; }
RETRO_API size_t retro_get_memory_size(unsigned) { return 0; }

} /* extern "C" */
