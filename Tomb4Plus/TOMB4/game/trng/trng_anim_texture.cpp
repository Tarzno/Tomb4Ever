#include "../../tomb4/pch.h"
#include "../../tomb4/legacy_saves.h"

#include "trng_anim_texture.h"

#include <vector>

#include "trng.h"
#include "trng_progressive_action.h"   // AZ_TEXTURE_SEQUENCE, log 1193
#include "trng_script_parser.h"   // ng_script_is_trng
#include "../control.h"           // GlobalCounter, for the debug trace only
#include "../gameflow.h"          // gfCurrentLevel, gfUVRotate
#include "../../specific/file.h"  // textinfo, aranges and their counts

namespace {

// The type word NGLE stores per range (chunk 0x8002).
constexpr uint16_t FAN_MASK_ANIM = 0xE000;
constexpr uint16_t FAN_MASK_FPS_UV = 0x1F00;     // a UV range: frames a second
constexpr uint16_t FAN_MASK_UVROTATE = 0x00FF;   // a UV range: pixels a step, signed
constexpr uint16_t FAN_MASK_FRAME_DELAY = 0x3FFF; // a frame range: milliseconds
constexpr uint16_t FAN_FRAMES = 0x0000;
constexpr uint16_t FAN_P_FRAMES = 0x4000;
constexpr uint16_t FAN_RIVER_ROTATE = 0xA000;
constexpr uint16_t FAN_HALF_ROTATE = 0xC000;

// Bits of an editor tile number in chunk 0x8018. NGLE sets the first; TRNG adds the
// other two at the level start from the texture itself.
constexpr uint16_t REMAP_TRIANGLE = 0x1000;
constexpr uint16_t REMAP_TRANSPARENT = 0x2000;
constexpr uint16_t REMAP_MIRRORED = 0x4000;
constexpr int32_t REMAP_TILE = 0x03FF;

constexpr uint16_t SAR_TEST_STOP = 0x0001;
constexpr uint16_t SAR_UV_NEGATIVE = 0x0002;

constexpr int32_t TABLE_RANGES = 40;   // the arrays of chunk 0x8002

struct UVEntry {
	std::vector<float> org_v;        // the top edge each texture scrolls from
	std::vector<uint16_t> slots;     // textinfo indices
	float height = 0.0F;             // of the part shown
	int32_t speed = 0;               // pixels a step
	int32_t mask = 0;                // the scroll position wraps at mask + 1
	uint32_t last_time = 0;
	uint32_t delay = 0;              // milliseconds between steps, 0 = every frame
	int32_t pos = 0;
	uint16_t type = 0;               // bit 0: the script's speed, times half the frame's ticks
	bool stopped = false;
	bool triangle = false;
	bool reversed = false;           // flipeffect 60 - `speed` already has the sign
	int32_t top = 1;                 // a triangle's highest corner, as an index into u1, v1, u2, ...
	int32_t range = -1;              // NGLE's range
};

struct FrameEntry {
	std::vector<uint16_t> slots;
	std::vector<TEXTURESTRUCT> records;   // the textures as the level has them (p-frames)
	uint32_t last_time = 0;
	uint32_t delay = 0;              // milliseconds between steps, 0 = the exe's own pace
	uint16_t type = FAN_FRAMES;
	bool stopped = false;
	int32_t frame_to_set = 0;
	int32_t index_to_set = 0;
	int32_t river = -1;              // the UV entry that scrolls the same textures
	int32_t range = -1;
};

std::vector<UVEntry> uv_list;
std::vector<FrameEntry> frame_list;
bool lists_active = false;

// TextureSequence= (log 1193). SEQ_ flags as TRNG's header.
constexpr uint16_t SEQ_LOOP = 0x0001;
constexpr uint16_t SEQ_LOOP_INVERSE = 0x0002;
constexpr uint16_t SEQ_STOP_AT_FIRST = 0x0004;
constexpr int32_t MAX_TEX_SEQUENCES = 100;     // a level's list (TRNG's MAX_TEX_SEQUENCE)
constexpr int32_t MAX_TEX_SEQUENCE_ID = 1000;  // VetID's size

struct TexSequence {
	uint32_t level = 0;
	uint16_t id = 0;
	uint16_t flags = 0;
	uint16_t frame_delay = 1;       // frames between pictures, 30 / FPS
	int32_t total = 0;              // TRNG's TotFrames: the count byte
	std::vector<uint8_t> pictures;  // two a byte as TRNG unpacks them (2 x total)
};

// Each level's list in script order, as TRNG's VetSequenze; and each id's place in it
// (VetID): -1 = no such id. A place at or past the list's end - an empty record's id -
// names an empty sequence.
std::vector<TexSequence> tex_sequences;   // all levels; `place` counts within one
struct TexSequenceId {
	uint32_t level;
	uint16_t id;
	int32_t place;
};
std::vector<TexSequenceId> tex_sequence_ids;

const TexSequence* TexSequenceAt(int32_t place) {
	int32_t n = 0;
	for (const TexSequence& t : tex_sequences) {
		if (t.level != (uint32_t)gfCurrentLevel)
			continue;
		if (n++ == place)
			return &t;
	}
	return nullptr;
}

int32_t TexSequencePlace(uint16_t id) {
	int32_t place = -1;
	for (const TexSequenceId& t : tex_sequence_ids)
		if (t.level == (uint32_t)gfCurrentLevel && t.id == id)
			place = t.place;   // the last record of that id wins, as VetID[] is overwritten
	return place;
}

// T4P_DEBUG_ANIM_TEXTURE_TRACE=1 - the two lists at the level start, every stop /
// restart / reversal, and the scroll positions every 30 frames.
bool AnimTextureTraceEnabled() {
	static const bool enabled = T4P_GETENV("T4P_DEBUG_ANIM_TEXTURE_TRACE") != nullptr;
	return enabled;
}

int32_t ToPixels(float cord) {
	const float temp = 256.0F * cord;
	return (int32_t)temp;
}

float ToCord(int32_t pixels) {
	return (float)pixels / 256.0F;
}

// GetTickCount() as Windows gives it: it moves 64 times a second. TRNG's intervals are
// compared with it, and for the short ones (32 ms against a 33 ms frame) that decides
// whether a surface moves every frame or every second one.
uint32_t WindowsTickCount() {
	const uint64_t ticks = (uint64_t)SDL_GetTicks() * 64 / 1000;
	return (uint32_t)(ticks * 1000 / 64);
}

bool SlotIsValid(int32_t slot) {
	return slot >= 0 && slot < num_textinfo;
}

// TRNG's TailTr4ToTom: the editor tile a texture of the level was made from, -1 when
// the table does not name it.
int32_t TileOfSlot(int32_t slot) {
	for (const NGTailRemap &r : ng_tail_remap)
		if (r.tr4 == slot)
			return r.tom;
	return -1;
}

// TRNG's TailTomToTr4. The flag bits count: a plain number finds the plain texture.
int32_t SlotOfTile(int32_t tile) {
	for (const NGTailRemap &r : ng_tail_remap)
		if (r.tom == tile)
			return r.tr4;
	return -1;
}

// The height of a texture in pixels, as TRNG measures it (right-hand corners).
int32_t TextureHeight(const TEXTURESTRUCT *t) {
	return ToPixels(t->v3) - ToPixels(t->v2) + 1;
}

uint16_t RangeWord(int32_t range) {
	if (range < 0 || range >= TABLE_RANGES)
		return 0;
	return ng_animated_texture.total_info_range_animation[range];
}

uint32_t WordInterval(uint16_t word) {
	const int32_t fps = (word & FAN_MASK_FPS_UV) >> 8;
	return fps ? (uint32_t)(1000 / fps) : 0;
}

struct RiverRange {
	std::vector<uint16_t> slots;
	int32_t range;
	uint32_t delay;
};

void AddUVTexture(UVEntry *e, int32_t slot) {
	if (!SlotIsValid(slot))
		return;
	e->org_v.push_back(textinfo[slot].v1);
	e->slots.push_back((uint16_t)slot);
}

} // namespace

