/*
 * OdinStation - linked cabinets on a split screen (cores/odin/odin_libretro.cpp, LinkedBoard) with a game's own ROMs: the
 * machines run, link and answer their own pads. tools/test-odin.sh runs it when it is given a folder with speedup.zip.
 *
 *   odin_link_test <assets folder> <games folder> <saves folder> <players> <frames> [picture prefix [every]] [script]
 *
 * ODIN_TEST_SCALE=2 to 4: drawn on this PC's Vulkan at that internal resolution.
 *
 * ODIN_TEST_GAME=radikalb: that set in place of speedup.
 *
 * The script is "frame:pad:button:frames,..." with a libretro button's number.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "../odin_libretro.cpp"
#include "test_card.hpp"

namespace {

std::string assets, games, saves, players_asked, scale_asked = "1";
unsigned long long now_frame;
struct Press {
	unsigned long long at, frames;
	unsigned pad, id;
};
std::vector<Press> presses;
std::vector<uint32_t> last;
unsigned last_w, last_h;
size_t samples;
double loudest;

bool environment(unsigned cmd, void *data)
{
	switch (cmd) {
	case RETRO_ENVIRONMENT_GET_CORE_ASSETS_DIRECTORY: *static_cast<const char **>(data) = assets.c_str(); return true;
	case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY: *static_cast<const char **>(data) = games.c_str(); return true;
	case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY: *static_cast<const char **>(data) = saves.c_str(); return true;
	case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: return true;
	case RETRO_ENVIRONMENT_SET_HW_RENDER:
	case RETRO_ENVIRONMENT_SET_HW_RENDER_CONTEXT_NEGOTIATION_INTERFACE: return scale_asked != "1";
	case RETRO_ENVIRONMENT_GET_HW_RENDER_INTERFACE:
		*static_cast<const retro_hw_render_interface_vulkan **>(data) = &iface;
		return true;
	case RETRO_ENVIRONMENT_GET_VARIABLE: {
		auto *v = static_cast<retro_variable *>(data);
		if (!std::strcmp(v->key, "odin_linked_players"))
			v->value = players_asked.c_str();
		else if (!std::strcmp(v->key, "odin_internal_resolution"))
			v->value = scale_asked.c_str();
		else
			return false;
		return true;
	}
	default: return false;
	}
}

void video(const void *data, unsigned w, unsigned h, size_t pitch)
{
	if (!data || data == RETRO_HW_FRAME_BUFFER_VALID)
		return;
	last_w = w;
	last_h = h;
	last.resize(size_t{ w } * h);
	for (unsigned y = 0; y < h; y++)
		std::memcpy(&last[size_t{ y } * w], static_cast<const uint8_t *>(data) + y * pitch, w * 4);
}

size_t audio(const int16_t *data, size_t frames)
{
	samples += frames;
	for (size_t i = 0; i < 2 * frames; i++)
		loudest = std::max(loudest, std::abs(data[i] / 32768.0));
	return frames;
}

int16_t input(unsigned port, unsigned device, unsigned, unsigned id)
{
	for (const Press &p : presses)
		if (p.pad == port && now_frame >= p.at && now_frame < p.at + p.frames && device == RETRO_DEVICE_JOYPAD && p.id == id)
			return 1;
	return 0;
}

void picture(const std::string &path)
{
	FILE *f = std::fopen(path.c_str(), "wb");
	if (!f)
		return;
	std::fprintf(f, "P6\n%u %u\n255\n", last_w, last_h);
	for (const uint32_t p : last) {
		const uint8_t rgb[3] = { uint8_t(p >> 16), uint8_t(p >> 8), uint8_t(p) };
		std::fwrite(rgb, 1, 3, f);
	}
	std::fclose(f);
}

} /* namespace */

