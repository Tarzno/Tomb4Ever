// TRNG's whirlpool (log 841), DLL routine 0x10065294 in 1.2.2.6 and 0x1009c09d
// in 1.3.0.7 - the same routine in both, with the same table.
//
// Flipeffects 349 / 350 call it once for every frame their trigger is
// performed: <&> is the OCB of a LARA_START_POS (the centre, usually on the
// bed), (E) the diameter in clicks (NGLE offers 4..40). It acts on Lara while
// she swims (under water or on the surface) or rides a motor boat, a rubber
// boat or a kayak, within half the diameter of the centre:
//   - she or her craft is carried round the centre and drawn towards it; how
//     fast comes from a table of 20 depths x 21 distances (the depth is that of
//     the centre under the water's surface in clicks, 1..20);
//   - within 257 units of the centre she is pulled under when the water is
//     deep enough: 3 clicks for a swimmer, 5 for the kayak, 8 for the rubber
//     boat, 12 for the motor boat. The CUST_SFX sound TS_WHIRLPOOL_SINKED_LARA
//     plays once, a craft sinks towards the centre's height with Lara losing 8
//     hit points a frame, a swimmer is drawn down and loses 8 air a frame.
// "Caught" refuses the dismount of the boats and the kayak; "sinking" is
// cleared by nothing but the next level load, as in the DLL, and no save
// carries either.
//
// Two things are not the DLL's:
//   - a swimmer on the SURFACE. The DLL writes "under water" into a local
//     copy of her water status and never stores it, so she is held at the
//     centre unharmed for ever (the surface code refills her air). Its plain
//     intention is stored here: she goes under (a deliberate
//     correction).
//   - the table index is clamped. A diameter above 40 clicks (the trigger
//     word allows 127) makes the DLL read past its table.
#include "../../tomb4/pch.h"

#include "trng_whirlpool.h"

#include "../control.h"
#include "../lara.h"
#include "../sound.h"
#include "../objects.h"
#include "../../specific/3dmath.h"
#include "../../specific/file.h"
#include "../../specific/function_stubs.h"
#include "../../tomb4/tomb4plus/t4plus_objects.h"
#include "trng.h"
#include "trng_script_parser.h"

uint8_t ng_whirl_caught = 0;
uint8_t ng_whirl_sinking = 0;
int32_t ng_whirl_hold_y = 0;

#define WHIRL_ROWS 20
#define WHIRL_COLS 21