bool NGBuildAnimatedTextures() {
	uv_list.clear();
	frame_list.clear();
	lists_active = false;

	if (!ng_script_is_trng || !aranges || num_anim_range_words < 1)
		return false;

	lists_active = true;

	const NGAnimatedTexture &table = ng_animated_texture;   // all zero without the chunk
	const bool has_table = table.test;
	const int32_t table_ranges = table.total_range_ng < TABLE_RANGES ? table.total_range_ng : TABLE_RANGES;
	const int32_t table_uv = table.total_uv_rotations < TABLE_RANGES ? table.total_uv_rotations : TABLE_RANGES;

	// CorreggiRemapTail: mark the transparent and the mirrored textures.
	for (NGTailRemap &r : ng_tail_remap) {
		if (!SlotIsValid(r.tr4))
			continue;
		if (textinfo[r.tr4].drawtype & 2)
			r.tom |= REMAP_TRANSPARENT;
		if (textinfo[r.tr4].flag & 1)
			r.tom |= REMAP_MIRRORED;
	}

	std::vector<RiverRange> rivers;
	int32_t pos = 0;
	const int32_t total = aranges[pos++];
	int32_t range = 0;    // TRNG's IndiceRangeNG: lives across the loop, a river range takes the one before it
	uint16_t type = 0;    // TRNG's SettingTipoAnim, likewise

	// aranges[pos] is a range's texture count less one; false past the end.
	auto range_fits = [&](int32_t at) -> bool {
		return at < num_anim_range_words && aranges[at] >= 0 && at + 1 + aranges[at] < num_anim_range_words;
	};

	for (int32_t r = 0; r < total; r++) {
		// The compiler (tom2pc) makes ranges of its own for the triangular,
		// transparent and mirrored copies of a scrolling tile. They are passed
		// over: the tile's own range takes the copies in below.
		bool skip;
		do {
			skip = false;
			if (r >= total || !range_fits(pos))
				break;
			const int32_t count = aranges[pos];
			for (int32_t z = 0; z <= count && !skip; z++) {
				const int32_t tile = TileOfSlot(aranges[pos + 1 + z]);
				if (tile == -1 || !(tile & (REMAP_TRIANGLE | REMAP_TRANSPARENT | REMAP_MIRRORED)))
					continue;

				for (int32_t j = 0; j < table_uv; j++) {
					if ((tile & REMAP_TILE) < table.from_tex[j] || (tile & REMAP_TILE) > table.to_tex[j])
						continue;

					// The transparent copy of a river animates AND scrolls: it
					// is added at the end.
					if ((RangeWord(j) & FAN_MASK_ANIM) == FAN_RIVER_ROTATE && (tile & REMAP_TRANSPARENT)) {
						RiverRange river;
						river.range = range;
						river.delay = WordInterval(RangeWord(j));
						for (int32_t k = 0; k <= count; k++)
							if (SlotIsValid(aranges[pos + 1 + k]))
								river.slots.push_back((uint16_t)aranges[pos + 1 + k]);
						if (!river.slots.empty())
							rivers.push_back(river);
					}

					skip = true;
					break;
				}
			}

			if (skip) {
				pos += count + 2;
				r++;
			}
		} while (skip);

		if (r >= total || !range_fits(pos))
			break;

		// NGLE's range, by the first texture whose tile lies in one.
		const int32_t count = aranges[pos];
		bool scrolls = false;
		range = -1;
		for (int32_t z = 0; z <= count && range == -1; z++) {
			const int32_t tile = TileOfSlot(aranges[pos + 1 + z]) & REMAP_TILE;   // TRNG masks the "not found" -1, too
			for (int32_t j = 0; j < table_ranges; j++) {
				if (tile >= table.from_tex[j] && tile <= table.to_tex[j]) {
					scrolls = j < table_uv;
					range = j;
					break;
				}
			}
		}

		const int16_t *slots = &aranges[pos + 1];
		pos += count + 2;

		if (!scrolls) {
			FrameEntry f;
			f.range = range;
			for (int32_t z = 0; z <= count; z++) {
				if (!SlotIsValid(slots[z]))
					continue;
				f.slots.push_back((uint16_t)slots[z]);
				f.records.push_back(textinfo[slots[z]]);
			}
			const uint16_t word = has_table ? RangeWord(range) : 0;
			f.type = word & FAN_MASK_ANIM;
			f.stopped = f.type == FAN_P_FRAMES;
			f.delay = word & FAN_MASK_FRAME_DELAY;
			frame_list.push_back(f);
			continue;
		}

		// A scrolling tile.
		const uint16_t word = RangeWord(range);
		UVEntry e;
		e.range = range;

		std::vector<int32_t> fragments;       // indices into ng_partial_textures
		std::vector<int32_t> triangles;       // indices into ng_tail_remap
		std::vector<int32_t> transparents;    // textinfo indices
		std::vector<int32_t> mirrored;
		int32_t height = 0;

		for (int32_t z = 0; z <= count; z++) {
			const int32_t slot = slots[z];
			if (!SlotIsValid(slot))
				continue;

			AddUVTexture(&e, slot);
			height = TextureHeight(&textinfo[slot]);

			const int32_t tile = TileOfSlot(slot);
			if (tile != -1) {
				for (int32_t k = 0; k < (int32_t)ng_partial_textures.size(); k++)
					if (ng_partial_textures[k].full == tile)
						fragments.push_back(k);
			}

			for (int32_t k = 0; k < (int32_t)ng_tail_remap.size(); k++) {
				const uint16_t tom = ng_tail_remap[k].tom;
				if (!(tom & (REMAP_TRIANGLE | REMAP_TRANSPARENT | REMAP_MIRRORED)) || SlotOfTile(tom & REMAP_TILE) != slot)
					continue;
				if (tom & REMAP_TRIANGLE)
					triangles.push_back(k);
				else if (tom & REMAP_TRANSPARENT)
					transparents.push_back(ng_tail_remap[k].tr4);
				else
					mirrored.push_back(ng_tail_remap[k].tr4);
			}
		}

		if (!has_table) {
			e.speed = gfUVRotate;
			e.delay = 0;
			type = FAN_HALF_ROTATE;
		} else {
			e.delay = WordInterval(word);
			// Meant for a river range - "always the fastest" - but `type` is still
			// the range before's here, and the authors saw the result.
			if ((type & FAN_MASK_ANIM) == FAN_RIVER_ROTATE)
				e.delay = 0;
			type = word & FAN_MASK_ANIM;
			e.speed = (int8_t)(word & FAN_MASK_UVROTATE);
			if (e.speed == 0) {
				e.speed = gfUVRotate;
				type |= 1;
			}
		}
		e.type = type;

		if ((RangeWord(range) & FAN_RIVER_ROTATE) != FAN_RIVER_ROTATE) {
			for (int32_t slot : transparents)
				AddUVTexture(&e, slot);
		}
		for (int32_t slot : mirrored)
			AddUVTexture(&e, slot);

		// Half the texture is shown: NGLE stores a scrolling tile doubled.
		e.height = ToCord(height / 2);
		e.mask = height / 2 - 1;
		uv_list.push_back(e);

		// The fragments: each takes its picture out of the full tile.
		for (int32_t k : fragments) {
			const NGPartialTexture &p = ng_partial_textures[k];
			const int32_t full = SlotOfTile(p.full);
			const int32_t part = SlotOfTile(p.fragment);
			if (!SlotIsValid(full) || !SlotIsValid(part))
				continue;

			TEXTURESTRUCT *t = &textinfo[part];
			const TEXTURESTRUCT *f = &textinfo[full];
			int32_t part_height = TextureHeight(t);
			const float size_x = ToCord(ToPixels(t->u2) - ToPixels(t->u1));
			const float size_y = ToCord(part_height - 1);

			t->tpage = f->tpage;
			t->u1 = f->u1 + ToCord(p.off_x);
			t->v1 = f->v1 + ToCord(p.off_y);
			t->u2 = t->u1 + size_x;
			t->v2 = t->v1;
			t->u3 = t->u1 + size_x;
			t->v3 = t->v1 + size_y;
			t->u4 = t->u1;
			t->v4 = t->v1 + size_y;

			const bool half = (type & FAN_MASK_ANIM) == FAN_HALF_ROTATE;
			UVEntry pe;
			pe.range = range;
			pe.org_v.push_back(f->v1);
			pe.slots.push_back((uint16_t)part);
			pe.delay = e.delay;
			pe.speed = e.speed;
			pe.type = type;
			pe.pos = half ? 0 : p.off_y;
			if (half)
				part_height /= 2;
			pe.height = ToCord(part_height);
			pe.mask = (half ? part_height / 2 : (int32_t)table.size_default) - 1;
			uv_list.push_back(pe);
		}

		// The triangles cut from the tile.
		for (int32_t k : triangles) {
			const int32_t full = SlotOfTile(ng_tail_remap[k].tom & REMAP_TILE);
			const int32_t part = ng_tail_remap[k].tr4;
			if (!SlotIsValid(full) || !SlotIsValid(part))
				break;   // TRNG leaves the loop here

			UVEntry te;
			te.range = range;
			te.triangle = true;

			float *cords = &textinfo[part].u1;
			float highest = 2.0F;
			for (int32_t j = 1; j < 6; j += 2) {
				cords[j] /= 2.0F;
				if (cords[j] < highest) {
					te.top = j;
					highest = cords[j];
				}
			}

			te.org_v.push_back(textinfo[full].v1);
			te.slots.push_back((uint16_t)part);
			te.mask = (int32_t)table.size_default - 1;
			te.pos = ToPixels(highest - te.org_v[0]);
			te.delay = e.delay;
			te.speed = e.speed;
			te.type = type;
			uv_list.push_back(te);
		}
	}

	// The river ranges: the textures take each other's place and scroll.
	for (const RiverRange &river : rivers) {
		FrameEntry f;
		f.range = river.range;
		f.slots = river.slots;
		for (uint16_t slot : river.slots)
			f.records.push_back(textinfo[slot]);
		f.delay = river.delay;
		f.river = (int32_t)uv_list.size();
		frame_list.push_back(f);

		UVEntry e;
		e.range = river.range;
		for (uint16_t slot : river.slots)
			AddUVTexture(&e, slot);
		e.speed = (int8_t)(RangeWord(river.range) & FAN_MASK_UVROTATE);
		if (e.speed == 0) {
			e.speed = gfUVRotate;
			type |= 1;
		}
		e.type = type;
		const int32_t height = TextureHeight(&textinfo[river.slots[0]]) / 2;
		e.height = ToCord(height);
		e.mask = height - 1;
		uv_list.push_back(e);
	}

	// T4P_DEBUG_FORCE_P_RANGE=<NGLE range> (log 1193): its frame entries become p-frames -
	// standing still until a trigger sets a picture - as in a level built with one. No
	// installed level has a p-range.
	if (const char* dbg = T4P_GETENV("T4P_DEBUG_FORCE_P_RANGE")) {
		const int32_t forced = atoi(dbg);
		for (FrameEntry& f : frame_list) {
			if (f.range == forced) {
				f.type = FAN_P_FRAMES;
				f.stopped = true;
			}
		}
	}
	// T4P_DEBUG_TEXTURE_SEQUENCE="<id>,<fps>,<flags>,<picture>,<picture>..." (log 1193):
	// a TextureSequence= record for the level being loaded, packed as NG_Center packs it
	// (a count byte, then two pictures a byte, low half first). Once per level.
	if (const char* dbg = T4P_GETENV("T4P_DEBUG_TEXTURE_SEQUENCE")) {
		static int32_t injected_for_level = -1;
		if (injected_for_level != (int32_t)gfCurrentLevel) {
			injected_for_level = (int32_t)gfCurrentLevel;
			std::vector<int32_t> v;
			char spec[512];
			strncpy(spec, dbg, sizeof(spec) - 1);
			spec[sizeof(spec) - 1] = 0;
			for (char* tok = strtok(spec, ","); tok; tok = strtok(nullptr, ","))
				v.push_back((int32_t)strtol(tok, nullptr, 0));
			if (v.size() >= 3) {
				std::vector<uint8_t> bytes;
				const int32_t count = (int32_t)v.size() - 3;
				bytes.push_back((uint8_t)count);
				for (int32_t k = 0; k < count; k += 2) {
					const int32_t lo = v[3 + k] & 0x0f;
					const int32_t hi = k + 1 < count ? (v[4 + k] & 0x0f) : 0;
					bytes.push_back((uint8_t)(lo | (hi << 4)));
				}
				if (bytes.size() & 1)
					bytes.push_back(0);
				std::vector<uint16_t> words = { (uint16_t)v[0], (uint16_t)v[1], (uint16_t)v[2] };
				if (count > 0)
					for (size_t k = 0; k < bytes.size(); k += 2)
						words.push_back((uint16_t)(bytes[k] | (bytes[k + 1] << 8)));
				NGRegisterTextureSequence((uint32_t)gfCurrentLevel, words.data(), (uint32_t)words.size());
			}
		}
	}

	if (AnimTextureTraceEnabled()) {
		fprintf(stderr, "ANIMTEX: level %d: %d ranges in the level (%d UV), table %s (%d ranges, %d UV), %d tiles, %d fragments -> "
		        "%d scrolling, %d frame entries\n",
		        (int32_t)gfCurrentLevel, total, (int32_t)nAnimUVRanges, has_table ? "present" : "absent", (int32_t)table.total_range_ng,
		        (int32_t)table.total_uv_rotations, (int32_t)ng_tail_remap.size(), (int32_t)ng_partial_textures.size(),
		        (int32_t)uv_list.size(), (int32_t)frame_list.size());
		for (const UVEntry &e : uv_list)
			fprintf(stderr, "ANIMTEX:   scroll range %d: %d textures from %d, %d pixels every %u ms%s, height %.0f, mask %d, start %d%s\n",
			        e.range, (int32_t)e.slots.size(), e.slots.empty() ? -1 : (int32_t)e.slots[0], e.speed, e.delay,
			        e.type & 1 ? " (the script's speed)" : "", e.height * 256.0F, e.mask, e.pos, e.triangle ? ", triangle" : "");
		for (const FrameEntry &f : frame_list)
			fprintf(stderr, "ANIMTEX:   frames range %d: %d textures from %d, every %u ms%s%s\n", f.range, (int32_t)f.slots.size(),
			        f.slots.empty() ? -1 : (int32_t)f.slots[0], f.delay, f.type == FAN_P_FRAMES ? ", p-frames" : "",
			        f.river >= 0 ? ", river" : "");
		fflush(stderr);
	}

	return true;
}

