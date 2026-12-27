/*
 * OdinStation - the racing wheel in the core (cores/odin/odin_libretro.cpp, Wheel), checked without a game's ROMs: which
 * games of Odin's list take it, what their controls read from it, and which way their motor turns it.
 *
 * The core's file is taken in whole, as in odin_scale_test.cpp (tools/test-odin.sh). An argument: Odin's game list.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "../odin_libretro.cpp"

#include <set>

namespace {

int failures;
std::set<unsigned> held; /* player 1's pad buttons */

#define CHECK(what, ...)                                                                                               \
	do {                                                                                                           \
		if (!(what)) {                                                                                         \
			failures++;                                                                                    \
			std::printf("FAIL line %d: ", __LINE__);                                                       \
			std::printf(__VA_ARGS__);                                                                      \
			std::printf("\n");                                                                             \
		}                                                                                                      \
	} while (0)

int16_t input(unsigned port, unsigned device, unsigned index, unsigned id)
{
	if (device == RETRO_DEVICE_ANALOG && index == RETRO_DEVICE_INDEX_ANALOG_LEFT && id == RETRO_DEVICE_ID_ANALOG_X)
		return port == 0 ? -12345 : 0;
	return device == RETRO_DEVICE_JOYPAD && port == 0 && held.count(id);
}

const GameControl &control(const std::string &id)
{
	for (const GameControl &c : running->game.controls)
		if (c.id == id)
			return c;
	std::printf("FAIL: %s has no control %s\n", running->game.name.c_str(), id.c_str());
	std::exit(1);
}

} /* namespace */

