#include "../../tomb4/pch.h"
#include "trng_show_sprite.h"
#include "trng_script_table.h"

#include "trng.h"
#include "trng_progressive_action.h"
#include "trng_script_parser.h"
#include "trng_extra_state.h"   // NGRecordRuns
#include "../control.h"
#include "../gameflow.h"
#include "../objects.h"
#include "../../specific/specificfx.h"
#include "../../specific/polyinsert.h"
#include "../../specific/function_table.h"
#include "../../specific/file.h"
#include "../../specific/gamemain.h"
#include "../../specific/3dmath.h"
#include "../../specific/trng_background.h"
#include <algorithm>

// See trng_show_sprite.h for the record layout and where it came from.

namespace {

struct ShowSpriteRecord {
	uint32_t level;
	uint16_t id;
	uint16_t flags;
	uint16_t origin_x, origin_y, width, height;   // thousandths of the screen
	uint16_t sprite_slot;
	uint16_t sprite_index;
	uint16_t color_rgb_id;
	uint32_t rgb;   // what that id named when the record was read (0xRRGGBB)
	int16_t grid_x, grid_y;   // signed in TRNG: IGNORE is -1, no field at all
	uint16_t extra;
};

struct VisibleSprite {
	bool active = false;
	uint16_t record_id = 0;
	int32_t frames_remaining = 0;   // 0 = until removed
	int32_t tick = 0;               // drives the FSS_ANIMATE sequence
	// TRNG's byte +0x1B (log 1192): the picture an animated sprite holds at, 255 =
	// none - set by 357 for an animated record. TRNG leaves it as it finds it for
	// any other (its records are not cleared); 0 here.
	uint8_t stop_picture = 0;
	// TRNG's word +6 (log 1228): frames of the entrance - the zoom or a slide - still
	// to come. The duration starts to count when it is 0.
	int32_t entrance_left = 0;
	bool short_grid_logged = false;   // its grid runs past the last sprite: said once
	bool by_flyby = false;            // NGFlybyPutsUp when it was shown
};

// What TRNG's records say of sprites the port's chunk 0x843C has not put on
// screen yet (log 1192, 1228).
struct PendingDetails {
	bool used = false;
	uint16_t record_id = 0;
	uint8_t stop_picture = 0;
	int32_t entrance_left = 0;
	int32_t tick = 0;   // of an animated one (log 1234)
};
PendingDetails pending_details[MAX_NG_SHOW_SPRITES];

NGScriptTable<ShowSpriteRecord> show_sprite_records;
VisibleSprite visible_sprites[MAX_NG_SHOW_SPRITES];

const ShowSpriteRecord* FindShowSpriteRecord(uint16_t id) {
	for (int32_t i = 0; i < show_sprite_records.Count(); i++) {
		if (show_sprite_records[i].id == id && show_sprite_records[i].level == (uint32_t)gfCurrentLevel) {
			return &show_sprite_records[i];
		}
	}
	return NULL;
}

// FSS_ANIMATE packs the sequence into ExtraValue as
// `FrameDurate * 256 + NumberOfSprites`. (The manual's prose says 245, but its
// own worked example uses 256 - "1*256 + 8 = 264 ($0108)" - and 256 is what
// makes this level's 0x020f read as the sensible "2 frames each, 15 sprites".)
//
// A FrameDurate of 0 (log 1234): TRNG counts a 16-bit word down and asks for zero
// AFTER taking one off (1.3.0.7 0x100be8c5), so from 0 it needs 65536 frames - the
// first picture stands still for 36 minutes. That is what such a level's author saw,
// and what is shown here; until log 1234 the port ran one picture a frame.
int32_t FrameDurate(const ShowSpriteRecord* rec) {
	const int32_t durate = (rec->extra >> 8) & 0xff;
	return durate ? durate : 0x10000;
}

// A back-and-forth run over 0 or 1 pictures stays on SpriteIndex. TRNG corrects its
// step past the end by going to the picture BEFORE the one on screen, which is then
// the one before SpriteIndex: it alternates with a picture the record does not name
// (for SpriteIndex 0 the slot before's last one). An error, not copied.
int32_t AnimatedSpriteIndex(const ShowSpriteRecord* rec, int32_t tick) {
	if (!(rec->flags & FSS_ANIMATE)) {
		return (int32_t)rec->sprite_index;
	}

	int32_t frame_durate = FrameDurate(rec);
	int32_t sprite_count = rec->extra & 0xff;
	if (sprite_count < 1) {
		return (int32_t)rec->sprite_index;
	}

	int32_t step = (tick / frame_durate);
	if (rec->flags & FSS_ANIMATE_FOR_BACK) {
		// 1234321234321 rather than 123412341234 - the manual's "for-back"
		// sequence. A cycle is one pass up and one pass back down, minus the
		// two endpoints so they are not held for two frames each.
		int32_t period = sprite_count > 1 ? (sprite_count - 1) * 2 : 1;
		step %= period;
		if (step >= sprite_count) {
			step = period - step;
		}
	} else {
		step %= sprite_count;
	}
	return (int32_t)rec->sprite_index + step;
}

// Frames a record's entrance takes: ExtraValue, a signed word. TRNG divides by a
// negative one (IGNORE is -1) and the sprite flies away from its place for half an
// hour; here it stands at once, as with 0.
int32_t EntranceFrames(const ShowSpriteRecord* rec) {
	if (!(rec->flags & (FSS_EFFECT_ZOOM | NG_FSS_SLIDE)))
		return 0;
	const int32_t frames = (int16_t)rec->extra;
	return frames > 0 ? frames : 0;
}

// Fields of a record's grid (FSS_SHOW_SPRITE_GRID, log 1229), each the record's
// size: GridX in a row, GridY rows.
int32_t GridColumns(const ShowSpriteRecord* rec) {
	return (rec->flags & FSS_SHOW_SPRITE_GRID) ? rec->grid_x : 1;
}

int32_t GridRows(const ShowSpriteRecord* rec) {
	return (rec->flags & FSS_SHOW_SPRITE_GRID) ? rec->grid_y : 1;
}

// The sprite's rect after `step` frames of its entrance, in thousandths of the
// screen (log 1228): CalcolaSpriteZoom (1.3.0.7 0x1007e329, a tenth of the size
// about the centre, then equal steps) and PreparaSpriteMovimento (0x1009c67d: from
// just outside the screen - the far edges are 1000 - to its place in equal steps;
// of several slides the LAST it tests wins: bottom, top, left, right). Two things
// TRNG breaks are not copied: a record with the zoom AND a slide adds each one's
// numbers to the other's there - here the slide wins, as for Image=; and an
// ANIMATED zoom, whose picture fields lie over the zoom's step from 1.3.0.0 on -
// here as in 1.2.2.6, where both work. Of a grid this is the first field: TRNG lets a
// grid from the left or the top start ONE field outside the screen, so that the other
// fields stand on it from the first frame; here the whole grid starts outside (1229).
void EntranceRect(const ShowSpriteRecord* rec, int32_t step, float* x, float* y, float* w, float* h) {
	*x = rec->origin_x;
	*y = rec->origin_y;
	*w = rec->width;
	*h = rec->height;
	const int32_t frames = EntranceFrames(rec);
	if (step >= frames)
		return;
	const float to_go = 1.0F - (float)step / (float)frames;
	if (rec->flags & FSS_EFFECT_FROM_RIGHT)
		*x += (1000.0F - *x) * to_go;
	else if (rec->flags & FSS_EFFECT_FROM_LEFT)
		*x += (-*w * (float)std::max(GridColumns(rec), 1) - *x) * to_go;
	else if (rec->flags & FSS_EFFECT_FROM_TOP)
		*y += (-*h * (float)std::max(GridRows(rec), 1) - *y) * to_go;
	else if (rec->flags & FSS_EFFECT_FROM_BOTTOM)
		*y += (1000.0F - *y) * to_go;
	else
		NGZoomInRect(step, frames, x, y, w, h);
}

// TRNG rounds a moving sprite's numbers to whole thousandths (Float2Int
// 0x10038468) and then cuts the pixels off (ConvertiSpriteMicroUnits 0x100222c0).
int32_t ThousandthsToPixels(float value, int32_t screen) {
	const int32_t whole = (int32_t)(value > 0.0F ? value + 0.5F : value - 0.5F);
	return (int32_t)((int64_t)whole * screen / 1000);
}

// One picture of a sprite, TRNG's MiaDraw2DSprite (1.3.0.7 0x10011e86). Opaque: draw
// type 1 in plain white - IdColorRGB is for a transparent one, as the manual says (the
// port tinted an opaque one until log 1229). Transparent: draw type 2, light added to
// the picture behind, in the record's colour through the exe's CalcColorSplit, where
// 128 is the sprite as it is; what is above 128 goes to the first corner's specular,
// which the exe switches off for this draw type (0x47F336). A transparent record
// without a colour is BLACK in TRNG, light of nothing: here 128,128,128, the colour
// TRNG itself takes for an IdColorRGB it does not find.
void DrawSpriteField(const ShowSpriteRecord* rec, const SPRITESTRUCT* sprite, int32_t x0, int32_t y0, int32_t x1, int32_t y1) {
	GFXTLVERTEX* v = MyVertexBuffer;
	setXY4(v, x0, y0, x1, y0, x1, y1, x0, y1, (int32_t)f_mznear, clipflags);

	const bool transparent = (rec->flags & FSS_TRANSPARENT) != 0;
	GFXCOLOR split[2] = { 0xFFFFFFFF, 0xFF000000 };
	if (transparent)
		CalcColorSplit(rec->color_rgb_id == 0xffff ? 0x808080 : rec->rgb, split);
	for (int32_t j = 0; j < 4; j++) {
		v[j].color = split[0] | 0xFF000000;
		v[j].specular = 0xFF000000;
	}

	TEXTURESTRUCT tex = {};
	tex.drawtype = transparent ? 2 : 1;
	tex.flag = 0;
	tex.tpage = sprite->tpage;
	tex.u1 = sprite->x1; tex.v1 = sprite->y1;
	tex.u2 = sprite->x2; tex.v2 = sprite->y1;
	tex.u3 = sprite->x2; tex.v3 = sprite->y2;
	tex.u4 = sprite->x1; tex.v4 = sprite->y2;
	AddQuadClippedSorted(v, 0, 1, 2, 3, &tex, 0);
}

// Is there such a picture? TRNG does not check that the slot is loaded: it indexes
// from the slot's sprite offset, which is 0 for an absent slot - i.e. into the
// level's GLOBAL sprite table. Easter Gardens names CUSTOM_SPRITES (494), which none
// of its .tr4 files contain, and its egg icons are global sprites 20/21 (the tail of
// a 33-sprite DEFAULT_SPRITES). Nor does it check the slot's own count: past its last
// picture come the next slot's, in a grid too (log 1229).
bool SpritePictureExists(int32_t object_slot, int32_t sprite_index, int32_t* sprite_base, const char** reason) {
	*sprite_base = 0;
	if (object_slot < 0 || object_slot >= NUMBER_OBJECTS) {
		*reason = "is outside the object table";
		return false;
	}
	if (objects[object_slot].loaded) {
		*sprite_base = objects[object_slot].mesh_index;
		if (objects[object_slot].nmeshes >= 0) {   // sprite objects store a negative count
			*reason = "has no sprites";
			return false;
		}
	}
	if (*sprite_base < 0 || sprite_index < 0 || *sprite_base + sprite_index >= spriteinfo_count) {
		*reason = "is past the level's last sprite";
		return false;
	}
	return true;
}

// The fields `from`..`to` - 1 of a grid's row or column that touch the screen.
void FieldsOnScreen(int32_t start, int32_t size, int32_t count, int32_t screen, int32_t* from, int32_t* to) {
	*from = 0;
	*to = count;
	if (size <= 0) {
		*to = std::min(count, 1);   // a field of no width: all lie on one another
		return;
	}
	if (start < 0)
		*from = std::max(std::min(count, -start / size - 1), 0);
	if (start < screen)
		*to = std::min(count, (screen - start) / size + 1);
	else
		*to = *from;
}

} // namespace