bool NGAnimateTextures(int32_t n) {
	if (!lists_active)
		return false;

	static int32_t comp;
	const uint32_t now = WindowsTickCount();
	bool first_pass = true;

	for (comp += n; comp > 5; comp -= 5) {
		for (FrameEntry &f : frame_list) {
			if (f.stopped || f.slots.empty())
				continue;
			if (f.delay && (!first_pass || now - f.last_time < f.delay))
				continue;

			f.last_time = now;

			if (f.type == FAN_P_FRAMES) {
				if (f.index_to_set < (int32_t)f.slots.size() && f.frame_to_set < (int32_t)f.records.size())
					textinfo[f.slots[f.index_to_set]] = f.records[f.frame_to_set];
				if (AnimTextureTraceEnabled()) {
					fprintf(stderr, "ANIMTEX: gc %u p-range %d: picture %d at position %d, then standing\n", (uint32_t)GlobalCounter,
					        f.range, f.frame_to_set, f.index_to_set);
					fflush(stderr);
				}
				f.stopped = true;   // until the next trigger
				continue;
			}

			const TEXTURESTRUCT first = textinfo[f.slots[0]];
			for (size_t j = 0; j + 1 < f.slots.size(); j++)
				textinfo[f.slots[j]] = textinfo[f.slots[j + 1]];
			textinfo[f.slots.back()] = first;

			if (f.river >= 0 && f.river < (int32_t)uv_list.size()) {
				std::vector<uint16_t> &slots = uv_list[f.river].slots;
				if (slots.size() > 1) {
					const uint16_t first_slot = slots.front();
					slots.erase(slots.begin());
					slots.push_back(first_slot);
				}
			}
		}
		first_pass = false;
	}

	for (UVEntry &e : uv_list) {
		if (e.stopped || (e.delay && now - e.last_time < e.delay))
			continue;

		e.last_time = now;
		const int32_t step = (e.type & 1) ? e.speed * (n / 2) : e.speed;
		e.pos = (e.pos - step) & e.mask;
		const float offset = ToCord(e.pos);

		for (size_t j = 0; j < e.slots.size(); j++) {
			TEXTURESTRUCT *t = &textinfo[e.slots[j]];
			float v = e.org_v[j] + offset;

			if (e.triangle) {
				float *cords = &t->u1;
				const float move = v - cords[e.top];
				for (int32_t z = 1; z < 8; z += 2)
					cords[z] += move;
			} else {
				t->v1 = v;
				t->v2 = v;
				v += e.height;
				t->v3 = v;
				t->v4 = v;
			}
		}
	}

	if (AnimTextureTraceEnabled() && (GlobalCounter % 30) == 0 && !uv_list.empty()) {
		fprintf(stderr, "ANIMTEX: frame %u scroll", (uint32_t)GlobalCounter);
		for (size_t i = 0; i < uv_list.size() && i < 8; i++)
			fprintf(stderr, "  [%d]=%d%s%s", (int32_t)i, uv_list[i].pos, uv_list[i].reversed ? "(inv)" : "",
			        uv_list[i].stopped ? "(stop)" : "");
		fprintf(stderr, "\n");
		fflush(stderr);
	}
	return true;
}