// 0x10115b5c (1.2.2.6) / 0x10168090 (1.3.0.7): high word = the pull towards
// the centre, low word = the turn round it, in angle units a frame.
static const uint32_t whirl_table[WHIRL_ROWS * WHIRL_COLS] = {
	0x00010000, 0x0001028F, 0x00010147, 0x000100D9, 0x000100A3, 0x00010082, 0x0001006C, 0x0001005D, 0x00010051, 0x00010048, 0x00010041, 0x0001003B, 0x00010036, 0x00010032, 0x0001002E, 0x0001002B, 0x00010028, 0x00010026, 0x00010024, 0x00010022, 0x00010020,
	0x00030000, 0x0003035E, 0x000301AC, 0x0003011E, 0x000300D6, 0x000300AB, 0x0003008E, 0x0003007A, 0x0003006B, 0x0003005F, 0x00030055, 0x0003004D, 0x00030047, 0x00030041, 0x0003003D, 0x00030039, 0x00030035, 0x00030032, 0x0003002F, 0x0003002D, 0x0003002A,
	0x00050000, 0x00050456, 0x00050226, 0x00050170, 0x00050113, 0x000500DC, 0x000500B7, 0x0005009D, 0x00050089, 0x0005007A, 0x0005006E, 0x00050064, 0x0005005B, 0x00050054, 0x0005004E, 0x00050049, 0x00050044, 0x00050040, 0x0005003D, 0x00050039, 0x00050037,
	0x00070000, 0x0007051E, 0x0007028F, 0x000701B4, 0x00070147, 0x00070105, 0x000700D9, 0x000700BA, 0x000700A3, 0x00070090, 0x00070082, 0x00070076, 0x0007006C, 0x00070064, 0x0007005D, 0x00070057, 0x00070051, 0x0007004C, 0x00070048, 0x00070044, 0x00070041,
	0x00090000, 0x000905F4, 0x000902FA, 0x000901F8, 0x0009017A, 0x0009012E, 0x000900FC, 0x000900D7, 0x000900BC, 0x000900A7, 0x00090097, 0x00090089, 0x0009007D, 0x00090074, 0x0009006B, 0x00090064, 0x0009005E, 0x00090058, 0x00090053, 0x0009004F, 0x0009004B,
	0x000B0000, 0x000B06EB, 0x000B0375, 0x000B0249, 0x000B01B7, 0x000B0160, 0x000B0124, 0x000B00FB, 0x000B00DB, 0x000B00C3, 0x000B00AF, 0x000B009F, 0x000B0092, 0x000B0086, 0x000B007D, 0x000B0075, 0x000B006D, 0x000B0067, 0x000B0061, 0x000B005C, 0x000B0057,
	0x000D0000, 0x000D07C1, 0x000D03E0, 0x000D028F, 0x000D01EC, 0x000D0188, 0x000D0147, 0x000D0118, 0x000D00F5, 0x000D00D9, 0x000D00C4, 0x000D00B2, 0x000D00A3, 0x000D0096, 0x000D008C, 0x000D0082, 0x000D007A, 0x000D0073, 0x000D006C, 0x000D0067, 0x000D0061,
	0x000F0000, 0x000F0888, 0x000F0444, 0x000F02D0, 0x000F021D, 0x000F01B2, 0x000F0168, 0x000F0135, 0x000F010E, 0x000F00F0, 0x000F00D8, 0x000F00C4, 0x000F00B4, 0x000F00A6, 0x000F009A, 0x000F0090, 0x000F0087, 0x000F007F, 0x000F0078, 0x000F0071, 0x000F006C,
	0x00110000, 0x0011097B, 0x001104BD, 0x00110329, 0x00110259, 0x001101E1, 0x00110192, 0x00110158, 0x0011012E, 0x0011010B, 0x001100F0, 0x001100DB, 0x001100C9, 0x001100B9, 0x001100AC, 0x001100A0, 0x00110096, 0x0011008D, 0x00110085, 0x0011007E, 0x00110078,
	0x00140000, 0x00140A3D, 0x0014051E, 0x00140369, 0x0014028F, 0x0014020C, 0x001401B4, 0x00140176, 0x00140147, 0x00140121, 0x00140105, 0x001400ED, 0x001400D9, 0x001400C9, 0x001400BA, 0x001400AE, 0x001400A3, 0x00140099, 0x00140090, 0x00140089, 0x00140082,
	0x00170000, 0x00170B21, 0x00170590, 0x001703B5, 0x001702C0, 0x00170234, 0x001701D7, 0x00170192, 0x00170160, 0x00170139, 0x00170119, 0x00170100, 0x001700EA, 0x001700D9, 0x001700C9, 0x001700BB, 0x001700B0, 0x001700A5, 0x0017009C, 0x00170094, 0x0017008C,
	0x001A0000, 0x001A0C30, 0x001A0618, 0x001A0400, 0x001A0303, 0x001A0264, 0x001A0200, 0x001A01B4, 0x001A017F, 0x001A0155, 0x001A0132, 0x001A0116, 0x001A00FF, 0x001A00EB, 0x001A00DA, 0x001A00CC, 0x001A00BF, 0x001A00B4, 0x001A00AA, 0x001A00A1, 0x001A0099,
	0x001D0000, 0x001D0CCC, 0x001D0666, 0x001D0444, 0x001D0333, 0x001D028F, 0x001D0222, 0x001D01D4, 0x001D0199, 0x001D016C, 0x001D0147, 0x001D0128, 0x001D010F, 0x001D00FB, 0x001D00E9, 0x001D00D9, 0x001D00CC, 0x001D00C0, 0x001D00B5, 0x001D00AC, 0x001D00A3,
	0x00200000, 0x00200E38, 0x002006EB, 0x00200492, 0x00200369, 0x002002B9, 0x00200243, 0x002001F0, 0x002001B2, 0x00200181, 0x0020015A, 0x0020013B, 0x00200121, 0x0020010B, 0x002000F8, 0x002000E7, 0x002000D9, 0x002000CC, 0x002000C0, 0x002000B6, 0x002000AD,
	0x00230000, 0x00230F0F, 0x00230750, 0x002304D4, 0x002303A8, 0x002302E8, 0x0023026A, 0x00230214, 0x002301D0, 0x0023019C, 0x00230174, 0x00230151, 0x00230135, 0x0023011E, 0x00230109, 0x002300F7, 0x002300E8, 0x002300DA, 0x002300CE, 0x002300C3, 0x002300B9,
	0x00270000, 0x00271000, 0x002707C1, 0x0027051E, 0x002703E0, 0x00270315, 0x0027028F, 0x00270230, 0x002701EC, 0x002701B4, 0x00270188, 0x00270164, 0x00270147, 0x0027012E, 0x00270118, 0x00270105, 0x002700F5, 0x002700E6, 0x002700D9, 0x002700CE, 0x002700C4,
	0x002B0000, 0x002B1111, 0x002B0842, 0x002B0572, 0x002B0410, 0x002B033D, 0x002B02B1, 0x002B024E, 0x002B0204, 0x002B01CA, 0x002B019C, 0x002B0176, 0x002B0157, 0x002B013E, 0x002B0127, 0x002B0113, 0x002B0102, 0x002B00F2, 0x002B00E5, 0x002B00D9, 0x002B00CE,
	0x00300000, 0x00301111, 0x00300888, 0x003005B0, 0x00300444, 0x00300369, 0x003002D8, 0x00300270, 0x00300222, 0x003001E5, 0x003001B4, 0x0030018D, 0x0030016C, 0x00300150, 0x00300138, 0x00300123, 0x00300111, 0x00300101, 0x003000F2, 0x003000E5, 0x003000DA,
	0x00350000, 0x00351249, 0x00350924, 0x003505F4, 0x0035047D, 0x0035039B, 0x003502FA, 0x0035028F, 0x0035023E, 0x003501FC, 0x003501CA, 0x003501A1, 0x0035017D, 0x00350160, 0x00350147, 0x00350130, 0x0035011E, 0x0035010C, 0x003500FE, 0x003500F0, 0x003500E4,
	0x003C0000, 0x003C13B1, 0x003C097B, 0x003C063E, 0x003C04BD, 0x003C03C3, 0x003C031F, 0x003C02AA, 0x003C0259, 0x003C0214, 0x003C01DE, 0x003C01B2, 0x003C018F, 0x003C0170, 0x003C0155, 0x003C013E, 0x003C012B, 0x003C0119, 0x003C0109, 0x003C00FB, 0x003C00EF,
};