int main(int argc, char **argv)
{
	if (argc < 6) {
		std::printf("usage: odin_link_test <assets> <games> <saves> <players> <frames> [prefix] [every] [script]\n");
		return 2;
	}
	assets = argv[1];
	games = argv[2];
	saves = argv[3];
	players_asked = argv[4];
	const unsigned long long frames = std::strtoull(argv[5], nullptr, 10);
	const std::string prefix = argc > 6 ? argv[6] : "";
	const unsigned long long every = argc > 7 ? std::strtoull(argv[7], nullptr, 10) : 0;
	for (const char *at = argc > 8 ? argv[8] : ""; *at;) {
		Press p{};
		int used = 0;
		if (std::sscanf(at, "%llu:%u:%u:%llu%n", &p.at, &p.pad, &p.id, &p.frames, &used) != 4)
			break;
		presses.push_back(p);
		at += used;
		if (*at == ',')
			at++;
	}
	retro_set_environment(environment);
	retro_set_video_refresh(video);
	retro_set_audio_sample_batch(audio);
	retro_set_input_poll([] {});
	retro_set_input_state(input);
	const char *const set = std::getenv("ODIN_TEST_GAME");
	const std::string path = games + "/" + (set ? set : "speedup") + ".zip";
	const retro_game_info info{ path.c_str(), nullptr, 0, nullptr };
	if (const char *const scale = std::getenv("ODIN_TEST_SCALE"))
		scale_asked = scale;
	if (!retro_load_game(&info))
		return 1;
	if (scale_asked != "1") {
		make_card([](void *, const retro_vulkan_image *, uint32_t, const VkSemaphore *, uint32_t) {});
		vk_context_reset();
	}
	uint64_t sent = 0, words = 0;
	std::vector<uint64_t> spent;
	for (now_frame = 0; now_frame < frames; now_frame++) {
		const auto from = std::chrono::steady_clock::now();
		retro_run();
		spent.push_back(static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - from).count()));
		if (running->board->machines() > 1) {
			auto &first = *static_cast<LinkedBoard *>(running->board.get());
			for (odin::GaelcoLink *cable : first.cables)
				for (const uint16_t word : cable->m_inbox) { /* what the frame sent, less its tick */
					words++;
					sent += (word & 0x100) != 0;
				}
		}
		if (every && now_frame % every == every - 1) {
			char name[32];
			std::snprintf(name, sizeof(name), "-%06llu.ppm", now_frame + 1);
			if (running->board->drew()) {
				const Pixels shown = read_window();
				last_w = shown.w;
				last_h = shown.h;
				last.resize(size_t{ shown.w } * shown.h);
				for (size_t i = 0; i < last.size(); i++)
					last[i] = uint32_t{ shown.rgba[4 * i] } << 16 | uint32_t{ shown.rgba[4 * i + 1] } << 8 | shown.rgba[4 * i + 2];
			}
			picture(prefix + name);
		}
	}
	std::sort(spent.begin(), spent.end());
	std::printf("%u machines, %ux%u, %zu samples, loudest %.2f; link: %llu words, %llu bytes; a frame %.1f ms (median), %.1f (99%%)\n",
	            running->board->machines(), last_w, last_h, samples, loudest, static_cast<unsigned long long>(words),
	            static_cast<unsigned long long>(sent), static_cast<double>(spent[spent.size() / 2]) / 1e3, static_cast<double>(spent[spent.size() * 99 / 100]) / 1e3);
	const bool linked = running->board->machines() == 1 || sent > 0;
	/* each player's own controller has the pedals' trigger effects, and no controller more */
	const bool has = set ? retro_odinstation_has_pedals(0) : true;
	bool pedals = true;
	for (int port = 0; port < 4; port++)
		if (retro_odinstation_has_pedals(port) != (has && port < static_cast<int>(running->board->machines()))) {
			std::printf("controller %d: pedals %d\n", port + 1, retro_odinstation_has_pedals(port));
			pedals = false;
		}
	retro_unload_game();
	return linked && pedals ? 0 : 1;
}