void NGStopAnimatedTextureRange(uint8_t range, bool stop) {
	int32_t entries = 0;

	for (FrameEntry &f : frame_list) {
		if (f.range == range) {
			f.stopped = stop;
			entries++;
		}
	}
	for (UVEntry &e : uv_list) {
		if (e.range == range) {
			e.stopped = stop;
			entries++;
		}
	}

	if (AnimTextureTraceEnabled()) {
		fprintf(stderr, "ANIMTEX: range %u %s, %d entries (frame %u)\n", range, stop ? "STOPPED" : "RESTARTED", entries,
		        (uint32_t)GlobalCounter);
		fflush(stderr);
	}
}

void NGInvertAnimatedTextureRange(uint8_t range) {
	// The UV list alone (trng_flipeffects.cpp case 60; handler 0x1009d9e1 of the
	// 1.3.0.7 DLLs): on a frame range nothing happens - log 1013.
	int32_t entries = 0;

	for (UVEntry &e : uv_list) {
		if (e.range == range) {
			e.speed = -e.speed;
			e.reversed = !e.reversed;
			entries++;
		}
	}

	if (AnimTextureTraceEnabled()) {
		fprintf(stderr, "ANIMTEX: range %u turned round, %d scrolling entries (frame %u)\n", range, entries, (uint32_t)GlobalCounter);
		fflush(stderr);
	}
}

