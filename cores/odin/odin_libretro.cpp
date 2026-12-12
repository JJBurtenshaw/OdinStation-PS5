/*
 * OdinStation - Odin's Gaelco 3D board (Radikal Bikers, Speed Up, Surf Planet, Football Power) and Gaelco's C82 board
 * (Rolling Extreme) as a libretro core, so
 * the Station host (src/core/host.c) runs it as it runs every other app's emulator. tools/build-odin.sh builds it
 * with Odin's machine code into one archive and renames the retro_* functions odin_retro_*.
 *
 * Odin is by Reda Cherif-Touil (https://github.com/Tovarichtch/Odin, GPL-3.0-or-later), in third_party/odin. This
 * file only calls its board (machine/boards/gaelco3d), its game list (odin-games.json) and its ROM loader; the
 * desktop program's host (SDL, its menus, its OpenGL/Vulkan renderers) is left out. Both boards draw their own picture
 * on the CPU (576 x 432, 512 x 384), as Odin does at 1x, so no GPU path is needed for these games.
 *
 * Not yet: Hikaru and the PowerVR board (ATV Track, Smashing Drive); Football Power's ball kicks
 * (Odin's BallKick); the cabinet link; force feedback; the EEPROM/NAND settings Odin keeps in kept.bin.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <algorithm>
#include <array>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <filesystem>

#include <miniz.h>

#include "libretro.h"

#include "odin/host/app/games.hpp"
#include "odin/host/app/rom_files.hpp"
#include "odin/host/audio/dac_stage.hpp"
#include "odin/host/app/user_files.hpp"
#include "odin/machine/boards/gaelco3d/gaelco3d.hpp"
#include "odin/machine/boards/hikaru/hikaru.hpp"
#include "odin/machine/boards/hikaru/hikaru_gpu.hpp"
#include "odin/machine/boards/hikaru/hikaru_draw.hpp"
#include "odin/machine/boards/rollext/rollext.hpp"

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
	unsigned width = 0, height = 0;
	double fps = 60, sample_rate = 44100;
	/* The cabinet's own pins: the coin, SERVICE and TEST */
	PortSwitch coin{}, service{}, test{};
};

/* Odin's gaelco3d_play.cpp: Radikal Bikers, Speed Up, Surf Planet, Football Power. Its picture is drawn on the CPU */
struct Gaelco3dBoard final : Board {
	explicit Gaelco3dBoard(const Game &game);
	void reset() override { board->reset(); }
	void run_frame() override { board->run_frame(); }
	const std::vector<uint32_t> &picture() const override { return board->picture(); }
	const std::vector<int16_t> &sound() const override { return board->sound(); }
	bool save_state(const std::string &path) override { return board->save_state(path); }
	bool load_state(const std::string &path) override { return board->load_state(path); }
	void set_switches(const std::array<uint16_t, 4> &switches) override { board->set_switches(switches); }
	void set_analog(const std::array<uint8_t, 4> &analog) override { board->set_analog(analog); }
	std::unique_ptr<Gaelco3d> board;
};

/* Odin's rollext_play.cpp: Rolling Extreme. Its D3PLUS-4 is drawn on the CPU; its TMS320C82 runs through Odin's code
 * generation. Its sound goes through the board's analog stages (DacStage), as Odin plays it */
