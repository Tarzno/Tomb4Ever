#include "../tomb4/pch.h"
#include "compass_sense.h"
#include "ask.h"
#include "level_facts.h"
#include "../specific/file.h"
#include "../specific/function_stubs.h"
#include "../game/control.h"
#include "../game/gameflow.h"
#include "../game/objects.h"
#include "../game/newinv.h"
#include "../game/trng/trng_flep_patches.h"
#include "../game/trng/trng_classic_inventory.h"
#include <cmath>
#include <vector>

// The game manager tells places by the compass ("9 squares northeast"), and a player holds that against the compass
// in the inventory and against a walkthrough. Both read the letter under the needle's red end as the way Lara faces -
// also where the needle is built as a real compass and turns the other way (measured on the walkthroughs of The Quest
// of Gold and Tomb Raider Redux, log 1351). Which letter that is differs from game to game:
//
//   * the needle's turn: tomb4 turns it by Lara's heading less half a turn; The Quest of Gold and Redux patch that to
//     minus her heading; ClassicInventory has a rule of its own per build and per record;
//   * the model: which end of the needle is red (Redux: the other one than tomb4's; Shadow of Darkness: a needle that
//     lies across), and how the needle's mesh lies on the dial.
//
// So the needle is worked out here as it is drawn. Of the needle's own mesh, +z points to the dial's N and +x to its E
// when it is not turned; tomb4's needle has its red end at -z, and what cannot be read is taken for that.

namespace {

std::vector<uint8_t> pages;
enum RedEnd { RED_UNKNOWN, RED_NEAR, RED_FAR, RED_LEFT, RED_RIGHT };   // -z, +z, -x, +x of the mesh
RedEnd red_end = RED_UNKNOWN;

const int32_t PAGE_BYTES = 256 * 256 * 4;
const int32_t NEEDLE_MESH = 1;

bool Wanted() {
	return T4PFactsRuns() || t4p_ask_socket >= 0;
}

struct Vec { double x, y, z; };

double Radians(int32_t angle) {
	return (double)(int16_t)angle * M_PI / 32768.0;
}

Vec RotX(Vec v, double a) { return {v.x, v.y * cos(a) - v.z * sin(a), v.y * sin(a) + v.z * cos(a)}; }
Vec RotY(Vec v, double a) { return {v.x * cos(a) + v.z * sin(a), v.y, v.z * cos(a) - v.x * sin(a)}; }
Vec RotZ(Vec v, double a) { return {v.x * cos(a) - v.y * sin(a), v.x * sin(a) + v.y * cos(a), v.z}; }

// gar_RotYXZsuperpack for a direction: the pose of mesh `index` on the mesh that carries it, in the first frame.
Vec Posed(Vec v, const uint16_t* rot, int32_t index) {
	for (; index > 0; index--)
		rot += (rot[0] & 0xC000) ? 1 : 2;
	switch (rot[0] >> 14) {
		case 0: {
			const uint32_t packed = ((uint32_t)rot[0] << 16) + rot[1];
			v = RotZ(v, Radians((packed & 0x3FF) << 6));
			v = RotX(v, Radians(((packed >> 20) & 0x3FF) << 6));
			return RotY(v, Radians(((packed >> 10) & 0x3FF) << 6));
		}
		case 1: return RotX(v, Radians((rot[0] & 0xFFF) << 4));
		case 2: return RotY(v, Radians((rot[0] & 0xFFF) << 4));
		default: return RotZ(v, Radians((rot[0] & 0xFFF) << 4));
	}
}

} // namespace

void T4PCompassKeepPages(const uint8_t* bgra, size_t bytes) {
	pages.clear();
	red_end = RED_UNKNOWN;
	if (Wanted() && bgra)
		pages.assign(bgra, bgra + bytes);
}