void NGSetPRangeFrame(int32_t which, uint8_t frame, uint8_t position) {
	// TrovaIndiceNG_P_Frame: the first / second NGLE range of type P-frames.
	const int32_t table_ranges = ng_animated_texture.total_range_ng < TABLE_RANGES ? ng_animated_texture.total_range_ng : TABLE_RANGES;
	int32_t range = -1;
	for (int32_t i = 0, found = 0; i < table_ranges && range == -1; i++) {
		if ((RangeWord(i) & FAN_MASK_ANIM) == FAN_P_FRAMES && found++ == which)
			range = i;
	}

	if (range == -1) {
		// As TRNG ("ERROR: cann't find %dth P-Frame"). No installed level has a
		// p-range. Said once a level.
		static int32_t reported_for_level = -1;
		if (reported_for_level != (int32_t)gfCurrentLevel) {
			reported_for_level = (int32_t)gfCurrentLevel;
			NGLog(NG_LOG_TYPE_POSSIBLE_INACCURACY,
			      "Flipeffect %d (p-range frame %u at position %u): this level has no %s p-range - nothing to do, as in TRNG",
			      which == 0 ? 58 : 59, frame, position, which == 0 ? "first" : "second");
		}
		return;
	}

	for (FrameEntry &f : frame_list) {
		if (f.type == FAN_P_FRAMES && f.range == range) {
			f.index_to_set = position;
			f.frame_to_set = frame;
			f.stopped = false;
		}
	}
}