int main(int argc, char **argv)
{
	odin::GameList list;
	if (argc < 2 || !list.load(argv[1])) {
		std::printf("no game list\n");
		return 1;
	}
	input_state_cb = input;
	const auto play = [&](const char *name) {
		std::optional<Game> game = list.describe(name);
		if (!game) {
			std::printf("FAIL: %s isn't in the list\n", name);
			std::exit(1);
		}
		running = std::make_unique<Running>();
		running->game = std::move(*game);
		buttons_load(running->game, "");
		held.clear();
		retro_odinstation_wheel(0, 0, 0, 0, 0, 0);
	};

	/* The games driven with a wheel, and no others */
	const std::set<std::string> driven = { "sgnascar", "atvtrack", "smashdrv", "radikalb", "speedup", "rollext", "surfplnt" };
	unsigned games = 0;
	for (const char *const name : { "airtrix", "airtrixo", "braveff", "pharrier", "swracer", "sgnascar", "sgnascaro", "von4",
	                                "atvtrack", "atvtracka", "gfootbal", "smashdrv", "smashdrvb", "smashdrvs", "radikalb",
	                                "radikalba", "footbpow", "footbpow14", "speedup", "speedup10", "surfplnt", "surfplnt10",
	                                "rollext" }) {
		play(name);
		const bool wants = driven.count(running->game.family()) != 0;
		CHECK((retro_odinstation_takes_wheel() != 0) == wants, "%s: takes_wheel is %d", name, !wants);
		retro_odinstation_wheel(1, 32767, 0xFFFF, 0xFFFF, 1, 1);
		CHECK(wheel.on == wants, "%s: the wheel is %s", name, wants ? "left out" : "taken");
		games++;
	}

	/* Star Wars Racer: a wheel handed over all the same changes nothing on its levers or its buttons */
	play("swracer");
	retro_odinstation_wheel(1, 32767, 0xFFFF, 0xFFFF, 1, 1);
	CHECK(channel(control("left_lever")) == 0x8000 && channel(control("right_lever")) == 0x8000, "swracer: a lever moved");
	CHECK(!control_pressed(control("boost")) && !control_pressed(control("brake")), "swracer: a button is pressed");

	/* NASCAR Arcade: the three channels at full resolution, the pad's stick left out; the pad's again without the wheel */
	play("sgnascar");
	retro_odinstation_wheel(1, 1, 257, 513, 0, 0);
	CHECK(channel(control("steering_wheel")) == 0x8001, "sgnascar: steering %04x", channel(control("steering_wheel")));
	CHECK(channel(control("gas_pedal")) == 257 && channel(control("brake_pedal")) == 513, "sgnascar: pedals");
	retro_odinstation_wheel(1, -32767, 0, 0, 0, 0);
	CHECK(channel(control("steering_wheel")) == 1, "sgnascar: full left %04x", channel(control("steering_wheel")));
	retro_odinstation_wheel(0, 0, 0, 0, 0, 0);
	CHECK(channel(control("steering_wheel")) == 0x8000 - 12345, "sgnascar: the stick");
	/* the stick steers while the pedals stay the wheel's; for each pedal the further pressed of it and the trigger */
	retro_odinstation_wheel(2, 20000, 257, 0xFFFF, 0, 0);
	CHECK(channel(control("steering_wheel")) == 0x8000 - 12345, "sgnascar: the stick over the wheel");
	CHECK(channel(control("gas_pedal")) == 257 && channel(control("brake_pedal")) == 0xFFFF, "sgnascar: pedals with the stick");
	retro_odinstation_wheel(1, 0, 0x5000, 0, 0, 0);
	CHECK(channel(control("gas_pedal")) == 0x5000, "sgnascar: gas past a quarter %04x", channel(control("gas_pedal")));
	held = { RETRO_DEVICE_ID_JOYPAD_R2 };
	CHECK(channel(control("gas_pedal")) == 0xFFFF, "sgnascar: the trigger over the pedal");
	held.clear();
	retro_odinstation_wheel(0, 0, 0, 0, 0, 0);
	/* its drive board: 01-3F to the left, 41-7F to the right, as DriveBoard has them */
	const unsigned first = running->game.drive_first_output;
	const auto drive = [&](uint8_t command) {
		std::array<uint8_t, 4> outputs{};
		for (unsigned bit = 0; bit < 8; bit++)
			if (~command & (1u << bit))
				outputs[(first - 1 + bit) / 8] |= static_cast<uint8_t>(0x80u >> ((first - 1 + bit) % 8));
		wheel.frame(running->game, { outputs, {}, std::nullopt, std::nullopt, {} });
		int force = 0, shake = 0;
		CHECK(retro_odinstation_wheel_feel(&force, &shake) == wheel.on, "sgnascar: its motor");
		return force;
	};
	CHECK(drive(0x7F) == 0, "a force with the wheel out");
	retro_odinstation_wheel(1, 0, 0, 0, 0, 0);
	CHECK(drive(0x7F) == 1000 && drive(0x3F) == -1000 && drive(0x40) == 0 && drive(0x00) == 0 && drive(0xC1) == 0,
	      "sgnascar: the drive board's forces");
	/* the drive board's own torque, when it runs, goes first */
	wheel.frame(running->game, { {}, {}, -21, std::nullopt, {} });
	CHECK(wheel.force == -333, "sgnascar: torque %d", wheel.force.load());

	/* pedals that are buttons, and the pad's own beside them */
	play("smashdrv");
	retro_odinstation_wheel(1, 0, 0x2000, 0, 0, 0);
	CHECK(!control_pressed(control("gas_pedal")), "smashdrv: gas at an eighth");
	retro_odinstation_wheel(1, 0, 0x5000, 0, 0, 0);
	CHECK(control_pressed(control("gas_pedal")) && !control_pressed(control("brake_pedal")), "smashdrv: gas");
	retro_odinstation_wheel(1, 0, 0, 0x5000, 0, 0);
	CHECK(!control_pressed(control("gas_pedal")) && control_pressed(control("brake_pedal")), "smashdrv: brake");
	/* its seat motor (output 19) shakes the wheel */
	std::array<uint8_t, 3> outputs{ 0, 0, 0x20 };
	std::array<uint8_t, 20> levels{};
	levels[18] = 255;
	wheel.frame(running->game, { outputs, levels, 63, std::nullopt, {} });
	CHECK(wheel.shake == Wheel::SHAKE_MOST && wheel.force == 1000 && wheel.motor, "smashdrv: its motors");

	/* ATV Track's levers: the brake pedal or either paddle */
	play("atvtrack");
	retro_odinstation_wheel(1, 0, 0, 0, 1, 0);
	CHECK(control_pressed(control("left_brake")) && !control_pressed(control("right_brake")), "atvtrack: left paddle");
	retro_odinstation_wheel(1, 0, 0, 0, 0, 1);
	CHECK(!control_pressed(control("left_brake")) && control_pressed(control("right_brake")), "atvtrack: right paddle");

	/* Rolling Extreme: brakes on the pedals, SMASH on the paddles (L1 and R1 with the pad's) */
	play("rollext");
	held = { RETRO_DEVICE_ID_JOYPAD_L };
	retro_odinstation_wheel(1, 0, 0, 0x5000, 1, 0);
	CHECK(control_pressed(control("left_brake")) && control_pressed(control("left_smash")) &&
	      !control_pressed(control("right_brake")) && !control_pressed(control("right_smash")), "rollext: left side");
	retro_odinstation_wheel(1, 0, 0, 0, 1, 0);
	CHECK(!control_pressed(control("left_brake")), "rollext: a paddle brakes");

	/* no motor of its own */
	play("radikalb");
	retro_odinstation_wheel(1, 0, 0, 0, 0, 0);
	wheel.frame(running->game, {});
	CHECK(!wheel.motor && wheel.force == 0, "radikalb: a motor");

	running.reset();
	if (!failures)
		std::printf("ok   the racing wheel: %u games\n", games);
	return failures != 0;
}