struct RollextBoard final : Board {
	explicit RollextBoard(const Game &game);
	void reset() override { board->reset(); }
	void run_frame() override;
	const std::vector<uint32_t> &picture() const override { return board->picture(); }
	const std::vector<int16_t> &sound() const override { return front; }
	bool save_state(const std::string &path) override { return board->save_state(path); }
	bool load_state(const std::string &path) override { return board->load_state(path); }
	void set_switches(const std::array<uint16_t, 4> &switches) override { board->set_switches(switches); }
	void set_analog(const std::array<uint8_t, 4> &analog) override { board->set_analog({ analog[0], analog[1] }); }
	std::unique_ptr<Rollext> board;
	/* left and right through the board's front stages (rollext_play.cpp: 3.3 k, 56 k... about 8 kHz), into the
	 * amplifiers' coupling */
	static constexpr odin::DacStage::Parts FRONT{ 3300, 1e-9, 56e3, 330e-12, 56e3, 680e-12, 56e3, 100e-12 };
	static constexpr double DAC_RATE = static_cast<double>(Rollext::SOUND_CLOCK_HZ) / Rollext::SOUND_DIVIDER;
	static constexpr double COUPLING = 220e-9 * (2200.0 * 2200.0 / (2200.0 + 2200.0) + 60e3);
	odin::DacStage left{ FRONT, DAC_RATE, FRONT.r_iv, COUPLING }, right{ FRONT, DAC_RATE, FRONT.r_iv, COUPLING };
	std::vector<int16_t> front;
};

/* SEGA Hikaru (main.cpp's play loop, without its Display): the board's CPUs, sound and JVS cabinet run, but its
 * 3D and 2D are drawn by Odin's renderer, which isn't in the core yet: the picture stays black. Its controls come
 * through the panel the board reads (HikaruPad), not through switches and ADC channels. */
struct HikaruBoard final : Board {
	HikaruBoard(std::unique_ptr<Hikaru> board, const Game &game, const std::string &saves);
	void reset() override { board->reset(); }
	/* As Odin's renderer does around each frame (Renderer::begin_frame, take_frame): the GPU's display list starts
	 * over. Without it the list only grows, by every frame's vertices, until memory runs out (Air Trix: a crash in
	 * operator new about a minute in). */
	void run_frame() override
	{
		odin::Antarctic &gpu = board->gpu().antarctic();
		gpu.begin_list();
		board->run_frame();
		gpu.end_open_mesh();
	}
	const std::vector<uint32_t> &picture() const override { return black; }
	const std::vector<int16_t> &sound() const override { return board->sound(false); }
	bool save_state(const std::string &path) override { return board->save_state(path); }
	bool load_state(const std::string &path) override { return board->load_state(path); }
	void set_switches(const std::array<uint16_t, 4> &) override {}
	void set_analog(const std::array<uint8_t, 4> &) override {}
	struct Pad final : odin::HikaruPanel {
		std::vector<GameControl> controls;
		bool coin_was = false;
		void read_inputs(odin::CabinetInputs &inputs) override;
	} pad;
	std::unique_ptr<Hikaru> board;
	std::vector<uint32_t> black;
};