void NGWhirlpoolLevelReset() {
	// 0x10086b76 (1.2.2.6) / 0x100b3f84 (1.3.0.7), the level's set-up.
	ng_whirl_caught = 0;
	ng_whirl_sinking = 0;
}

// 0x1002db1a: to the nearest whole number, halves away from zero.
static int32_t WhirlRound(float v) {
	return (int32_t)(v > 0.0 ? (double)v + 0.5 : (double)v - 0.5);
}

// 0x100651f1.
static int32_t WhirlDistance(int32_t x1, int32_t z1, int32_t x2, int32_t z2) {
	const float dx = (float)((double)x1 - x2);
	const float dz = (float)((double)z1 - z2);

	return WhirlRound((float)sqrt((double)dx * dx + (double)dz * dz));
}

// 0x10044a1b (0x1005731f in 1.3.0.7): the offset `dist` away at `angle`. The
// DLL takes the exe's sine table (0x4B34D0) down to 1024 for a full unit and
// cuts the product off. It multiplies on the FPU (0x10057613: fild, fmul,
// _ftol) where this multiplies in single precision - the same: a value is at
// most 1024 and a distance at most 16256 (127 clicks), so the product never
// needs more than 24 bits (all 16.6 million pairs compared, log 1178).
static void WhirlOffset(int16_t angle, int32_t* dx, int32_t* dz, int32_t dist) {
	if (!dist) {
		*dx = 0;
		*dz = 0;
		return;
	}

	int32_t s = phd_sin(angle) >> 4;
	int32_t c = phd_cos(angle) >> 4;

	if (dist != 0x400) {
		const float scale = (float)dist / 1024.0f;

		s = (int32_t)((float)s * scale);
		c = (int32_t)((float)c * scale);
	}

	*dx = s;
	*dz = c;
}