void T4PCompassReadNeedle() {
	const OBJECT_INFO* object = &objects[COMPASS_ITEM];
	if (pages.empty())
		return;
	if (object->loaded && object->nmeshes > NEEDLE_MESH && meshes) {
		const MESH_DATA* mesh = (const MESH_DATA*)meshes[object->mesh_index + 2 * NEEDLE_MESH];
		double red[4] = {}, low[2] = {1e9, 1e9}, high[2] = {-1e9, -1e9};   // red: -z, +z, -x, +x
		int32_t samples[4] = {};
		const auto face = [&](const int16_t* corner, int32_t count, uint16_t texture) {
			texture &= 0x7FFF;
			if (texture >= num_textinfo)
				return;
			const TEXTURESTRUCT* t = &textinfo[texture];
			const float us[4] = {t->u1, t->u2, t->u3, t->u4}, vs[4] = {t->v1, t->v2, t->v3, t->v4};
			double mx = 0, mz = 0, mu = 0, mv = 0;
			for (int32_t i = 0; i < count; i++) {
				if (corner[i] < 0 || corner[i] >= mesh->nVerts)
					return;
				const GFXVERTEX& p = mesh->Buffer[corner[i]];
				mx += p.x / count; mz += p.z / count; mu += us[i] / count; mv += vs[i] / count;
				low[0] = std::min(low[0], (double)p.x); high[0] = std::max(high[0], (double)p.x);
				low[1] = std::min(low[1], (double)p.z); high[1] = std::max(high[1], (double)p.z);
			}
			for (int32_t i = 0; i < count; i++) {
				for (const double in : {0.15, 0.35, 0.55}) {   // from the corner towards the face's middle
					const GFXVERTEX& p = mesh->Buffer[corner[i]];
					const double x = p.x * (1 - in) + mx * in, z = p.z * (1 - in) + mz * in;
					const int32_t u = (int32_t)((us[i] * (1 - in) + mu * in) * 255.0), v = (int32_t)((vs[i] * (1 - in) + mv * in) * 255.0);
					const size_t at = (size_t)t->tpage * PAGE_BYTES + ((v & 255) * 256 + (u & 255)) * 4;
					if (at + 4 > pages.size())
						continue;
					const int32_t end = fabs(z) >= fabs(x) ? (z > 0 ? 1 : 0) : (x > 0 ? 3 : 2);
					red[end] += pages[at + 2] - (pages[at + 1] + pages[at]) / 2.0;
					samples[end]++;
				}
			}
		};
		if (mesh && mesh->Buffer && mesh->nVerts > 0) {
			for (int32_t i = 0; i < mesh->ngt4; i++)
				face(mesh->gt4 + 6 * i, 4, (uint16_t)mesh->gt4[6 * i + 4]);
			for (int32_t i = 0; i < mesh->ngt3; i++)
				face(mesh->gt3 + 5 * i, 3, (uint16_t)mesh->gt3[5 * i + 3]);
			const int32_t a = high[1] - low[1] >= high[0] - low[0] ? 0 : 2;   // the needle lies along z, or along x
			if (samples[a] && samples[a + 1]) {
				const double first = red[a] / samples[a], second = red[a + 1] / samples[a + 1];
				if (std::max(first, second) > 50.0 && fabs(first - second) > 40.0)
					red_end = (RedEnd)(RED_NEAR + a + (second > first ? 1 : 0));
				Log(5, "Compass needle: along %s, redness %.0f at the low end, %.0f at the high end", a ? "x" : "z", first, second);
			}
		}
	}
	std::vector<uint8_t>().swap(pages);
}

std::string T4PCompassJson() {
	const OBJECT_INFO* object = &objects[COMPASS_ITEM];
	if (!object->loaded || object->nmeshes <= NEEDLE_MESH || object->anim_index < 0)
		return "";
	const int16_t* frame = anims[object->anim_index].frame_ptr;
	if (!frame)
		return "";

	// On tomb4's dial the needle's z runs up the mesh that carries it. A model built another way (Kitten Adventure:
	// four meshes, needle and dial both turned round) has a dial of its own, whose N is not known: its maker made the
	// needle fit it, so it is read as tomb4's.
	const Vec along = Posed({0, 0, 1}, (const uint16_t*)frame + 9, NEEDLE_MESH);
	const RedEnd red = along.y < -0.9 ? red_end : RED_UNKNOWN;
	if (T4P_GETENV("T4P_DEBUG_COMPASS")) {
		fprintf(stderr, "COMPASS: level %d, %d meshes, red end %d (1 -z, 2 +z, 3 -x, 4 +x), the needle's z lies at (%.2f,%.2f,%.2f) of the dial - %s\n",
		        (int32_t)gfCurrentLevel, (int32_t)object->nmeshes, (int32_t)red_end, along.x, along.y, along.z, red == red_end ? "tomb4's dial" : "another dial");
	}

	static const Vec ends[] = {{0, 0, -1}, {0, 0, -1}, {0, 0, 1}, {-1, 0, 0}, {1, 0, 0}};
	static const char* const ways[] = {"\"+z\"", "\"+x\"", "\"-z\"", "\"-x\""};
	const char *north = nullptr, *east = nullptr;
	for (int32_t quarter = 0; quarter < 4; quarter++) {   // Lara faces +z, +x, -z, -x
		const int32_t heading = quarter * 0x4000;
		int32_t turn;
		if (NGCinvActive()) {
			if (!NGCinvCompassTurn(heading, NEEDLE_MESH, &turn))
				return "";
		} else if (NGFlepExePatches()->compass_needle_xor_on) {
			turn = heading ^ NGFlepExePatches()->compass_needle_xor;
		} else {
			turn = heading - 0x8000;
		}
		const Vec tip = RotY(ends[red], Radians(turn));
		const double letter = atan2(tip.x, tip.z) * 180.0 / M_PI;   // 0 = N, 90 = E
		if (fabs(letter) < 30.0)
			north = ways[quarter];
		else if (fabs(letter - 90.0) < 30.0)
			east = ways[quarter];
	}
	return north && east ? std::string("[") + north + "," + east + "]" : "";
}