bool NGRegisterShowSpriteRecord(uint32_t level, const uint16_t* words, uint32_t word_count, uint32_t rgb) {
	if (word_count < 12) {
		return false;
	}

	uint16_t id = words[0];

	ShowSpriteRecord* rec = NULL;
	for (int32_t i = 0; i < show_sprite_records.Count(); i++) {
		if (show_sprite_records[i].id == id && show_sprite_records[i].level == level) {
			rec = &show_sprite_records[i];   // re-parse: overwrite in place
			break;
		}
	}
	if (!rec) {
		rec = &show_sprite_records.Add();
	}

	rec->level = level;
	rec->id = id;

	// 0xffff is NGLE's IGNORE, i.e. "no flags" - it is NOT a flag word with
	// every bit set. Storing it raw makes every `flags & FSS_...` test true at
	// once, and for a plain static sprite the damage is invisible until the
	// FSS_ANIMATE path walks its index off the end of the object: Kitten
	// Adventure's two HUD pictograms are IGNORE/IGNORE records, and with
	// extra=0xffff they stepped one sprite every 255 ticks until the index left
	// the 3-sprite object and they vanished for the rest of the level. The
	// GlobalTrigger parser normalises this same sentinel explicitly; every
	// record that stores a flag word needs to.
	rec->flags = (words[1] == 0xffff) ? 0 : words[1];
	rec->origin_x = words[2];
	rec->origin_y = words[3];
	rec->width = words[4];
	rec->height = words[5];
	rec->sprite_slot = words[6];
	rec->sprite_index = words[7];
	rec->color_rgb_id = words[8];
	rec->rgb = rgb;
	rec->grid_x = (int16_t)words[9];
	rec->grid_y = (int16_t)words[10];
	rec->extra = words[11];

	if (T4P_GETENV("T4P_DEBUG_SHOW_SPRITE")) {
		fprintf(stderr, "SHOW_SPRITE_DEF: level=%u id=%u flags=%#06x rect=(%u,%u %ux%u) slot=%u sprite=%u colorRGB=%u grid=%dx%d extra=%#06x rgb=%06x\n",
		        level, id, rec->flags, rec->origin_x, rec->origin_y, rec->width, rec->height,
		        rec->sprite_slot, rec->sprite_index, rec->color_rgb_id, rec->grid_x, rec->grid_y, rec->extra, rec->rgb);
		fflush(stderr);
	}
	return true;
}