static void WhirlRun(int32_t cx, int32_t cy, int32_t cz, int16_t centre_room, int32_t diameter, bool clockwise) {
	const bool trace = T4P_GETENV("T4P_DEBUG_WHIRL") != nullptr;
	const int32_t radius = diameter >> 1;
	ITEM_INFO* item;
	bool is_lara;
	int32_t object_number = -1;

	ng_whirl_caught = 0;

	if (lara.vehicle == NO_ITEM) {
		is_lara = true;
		item = lara_item;

		if (lara.water_status != LW_UNDERWATER && lara.water_status != LW_SURFACE)
			return;
	} else {
		is_lara = false;
		item = &items[lara.vehicle];
		object_number = item->object_number;

		// 465, 467 and 492 by number, and the two slots the boats were
		// installed on (0x1021a91d / 0x1021a915).
		if (object_number != 465 && object_number != 467 && object_number != 492 &&
		    object_number != T4PlusGetMotorBoatSlotID() && object_number != T4PlusGetRubberBoatSlotID())
			return;
	}

	// 0x1001370e: first Lara's larger axis distance, then the true distance of
	// what is carried.
	{
		const int32_t ax = abs(cx - lara_item->pos.x_pos);
		const int32_t az = abs(cz - lara_item->pos.z_pos);

		if ((ax > az ? ax : az) > radius)
			return;
	}

	int32_t dist = WhirlDistance(cx, cz, item->pos.x_pos, item->pos.z_pos);

	if (dist > radius)
		return;

	const int32_t from_x = item->pos.x_pos, from_z = item->pos.z_pos, from_dist = dist;   // for the trace (log 1178)

	ng_whirl_caught = 1;

	int16_t angle = (int16_t)(mGetAngle(cx, cz, item->pos.x_pos, item->pos.z_pos) + 0x4000);
	const int32_t water = GetWaterHeight(cx, cy, cz, centre_room);

	if (water == NO_HEIGHT)
		return;

	int32_t depth = (cy - water) >> 8;

	if (depth < 1)
		depth = 1;

	if (depth > WHIRL_ROWS)
		depth = WHIRL_ROWS;

	const int32_t dist_clicks = dist >> 8;
	int32_t index = (depth - 1) * WHIRL_COLS + dist_clicks;

	// Not the DLL's: it reads past its table for a diameter above 40 clicks.
	if (index > WHIRL_ROWS * WHIRL_COLS - 2)
		index = WHIRL_ROWS * WHIRL_COLS - 2;

	const int16_t turn = dist_clicks ? (int16_t)(whirl_table[index] & 0xFFFF) : 0;
	int32_t pull = (int32_t)(whirl_table[index] >> 16);

	if (ng_whirl_sinking)
		pull = 0x80;
	else {
		const float nearness = (float)(radius - dist) / (float)radius;

		pull += WhirlRound((float)(pull * 3) * nearness);

		if (pull > 0x80)
			pull = 0x80;
	}

	if (clockwise) {
		angle = (int16_t)(angle + turn);
		item->pos.y_rot = (int16_t)(item->pos.y_rot + (turn >> 1));
	} else {
		angle = (int16_t)(angle - turn);
		item->pos.y_rot = (int16_t)(item->pos.y_rot - (turn >> 1));
	}

	dist -= pull;

	if (dist < 0)
		dist = 0;

	int32_t dx, dz;

	WhirlOffset(angle, &dx, &dz, dist);
	item->pos.x_pos = cx + dx;
	item->pos.z_pos = cz + dz;

	if (!is_lara) {
		lara_item->pos.x_pos = item->pos.x_pos;
		lara_item->pos.z_pos = item->pos.z_pos;
	}

	if (trace) {
		fprintf(stderr, "WHIRL: gc=%u %s obj=%d dist=%d depth=%d turn=%d pull=%d pos=(%d,%d,%d) yrot=%d caught=%d sinking=%d"
		        " from=(%d,%d) dist0=%d angle=%d hp=%d\n",
		        (uint32_t)GlobalCounter, is_lara ? "lara" : "craft", object_number, dist, depth, (int32_t)turn, pull,
		        item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, (int32_t)item->pos.y_rot, (int32_t)ng_whirl_caught,
		        (int32_t)ng_whirl_sinking, from_x, from_z, from_dist, (int32_t)angle, (int32_t)lara_item->hit_points);
		fflush(stderr);
	}

	if (dist >= 0x101)
		return;

	bool sink = false;

	if (is_lara) {
		if (depth >= 3)
			sink = true;
	} else {
		if (depth >= 5 && object_number == 492)
			sink = true;

		if (depth >= 8 && (object_number == 467 || object_number == T4PlusGetRubberBoatSlotID()))
			sink = true;

		if (depth >= 12 && (object_number == 465 || object_number == T4PlusGetMotorBoatSlotID()))
			sink = true;
	}

	// The turn at the centre: the NEXT entry's low word, a quarter of it.
	{
		const int32_t spin = (int32_t)((whirl_table[index + 1] & 0xFFFF) >> 1) >> 1;

		item->pos.y_rot = (int16_t)(clockwise ? item->pos.y_rot + spin : item->pos.y_rot - spin);
	}

	if (!sink)
		return;

	if (!ng_whirl_sinking) {
		ng_whirl_hold_y = item->pos.y_pos;
		SoundEffect(NGCustSfx(NG_TS_WHIRLPOOL_SINKED_LARA), &item->pos, SFX_DEFAULT);

		if (trace) {
			fprintf(stderr, "WHIRL: gc=%u pulled under: sound %d (CUST_SFX TS_WHIRLPOOL_SINKED_LARA), held at y %d\n",
			        (uint32_t)GlobalCounter, NGCustSfx(NG_TS_WHIRLPOOL_SINKED_LARA), ng_whirl_hold_y);
			fflush(stderr);
		}
	}

	ng_whirl_sinking = 1;

	int32_t dy = cy - item->pos.y_pos;

	if (abs(dy) < 50) {
		dy = 0;
		item->pos.x_pos = cx;
		item->pos.z_pos = cz;
	} else {
		dy >>= 1;

		if (dy > 0x80)
			dy = 0x80;

		if (dy < -0x80)
			dy = -0x80;
	}

	if (!is_lara) {
		lara_item->hit_points -= 8;
		lara_item->hit_status = 1;
		ng_whirl_hold_y += dy;
	} else {
		item->pos.y_pos += dy;

		// The DLL sets a LOCAL copy of the water status here (0x10065828) and
		// drops it; stored, as it was plainly meant (see the head of the file).
		if (lara.water_status == LW_SURFACE)
			lara.water_status = LW_UNDERWATER;

		lara.air -= 8;
	}
}