struct Running {
	Game game;
	std::unique_ptr<Board> board;
	unsigned coin = 0;
	bool coin_was = false;
	std::vector<uint32_t> frame; /* XRGB8888 */
	std::string state_path;      /* save_state/load_state take a file: a scratch file in the save folder */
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

Gaelco3dBoard::Gaelco3dBoard(const Game &game) : board(std::make_unique<Gaelco3d>(gaelco3d_roms(game)))
{
	board->set_name(game.name);
	board->reset();
	board->set_gpu(false, false, false); /* the board's own picture, drawn on the CPU, as Odin at 1x */
	board->set_one_picture(true);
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

RollextBoard::RollextBoard(const Game &game) : board(std::make_unique<Rollext>(rollext_roms(game)))
{
	board->set_name(game.name);
	/* the cabinet's mode in its EEPROM (Odin's play_rollext): the standard (upright) cabinet's value, put back only
	 * where another cabinet's was left */
	for (const Game::Cabinet &model : game.cabinets)
		if (model.eeprom_setting)
			board->set_eeprom_setting(model.eeprom_setting->byte, model.eeprom_setting->standard,
			                          model.eeprom_setting->value);
	board->reset();
	board->d3plus().set_gpu(false, false); /* the board's own picture, drawn on the CPU, as Odin at 1x */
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

void RollextBoard::run_frame()
{
	board->run_frame();
	const std::vector<int16_t> &in = board->sound();
	front.resize(in.size());
	for (size_t i = 0; i + 1 < in.size(); i += 2) {
		front[i] = left(in[i]);
		front[i + 1] = right(in[i + 1]);
	}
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
	switch (role) {
	case Role::START: return RETRO_DEVICE_ID_JOYPAD_START;
	case Role::SERVICE: return RETRO_DEVICE_ID_JOYPAD_R3;
	case Role::UP: case Role::STICK_UP: case Role::STICK2_UP: return RETRO_DEVICE_ID_JOYPAD_UP;
	case Role::DOWN: case Role::STICK_DOWN: case Role::STICK2_DOWN: return RETRO_DEVICE_ID_JOYPAD_DOWN;
	case Role::LEFT: case Role::STICK_LEFT: case Role::STICK2_LEFT: return RETRO_DEVICE_ID_JOYPAD_LEFT;
	case Role::RIGHT: case Role::STICK_RIGHT: case Role::STICK2_RIGHT: return RETRO_DEVICE_ID_JOYPAD_RIGHT;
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

bool pressed(unsigned port, unsigned id)
{
	return input_state_cb(port, RETRO_DEVICE_JOYPAD, 0, id) != 0;
}

bool control_pressed(const GameControl &control)
{
	const unsigned port = control.player & 1;
	for (const std::string &name : control.pad)
		if (const std::optional<unsigned> id = pad_button(name); id && pressed(port, *id))
			return true;
	if (const std::optional<unsigned> id = role_button(control.role))
		return pressed(port, *id);
	return false;
}

/* An analog control's ADC channel, 0 to 0xFFFF, as Odin's ControlPanel::channel makes it from a gamepad: a stick
 * from its centre, a pedal from released, turned over when the control's low end is the axis's far one */
uint16_t channel(const GameControl &control)
{
	const unsigned port = control.player & 1;
	const bool over = GameControl::turned_over(control.low);
	const auto stick = [&](unsigned index, unsigned id) {
		const int value = input_state_cb(port, RETRO_DEVICE_ANALOG, index, id);
		return static_cast<uint16_t>(std::clamp(over ? 0x8000 - value : 0x8000 + value, 0, 0xFFFF));
	};
	const auto pedal = [&](unsigned id) {
		int value = input_state_cb(port, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_BUTTON, id);
		if (value == 0 && pressed(port, id))
			value = 0x7FFF;
		const int word = std::max(value, 0) * 0xFFFF / 0x7FFF;
		return static_cast<uint16_t>(over ? 0xFFFF - word : word);
	};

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

uint8_t adc(const std::array<uint8_t, 2> &span, uint16_t value)
{
	return static_cast<uint8_t>(span[0] + (span[1] - span[0]) * (value / 65535.0) + 0.5);
}

HikaruBoard::HikaruBoard(std::unique_ptr<Hikaru> made, const Game &game, const std::string &saves) : board(std::move(made))
{
	pad.controls = game.controls;
	board->set_panel(&pad);
	if (!saves.empty())
		board->keep_in(odin::SaveFolder(saves + "/" + game.name));
	board->reset();
	width = odin::SCREEN_WIDTH;
	height = odin::SCREEN_HEIGHT;
	black.assign(size_t{ width } * height, 0xFF000000u);
	fps = 1e9 / static_cast<double>(board->frame_nanoseconds());
	sample_rate = 44100; /* the AICA's */
}

/* The JVS cabinet from the pads: a player word's high byte START, SERVICE, UP, DOWN, LEFT, RIGHT, PUSH1, PUSH2 and
 * the rest as the game list wires each control; the analog channels 0x8000 at the centre (hikaru_host.hpp). Select
 * drops a coin, L3 is TEST, R3 the player's SERVICE */
void HikaruBoard::Pad::read_inputs(odin::CabinetInputs &in)
{
	in = {};
	for (uint16_t &channel : in.jvs_analog)
		channel = 0x8000;
	const bool coin = pressed(0, RETRO_DEVICE_ID_JOYPAD_SELECT) || pressed(1, RETRO_DEVICE_ID_JOYPAD_SELECT);
	in.jvs_coin[0] = coin && !coin_was;
	coin_was = coin;
	if (pressed(0, RETRO_DEVICE_ID_JOYPAD_L3))
		in.jvs_system |= 0x80;
	for (unsigned player = 0; player < 2; player++)
		if (pressed(player, RETRO_DEVICE_ID_JOYPAD_R3))
			in.jvs_player[player] |= 0x4000;
	for (const GameControl &control : controls) {
		if (control.type == GameControl::Type::ANALOG) {
			if (control.analog < 8)
				in.jvs_analog[control.analog] = channel(control);
			continue;
		}
		if (control.button.mask && control_pressed(control))
			in.jvs_player[control.button.player & 1] |= control.button.mask;
	}
}

/* The cabinet's switches and ADC channels from the two pads (Odin's Gaelco3dGame::read_controls, without the balls).
 * Select drops a coin, L3 is TEST, R3 the player's SERVICE. */
void read_controls(Running &r)
{
	std::array<uint16_t, 4> switches{};
	std::array<uint8_t, 4> analog{ 0x80, 0x80, 0x80, 0x80 };
	const auto close = [&](PortSwitch pin) { switches[pin.group] = static_cast<uint16_t>(switches[pin.group] | 1u << pin.bit); };

	input_poll_cb();
	const bool coin = pressed(0, RETRO_DEVICE_ID_JOYPAD_SELECT) || pressed(1, RETRO_DEVICE_ID_JOYPAD_SELECT);
	if (coin && !r.coin_was)
		r.coin = COIN_FRAMES;
	r.coin_was = coin;
	if (r.coin > 0) {
		close(r.board->coin);
		r.coin--;
	}
	if (pressed(0, RETRO_DEVICE_ID_JOYPAD_L3))
		close(r.board->test);
	if (pressed(0, RETRO_DEVICE_ID_JOYPAD_R3))
		close(r.board->service);
	for (const GameControl &control : r.game.controls) {
		if (control.port && control.type != GameControl::Type::ANALOG && control_pressed(control))
			close(*control.port);
		if (control.span)
			analog[control.analog & 3] = adc(*control.span, channel(control));
	}
	for (const PortSwitch pin : r.game.grounded_pins)
		close(pin);
	r.board->set_switches(switches);
	r.board->set_analog(analog);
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
RETRO_API void retro_set_controller_port_device(unsigned, unsigned) {}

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
	info->geometry.base_width = info->geometry.max_width = board ? board->width : Gaelco3d::WIDTH;
	info->geometry.base_height = info->geometry.max_height = board ? board->height : Gaelco3d::HEIGHT;
	info->geometry.aspect_ratio = 4.0f / 3.0f;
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
	odin::GameList list;
	if (!list.load(list_path)) {
		say(RETRO_LOG_ERROR, "can't read the game list %s", list_path.c_str());
		return false;
	}
	const std::string machine = list.machine(name);
	if (!odin::gaelco3d_machine(machine) && !odin::rollext_machine(machine) && machine != "hikaru") {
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

	auto r = std::make_unique<Running>();
	r->game = std::move(*game);
	if (r->game.machine == "hikaru") {
		std::unique_ptr<Hikaru> hikaru = Hikaru::make(r->game, false);
		if (!hikaru) {
			say(RETRO_LOG_ERROR, "%s: the Hikaru board couldn't be built from its files", name.c_str());
			return false;
		}
		r->board = std::make_unique<HikaruBoard>(std::move(hikaru), r->game, saves);
	} else if (odin::rollext_machine(r->game.machine))
		r->board = std::make_unique<RollextBoard>(r->game);
	else
		r->board = std::make_unique<Gaelco3dBoard>(r->game);
	r->frame.assign(size_t{ r->board->width } * r->board->height, 0);
	r->state_path = (saves.empty() ? folder_of(info->path) : saves) + "/" + name + ".odin-state.tmp";
	frames_run = 0;
	running = std::move(r);
	say(RETRO_LOG_INFO, "%s (%s) started", running->game.title.c_str(), running->game.machine.c_str());
	return true;
}

RETRO_API bool retro_load_game_special(unsigned, const struct retro_game_info *, size_t) { return false; }

RETRO_API void retro_unload_game(void)
{
	if (running)
		std::remove(running->state_path.c_str());
	running.reset();
}

RETRO_API unsigned retro_get_region(void) { return RETRO_REGION_NTSC; }

RETRO_API void retro_reset(void)
{
	if (running)
		running->board->reset();
}

RETRO_API void retro_run(void)
{
	if (!running)
		return;
	Running &r = *running;

	frames_run++;
	read_controls(r);
	r.board->run_frame();

	/* RGBA bytes (R first in memory) to XRGB8888 */
	const std::vector<uint32_t> &picture = r.board->picture();
	const size_t n = std::min(picture.size(), r.frame.size());
	for (size_t i = 0; i < n; i++) {
		const uint32_t p = picture[i];
		r.frame[i] = (p & 0xFFu) << 16 | (p & 0xFF00u) | (p >> 16 & 0xFFu);
	}
	video_cb(r.frame.data(), r.board->width, r.board->height, r.board->width * sizeof(uint32_t));

	const std::vector<int16_t> &sound = r.board->sound(); /* left, right */
	if (audio_batch_cb && sound.size() >= 2)
		audio_batch_cb(sound.data(), sound.size() / 2);
}

/* Save states: Odin's board writes them to a file, so they go through a scratch file */
static std::vector<uint8_t> state_bytes()
{
	std::vector<uint8_t> bytes;
	if (!running || !running->board->save_state(running->state_path))
		return bytes;
	if (FILE *f = std::fopen(running->state_path.c_str(), "rb")) {
		std::fseek(f, 0, SEEK_END);
		const long size = std::ftell(f);
		std::fseek(f, 0, SEEK_SET);
		if (size > 0) {
			bytes.resize(static_cast<size_t>(size));
			if (std::fread(bytes.data(), 1, bytes.size(), f) != bytes.size())
				bytes.clear();
		}
		std::fclose(f);
	}
	return bytes;
}

RETRO_API size_t retro_serialize_size(void)
{
	const size_t size = state_bytes().size();
	return size ? size + 64 * 1024 : 0; /* room for a state that grows a little */
}

RETRO_API bool retro_serialize(void *data, size_t size)
{
	const std::vector<uint8_t> bytes = state_bytes();
	if (bytes.empty() || bytes.size() + sizeof(uint32_t) > size)
		return false;
	const uint32_t length = static_cast<uint32_t>(bytes.size());
	std::memcpy(data, &length, sizeof(length));
	std::memcpy(static_cast<uint8_t *>(data) + sizeof(length), bytes.data(), bytes.size());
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
	FILE *f = std::fopen(running->state_path.c_str(), "wb");
	if (!f)
		return false;
	const bool written = std::fwrite(static_cast<const uint8_t *>(data) + sizeof(length), 1, length, f) == length;
	std::fclose(f);
	return written && running->board->load_state(running->state_path);
}

RETRO_API void retro_cheat_reset(void) {}
RETRO_API void retro_cheat_set(unsigned, bool, const char *) {}
RETRO_API void *retro_get_memory_data(unsigned) { return nullptr; }
RETRO_API size_t retro_get_memory_size(unsigned) { return 0; }

} /* extern "C" */