void NGResetShowSprites() {
	for (int32_t i = 0; i < MAX_NG_SHOW_SPRITES; i++) {
		visible_sprites[i] = VisibleSprite();
		pending_details[i] = PendingDetails();
	}
}

bool NGShowSprite(uint16_t record_id, int32_t duration_frames) {
	const ShowSpriteRecord* rec = FindShowSpriteRecord(record_id);
	if (!rec) {
		NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "Flipeffect 357: no PARAM_SHOW_SPRITE record %u in this level", record_id);
		return true;
	}

	// Showing a record that is already on screen restarts it rather than
	// stacking a second copy - the level re-issues the objective panel's
	// sprites whenever the objective changes.
	VisibleSprite* slot = NULL;
	for (int32_t i = 0; i < MAX_NG_SHOW_SPRITES; i++) {
		if (visible_sprites[i].active && visible_sprites[i].record_id == record_id) {
			slot = &visible_sprites[i];
			break;
		}
	}
	if (!slot) {
		for (int32_t i = 0; i < MAX_NG_SHOW_SPRITES; i++) {
			if (!visible_sprites[i].active) {
				slot = &visible_sprites[i];
				break;
			}
		}
	}
	if (!slot) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 357: already showing %d sprites, dropping record %u", MAX_NG_SHOW_SPRITES, record_id);
		return true;
	}

	slot->active = true;
	slot->record_id = record_id;
	slot->frames_remaining = duration_frames > 0 ? duration_frames : 0;
	slot->tick = 0;
	// TRNG makes a new record each time (the old one is ended), and sets the
	// stop byte to 255 for an animated one only (source, flipeffect 357).
	slot->stop_picture = (rec->flags & FSS_ANIMATE) ? 255 : 0;
	slot->entrance_left = EntranceFrames(rec);
	slot->by_flyby = NGFlybyPutsUp();

	if (T4P_GETENV("T4P_DEBUG_SHOW_SPRITE")) {
		fprintf(stderr, "SHOW_SPRITE: GlobalCounter=%u show record %u for %d frames\n",
		        (uint32_t)GlobalCounter, record_id, duration_frames);
		fflush(stderr);
	}
	return true;
}