int32_t NGAnimatedTextureRangeState(int32_t range) {
	// TRNG takes the first entry of that range, the frame list first.
	for (const FrameEntry &f : frame_list)
		if (f.range == range)
			return f.stopped ? 0 : 1;
	for (const UVEntry &e : uv_list)
		if (e.range == range)
			return e.stopped ? 0 : 1;
	return -1;
}

int32_t NGAnimRangeCount() {
	return (int32_t)(uv_list.size() + frame_list.size());
}

uint16_t NGGetAnimRangeFlags(int32_t index) {
	// TRNG's reader turns the level's own speed round when bit 1 is set, so for it
	// the bit means "reversed since the level started". (Its writer sets it for a
	// NEGATIVE speed, which would turn an untouched range with a negative speed of
	// its own round on every load: its error, not repeated. No installed level has
	// such a range.)
	if (index >= 0 && index < (int32_t)uv_list.size()) {
		const UVEntry &e = uv_list[index];
		return (uint16_t)((e.stopped ? SAR_TEST_STOP : 0) | (e.reversed ? SAR_UV_NEGATIVE : 0));
	}
	index -= (int32_t)uv_list.size();
	if (index >= 0 && index < (int32_t)frame_list.size())
		return frame_list[index].stopped ? SAR_TEST_STOP : 0;
	return 0;
}

void NGRestoreAnimRangeFlags(int32_t index, uint16_t flags) {
	// As TRNG's reader: a set bit changes the level's start state, a clear one
	// leaves it alone.
	if (AnimTextureTraceEnabled() && (flags & (SAR_TEST_STOP | SAR_UV_NEGATIVE))) {
		fprintf(stderr, "ANIMTEX: entry %d from TRNG's 0x8030: flags 0x%x\n", index, flags);
		fflush(stderr);
	}

	if (index >= 0 && index < (int32_t)uv_list.size()) {
		UVEntry &e = uv_list[index];
		if (flags & SAR_TEST_STOP)
			e.stopped = true;
		if (flags & SAR_UV_NEGATIVE) {
			e.speed = -e.speed;
			e.reversed = !e.reversed;
		}
		return;
	}
	index -= (int32_t)uv_list.size();
	if (index >= 0 && index < (int32_t)frame_list.size() && (flags & SAR_TEST_STOP))
		frame_list[index].stopped = true;
}

#if T4P_LEGACY_SAVES
void NGRestoreOldAnimTextureRange(uint16_t range, uint16_t flags, bool first) {
	if (first) {
		for (UVEntry &e : uv_list) {
			e.stopped = false;
			if (e.reversed) {
				e.speed = -e.speed;
				e.reversed = false;
			}
		}
		for (FrameEntry &f : frame_list)
			f.stopped = f.type == FAN_P_FRAMES;
	}

	for (FrameEntry &f : frame_list)
		if (f.range == (int32_t)range && (flags & 0x0001))
			f.stopped = true;
	for (UVEntry &e : uv_list) {
		if (e.range != (int32_t)range)
			continue;
		if (flags & 0x0001)
			e.stopped = true;
		if (flags & 0x0002) {
			e.speed = -e.speed;
			e.reversed = true;
		}
	}
}
#endif