bool NGWhirlpoolFlipEffect(int32_t centre_ocb, int32_t diameter_clicks, bool clockwise) {
	const int32_t index = NGFindIndexForLaraStartPosWithMatchingOCB((uint32_t)centre_ocb);

	if (index < 0)
		return false;

	const AIOBJECT* centre = &AIObjects[index];

	WhirlRun(centre->x, centre->y, centre->z, centre->room_number, diameter_clicks << 8, clockwise);
	return true;
}

// T4P_DEBUG_WHIRL="x,y,z,room,clicks,cw[,from frame[,at]]": a whirl there
// every frame, for a level without one. Any other value only switches the
// trace on. `at` 0 (the default) runs it at the start of the frame; 1 runs it
// where a floor trigger's flipeffect runs for a boat - in the boat's control,
// in its trigger test, after the boat has moved (log 1178).
static bool WhirlDebugSpec(int32_t want_at) {
	const char* env = T4P_GETENV("T4P_DEBUG_WHIRL");
	int32_t x, y, z, rn, clicks, cw, from = 0, at = 0;

	if (!env || sscanf(env, "%d,%d,%d,%d,%d,%d,%d,%d", &x, &y, &z, &rn, &clicks, &cw, &from, &at) < 6)
		return false;

	if (at != want_at || rn < 0 || rn >= number_rooms || (int32_t)GlobalCounter < from)
		return false;

	WhirlRun(x, y, z, (int16_t)rn, clicks << 8, cw != 0);
	return true;
}

void NGWhirlpoolDebugFrame() {
	WhirlDebugSpec(0);
}

void NGWhirlpoolDebugTrigger() {
	WhirlDebugSpec(1);
}