bool NGRemoveShowSprite(uint16_t record_id) {
	for (int32_t i = 0; i < MAX_NG_SHOW_SPRITES; i++) {
		if (visible_sprites[i].active && visible_sprites[i].record_id == record_id) {
			visible_sprites[i] = VisibleSprite();
			if (T4P_GETENV("T4P_DEBUG_SHOW_SPRITE")) {
				fprintf(stderr, "SHOW_SPRITE: GlobalCounter=%u remove record %u\n", (uint32_t)GlobalCounter, record_id);
				fflush(stderr);
			}
			return true;
		}
	}
	// Removing something that is not showing is not an error - the level's
	// cleanup groups fire 358 unconditionally.
	return true;
}

bool NGSetShowSpriteStop(uint16_t record_id, uint8_t stop_picture) {
	// TRNG takes the first AZ_SHOW_SPRITE record with this id; there is only
	// ever one (357 ends an old one first).
	for (int32_t i = 0; i < MAX_NG_SHOW_SPRITES; i++) {
		if (visible_sprites[i].active && visible_sprites[i].record_id == record_id) {
			visible_sprites[i].stop_picture = stop_picture;
			if (T4P_GETENV("T4P_DEBUG_SHOW_SPRITE")) {
				fprintf(stderr, "SHOW_SPRITE: GlobalCounter=%u record %u stop picture %u (tick %d)\n",
				        (uint32_t)GlobalCounter, record_id, stop_picture, visible_sprites[i].tick);
				fflush(stderr);
			}
			return true;
		}
	}
	return false;
}