// ---- TRNG's Texture Sequences (log 1193; trng_anim_texture.h) ----

void NGResetTextureSequences() {
	tex_sequences.clear();
	tex_sequence_ids.clear();
}

void NGRegisterTextureSequence(uint32_t level, const uint16_t* words, uint32_t word_count) {
	if (word_count < 3) {
		NGLog(NG_LOG_TYPE_ERROR, "TextureSequence= record of %u words in level %u - too short, dropped", word_count, level);
		return;
	}
	int32_t count_in_level = 0;
	for (const TexSequence& t : tex_sequences)
		if (t.level == level)
			count_in_level++;
	if (count_in_level >= MAX_TEX_SEQUENCES) {
		NGLog(NG_LOG_TYPE_ERROR, "ERROR: reached max number for TextureSequence in current level (level %u)", level);
		return;
	}

	TexSequence t;
	t.level = level;
	t.id = words[0];
	if (t.id >= MAX_TEX_SEQUENCE_ID) {
		NGLog(NG_LOG_TYPE_ERROR, "Too big ID value (%d) for TextureSequence command in current level section (level %u)", (int32_t)t.id, level);
		return;
	}
	tex_sequence_ids.push_back({ level, t.id, count_in_level });

	uint16_t fps = words[1];
	if (fps == 0xffff || fps < 1 || fps > 30)
		fps = 30;
	t.frame_delay = (uint16_t)(30 / fps);

	t.flags = words[2] == 0xffff ? 0 : words[2];
	if (t.flags & SEQ_LOOP_INVERSE)
		t.flags |= SEQ_LOOP;

	if (word_count == 3)
		return;   // no pictures: TRNG neither counts it nor keeps it (its id names the next record's place)

	// The rest as bytes: the count, then the pictures two a byte. TRNG reads `count`
	// bytes of pictures - twice what it uses; only the first `count` are ever shown.
	const uint32_t byte_count = (word_count - 3) * 2;
	auto byte_at = [&](uint32_t k) -> int32_t {
		if (k >= byte_count)
			return -1;
		const uint16_t w = words[3 + k / 2];
		return (k & 1) ? (w >> 8) : (w & 0xff);
	};
	t.total = byte_at(0);
	bool short_record = false;
	for (int32_t j = 0; j < t.total; j++) {
		int32_t b = byte_at(1 + (uint32_t)j);
		if (b < 0) {
			// Past the record: TRNG reads on into the script's next bytes.
			if (2 * j < t.total)
				short_record = true;
			b = 0;
		}
		t.pictures.push_back((uint8_t)(b & 0x0f));
		t.pictures.push_back((uint8_t)((b & 0xf0) >> 4));
	}
	if (short_record)
		NGLog(NG_LOG_TYPE_ERROR, "TextureSequence= %u (level %u) names %d pictures and holds fewer - the rest read as 0", t.id, level, t.total);
	tex_sequences.push_back(t);

	if (AnimTextureTraceEnabled()) {
		fprintf(stderr, "TEXSEQ: level %u id %u place %d: %d pictures, every %u frames, flags %#x:", level, t.id, count_in_level,
		        t.total, t.frame_delay, t.flags);
		for (int32_t j = 0; j < t.total && j < 32; j++)
			fprintf(stderr, " %u", t.pictures[j]);
		fprintf(stderr, "\n");
		fflush(stderr);
	}
}

void NGStartTextureSequence(uint8_t sequence_id, uint8_t range) {
	// The first frame-list entry made from NGLE range (E). TRNG's error line for a
	// missing one is a debug build's only: nothing is said.
	int32_t start_range = -1;
	for (size_t i = 0; i < frame_list.size(); i++) {
		if (frame_list[i].range == (int32_t)range) {
			start_range = (int32_t)i;
			break;
		}
	}
	if (start_range < 0) {
		if (AnimTextureTraceEnabled()) {
			fprintf(stderr, "TEXSEQ: gc %u flipeffect 94: no frame range %u in this level - nothing, as in TRNG\n", (uint32_t)GlobalCounter, range);
			fflush(stderr);
		}
		return;
	}
	const int32_t place = TexSequencePlace(sequence_id);
	if (place < 0) {
		if (AnimTextureTraceEnabled()) {
			fprintf(stderr, "TEXSEQ: gc %u flipeffect 94: no TextureSequence= %u in this level - nothing, as in TRNG\n", (uint32_t)GlobalCounter, sequence_id);
			fflush(stderr);
		}
		return;
	}
	// Already playing that sequence on that range: nothing.
	for (int32_t i = 0; i < progressive_action_count; i++) {
		const NGProgressiveAction& r = progressive_actions[i];
		if (r.type == AZ_TEXTURE_SEQUENCE && r.item_index == (int16_t)place && r.duration == (uint16_t)start_range)
			return;
	}
	NGProgressiveAction* r = NGCreateProgressiveAction();
	if (!r)
		return;
	r->type = AZ_TEXTURE_SEQUENCE;
	r->item_index = (int16_t)place;          // +2 the sequence's place in the level's list
	r->duration = (uint16_t)start_range;     // +4 the frame range (TRNG's VetFrameRanges index)
	r->argument1_u16 = 1;                    // +6 frames to the next picture
	// +8 the position: TRNG writes 0 and steps before it shows, so the list's first
	// picture was skipped at the start - an error of the original,
	// corrected (log 1193). -1: the first step shows the first picture. A Windows engine
	// loading the record steps the same way.
	r->argument2_i32[0] = -1;
	r->argument2_i32[1] = 1;                 // +0xC the step, +1 or -1
	if (AnimTextureTraceEnabled()) {
		fprintf(stderr, "TEXSEQ: gc %u start sequence %u (place %d) on frame range %u (list entry %d, first texture %d)\n",
		        (uint32_t)GlobalCounter, sequence_id, place, range, start_range,
		        frame_list[start_range].slots.empty() ? -1 : (int32_t)frame_list[start_range].slots[0]);
		fflush(stderr);
	}
}