// The tick of an animated sprite from TRNG's record: the picture +0x1E, the direction
// +0x1A and the 16-bit countdown +0x1C, which from a FrameDurate of 0 runs through the
// negative numbers (log 1234).
static int32_t TickOfSpriteRecord(const ShowSpriteRecord* rec, const NGProgressiveAction* r) {
	if (!(rec->flags & FSS_ANIMATE))
		return 0;
	const int32_t durate = FrameDurate(rec);
	const int32_t count = rec->extra & 0xff;
	int32_t step = r->argument2_s16[11] - (int32_t)rec->sprite_index;
	if (r->argument2_s8[18] < 0 && count > 1 && step > 0)
		step = (count - 1) * 2 - step;
	if (step < 0)
		return 0;
	const int32_t elapsed = (uint16_t)(durate - r->argument2_s16[10]);
	return step * durate + (elapsed < durate ? elapsed : 0);
}

void NGRestoreShowSpriteDetails(const NGProgressiveAction* r) {
	const uint16_t record_id = (uint16_t)r->item_index;
	const ShowSpriteRecord* rec = FindShowSpriteRecord(record_id);
	if (!rec)
		return;
	// For a record that is not animated +0x1B is a byte of the zoom's step, or nothing.
	const uint8_t stop_picture = (rec->flags & FSS_ANIMATE) ? r->argument2_u8[19] : 0;
	const int32_t frames = EntranceFrames(rec);
	const int32_t entrance_left = r->argument1_u16 < frames ? r->argument1_u16 : frames;
	const int32_t tick = TickOfSpriteRecord(rec, r);
	for (int32_t i = 0; i < MAX_NG_SHOW_SPRITES; i++) {
		if (visible_sprites[i].active && visible_sprites[i].record_id == record_id) {
			visible_sprites[i].stop_picture = stop_picture;
			visible_sprites[i].entrance_left = entrance_left;
			if (rec->flags & FSS_ANIMATE)
				visible_sprites[i].tick = tick;
			return;
		}
	}
	for (int32_t i = 0; i < MAX_NG_SHOW_SPRITES; i++) {
		if (!pending_details[i].used || pending_details[i].record_id == record_id) {
			pending_details[i].used = true;
			pending_details[i].record_id = record_id;
			pending_details[i].stop_picture = stop_picture;
			pending_details[i].entrance_left = entrance_left;
			pending_details[i].tick = tick;
			return;
		}
	}
}

int32_t NGGetVisibleShowSpriteCount() {
	int32_t count = 0;
	for (int32_t i = 0; i < MAX_NG_SHOW_SPRITES; i++) {
		if (visible_sprites[i].active) count++;
	}
	return count;
}

bool NGGetVisibleShowSprite(int32_t index, uint16_t* out_record, uint16_t* out_remaining, uint16_t* out_tick) {
	int32_t count = 0;
	for (int32_t i = 0; i < MAX_NG_SHOW_SPRITES; i++) {
		if (!visible_sprites[i].active) continue;
		if (count++ != index) continue;
		if (out_record) *out_record = visible_sprites[i].record_id;
		if (out_remaining) *out_remaining = (uint16_t)visible_sprites[i].frames_remaining;
		if (out_tick) *out_tick = (uint16_t)visible_sprites[i].tick;
		return true;
	}
	return false;
}

void NGRestoreVisibleShowSprite(uint16_t record, uint16_t remaining, uint16_t tick) {
	for (int32_t i = 0; i < MAX_NG_SHOW_SPRITES; i++) {
		if (visible_sprites[i].active) continue;
		visible_sprites[i].active = true;
		visible_sprites[i].record_id = record;
		visible_sprites[i].frames_remaining = (int32_t)remaining;
		visible_sprites[i].tick = (int32_t)tick;
		visible_sprites[i].entrance_left = 0;
		// The stop byte and the entrance: TRNG's record's, if the save's chunk 0x8007
		// named one (log 1192, 1228), else what 357 sets and an entrance that is over.
		const ShowSpriteRecord* rec = FindShowSpriteRecord(record);
		visible_sprites[i].stop_picture = (rec && (rec->flags & FSS_ANIMATE)) ? 255 : 0;
		for (int32_t j = 0; j < MAX_NG_SHOW_SPRITES; j++) {
			if (pending_details[j].used && pending_details[j].record_id == record) {
				visible_sprites[i].stop_picture = pending_details[j].stop_picture;
				visible_sprites[i].entrance_left = pending_details[j].entrance_left;
				// The chunk's tick is 16 bits of one that runs on: past 65535 frames
				// on screen the picture jumped with a load (log 1234).
				if (rec && (rec->flags & FSS_ANIMATE))
					visible_sprites[i].tick = pending_details[j].tick;
				pending_details[j] = PendingDetails();
				break;
			}
		}
		return;
	}
}

// TRNG's record of a sprite on screen, AZ_SHOW_SPRITE 59 (log 1053; its starter is
// 1.3.0.7 0x100a657e): +2 the PARAM_SHOW_SPRITE id, +4 frames left, +6 frames of the
// entrance left, and for an animated one +0x1A the direction, +0x1B 255, +0x1C frames
// until the next picture, +0x1E the picture. While an entrance runs (log 1228) floats:
// a zoom's corner +8 / +0xC, size +0x10 / +0x14 and the corner's step +0x18 / +0x1C; a
// slide's corner +8 / +0xC and step +0x10 / +0x14. An animated record's fields lie over
// the zoom's step, as in TRNG; the reader here needs only the frames left.
int32_t NGSynthesizeSpriteRecords(NGProgressiveAction* out, int32_t max_out) {
	int32_t n = 0;
	for (int32_t i = 0; i < MAX_NG_SHOW_SPRITES && n < max_out; i++) {
		const VisibleSprite& vis = visible_sprites[i];
		const ShowSpriteRecord* rec = vis.active ? FindShowSpriteRecord(vis.record_id) : NULL;
		if (!rec)
			continue;
		NGProgressiveAction* r = &out[n++];
		memset(r, 0, sizeof(*r));
		r->type = AZ_SHOW_SPRITE;
		r->item_index = (int16_t)vis.record_id;
		r->duration = vis.frames_remaining > 0 ? (uint16_t)vis.frames_remaining : 0xffff;
		// +0x1B: the stop picture of flipeffect 402, 255 = none (log 1192).
		r->argument2_u8[19] = vis.stop_picture;
		if (vis.entrance_left > 0) {
			const int32_t frames = EntranceFrames(rec);
			float x, y, w, h, x0, y0, w0, h0;
			EntranceRect(rec, frames - vis.entrance_left, &x, &y, &w, &h);
			EntranceRect(rec, 0, &x0, &y0, &w0, &h0);
			const bool slide = (rec->flags & NG_FSS_SLIDE) != 0;
			const int32_t step_at = slide ? 2 : 4;
			r->argument1_u16 = (uint16_t)vis.entrance_left;
			r->argument2_f32[0] = x;
			r->argument2_f32[1] = y;
			if (!slide) {
				r->argument2_f32[2] = w;
				r->argument2_f32[3] = h;
			}
			r->argument2_f32[step_at] = ((float)rec->origin_x - x0) / (float)frames;
			r->argument2_f32[step_at + 1] = ((float)rec->origin_y - y0) / (float)frames;
		}
		if (rec->flags & FSS_ANIMATE) {
			r->argument2_u8[19] = vis.stop_picture;
			const int32_t durate = FrameDurate(rec);
			const int32_t count = rec->extra & 0xff;
			const int32_t step = vis.tick / durate;
			const bool back = (rec->flags & FSS_ANIMATE_FOR_BACK) && count > 1 && step % ((count - 1) * 2) >= count;
			r->argument2_s8[18] = back ? -1 : 1;
			r->argument2_s16[10] = (int16_t)(durate - vis.tick % durate);
			r->argument2_s16[11] = (int16_t)AnimatedSpriteIndex(rec, vis.tick);
		}
	}
	return n;
}