void NGStopTextureSequence(uint8_t sequence_id) {
	const int32_t place = TexSequencePlace(sequence_id);
	if (place < 0)
		return;
	NGProgressiveAction* found = nullptr;
	for (int32_t i = 0; i < progressive_action_count; i++) {
		NGProgressiveAction& r = progressive_actions[i];
		if (r.type == AZ_TEXTURE_SEQUENCE && r.item_index == (int16_t)place) {
			r.type = AZ_NONE;
			found = &r;
			break;
		}
	}
	if (!found)
		return;
	const TexSequence* t = TexSequenceAt(place);
	const int32_t entry = (int32_t)found->duration;
	if (t && (t->flags & SEQ_STOP_AT_FIRST) && entry < (int32_t)frame_list.size()) {
		FrameEntry& f = frame_list[entry];
		if (!f.slots.empty() && !f.records.empty())
			textinfo[f.slots[0]] = f.records[0];
	}
	if (AnimTextureTraceEnabled()) {
		fprintf(stderr, "TEXSEQ: gc %u stop sequence %u (place %d)%s\n", (uint32_t)GlobalCounter, sequence_id, place,
		        t && (t->flags & SEQ_STOP_AT_FIRST) ? ", the range's first picture set" : "");
		fflush(stderr);
	}
}

void NGTextureSequenceStep(NGProgressiveAction* r) {
	r->argument1_u16--;
	if (r->argument1_u16 != 0)
		return;

	const TexSequence* t = TexSequenceAt(r->item_index);
	const int32_t entry = (int32_t)r->duration;
	if (entry < 0 || entry >= (int32_t)frame_list.size()) {
		NGLog(NG_LOG_TYPE_ERROR, "TextureSequence record: frame range %d is not in this level's list - ended", entry);
		r->type = AZ_NONE;
		return;
	}
	FrameEntry& f = frame_list[entry];
	// A place past the level's list: TRNG reads an empty sequence there - no pictures,
	// no delay (its countdown then wraps round once before the record ends).
	const uint16_t delay = t ? t->frame_delay : 0;
	const int32_t total = t ? t->total : 0;
	const uint16_t flags = t ? t->flags : 0;
	r->argument1_u16 = delay;

	int32_t inc = r->argument2_i32[1];
	int32_t i = r->argument2_i32[0] + inc;
	if ((inc > 0 && i >= total) || (inc < 0 && i < 0)) {
		if (!(flags & SEQ_LOOP)) {
			if (flags & SEQ_STOP_AT_FIRST) {
				// The p-range shows its first picture at its next step, then stands.
				f.index_to_set = 0;
				f.frame_to_set = 0;
				f.stopped = false;
			}
			r->type = AZ_NONE;
			if (AnimTextureTraceEnabled()) {
				fprintf(stderr, "TEXSEQ: gc %u sequence place %d ended%s\n", (uint32_t)GlobalCounter, (int32_t)r->item_index,
				        flags & SEQ_STOP_AT_FIRST ? " (first picture next)" : "");
				fflush(stderr);
			}
			return;
		}
		if (flags & SEQ_LOOP_INVERSE) {
			inc = -inc;
			i += inc * 2;
			r->argument2_i32[1] = inc;
		} else {
			i = 0;
		}
	}
	// i is -1 only for a back-and-forth sequence of one picture: TRNG reads the byte
	// before the list there, the high byte of the delay - 0.
	const int32_t picture = (t && i >= 0 && i < (int32_t)t->pictures.size()) ? t->pictures[i] : 0;
	r->argument2_i32[0] = i;
	if (f.slots.empty())
		return;
	if (picture >= (int32_t)f.records.size()) {
		// TRNG copies a record past the range's own (a stale one). Nothing here.
		static int32_t reported_level = -1;
		if (reported_level != (int32_t)gfCurrentLevel) {
			reported_level = (int32_t)gfCurrentLevel;
			NGLog(NG_LOG_TYPE_ERROR, "TextureSequence: picture %d of a frame range of %d textures - not shown", picture, (int32_t)f.records.size());
		}
		return;
	}
	textinfo[f.slots[0]] = f.records[picture];
	if (AnimTextureTraceEnabled()) {
		fprintf(stderr, "TEXSEQ: gc %u place %d position %d picture %d -> texture %u (step %+d, next in %u)\n", (uint32_t)GlobalCounter,
		        (int32_t)r->item_index, i, picture, f.slots[0], inc, delay);
		fflush(stderr);
	}
}