bool NGRestoreSpriteRecord(const NGProgressiveAction* r) {
	if (r->type != AZ_SHOW_SPRITE)
		return false;
	const ShowSpriteRecord* rec = FindShowSpriteRecord((uint16_t)r->item_index);
	if (!rec)
		return true;
	NGRestoreShowSpriteDetails(r);   // the tick among them
	NGRestoreVisibleShowSprite((uint16_t)r->item_index, r->duration == 0xffff ? 0 : r->duration, 0);
	return true;
}

void NGShowSpritesOutliveFlyby() {
	for (int32_t i = 0; i < MAX_NG_SHOW_SPRITES; i++)
		visible_sprites[i].by_flyby = false;
}

bool NGDrawSpriteRecord(const uint16_t words[12], int32_t frames) {
	ShowSpriteRecord rec = {};
	rec.flags = (words[1] == 0xffff) ? 0 : words[1];
	rec.origin_x = words[2];
	rec.origin_y = words[3];
	rec.width = words[4];
	rec.height = words[5];
	rec.sprite_slot = words[6];
	rec.sprite_index = words[7];
	rec.color_rgb_id = words[8];
	rec.grid_x = rec.grid_y = 1;
	rec.extra = words[11];
	int32_t sprite_base = 0;
	const char* reason = NULL;
	if (!SpritePictureExists(rec.sprite_slot, rec.sprite_index, &sprite_base, &reason))
		return false;
	float fx, fy, fw, fh;
	EntranceRect(&rec, frames, &fx, &fy, &fw, &fh);
	const int32_t left = ThousandthsToPixels(fx, phd_winwidth), top = ThousandthsToPixels(fy, phd_winheight);
	DrawSpriteField(&rec, &spriteinfo[sprite_base + rec.sprite_index], left, top,
	                left + ThousandthsToPixels(fw, phd_winwidth) + 1, top + ThousandthsToPixels(fh, phd_winheight) + 1);
	return true;
}

void NGDrawShowSprites() {
	if (NGGetDrawState() == NG_DRAW_STATE_BLANK) {
		return;
	}

	// T4P_DEBUG_FORCE_SHOW_SPRITE="<record id>[,<id>...]" - show these without
	// reaching the trigger, to check placement headlessly.
	if (const char* dbg_force = T4P_GETENV("T4P_DEBUG_FORCE_SHOW_SPRITE")) {
		static bool forced = false;
		if (!forced) {
			forced = true;
			char spec[128];
			strncpy(spec, dbg_force, sizeof(spec) - 1);
			spec[sizeof(spec) - 1] = 0;
			for (char* tok = strtok(spec, ","); tok; tok = strtok(NULL, ",")) {
				NGShowSprite((uint16_t)atoi(tok), 0);
			}
		}
	}

	// TRNG draws its list from the first record to the last, all at one depth, where
	// Direct3D's LESSEQUAL lets the LAST one win. This port's depth test for opaque
	// sorted faces is LESS, so the first would: the list, and the fields of a grid, are
	// drawn from the back (log 1229). A transparent sprite comes after every opaque one
	// in both.
	for (int32_t i = MAX_NG_SHOW_SPRITES - 1; i >= 0; i--) {
		VisibleSprite& vis = visible_sprites[i];
		// One that does not run now is neither drawn nor counted (NGTextPassRuns).
		if (!vis.active || !NGRecordRuns(vis.by_flyby)) {
			continue;
		}

		const ShowSpriteRecord* rec = FindShowSpriteRecord(vis.record_id);
		if (!rec) {
			vis = VisibleSprite();
			continue;
		}

		// The entrance first, its first step in the first frame; the duration counts
		// from the frame after its last (TRNG: "time in the final position"). A
		// duration of 0 means "until flipeffect 358 removes me".
		if (vis.entrance_left > 0) {
			vis.entrance_left--;
		} else if (vis.frames_remaining > 0 && --vis.frames_remaining == 0) {
			vis = VisibleSprite();
			continue;
		}

		int32_t sprite_index = AnimatedSpriteIndex(rec, vis.tick);
		// Flipeffect 402 (log 1192): an animated sprite showing its stop picture
		// holds - TRNG neither counts down nor steps (1.3.0.7 0x100be8c5: the
		// record's picture +0x1E against the byte +0x1B). Its duration runs on.
		const bool held = (rec->flags & FSS_ANIMATE) && sprite_index == (int32_t)vis.stop_picture;
		if (!held)
			vis.tick++;
		if (const char* dbg = T4P_GETENV("T4P_DEBUG_SHOW_SPRITE")) {
			if (dbg[0] >= '2') {
				fprintf(stderr, "SHOW_SPRITE_FRAME: GlobalCounter=%u record %u picture %d tick %d stop %u%s\n",
				        (uint32_t)GlobalCounter, rec->id, sprite_index, vis.tick, vis.stop_picture, held ? " HELD" : "");
				fflush(stderr);
			}
		}

		int32_t sprite_base = 0;
		const char* reason = NULL;
		if (!SpritePictureExists(rec->sprite_slot, sprite_index, &sprite_base, &reason)) {
			NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 357: record %u wants sprite %d of slot %d, which %s",
			      rec->id, sprite_index, (int32_t)rec->sprite_slot, reason);
			vis = VisibleSprite();
			continue;
		}

		// TRNG leaves the four numbers unconverted - thousandths taken for pixels - when
		// the left one is -1, which a slide from the left can pass in one frame; not here.
		float fx, fy, fw, fh;
		EntranceRect(rec, EntranceFrames(rec) - vis.entrance_left, &fx, &fy, &fw, &fh);
		const int32_t x0 = ThousandthsToPixels(fx, phd_winwidth);
		const int32_t y0 = ThousandthsToPixels(fy, phd_winheight);
		const int32_t wide = ThousandthsToPixels(fw, phd_winwidth);
		const int32_t high = ThousandthsToPixels(fh, phd_winheight);
		if (const char* dbg = T4P_GETENV("T4P_DEBUG_SHOW_SPRITE")) {
			if (dbg[0] >= '2') {
				fprintf(stderr, "SHOW_SPRITE_RECT: GlobalCounter=%u record %u at %d,%d %dx%d of %dx%d, entrance %d to go, duration %d\n",
				        (uint32_t)GlobalCounter, rec->id, x0, y0, wide, high, phd_winwidth, phd_winheight,
				        vis.entrance_left, vis.frames_remaining);
				fflush(stderr);
			}
		}

		// The grid: the fields lie side by side in whole pixels, each with the next
		// picture - or with the same one, FSS_CLONE_SPRITE (1.3.0.7 0x100be9d1).
		const int32_t columns = GridColumns(rec), rows = GridRows(rec);
		const bool clone = (rec->flags & FSS_CLONE_SPRITE) != 0;
		const bool transparent = (rec->flags & FSS_TRANSPARENT) != 0;
		int32_t col0, col1, row0, row1;
		FieldsOnScreen(x0, wide, columns, phd_winwidth, &col0, &col1);
		FieldsOnScreen(y0, high, rows, phd_winheight, &row0, &row1);
		for (int32_t gy = row1 - 1; gy >= row0; gy--) {
			for (int32_t gx = col1 - 1; gx >= col0; gx--) {
				const int64_t picture = sprite_index + (clone ? 0 : (int64_t)gy * columns + gx);
				if (sprite_base + picture >= spriteinfo_count) {
					if (!vis.short_grid_logged) {
						vis.short_grid_logged = true;
						NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 357: the %dx%d grid of record %u runs past the level's last sprite", columns, rows, rec->id);
					}
					continue;
				}
				// The quad ends a pixel behind the size, as TRNG's MiaDraw2DSprite
				// and the exe's Draw2DSprite (log 1228). In a transparent grid that
				// pixel would lie on the next field and be added twice, a bright line
				// between the fields, as TRNG shows it; here it ends where that begins.
				const int32_t left = x0 + wide * gx, top = y0 + high * gy;
				const int32_t right = left + wide + (transparent && gx < columns - 1 ? 0 : 1);
				const int32_t bottom = top + high + (transparent && gy < rows - 1 ? 0 : 1);
				if (const char* dbg = T4P_GETENV("T4P_DEBUG_SHOW_SPRITE")) {
					if (dbg[0] == '3') {
						fprintf(stderr, "SHOW_SPRITE_FIELD: GlobalCounter=%u record %u field %d,%d picture %d at %d,%d to %d,%d%s\n",
						        (uint32_t)GlobalCounter, rec->id, gx, gy, (int32_t)picture, left, top, right, bottom, transparent ? " transparent" : "");
						fflush(stderr);
					}
				}
				DrawSpriteField(rec, &spriteinfo[sprite_base + picture], left, top, right, bottom);
			}
		}
	}
}
