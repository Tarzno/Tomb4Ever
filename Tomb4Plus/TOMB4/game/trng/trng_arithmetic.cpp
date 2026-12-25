#include "../../tomb4/pch.h"

#include "trng.h"
#include "trng_arithmetic.h"
#include "trng_extra_state.h"
#include "trng_triggergroup.h"
#include "trng_progressive_action.h"   // NGGetCameraTurn, script variable 0x5F

#include "../lara.h"
#include "../items.h"        // RoomHoldingItem
#include "../rope.h"         // nRope
#include "../gameflow.h"
#include "../savegame.h"
#include "../control.h"
#include "../newinv.h"   // INVOBJ / inventry_objects_list, for the inventory memory zone
#include "../camera.h"       // camera.type / old_type / bounce, for the code memory zone
#include "../spotcam.h"      // bUseSpotCam
#include "../effects.h"      // GlobalFogOff
#include "../text.h"         // GnFrameCounter
#include "../../specific/input.h"     // input
#include "../../specific/audio.h"     // S_CDGetTrackID
#include "../../specific/LoadSave.h"  // MusicVolume / SFXVolume
#include "../../specific/3dmath.h"    // phd_winwidth / phd_winheight
#include "../../specific/file.h"      // num_anims, for the animation memory zone


// Signed or unsigned (settled, log 951): set / add / subtract / multiply keep
// only the variable's width, where the two agree bit for bit. Where they differ
// the port follows the DLL - the variable reader 0x10021182 ZERO-extends a byte
// (`xor edx,edx / mov dl,..`) and SIGN-extends a short (`movsx`), as
// NGNumericGetVariable does; the divide is `cdq / idiv` (below); the memory
// zones' widths by type since log 766.
//
// The bit operations: TRNG's handlers (flipeffects 234 / 235 at DLL 1.3.0.7
// 0x100a37eb / 0x100a384a) read the variable into 32 bits and do `mov edx,1 /
// shl edx,cl / or` (or `not / and`) with the trigger's (E) in ecx. The x86
// shift takes the count modulo 32, so (E) = 40 is bit 8; written out here
// because a C shift by 32 or more is undefined (review round 2, entry 20).
uint8_t NGNumericOperation8(NGNumericOperationType number_operation_type, uint8_t variable, uint32_t value) {
	switch (number_operation_type) {
		case NG_SET: {
			return value;
		}
		case NG_ADD: {
			return variable + value;
		}
		case NG_SUBTRACT: {
			return variable - value;
		}
		case NG_MULTIPLY: {
			return variable * value;
		}
		case NG_DIVIDE: {
			// TRNG's divide (flipeffect 253, DLL 1.3.0.7 0x100a3f46) is ONE
			// routine for every width: read the variable (a byte ZERO-extended,
			// a short SIGN-extended - reader 0x10021182), `cdq / idiv` by (E),
			// store at the variable's width. It has no test for a zero (E),
			// which NG_Center lets an author pick: the original faults there.
			// This port leaves the variable alone instead, at every width (the
			// byte case used to answer 0 - review round 2, entry 13).
			if (value == 0) {
				return variable;
			}
			return (uint8_t)((int32_t)variable / (int32_t)value);
		}
		case NG_BIT_SET: {
			return variable | (1u << (value & 31));
		}
		case NG_BIT_CLEAR: {
			return variable & ~(1u << (value & 31));
		}
		case NG_INVERT_SIGN: {
			return (uint8_t)(-(int8_t)value);
		}
	}

	return 0;
}

uint16_t NGNumericOperation16(NGNumericOperationType number_operation_type, uint16_t variable, uint32_t value) {
	switch (number_operation_type) {
		case NG_SET: {
			return value;
			break;
		}
		case NG_ADD: {
			return variable + value;
			break;
		}
		case NG_SUBTRACT: {
			return variable - value;
			break;
		}
		case NG_MULTIPLY: {
			return variable * value;
			break;
		}
		case NG_DIVIDE: {
			// See NGNumericOperation8: a SIGNED divide of the sign-extended
			// short (-100 / 2 is -50; an unsigned one made it 32718), and a
			// zero divisor leaves the variable alone - what TRNG's other
			// divide, flipeffect 287, does on purpose.
			if (value == 0) {
				return variable;
			}
			return (uint16_t)((int32_t)(int16_t)variable / (int32_t)value);
			break;
		}
		case NG_BIT_SET: {
			return variable | (1u << (value & 31));
		}
		case NG_BIT_CLEAR: {
			return variable & ~(1u << (value & 31));
		}
		case NG_INVERT_SIGN: {
			return (uint16_t)(-(int16_t)value);
		}
	}

	return 0;
}

uint32_t NGNumericOperation32(NGNumericOperationType number_operation_type, uint32_t variable, uint32_t value) {
	switch (number_operation_type) {
		case NG_SET: {
			return value;
			break;
		}
		case NG_ADD: {
			return variable + value;
			break;
		}
		case NG_SUBTRACT: {
			return variable - value;
			break;
		}
		case NG_MULTIPLY: {
			return variable * value;
			break;
		}
		case NG_DIVIDE: {
			// See NGNumericOperation8: signed, as `cdq / idiv`. The one
			// quotient that does not fit (INT_MIN / -1, a fault on x86) is
			// left alone like the zero divisor.
			if (value == 0 || ((int32_t)variable == INT32_MIN && (int32_t)value == -1)) {
				return variable;
			}
			return (uint32_t)((int32_t)variable / (int32_t)value);
			break;
		}
		case NG_BIT_SET: {
			return variable | (1u << (value & 31));
		}
		case NG_BIT_CLEAR: {
			return variable & ~(1u << (value & 31));
		}
		case NG_INVERT_SIGN: {
			return (uint32_t)(-(int32_t)value);
		}
	}

	return 0;
}

void NGNumericOperation(NGNumericOperationType number_operation, uint32_t variable, uint32_t value) {
	switch (variable) {
		case 0xffffffff:
		case 0xffff:
		case 0xff:
		// 0x800 is the same variable under TRNG's internal numbering - see the
		// translator comment in NGNumericGetVariable below.
		case 0x800: {
			// THIRTY-TWO bit, not eight. CurrentValue is a 32-bit signed
			// accumulator in TRNG too (its handlers reach it as a dword and
			// divide it with `cdq; idiv`), and this used to go through
			// NGNumericOperation8, which truncated both the old value and the
			// new one to a byte. Setting it to a big number - the whole point
			// of flipeffect 263 - therefore stored `n & 0xff`: MatM's boss
			// health bar asks for 10000 and got 16.
			ng_current_value = (int32_t)NGNumericOperation32(number_operation, (uint32_t)ng_current_value, value);
			break;
		}
		case 0x200: {
			ng_last_input_number = (int32_t)NGNumericOperation32(number_operation, (uint32_t)ng_last_input_number, value);
			break;
		}

		/* Globals */

		// Global Alfa Byte
		case 0x00: {
			uint8_t ng_global_alfa_1 = (ng_global_alfa & 0xff);
			ng_global_alfa_1 = NGNumericOperation8(number_operation, ng_global_alfa_1, value);
			ng_global_alfa = (ng_global_alfa & ~0xff) | (((int32_t)ng_global_alfa_1)) & 0xff;
			break;
		}
		case 0x01: {
			uint8_t ng_global_alfa_2 = (ng_global_alfa >> 8) & 0xff;
			ng_global_alfa_2 = NGNumericOperation8(number_operation, ng_global_alfa_2, value);
			ng_global_alfa = (ng_global_alfa & ~0xff00) | (((int32_t)ng_global_alfa_2) << 8) & 0xff00;
			break;
		}
		case 0x02: {
			uint8_t ng_global_alfa_3 = (ng_global_alfa >> 16) & 0xff;
			ng_global_alfa_3 = NGNumericOperation8(number_operation, ng_global_alfa_3, value);
			ng_global_alfa = (ng_global_alfa & ~0xff0000) | (((int32_t)ng_global_alfa_3) << 16) & 0xff0000;
			break;
		}
		case 0x03: {
			uint8_t ng_global_alfa_4 = (ng_global_alfa >> 24) & 0xff;
			ng_global_alfa_4 = NGNumericOperation8(number_operation, ng_global_alfa_4, value);
			ng_global_alfa = (ng_global_alfa & ~0xff000000) | (((int32_t)ng_global_alfa_4) << 24) & 0xff000000;
			break;
		}
		// Global Beta Byte
		case 0x04: {
			uint8_t ng_global_beta_1 = (ng_global_beta & 0xff);
			ng_global_beta_1 = NGNumericOperation8(number_operation, ng_global_beta_1, value);
			ng_global_beta = (ng_global_beta & ~0xff) | (((int32_t)ng_global_beta_1)) & 0xff;
			break;
		}
		case 0x05: {
			uint8_t ng_global_beta_2 = (ng_global_beta >> 8) & 0xff;
			ng_global_beta_2 = NGNumericOperation8(number_operation, ng_global_beta_2, value);
			ng_global_beta = (ng_global_beta & ~0xff00) | (((int32_t)ng_global_beta_2) << 8) & 0xff00;
			break;
		}
		case 0x06: {
			uint8_t ng_global_beta_3 = (ng_global_beta >> 16) & 0xff;
			ng_global_beta_3 = NGNumericOperation8(number_operation, ng_global_beta_3, value);
			ng_global_beta = (ng_global_beta & ~0xff0000) | (((int32_t)ng_global_beta_3) << 16) & 0xff0000;
			break;
		}
		case 0x07: {
			uint8_t ng_global_beta_4 = (ng_global_beta >> 24) & 0xff;
			ng_global_beta_4 = NGNumericOperation8(number_operation, ng_global_beta_4, value);
			ng_global_beta = (ng_global_beta & ~0xff000000) | (((int32_t)ng_global_beta_4) << 24) & 0xff000000;
			break;
		}
		// Global Delta Byte
		case 0x08: {
			uint8_t ng_global_delta_1 = (ng_global_delta & 0xff);
			ng_global_delta_1 = NGNumericOperation8(number_operation, ng_global_delta_1, value);
			ng_global_delta = (ng_global_delta & ~0xff) | (((int32_t)ng_global_delta_1)) & 0xff;
			break;
		}
		case 0x09: {
			uint8_t ng_global_delta_2 = (ng_global_delta >> 8) & 0xff;
			ng_global_delta_2 = NGNumericOperation8(number_operation, ng_global_delta_2, value);
			ng_global_delta = (ng_global_delta & ~0xff00) | (((int32_t)ng_global_delta_2) << 8) & 0xff00;
			break;
		}
		case 0x0a: {
			uint8_t ng_global_delta_3 = (ng_global_delta >> 16) & 0xff;
			ng_global_delta_3 = NGNumericOperation8(number_operation, ng_global_delta_3, value);
			ng_global_delta = (ng_global_delta & ~0xff0000) | (((int32_t)ng_global_delta_3) << 16) & 0xff0000;
			break;
		}
		case 0x0b: {
			uint8_t ng_global_delta_4 = (ng_global_delta >> 24) & 0xff;
			ng_global_delta_4 = NGNumericOperation8(number_operation, ng_global_delta_4, value);
			ng_global_delta = (ng_global_delta & ~0xff000000) | (((int32_t)ng_global_delta_4) << 24) & 0xff000000;
			break;
		}
		// Global 16 Alfa
		case 0x10: {
			uint16_t ng_global_16_alfa_1 = (ng_global_alfa & 0xffff);
			ng_global_16_alfa_1 = NGNumericOperation16(number_operation, ng_global_16_alfa_1, value);
			ng_global_alfa = (ng_global_alfa & ~0xffff) | (((int32_t)ng_global_16_alfa_1)) & 0xffff;
			break;
		}
		case 0x11: {
			// High 16-bit half: must shift, not mask - assigning the masked
			// high word straight into a uint16_t truncates it to 0, so these
			// variables previously always read and wrote as zero.
			uint16_t ng_global_16_alfa_2 = (uint16_t)((ng_global_alfa >> 16) & 0xffff);
			ng_global_16_alfa_2 = NGNumericOperation16(number_operation, ng_global_16_alfa_2, value);
			ng_global_alfa = (ng_global_alfa & 0xffff) | ((int32_t)ng_global_16_alfa_2 << 16);
			break;
		}
		// Global 16 Beta
		case 0x12: {
			uint16_t ng_global_16_beta_1 = (ng_global_beta & 0xffff);
			ng_global_16_beta_1 = NGNumericOperation16(number_operation, ng_global_16_beta_1, value);
			ng_global_beta = (ng_global_beta & ~0xffff) | (((int32_t)ng_global_16_beta_1)) & 0xffff;
			break;
		}
		case 0x13: {
			uint16_t ng_global_16_beta_2 = (uint16_t)((ng_global_beta >> 16) & 0xffff);
			ng_global_16_beta_2 = NGNumericOperation16(number_operation, ng_global_16_beta_2, value);
			ng_global_beta = (ng_global_beta & 0xffff) | ((int32_t)ng_global_16_beta_2 << 16);
			break;
		}
		// Global 16 Delta
		case 0x14: {
			uint16_t ng_global_16_delta_1 = (ng_global_delta & 0xffff);
			ng_global_16_delta_1 = NGNumericOperation16(number_operation, ng_global_16_delta_1, value);
			ng_global_delta = (ng_global_delta & ~0xffff) | (((int32_t)ng_global_16_delta_1)) & 0xffff;
			break;
		}
		case 0x15: {
			uint16_t ng_global_16_delta_2 = (uint16_t)((ng_global_delta >> 16) & 0xffff);
			ng_global_16_delta_2 = NGNumericOperation16(number_operation, ng_global_16_delta_2, value);
			ng_global_delta = (ng_global_delta & 0xffff) | ((int32_t)ng_global_16_delta_2 << 16);
			break;
		}

		// Global 32 Alfa
		case 0x30: {
			ng_global_alfa = NGNumericOperation32(number_operation, ng_global_alfa, value);
			break;
		}
		// Global 32 Beta
		case 0x31: {
			ng_global_beta = NGNumericOperation32(number_operation, ng_global_beta, value);
			break;
		}
		// Global 32 Delta
		case 0x32: {
			ng_global_delta = NGNumericOperation32(number_operation, ng_global_delta, value);
			break;
		}
		// Global 32 Timer
		case 0x33: {
			ng_global_timer = NGNumericOperation32(number_operation, ng_global_timer, value);
			break;
		}
		// Global Last Input Number
		case 0x35: {
			// Operand was ng_global_timer - a copy of the case above (review
			// round 2, log 716). Case 0x200, the same variable under the other
			// numbering, always had it right.
			ng_last_input_number = (int32_t)NGNumericOperation32(number_operation, (uint32_t)ng_last_input_number, value);
			break;
		}

		/* Locals */

		// Local Alfa Byte
		case 0x40: {
			uint8_t ng_local_alfa_1 = (ng_local_alfa & 0xff);
			ng_local_alfa_1 = NGNumericOperation8(number_operation, ng_local_alfa_1, value);
			ng_local_alfa = (ng_local_alfa & ~0xff) | (((int32_t)ng_local_alfa_1)) & 0xff;
			break;
		}
		case 0x41: {
			uint8_t ng_local_alfa_2 = (ng_local_alfa >> 8) & 0xff;
			ng_local_alfa_2 = NGNumericOperation8(number_operation, ng_local_alfa_2, value);
			ng_local_alfa = (ng_local_alfa & ~0xff00) | (((int32_t)ng_local_alfa_2) << 8) & 0xff00;
			break;
		}
		case 0x42: {
			uint8_t ng_local_alfa_3 = (ng_local_alfa >> 16) & 0xff;
			ng_local_alfa_3 = NGNumericOperation8(number_operation, ng_local_alfa_3, value);
			ng_local_alfa = (ng_local_alfa & ~0xff0000) | (((int32_t)ng_local_alfa_3) << 16) & 0xff0000;
			break;
		}
		case 0x43: {
			uint8_t ng_local_alfa_4 = (ng_local_alfa >> 24) & 0xff;
			ng_local_alfa_4 = NGNumericOperation8(number_operation, ng_local_alfa_4, value);
			ng_local_alfa = (ng_local_alfa & ~0xff000000) | (((int32_t)ng_local_alfa_4) << 24) & 0xff000000;
			break;
		}
		// Local Beta Byte
		case 0x44: {
			uint8_t ng_local_beta_1 = (ng_local_beta & 0xff);
			ng_local_beta_1 = NGNumericOperation8(number_operation, ng_local_beta_1, value);
			ng_local_beta = (ng_local_beta & ~0xff) | (((int32_t)ng_local_beta_1)) & 0xff;
			break;
		}
		case 0x45: {
			uint8_t ng_local_beta_2 = (ng_local_beta >> 8) & 0xff;
			ng_local_beta_2 = NGNumericOperation8(number_operation, ng_local_beta_2, value);
			ng_local_beta = (ng_local_beta & ~0xff00) | (((int32_t)ng_local_beta_2) << 8) & 0xff00;
			break;
		}
		case 0x46: {
			uint8_t ng_local_beta_3 = (ng_local_beta >> 16) & 0xff;
			ng_local_beta_3 = NGNumericOperation8(number_operation, ng_local_beta_3, value);
			ng_local_beta = (ng_local_beta & ~0xff0000) | (((int32_t)ng_local_beta_3) << 16) & 0xff0000;
			break;
		}
		case 0x47: {
			uint8_t ng_local_beta_4 = (ng_local_beta >> 24) & 0xff;
			ng_local_beta_4 = NGNumericOperation8(number_operation, ng_local_beta_4, value);
			ng_local_beta = (ng_local_beta & ~0xff000000) | (((int32_t)ng_local_beta_4) << 24) & 0xff000000;
			break;
		}
		// Local Delta Byte
		case 0x48: {
			uint8_t ng_local_delta_1 = (ng_local_delta & 0xff);
			ng_local_delta_1 = NGNumericOperation8(number_operation, ng_local_delta_1, value);
			ng_local_delta = (ng_local_delta & ~0xff) | (((int32_t)ng_local_delta_1)) & 0xff;
			break;
		}
		case 0x49: {
			uint8_t ng_local_delta_2 = (ng_local_delta >> 8) & 0xff;
			ng_local_delta_2 = NGNumericOperation8(number_operation, ng_local_delta_2, value);
			ng_local_delta = (ng_local_delta & ~0xff00) | (((int32_t)ng_local_delta_2) << 8) & 0xff00;
			break;
		}
		case 0x4a: {
			uint8_t ng_local_delta_3 = (ng_local_delta >> 16) & 0xff;
			ng_local_delta_3 = NGNumericOperation8(number_operation, ng_local_delta_3, value);
			ng_local_delta = (ng_local_delta & ~0xff0000) | (((int32_t)ng_local_delta_3) << 16) & 0xff0000;
			break;
		}
		case 0x4b: {
			uint8_t ng_local_delta_4 = (ng_local_delta >> 24) & 0xff;
			ng_local_delta_4 = NGNumericOperation8(number_operation, ng_local_delta_4, value);
			ng_local_delta = (ng_local_delta & ~0xff000000) | (((int32_t)ng_local_delta_4) << 24) & 0xff000000;
			break;
		}
		// Local 16 Alfa
		case 0x50: {
			uint16_t ng_local_16_alfa_1 = (ng_local_alfa & 0xffff);
			ng_local_16_alfa_1 = NGNumericOperation16(number_operation, ng_local_16_alfa_1, value);
			ng_local_alfa = (ng_local_alfa & ~0xffff) | (((int32_t)ng_local_16_alfa_1)) & 0xffff;
			break;
		}
		case 0x51: {
			// Movement At The Monastery uses Local 16 Alfa 2 (0x51) as the
			// stage counter for the paired-monk dialogue in the monastery;
			// the truncation bug above silently kept it at 0 forever.
			uint16_t ng_local_16_alfa_2 = (uint16_t)((ng_local_alfa >> 16) & 0xffff);
			ng_local_16_alfa_2 = NGNumericOperation16(number_operation, ng_local_16_alfa_2, value);
			ng_local_alfa = (ng_local_alfa & 0xffff) | ((int32_t)ng_local_16_alfa_2 << 16);
			break;
		}
		// Local 16 Beta
		case 0x52: {
			uint16_t ng_local_16_beta_1 = (ng_local_beta & 0xffff);
			ng_local_16_beta_1 = NGNumericOperation16(number_operation, ng_local_16_beta_1, value);
			ng_local_beta = (ng_local_beta & ~0xffff) | (((int32_t)ng_local_16_beta_1)) & 0xffff;
			break;
		}
		case 0x53: {
			uint16_t ng_local_16_beta_2 = (uint16_t)((ng_local_beta >> 16) & 0xffff);
			ng_local_16_beta_2 = NGNumericOperation16(number_operation, ng_local_16_beta_2, value);
			ng_local_beta = (ng_local_beta & 0xffff) | ((int32_t)ng_local_16_beta_2 << 16);
			break;
		}
		// Local 16 Delta
		case 0x54: {
			uint16_t ng_local_16_delta_1 = (ng_local_delta & 0xffff);
			ng_local_16_delta_1 = NGNumericOperation16(number_operation, ng_local_16_delta_1, value);
			ng_local_delta = (ng_local_delta & ~0xffff) | (((int32_t)ng_local_16_delta_1)) & 0xffff;
			break;
		}
		case 0x55: {
			uint16_t ng_local_16_delta_2 = (uint16_t)((ng_local_delta >> 16) & 0xffff);
			ng_local_16_delta_2 = NGNumericOperation16(number_operation, ng_local_16_delta_2, value);
			ng_local_delta = (ng_local_delta & 0xffff) | ((int32_t)ng_local_16_delta_2 << 16);
			break;
		}

		// Local 32 Alfa
		case 0x70: {
			ng_local_alfa = NGNumericOperation32(number_operation, ng_local_alfa, value);
			break;
		}
		// Local 32 Beta
		case 0x71: {
			ng_local_beta = NGNumericOperation32(number_operation, ng_local_beta, value);
			break;
		}
		// Local 32 Delta
		case 0x72: {
			ng_local_delta = NGNumericOperation32(number_operation, ng_local_delta, value);
			break;
		}
		// Local 32 Timer
		case 0x73: {
			ng_local_timer = NGNumericOperation32(number_operation, ng_local_timer, value);
			break;
		}
	}
}

int32_t NGNumericGetVariable(uint32_t variable) {
	switch (variable) {
		case 0xffffffff: {
			return ng_current_value;
		}
		case 0xffff: {
			return ng_current_value;
		}
		case 0xff: {
			return ng_current_value;
		}
		// TRNG has TWO numberings for the same variables. A trigger's <&>/<#>
		// field carries the compact NGLE id; a SCRIPT COMMAND's field carries
		// the engine's internal id. Its translator (0x1007dfd7) is the whole
		// difference between them and is exactly two entries long:
		//
		//     0xff -> 0x800   (Current Value)
		//     0x35 -> 0x200   (Last Input Number)
		//
		// everything else passing through unchanged. Both forms are accepted
		// here so a caller does not have to know which side it came from -
		// Customize=CUST_BAR's Extra field, which names the variable a custom
		// bar draws, is a script field and says 0x800.
		case 0x800: {
			return ng_current_value;
		}
		case 0x200: {
			return ng_last_input_number;
		}

		/* Globals */

		// Global Alfa Byte
		case 0x00: {
			uint8_t ng_global_alfa_1 = (ng_global_alfa & 0xff);
			return ng_global_alfa_1;
		}
		case 0x01: {
			uint8_t ng_global_alfa_2 = (ng_global_alfa >> 8) & 0xff;
			return ng_global_alfa_2;
		}
		case 0x02: {
			uint8_t ng_global_alfa_3 = (ng_global_alfa >> 16) & 0xff;
			return ng_global_alfa_3;
		}
		case 0x03: {
			uint8_t ng_global_alfa_4 = (ng_global_alfa >> 24) & 0xff;
			return ng_global_alfa_4;
		}
		// Global Beta Byte
		case 0x04: {
			uint8_t ng_global_beta_1 = (ng_global_beta & 0xff);
			return ng_global_beta_1;
		}
		case 0x05: {
			uint8_t ng_global_beta_2 = (ng_global_beta >> 8) & 0xff;
			return ng_global_beta_2;
		}
		case 0x06: {
			uint8_t ng_global_beta_3 = (ng_global_beta >> 16) & 0xff;
			return ng_global_beta_3;
		}
		case 0x07: {
			uint8_t ng_global_beta_4 = (ng_global_beta >> 24) & 0xff;
			return ng_global_beta_4;
		}
		// Global Delta Byte
		case 0x08: {
			uint8_t ng_global_delta_1 = (ng_global_delta & 0xff);
			return ng_global_delta_1;
		}
		case 0x09: {
			uint8_t ng_global_delta_2 = (ng_global_delta >> 8) & 0xff;
			return ng_global_delta_2;
		}
		case 0x0a: {
			uint8_t ng_global_delta_3 = (ng_global_delta >> 16) & 0xff;
			return ng_global_delta_3;
		}
		case 0x0b: {
			uint8_t ng_global_delta_4 = (ng_global_delta >> 24) & 0xff;
			return ng_global_delta_4;
		}
		// The 16-bit ("Short") variables are SIGNED - TRNG's own SDK declares
		// them as `short VetNumeriShort[8]` (StrBloccoNumVar, structures.h),
		// while the 8-bit ones are `BYTE` and stay unsigned. Returning a short
		// zero-extended made every "variable < 0" test unreachable: Kitten4's
		// harpy encounter copies a dead enemy's HP (-16384) into Local Short
		// Beta2 and gates its second wave on "== 0 OR < 0", which read as
		// 49152 and never fired - the door then never reopened (log 448).
		// Global 16 Alfa
		case 0x10: {
			int16_t ng_global_16_alfa_1 = (int16_t) (ng_global_alfa & 0xffff);
			return ng_global_16_alfa_1;
		}
		case 0x11: {
			// High 16-bit half: shift, don't mask (see NGNumericSetVariable).
			int16_t ng_global_16_alfa_2 = (int16_t) (uint16_t)((ng_global_alfa >> 16) & 0xffff);
			return ng_global_16_alfa_2;
		}
		// Global 16 Beta
		case 0x12: {
			int16_t ng_global_16_beta_1 = (int16_t) (ng_global_beta & 0xffff);
			return ng_global_16_beta_1;
		}
		case 0x13: {
			int16_t ng_global_16_beta_2 = (int16_t) (uint16_t)((ng_global_beta >> 16) & 0xffff);
			return ng_global_16_beta_2;
		}
		// Global 16 Delta
		case 0x14: {
			int16_t ng_global_16_delta_1 = (int16_t) (ng_global_delta & 0xffff);
			return ng_global_16_delta_1;
		}
		case 0x15: {
			int16_t ng_global_16_delta_2 = (int16_t) (uint16_t)((ng_global_delta >> 16) & 0xffff);
			return ng_global_16_delta_2;
		}

		// Global 32 Alfa
		case 0x30: {
			return ng_global_alfa;
		}
		// Global 32 Beta
		case 0x31: {
			return ng_global_beta;
		}
		// Global 32 Delta
		case 0x32: {
			return ng_global_delta;
		}
		// Global 32 Timer
		case 0x33: {
			return ng_global_timer;
		}
		// Global Last Input Number
		case 0x35: {
			return ng_last_input_number;
		}

		/* Locals */

		// Local Alfa Byte
		case 0x40: {
			uint8_t ng_local_alfa_1 = (ng_local_alfa & 0xff);
			return ng_local_alfa_1;
		}
		case 0x41: {
			uint8_t ng_local_alfa_2 = (ng_local_alfa >> 8) & 0xff;
			return ng_local_alfa_2;
		}
		case 0x42: {
			uint8_t ng_local_alfa_3 = (ng_local_alfa >> 16) & 0xff;
			return ng_local_alfa_3;
		}
		case 0x43: {
			uint8_t ng_local_alfa_4 = (ng_local_alfa >> 24) & 0xff;
			return ng_local_alfa_4;
		}
		// Local Beta Byte
		case 0x44: {
			uint8_t ng_local_beta_1 = (ng_local_beta & 0xff);
			return ng_local_beta_1;
		}
		case 0x45: {
			uint8_t ng_local_beta_2 = (ng_local_beta >> 8) & 0xff;
			return ng_local_beta_2;
		}
		case 0x46: {
			uint8_t ng_local_beta_3 = (ng_local_beta >> 16) & 0xff;
			return ng_local_beta_3;
		}
		case 0x47: {
			uint8_t ng_local_beta_4 = (ng_local_beta >> 24) & 0xff;
			return ng_local_beta_4;
		}
		// Local Delta Byte
		case 0x48: {
			uint8_t ng_local_delta_1 = (ng_local_delta & 0xff);
			return ng_local_delta_1;
		}
		case 0x49: {
			uint8_t ng_local_delta_2 = (ng_local_delta >> 8) & 0xff;
			return ng_local_delta_2;
		}
		case 0x4a: {
			uint8_t ng_local_delta_3 = (ng_local_delta >> 16) & 0xff;
			return ng_local_delta_3;
		}
		case 0x4b: {
			uint8_t ng_local_delta_4 = (ng_local_delta >> 24) & 0xff;
			return ng_local_delta_4;
		}
		// Local 16 Alfa
		case 0x50: {
			int16_t ng_local_16_alfa_1 = (int16_t) (ng_local_alfa & 0xffff);
			return ng_local_16_alfa_1;
		}
		case 0x51: {
			int16_t ng_local_16_alfa_2 = (int16_t) (uint16_t)((ng_local_alfa >> 16) & 0xffff);
			return ng_local_16_alfa_2;
		}
		// Local 16 Beta
		case 0x52: {
			int16_t ng_local_16_beta_1 = (int16_t) (ng_local_beta & 0xffff);
			return ng_local_16_beta_1;
		}
		case 0x53: {
			int16_t ng_local_16_beta_2 = (int16_t) (uint16_t)((ng_local_beta >> 16) & 0xffff);
			return ng_local_16_beta_2;
		}
		// Local 16 Delta
		case 0x54: {
			int16_t ng_local_16_delta_1 = (int16_t) (ng_local_delta & 0xffff);
			return ng_local_16_delta_1;
		}
		case 0x55: {
			int16_t ng_local_16_delta_2 = (int16_t) (uint16_t)((ng_local_delta >> 16) & 0xffff);
			return ng_local_16_delta_2;
		}

		// Local 32 Alfa
		case 0x70: {
			return ng_local_alfa;
		}
		// Local 32 Beta
		case 0x71: {
			return ng_local_beta;
		}
		// Local 32 Delta
		case 0x72: {
			return ng_local_delta;
		}
		// Local 32 Timer
		case 0x73: {
			return ng_local_timer;
		}
		default: {
			NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGNumericGetVariable: variable type %u unimplemented!", variable);
			return 0;
		}
	}
}

// Which ids NGNumericGetVariable above can actually produce a number for.
//
// Deliberately kept immediately below that function so the two are read
// together: this engine has been bitten before by a "what we support" list
// living in a different file from the thing that does the work, and drifting.
// If a case is added above, add its id here.
//
// Used by NGSubstituteVariablePlaceholders: an id NOT in this set is left in
// the text as its literal "#XXXX" token rather than printed as 0, because a
// visible placeholder is better than a plausible wrong number.
bool NGNumericVariableIsPrintable(uint32_t variable) {
	switch (variable) {
		case 0xff: case 0xffff: case 0xffffffff:            // Current Value
		case 0x00: case 0x01: case 0x02: case 0x03:         // Global Byte Alfa1-4
		case 0x04: case 0x05: case 0x06: case 0x07:         // Global Byte Beta1-4
		case 0x08: case 0x09: case 0x0a: case 0x0b:         // Global Byte Delta1-4
		case 0x10: case 0x11: case 0x12: case 0x13:         // Global Short Alfa1-2 / Beta1-2
		case 0x14: case 0x15:                               // Global Short Delta1-2
		case 0x30: case 0x31: case 0x32: case 0x33:         // Global Long Alfa/Beta/Delta/Timer
		case 0x35:
		case 0x40: case 0x41: case 0x42: case 0x43:         // Local Byte Alfa1-4
		case 0x44: case 0x45: case 0x46: case 0x47:         // Local Byte Beta1-4
		case 0x48: case 0x49: case 0x4a: case 0x4b:         // Local Byte Delta1-4
		case 0x50: case 0x51: case 0x52: case 0x53:         // Local Short Alfa1-2 / Beta1-2
		case 0x54: case 0x55:                               // Local Short Delta1-2
		case 0x70: case 0x71: case 0x72: case 0x73:         // Local Long Alfa/Beta/Delta/Timer
			return true;
		default:
			return false;
	}
}

// TRNG's TEXT variables (log 1186): Text1-Text4 (80 bytes each), the Last
// Input Text (80) and the Big Text (320, see BIG_TEXT_ROOM_SIZE). Read from
// Tomb_NextGeneration.dll 1.3.0.7 beside Paolone's 1.3.1.0 source, which agree:
//   reader  LeggiVariabileTesto 0x10021686: 0x400 or 0x36 -> Last Input Text,
//           0x1000 or 0x37 -> Big Text, anything else -> Text[code & 0xF];
//   ConvertiCodText 0x1009b9ec: 0x36 -> 0x400, 0x37 -> 0x1000, else as is;
//   writer  ScriveVariabileTesto 0x1009ba28: strcpy, no length check.
// The trigger lists (NG_Center's #VAR_TEXT#) give Text1-4 as 0x20-0x23 and the
// two specials as 0x36 / 0x37. TRNG masks with 0xF without a bound, so an index
// of 4..15 reads and writes the bytes after Text4 (store variables, the last
// input text, ...); the port reports such a code and gives no buffer.
int8_t *NGTextVariable(uint16_t code, size_t *capacity) {
	int8_t *buffer = NULL;
	size_t size = 0;
	if (code == 0x400 || code == 0x36) {
		buffer = ng_last_text_input;
		size = sizeof(ng_last_text_input);
	} else if (code == 0x1000 || code == 0x37) {
		buffer = ng_text_big;
		size = sizeof(ng_text_big);
	} else {
		switch (code & 0xF) {
			case 0: buffer = ng_string1; size = sizeof(ng_string1); break;
			case 1: buffer = ng_string2; size = sizeof(ng_string2); break;
			case 2: buffer = ng_string3; size = sizeof(ng_string3); break;
			case 3: buffer = ng_string4; size = sizeof(ng_string4); break;
			default:
				NGLog(NG_LOG_TYPE_ERROR, "Text variable code %#x names Text%u, which TRNG does not have (it would use the bytes after Text4); ignored",
				      (uint32_t)code, (uint32_t)(code & 0xF) + 1);
				break;
		}
	}
	if (capacity)
		*capacity = size;
	return buffer;
}

uint16_t NGConvertTextVariableCode(uint16_t code) {
	if (code == 0x36)
		return 0x400;
	if (code == 0x37)
		return 0x1000;
	return code;
}

// Copies `text` into the text variable `code` (already converted). TRNG's
// strcpy has no bound: a text longer than the variable runs on into the next
// one (Text1 into Text2 ...). The port cuts it at the variable's end instead.
void NGWriteTextVariable(uint16_t code, const char *text) {
	size_t capacity = 0;
	int8_t *destination = NGTextVariable(code, &capacity);
	if (!destination || !text || capacity == 0)
		return;
	if (strlen(text) >= capacity)
		NGLog(NG_LOG_TYPE_ERROR, "Text variable %#x: a text of %u characters cut to %u (TRNG would run on into the next variable)",
		      (uint32_t)code, (uint32_t)strlen(text), (uint32_t)capacity - 1);
	memmove(destination, text, strnlen(text, capacity - 1));
	destination[strnlen(text, capacity - 1)] = 0;
}

// strcat onto the Big Text, cut at its room (TRNG's strcat has no bound and
// past 399 characters overwrites the local variables).
void NGAppendToBigText(const char *text) {
	if (!text)
		return;
	const size_t room = sizeof(ng_text_big);
	size_t used = strnlen((const char *)ng_text_big, room - 1);
	size_t add = strlen(text);
	if (used + add > room - 1) {
		NGLog(NG_LOG_TYPE_ERROR, "Big Text: %u + %u characters cut to %u (TRNG would overwrite the local variables)",
		      (uint32_t)used, (uint32_t)add, (uint32_t)(room - 1));
		add = room - 1 - used;
	}
	memcpy(ng_text_big + used, text, add);
	ng_text_big[used + add] = 0;
}

// TRNG's FormattaTimer (1.3.0.7 0x10046f2a, the same in the 1.3.1.0 source): a
// timer variable counted in frames as "MM:SS:d". The tenth is the first digit
// after the point of "%0.1f" of the seconds-and-frames divided by 30.0 (the
// DLL keeps the x87 quotient and prints it as a double; a float copy it also
// stores is never read), while the seconds are truncated - so 29 frames print
// "00:00:0" ("0.966" rounds to "1.0"), as on Windows.
const char *NGFormatTimer(int32_t frames) {
	static char buffer[80];
	const int32_t minutes = frames / (30 * 60);
	int32_t seconds = frames % (30 * 60);
	char tenths_text[60];
	snprintf(tenths_text, sizeof(tenths_text), "%0.1f", (double)seconds / 30.0);
	seconds /= 30;
	char digit[2] = { 0, 0 };
	for (const char *c = tenths_text; *c; c++) {
		if (*c == '.' || *c == ',') {
			digit[0] = c[1];
			break;
		}
	}
	snprintf(buffer, sizeof(buffer), "%02d:%02d:%s", minutes, seconds, digit);
	return buffer;
}

// TRNG "VARIABLE PLACE FOLDERS" (script manual p.94): inside a printed string,
// a '#' followed by FOUR HEX digits is replaced with the value of a TRNG
// numeric variable, using the same numbering NGNumericGetVariable takes -
// #0002 is Global Byte Alfa3, #0072 is Local Long Delta, and so on.
//
// Substitution happens at DRAW time, not when the string is queued, so a
// counter left on screen updates as its variable changes. That is what the
// feature is for: Kitten Adventure's HUD prints "#0002 / 125" and expects the
// live paw-coin count.
//
// The manual also lists TEXT placeholders (#0020-#0023 Text1-4, #0400 Last
// Input Text, #1000 Big Text). Those name string variables, not numbers.
//
// The order of the tests is TRNG's (ReplaceVarPlaceFolders, 1.3.0.7
// 0x10020c80..0x10020e43, the same in the 1.3.1.0 source; log 1186): #0200
// (Last Input Number), #0400 and #1000 first; then a TEXT variable is any id
// without the store bit 0x100 whose bits 0x30 are 0x20 - Text[id & 0xF], so
// #0060-#0063 name Text1-4 too; then a number, where the two timers #0033 and
// #0073 print as "MM:SS:d" (NGFormatTimer). #0800 is Current Value (the
// manual's list; TRNG's reader tests the 0x200 and 0x800 bits first). A text
// id past Text4, which TRNG would read from the bytes after Text4, is left
// literal and reported once.
// Store variables (#0100-#01FF: TRNG's reader takes the 0x100 bit first) print
// through NGStoreVariableGet; one without width bits, or past the 64-byte
// block (TRNG reads garbage), is left literal.
//
// Not followed: TRNG takes the four characters after '#' through sscanf("%X"),
// so fewer than four hex digits (or a leading blank or sign) still make a
// placeholder and four characters are always skipped. The port wants exactly
// four hex digits. No installed string has such a '#' outside its diaries,
// which TRNG does not pass through this routine (log 1186, open list).
//
// Returns `text` itself when there is nothing to do, so the common path costs
// one strchr and no copying.
const char *NGSubstituteVariablePlaceholders(const char *text) {
	if (!text || !strchr(text, '#'))
		return text;

	static char buffers[NG_PLACEHOLDER_BUFFER_COUNT][NG_PLACEHOLDER_BUFFER_SIZE];
	static int32_t next_buffer = 0;
	char *out = buffers[next_buffer];
	next_buffer = (next_buffer + 1) % NG_PLACEHOLDER_BUFFER_COUNT;

	size_t w = 0;
	for (const char *p = text; *p && w + 1 < NG_PLACEHOLDER_BUFFER_SIZE; ) {
		if (p[0] != '#') {
			out[w++] = *p++;
			continue;
		}

		// Exactly four hex digits, or it is not a placeholder at all - a bare
		// '#' in prose must survive untouched.
		uint32_t id = 0;
		int32_t digits = 0;
		for (; digits < 4; digits++) {
			char c = p[1 + digits];
			int32_t v;
			if (c >= '0' && c <= '9') v = c - '0';
			else if (c >= 'a' && c <= 'f') v = c - 'a' + 10;
			else if (c >= 'A' && c <= 'F') v = c - 'A' + 10;
			else break;
			id = (id << 4) | (uint32_t)v;
		}

		// TEXT placeholders. #0020-#0023 name TRNG's four text variables
		// (Text1-Text4), which flipeffect 239 fills from an NG string. Unlike
		// the numeric ids these substitute a STRING, so they are handled ahead
		// of NGNumericVariableIsPrintable rather than through it.
		//
		// This is how a level gives a custom bar a name that changes: MatM's
		// boss bar is FBAR_SHOW_BAR_NAME on BAR_CUSTOM1, whose name string
		// (NG string 301) is the single token "#0020", and the level copies
		// "The Being from another world" into Text1 while that boss is the one
		// Lara is aiming at.
		if (digits == 4) {
			const char *value = NULL;
			char number[16];
			if (id == 0x200) {
				snprintf(number, sizeof(number), "%d", (int32_t)ng_last_input_number);
				value = number;
			} else if (id == 0x400) {
				value = (const char *)ng_last_text_input;
			} else if (id == 0x1000) {
				value = (const char *)ng_text_big;
			} else if (id == 0x800) {
				snprintf(number, sizeof(number), "%d", (int32_t)ng_current_value);
				value = number;
			} else if ((id & 0x100) == 0 && (id & 0x30) == 0x20 && (id & 0xF) <= 3) {
				value = (const char *)NGTextVariable((uint16_t)id, NULL);
			} else if (id >= 0x100 && id <= 0x1ff && (id & 0xc0) != 0 &&
			           (id & 0x3f) * ((id & 0xc0) == 0x40 ? 1 : (id & 0xc0) == 0x80 ? 2 : 4) < sizeof(ng_store_variables)) {
				// A store variable (TRNG's reader takes the 0x100 bit first: 0x10021228),
				// with the width bits and inside the 64-byte block - checked here so a
				// bad one is left literal and reported once, not logged every frame.
				snprintf(number, sizeof(number), "%d", NGStoreVariableGet(id));
				value = number;
			}
			if (value) {
				for (const char *n = value; *n && w + 1 < NG_PLACEHOLDER_BUFFER_SIZE; n++)
					out[w++] = *n;
				p += 5;   // '#' plus four digits
				continue;
			}
		}

		// #00FF, #0035 and #FFFF are the TRIGGER numbering's Current Value / Last
		// Input Number; a placeholder is read without that translation (TRNG's
		// reader gets the id as written, 0x10020df4), where they select no such
		// variable - the manual's are #0800 and #0200, handled above (log 1186).
		const bool trigger_alias = id == 0xff || id == 0x35 || id == 0xffff;
		if (digits != 4 || trigger_alias || !NGNumericVariableIsPrintable(id)) {
			if (digits == 4) {
				static bool reported[0x2000] = {};
				if (id < 0x2000 && !reported[id]) {
					reported[id] = true;
					NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
					      "Variable placeholder #%04X has no value this engine can print - left as literal text", id);
				}
			}
			out[w++] = *p++;   // copy the '#' and carry on
			continue;
		}

		char number[16];
		const char *printed = number;
		if (id == 0x33 || id == 0x73)
			printed = NGFormatTimer(NGNumericGetVariable(id));   // the two timers, as TRNG prints them
		else
			snprintf(number, sizeof(number), "%d", NGNumericGetVariable(id));
		for (const char *n = printed; *n && w + 1 < NG_PLACEHOLDER_BUFFER_SIZE; n++)
			out[w++] = *n;
		p += 5;   // '#' plus four digits
	}

	out[w] = 0;
	return out;
}

// TRNG "memory zone" field tables, decoded from Tomb_NextGeneration.dll rather
// than guessed. The reader at 0x10020945 picks a zone base by a bit in the
// argument's high byte and indexes it with the low byte; each entry is a 9-byte
// record of {u32 offset, u8 type, u32 name-pointer}, and the name pointer is a
// plain C string, so the DLL names its own fields. Zone 0x400 (table
// 0x1014cde0) is the Selected Item and matches tomb4's ITEM_INFO layout exactly;
// zone 0x2000 (table 0x1014d368) is the Inventory and matches INVOBJ.
//
// Indexed by FIELD INDEX, not by raw offset: the offsets are the original exe's
// and only agree with ours because these two structs happen to be laid out
// identically. Going through the index keeps that a coincidence we rely on
// deliberately rather than silently.
// An object a script can name by its number: one of the level, one made during play that stands in a room, or the model of
// Lara's big weapon, which has no room (savegame field 0x0D). Only the level's own until log 1253.
bool NGItemIndexInUse(int32_t index) {
	if (index < 0 || index >= ITEM_COUNT)
		return false;
	return index < level_items || index == lara.weapon_item || RoomHoldingItem((int16_t)index) >= 0;
}

int32_t NGGetSelectedItemMemory(uint32_t field) {
	if (!NGItemIndexInUse(ng_selected_item_index)) {
		NGLog(NG_LOG_TYPE_ERROR, "NGGetSelectedItemMemory: selected item %d is out of range", ng_selected_item_index);
		return 0;
	}

	ITEM_INFO *item = &items[ng_selected_item_index];

	// Field names are the DLL's own. Mapped BY INDEX to our named fields, never
	// by the original's byte offsets: this build is 64-bit, so `void *data`
	// alone already shifts everything after it, and an offset-based read would
	// be quietly wrong from ITEM_INFO+0x3c on.
	switch (field) {
		case 0:  return item->floor;                    // Height Floor below the item
		case 1:  return (int32_t)item->touch_bits;      // Contact Flags
		case 2:  return (int32_t)item->mesh_bits;       // Visible Mesh Flags
		case 3:  return item->object_number;            // Slot Id
		case 4:  return item->current_anim_state;       // State Id Now
		case 5:  return item->goal_anim_state;          // State Id Next
		case 6:  return item->required_anim_state;      // State ID (at AI objects)
		case 7:  return item->anim_number;              // Animation Now
		case 8:  return item->frame_number;             // Frame Now (absolute)
		case 9:  return item->room_number;              // Room
		case 10: return item->speed;                    // Speed in horizontal movements
		case 11: return item->fallspeed;                // Speed vertical movements
		case 12: return item->hit_points;               // HP
		case 13: return item->timer;                    // Object timer
		case 14: return item->flags;                    // Object buttons
		case 15: return (item->flags >> 8) & 0xff;      // Object status - the HIGH BYTE of flags (table offset 0x29 against flags at 0x28)
		case 16: return item->shade;                    // "Unknown (granade)"
		case 17: return item->trigger_flags;            // OCB Code
		case 18: return item->carried_item & 0xff;      // "Sprite1 Id" - low byte of carried_item
		case 19: return (item->carried_item >> 8) & 0xff; // "Sprite2 Id" - high byte
		case 20: return item->after_death;              // Transparence level - the same field draw.cpp uses as a fade override
		case 21: return item->item_flags[0];            // Custom_A
		case 22: return item->item_flags[1];            // Custom_B
		case 23: return item->item_flags[2];            // Custom_C
		case 24: return item->item_flags[3];            // Custom_D
		case 25: return item->pos.x_pos;                // Position X
		case 26: return item->pos.y_pos;                // Position Y
		case 27: return item->pos.z_pos;                // Position Z
		case 28: return item->pos.x_rot;                // Facing Vertical
		case 29: return item->pos.y_rot;                // Facing Horizontal
		case 30: return item->pos.z_rot;                // Facing Rotation
		// 31..38: the head of the exe's ITEM_LIGHT (0x52..0x6e), eight whole numbers this engine keeps in the same order (log 1310).
		case 31: return item->il.r;                     // Light on object. Red ambience
		case 32: return item->il.g;                     // Green
		case 33: return item->il.b;                     // Blue
		case 34: return item->il.ambient;               // RedGreenBlue ambience: the room's, 0x00RRGGBB
		case 35: return item->il.rs;                    // Red ambience difference: what one step of a change adds
		case 36: return item->il.gs;
		case 37: return item->il.bs;
		case 38: return item->il.fcnt;                  // Ambience changing degrees: the steps left, -1 = take the room's at once
		case 39: return (int32_t)NGItemFlagsWord(item); // Flags of Item (exe offset 0x15ea, the bitfield word)
		default:
			NGLog(NG_LOG_TYPE_ERROR, "NGGetSelectedItemMemory: item-memory field %u is past TRNG's 40-field table", field);
			return 0;
	}
}

// Field 39 of the item zone, "Flags of Item", is the 32-bit word at exe offset
// 0x15ea: the item's bitfields, in the order tomb4 declares them (active bit 0,
// status bits 1-2, gravity 3, hit 4, collidable 5, looked_at 6, dynamic_light 7,
// poisoned 8, ai_bits 9-13, really_active 14). This build keeps that order in
// ITEM_INFO, but a bitfield's storage is the compiler's business, so the word is
// packed and unpacked by hand rather than aliased - the layout the DLL documents
// is the contract, not whatever the struct happens to look like in memory.
//
// It is the field TRBiohazard writes: "clear bit 11" on a patrolling SAS (level
// 7, TriggerGroup 67 via Organizer 15) is ai_bits & ~PATROL1, i.e. "stop
// patrolling and engage" once Lara enters the zone.
uint32_t NGItemFlagsWord(const ITEM_INFO *item) {
	return (item->active ? 0x01u : 0)
	     | ((uint32_t)item->status << 1)
	     | (item->gravity_status ? 0x08u : 0)
	     | (item->hit_status ? 0x10u : 0)
	     | (item->collidable ? 0x20u : 0)
	     | (item->looked_at ? 0x40u : 0)
	     | (item->dynamic_light ? 0x80u : 0)
	     | (item->poisoned ? 0x100u : 0)
	     | ((uint32_t)item->ai_bits << 9)
	     | (item->really_active ? 0x4000u : 0);
}

void NGSetItemFlagsWord(ITEM_INFO *item, uint32_t word) {
	item->active = (word >> 0) & 1;
	item->status = (word >> 1) & 3;
	item->gravity_status = (word >> 3) & 1;
	item->hit_status = (word >> 4) & 1;
	item->collidable = (word >> 5) & 1;
	item->looked_at = (word >> 6) & 1;
	item->dynamic_light = (word >> 7) & 1;
	item->poisoned = (word >> 8) & 1;
	item->ai_bits = (word >> 9) & 0x1f;
	item->really_active = (word >> 14) & 1;
}

// The WRITE half of the item zone (flipeffects 255/257/258/259/260/261/275).
// TRNG's writer (0x1009baa4) stores exactly the field's declared width - a byte
// for type 'B', a word for 'S', a dword for 'L' - which the casts below repeat,
// so a value too wide for its field truncates the way it does on the original.
// Field 15 ("Object status") is the HIGH byte of `flags`; 18/19 the two bytes
// of carried_item. Same index-not-offset rule as the getter.
void NGSetSelectedItemMemory(uint32_t field, int32_t value) {
	if (!NGItemIndexInUse(ng_selected_item_index)) {
		NGLog(NG_LOG_TYPE_ERROR, "NGSetSelectedItemMemory: selected item %d is out of range", ng_selected_item_index);
		return;
	}

	ITEM_INFO *item = &items[ng_selected_item_index];

	switch (field) {
		case 0:  item->floor = value; break;
		case 1:  item->touch_bits = (uint32_t)value; break;
		case 2:  item->mesh_bits = (uint32_t)value; break;
		case 3:  item->object_number = (int16_t)value; break;
		case 4:  item->current_anim_state = (int16_t)value; break;
		case 5:  item->goal_anim_state = (int16_t)value; break;
		case 6:  item->required_anim_state = (int16_t)value; break;
		case 7:  item->anim_number = (int16_t)value; break;
		case 8:  item->frame_number = (int16_t)value; break;
		case 9:  item->room_number = (int16_t)value; break;   // a raw write, as on the original: no ItemNewRoom
		case 10: item->speed = (int16_t)value; break;
		case 11: item->fallspeed = (int16_t)value; break;
		case 12: item->hit_points = (int16_t)value; break;
		case 13: item->timer = (int16_t)value; break;
		case 14: item->flags = (int16_t)value; break;
		case 15: item->flags = (int16_t)((item->flags & 0x00ff) | ((value & 0xff) << 8)); break;
		case 16: item->shade = (int16_t)value; break;
		case 17: item->trigger_flags = (int16_t)value; break;
		case 18: item->carried_item = (int16_t)((item->carried_item & 0xff00) | (value & 0xff)); break;
		case 19: item->carried_item = (int16_t)((item->carried_item & 0x00ff) | ((value & 0xff) << 8)); break;
		case 20: item->after_death = (int16_t)value; break;
		case 21: item->item_flags[0] = (int16_t)value; break;
		case 22: item->item_flags[1] = (int16_t)value; break;
		case 23: item->item_flags[2] = (int16_t)value; break;
		case 24: item->item_flags[3] = (int16_t)value; break;
		case 25: item->pos.x_pos = value; break;
		case 26: item->pos.y_pos = value; break;
		case 27: item->pos.z_pos = value; break;
		case 28: item->pos.x_rot = (int16_t)value; break;
		case 29: item->pos.y_rot = (int16_t)value; break;
		case 30: item->pos.z_rot = (int16_t)value; break;
		case 31: item->il.r = value; break;
		case 32: item->il.g = value; break;
		case 33: item->il.b = value; break;
		case 34: item->il.ambient = value; break;
		case 35: item->il.rs = value; break;
		case 36: item->il.gs = value; break;
		case 37: item->il.bs = value; break;
		case 38: item->il.fcnt = value; break;
		case 39: NGSetItemFlagsWord(item, (uint32_t)value); break;
		default:
			NGLog(NG_LOG_TYPE_ERROR, "NGSetSelectedItemMemory: item-memory field %u is past TRNG's 40-field table", field);
			break;
	}

	if (T4P_GETENV("T4P_DEBUG_NG_MEMORY")) {
		fprintf(stderr, "NG_MEMORY: selected item %d field %u <- %d (reads back %d)\n",
		        ng_selected_item_index, field, value, NGGetSelectedItemMemory(field));
		fflush(stderr);
	}
}

// See the NG_ITEM_HANDLE_ comment in trng_arithmetic.h for why these exist.
int32_t NGItemHandleFromIndex(int32_t item_index) {
	if (item_index < 0 || item_index >= ITEM_COUNT) {
		return 0;
	}
	return NG_ITEM_HANDLE_BASE + item_index * NG_ITEM_HANDLE_STRIDE;
}

int32_t NGItemIndexFromHandle(int32_t handle) {
	if (handle < NG_ITEM_HANDLE_BASE) {
		return 0;
	}
	int32_t offset = handle - NG_ITEM_HANDLE_BASE;
	if (offset % NG_ITEM_HANDLE_STRIDE) {
		return 0;
	}
	int32_t index = offset / NG_ITEM_HANDLE_STRIDE;
	if (index >= ITEM_COUNT) {
		return 0;
	}
	return index;
}

// TRNG memory zone 0x800, the "Selected Slot": the OBJECT_INFO of the slot named
// by flipeffect 292 or savegame field 0x54. Field table decoded from
// Tomb_NextGeneration.dll 1.3.0.7 (base 0x1014cd28, the same 9-byte {offset,
// type, name-pointer} records as the item zone; Paolone's VetSlotMemory agrees),
// so the names in the comments are the DLL's own. The offsets are the exe's
// OBJECT_INFO (the SDK's StrSlot): this build's struct is longer (64-bit
// pointers, and upstream's own `aggression` after `radius`), so every field is
// mapped BY NAME, never by offset.
//
// The procedure-pointer fields (2-7 and 15) are addresses in the original
// 32-bit exe. A level can only sensibly compare or copy them, never call them,
// and this build's function pointers are 64-bit anyway - so they are reported
// rather than truncated into something that would compare unequal for the
// wrong reason. Before log 1187 fields 13, 14, 16 and 17 were reported too;
// they are plain values (bite_offset, the flags word, the shatterable-mesh bits
// and the unused 0x3C word).
//
// Field 14 is the exe's bit-field word at 0x32, LSB first as MSVC lays it out
// (the SDK's FSLOT_ constants agree: 0x0001 present, 0x0008 save position,
// 0x1000 undead, 0x2000 save mesh). It is built and split here bit by bit, so
// the compiler's own bit-field layout never reaches a value a script sees.
// Bits 14 and 15 have no field in this build: they read 0 and a write drops them.
static uint16_t NGSlotFlagsWord(const OBJECT_INFO *obj) {
	return (uint16_t)(obj->loaded
	                  | (obj->intelligent << 1)
	                  | (obj->non_lot << 2)
	                  | (obj->save_position << 3)
	                  | (obj->save_hitpoints << 4)
	                  | (obj->save_flags << 5)
	                  | (obj->save_anim << 6)
	                  | (obj->semi_transparent << 7)
	                  | (obj->water_creature << 8)
	                  | (obj->using_drawanimating_item << 9)
	                  | (obj->HitEffect << 10)
	                  | (obj->undead << 12)
	                  | (obj->save_mesh << 13));
}

static void NGSetSlotFlagsWord(OBJECT_INFO *obj, uint16_t word) {
	obj->loaded = word & 1;
	obj->intelligent = (word >> 1) & 1;
	obj->non_lot = (word >> 2) & 1;
	obj->save_position = (word >> 3) & 1;
	obj->save_hitpoints = (word >> 4) & 1;
	obj->save_flags = (word >> 5) & 1;
	obj->save_anim = (word >> 6) & 1;
	obj->semi_transparent = (word >> 7) & 1;
	obj->water_creature = (word >> 8) & 1;
	obj->using_drawanimating_item = (word >> 9) & 1;
	obj->HitEffect = (word >> 10) & 3;
	obj->undead = (word >> 12) & 1;
	obj->save_mesh = (word >> 13) & 1;
}

// The DLL's table has 19 fields (0-18); a field past it reads the table's
// terminator (or beyond) on Windows - here an error line and nothing done.
#define NG_SLOT_MEMORY_FIELDS 19

int32_t NGGetSelectedSlotMemory(uint32_t field) {
	if (ng_selected_slot_index < 0 || ng_selected_slot_index >= NUMBER_OBJECTS) {
		NGLog(NG_LOG_TYPE_ERROR, "NGGetSelectedSlotMemory: selected slot %d is out of range", ng_selected_slot_index);
		return 0;
	}

	OBJECT_INFO *obj = &objects[ng_selected_slot_index];

	switch (field) {
		case 0:  return obj->nmeshes;                   // Number of Meshes
		case 1:  return obj->mesh_index;                // First Mesh Index
		case 8:  return obj->object_mip;                // Distance to enable the MIP version
		case 9:  return obj->hit_points;                // HP. Max Vitality at start
		case 10: return obj->pivot_length;              // Distance to detect Lara
		case 11: return obj->radius;                    // "Unknown3 (copied into Custom_B of the item)"
		case 12: return obj->shadow_size;               // FootStep (shadow below Lara or enemies)
		case 13: return (int16_t)obj->bite_offset;      // "Test Attack Lara" - the exe's bite_offset at 0x30; 'S', so signed
		case 14: return (int16_t)NGSlotFlagsWord(obj);  // Flags. Main flags
		case 16: return (int32_t)obj->explodable_meshbits; // Shatterable meshes
		case 17: return (int32_t)obj->pad;              // Unknown4 (0x3C)
		case 18: return obj->anim_index;                // First Animation Index
		case 2: case 3: case 4: case 5: case 6: case 7: case 15:
			NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
			      "NGGetSelectedSlotMemory: slot-memory field %u is a procedure address of the original 32-bit exe - not readable here", field);
			return 0;
		default:
			NGLog(NG_LOG_TYPE_ERROR,
			      "NGGetSelectedSlotMemory: slot-memory field %u is past TRNG's %d-field table", field, NG_SLOT_MEMORY_FIELDS);
			return 0;
	}
}

// Flipeffect 294 (log 1187): the writing side, field for field. TRNG writes the
// value truncated to the field's size ('S' a short, 'L' a long) with no check of
// the value - so does this, as NGSetSelectedItemMemory does for the item zone:
// a nonsense mesh or animation index here is a nonsense one on Windows too.
// A change lives in the level's slot table, which a level load rebuilds: it is
// gone after a load or a level change, on Windows as here.
void NGSetSelectedSlotMemory(uint32_t field, int32_t value) {
	if (ng_selected_slot_index < 0 || ng_selected_slot_index >= NUMBER_OBJECTS) {
		NGLog(NG_LOG_TYPE_ERROR, "NGSetSelectedSlotMemory: selected slot %d is out of range", ng_selected_slot_index);
		return;
	}

	OBJECT_INFO *obj = &objects[ng_selected_slot_index];

	switch (field) {
		case 0:  obj->nmeshes = (int16_t)value; break;
		case 1:  obj->mesh_index = (int16_t)value; break;
		case 8:  obj->object_mip = (int16_t)value; break;
		case 9:  obj->hit_points = (int16_t)value; break;
		case 10: obj->pivot_length = (int16_t)value; break;
		case 11: obj->radius = (int16_t)value; break;
		case 12: obj->shadow_size = (int16_t)value; break;
		case 13: obj->bite_offset = (uint16_t)value; break;
		case 14: NGSetSlotFlagsWord(obj, (uint16_t)value); break;
		case 16: obj->explodable_meshbits = (uint32_t)value; break;
		case 17: obj->pad = (uint32_t)value; break;
		case 18: obj->anim_index = (int16_t)value; break;
		case 2: case 3: case 4: case 5: case 6: case 7: case 15:
			NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
			      "NGSetSelectedSlotMemory: slot-memory field %u is a procedure address of the original 32-bit exe - not writable here", field);
			return;
		default:
			NGLog(NG_LOG_TYPE_ERROR,
			      "NGSetSelectedSlotMemory: slot-memory field %u is past TRNG's %d-field table", field, NG_SLOT_MEMORY_FIELDS);
			return;
	}

	if (T4P_GETENV("T4P_DEBUG_NG_MEMORY")) {
		fprintf(stderr, "NG_MEMORY: selected slot %d field %u <- %d (reads back %d)\n",
		        ng_selected_slot_index, field, value, NGGetSelectedSlotMemory(field));
		fflush(stderr);
	}
}

// TRNG memory zone 0x1000, the "Selected Animation" (log 1187): one record of
// anims[], picked by flipeffect 307 or savegame field 0x55. Table decoded from
// Tomb_NextGeneration.dll 1.3.0.7 (base 0x1014cf58; Paolone's VetMemoryAnimation
// agrees): {exe offset, size}, 19 fields, offsets 4..0x26 of the exe's 40-byte
// record (offset 0, the frame pointer, is not in it). The loader (file.cpp)
// copies those 36 bytes of each record from the level file unchanged, after this
// build's 8-byte pointer, so here the offset is taken from `interpolation`
// (exe offset 4) - exactly the bytes the DLL reads. 'S' fields read signed,
// 'B' fields unsigned, as the DLL's reader does. Some 'S' fields are halves of
// a 16.16 speed: field 3 / 4 are the low / high word of `velocity`, 5 / 6 of
// `acceleration`, 7 / 8 of `Xvelocity`, 9 / 10 of `Xacceleration`.
static const struct {
	uint8_t offset;
	char size;
} ng_animation_memory_fields[] = {
	{0x04, 'B'}, // 0 Frame Rate
	{0x05, 'B'}, // 1 Frame Size
	{0x06, 'S'}, // 2 State Id
	{0x08, 'S'}, // 3 Unknown1 (velocity, low word)
	{0x0A, 'S'}, // 4 Speed (velocity, high word)
	{0x0C, 'S'}, // 5 Low Accelleration
	{0x0E, 'S'}, // 6 High Accelleration
	{0x10, 'S'}, // 7 Unknown2 (Xvelocity, low word)
	{0x12, 'S'}, // 8 Next Speed (Xvelocity, high word - the sideways speed)
	{0x14, 'S'}, // 9 Next Low Acceleration
	{0x16, 'S'}, // 10 Next High Acceleration
	{0x18, 'S'}, // 11 First absolute Frame index
	{0x1A, 'S'}, // 12 Last absolute Frame index
	{0x1C, 'S'}, // 13 Next Animation index
	{0x1E, 'S'}, // 14 Next Frame index
	{0x20, 'S'}, // 15 Number of State Changes
	{0x22, 'S'}, // 16 Absolute Index of first State Change
	{0x24, 'S'}, // 17 Number of Animation Commands
	{0x26, 'S'}, // 18 Absolute Index of first AnimCommand
};
#define NG_ANIMATION_MEMORY_FIELDS (int32_t)(sizeof(ng_animation_memory_fields) / sizeof(ng_animation_memory_fields[0]))

// The exe's record from offset 4 on, as this build lays it out.
static_assert(offsetof(ANIM_STRUCT, current_anim_state) - offsetof(ANIM_STRUCT, interpolation) == 0x06 - 0x04, "ANIM_STRUCT layout");
static_assert(offsetof(ANIM_STRUCT, velocity) - offsetof(ANIM_STRUCT, interpolation) == 0x08 - 0x04, "ANIM_STRUCT layout");
static_assert(offsetof(ANIM_STRUCT, Xacceleration) - offsetof(ANIM_STRUCT, interpolation) == 0x14 - 0x04, "ANIM_STRUCT layout");
static_assert(offsetof(ANIM_STRUCT, command_index) - offsetof(ANIM_STRUCT, interpolation) == 0x26 - 0x04, "ANIM_STRUCT layout");

static uint8_t *NGSelectedAnimationField(uint32_t field, const char *who, char *size) {
	if (ng_selected_animation_index < 0 || ng_selected_animation_index >= num_anims) {
		NGLog(NG_LOG_TYPE_ERROR, "%s: selected animation %d is out of range (the level has %d)",
		      who, ng_selected_animation_index, num_anims);
		return NULL;
	}

	if (field >= (uint32_t)NG_ANIMATION_MEMORY_FIELDS) {
		NGLog(NG_LOG_TYPE_ERROR, "%s: animation-memory field %u is past TRNG's %d-field table",
		      who, field, NG_ANIMATION_MEMORY_FIELDS);
		return NULL;
	}

	*size = ng_animation_memory_fields[field].size;
	return (uint8_t *)&anims[ng_selected_animation_index].interpolation + (ng_animation_memory_fields[field].offset - 0x04);
}

int32_t NGGetSelectedAnimationMemory(uint32_t field) {
	char size = 0;
	uint8_t *p = NGSelectedAnimationField(field, "NGGetSelectedAnimationMemory", &size);
	if (!p) {
		return 0;
	}

	if (size == 'B') {
		return *p;
	}

	int16_t v;
	memcpy(&v, p, sizeof(v));
	return v;
}

// Flipeffect 296: the writing side. As the slot zone: truncated to the field's
// size, no check of the value, gone at the next level load (anims[] is the
// level's own table).
void NGSetSelectedAnimationMemory(uint32_t field, int32_t value) {
	char size = 0;
	uint8_t *p = NGSelectedAnimationField(field, "NGSetSelectedAnimationMemory", &size);
	if (!p) {
		return;
	}

	if (size == 'B') {
		*p = (uint8_t)value;
	} else {
		int16_t v = (int16_t)value;
		memcpy(p, &v, sizeof(v));
	}

	if (T4P_GETENV("T4P_DEBUG_NG_MEMORY")) {
		fprintf(stderr, "NG_MEMORY: selected animation %d field %u <- %d (reads back %d)\n",
		        ng_selected_animation_index, field, value, NGGetSelectedAnimationMemory(field));
		fflush(stderr);
	}
}

// TRNG's inventory memory zone (flipeffects 336-339, AkyVMix02; logs 918, 1188):
// the item flipeffect 335 selected, ten fields - the DLL's own table (1.3.0.7
// 0x1014d368, 9-byte records {offset, type, name}, the same as the 1.3.1.0
// source's VetMemoryInventory):
//   0-7  'S' the exe's inventory record (INVOBJ) from offset 0 to 0x0e
//   8    'L' offset 0x10, "Unknown. (It may be only 1 or -1)" - the record's
//            mesh mask (meshbits), -1 = every mesh
//   9    'S' offset 0xff, the DLL's mark for "the type flags, in a separate
//            word table": the exe's options table 0x4AC9B8 (NGInvOptionsGet /
//            Set in newinv.cpp; TRNG puts it back at every level start)
// The reader (0x10020945) takes 'S' signed and 'L' whole, the writer
// (0x1009baa4) truncates to the field's width; neither checks the item index
// (word 0x1036c1a4, read `movsx`) or the field. Fields 0-8 are never put back
// by TRNG: like the exe's table they keep a script's value until the program
// ends, over level changes and loads alike.
#define NG_INVENTORY_MEMORY_FIELDS 10

static bool NGInventoryMemoryCheck(uint32_t field, const char *who) {
	if (ng_selected_inventory_item_memory >= NUM_INVOBJ) {
		NGLog(NG_LOG_TYPE_ERROR, "%s: selected inventory item %u is out of range",
		      who, (uint32_t)ng_selected_inventory_item_memory);
		return false;
	}
	if (field >= NG_INVENTORY_MEMORY_FIELDS) {
		NGLog(NG_LOG_TYPE_ERROR, "%s: inventory-memory field %u is past TRNG's %d-field table",
		      who, field, NG_INVENTORY_MEMORY_FIELDS);
		return false;
	}
	return true;
}

int32_t NGGetInventoryMemory(uint32_t field) {
	if (!NGInventoryMemoryCheck(field, "NGGetInventoryMemory")) {
		return 0;
	}

	const int32_t index = ng_selected_inventory_item_memory;
	const INVOBJ *obj = &inventry_objects_list[index];

	switch (field) {
		case 0: return obj->object_number;
		case 1: return obj->yoff;
		case 2: return obj->scale1;
		case 3: return obj->yrot;
		case 4: return obj->xrot;
		case 5: return obj->zrot;
		case 6: return obj->flags;
		case 7: return obj->objname;
		case 8: return (int32_t)obj->meshbits;
		default: return NGInvOptionsGet(index);   // 9
	}
}

void NGSetInventoryMemory(uint32_t field, int32_t value) {
	if (!NGInventoryMemoryCheck(field, "NGSetInventoryMemory")) {
		return;
	}

	const int32_t index = ng_selected_inventory_item_memory;
	INVOBJ *obj = &inventry_objects_list[index];

	switch (field) {
		case 0: obj->object_number = (int16_t)value; break;  // "Slot of Mesh to show in Inventory"
		case 1: obj->yoff = (int16_t)value; break;           // "Top Border in 2d plane"
		case 2: obj->scale1 = (int16_t)value; break;         // "Distance of Cam"
		case 3: obj->yrot = (int16_t)value; break;           // exe offset 6
		case 4: obj->xrot = (int16_t)value; break;           // exe offset 8
		case 5: obj->zrot = (int16_t)value; break;           // exe offset 0x0a
		case 6: obj->flags = (int16_t)value; break;          // "View Flags.(2 = turn endless)"
		case 7: obj->objname = (int16_t)value; break;        // "String index of Name"
		case 8: obj->meshbits = (uint32_t)value; break;      // offset 0x10, 'L'
		default: NGInvOptionsSet(index, (int16_t)value); break;   // 9, "Type Flags"
	}

	if (T4P_GETENV("T4P_DEBUG_NG_MEMORY")) {
		fprintf(stderr, "NG_MEMORY: inventory item %d field %u <- %d (reads back %d)\n",
		        index, field, value, NGGetInventoryMemory(field));
		fflush(stderr);
	}
}

// The two status bytes of Lara, 0x80df04 and 0x80df05: bit 0 first, in the order of LARA_INFO's bits.
static int32_t NGLaraStatusByte(int32_t which) {
	if (which)
		return lara.OnBeetleFloor | lara.BurnGreen << 1 | lara.IsDucked << 2 | lara.has_fired << 3 | lara.Busy << 4 |
		       lara.LitTorch << 5 | lara.IsClimbing << 6 | lara.Fired << 7;
	return lara.flare_control_left | lara.Unused1 << 1 | lara.look << 2 | lara.burn << 3 | lara.keep_ducked << 4 |
	       lara.IsMoving << 5 | lara.CanMonkeySwing << 6 | lara.Unused2 << 7;
}

static void NGSetLaraStatusByte(int32_t which, uint8_t bits) {
	if (which) {
		lara.OnBeetleFloor = bits & 1;
		lara.BurnGreen = (bits >> 1) & 1;
		lara.IsDucked = (bits >> 2) & 1;
		lara.has_fired = (bits >> 3) & 1;
		lara.Busy = (bits >> 4) & 1;
		lara.LitTorch = (bits >> 5) & 1;
		lara.IsClimbing = (bits >> 6) & 1;
		lara.Fired = (bits >> 7) & 1;
	} else {
		lara.flare_control_left = bits & 1;
		lara.Unused1 = (bits >> 1) & 1;
		lara.look = (bits >> 2) & 1;
		lara.burn = (bits >> 3) & 1;
		lara.keep_ducked = (bits >> 4) & 1;
		lara.IsMoving = (bits >> 5) & 1;
		lara.CanMonkeySwing = (bits >> 6) & 1;
		lara.Unused2 = (bits >> 7) & 1;
	}
}

// A script may put any number into the fields that name an object; TRNG takes it and the next trigger that uses it reads
// past the objects. -1 is "none".
static bool NGSavegameIndexValid(uint32_t variable, int32_t value) {
	const int16_t index = (int16_t)value;
	if (index >= -1 && index < ITEM_COUNT)
		return true;
	NGLog(NG_LOG_TYPE_ERROR, "NGNumericSetSavegameValue: %d in field %#x is no object's number", value, variable);
	return false;
}

// Frame and animation of one of Lara's arms, as TRNG writes them: the frames' address stays what the weapon's own step
// made it. Refused where the two together would be read from outside the level's frames.
static void NGSetArmAnimation(LARA_ARM *arm, int16_t anim, int16_t frame) {
	bool inside = anim >= 0 && anim < num_anims;
	if (inside && arm->frame_base) {
		const int64_t size = anims[anim].interpolation >> 8;   // how the arms are drawn: delstuff.cpp
		const int64_t first = arm->frame_base - frames;
		const int64_t own = first + size * (frame - anims[anim].frame_base), whole = first + size * frame;
		inside = own >= 0 && own + 2 * size <= num_frame_words && whole >= 0 && whole + 2 * size <= num_frame_words;
	}
	if (!inside) {
		NGLog(NG_LOG_TYPE_ERROR, "NGNumericSetSavegameValue: frame %d of animation %d is not in the level", (int32_t)frame, (int32_t)anim);
		return;
	}
	arm->anim_number = anim;
	arm->frame_number = frame;
}

// The savegame memory zone. TRNG's table (DLL 1.3.0.7 0x1014d010, 9-byte
// records {exe address, type, name}) gives every field a WIDTH, and the
// reader (0x10020b3c) and writer (0x1009bcbc) follow it and nothing else:
// 'B' reads one byte ZERO-extended and writes one byte, 'S' reads 16 bits
// SIGN-extended and writes 16, 'L' is the whole 32. Where the table's width
// is not the field's - the low and high bytes of the 16-bit item masks, the
// 16-bit "Used Ammos" over a 32-bit counter, the 16-bit scarab count over
// two byte fields - only those bytes are read or written (review round 2,
// entry 13: three writes sign-extended a narrow value into the whole field).
int32_t NGNumericGetSavegameValue(uint32_t variable) {
	switch (variable) {
		case 0x00: {
			return NGGetItemIndexConditional();
		}
		case 0x01: {
			return NGGetItemIndexAnimCommand();
		}
		case 0x02: {
			// "TRNG Index. Item Index for Selected Item Memory" - the same
			// selector ACTION 54 writes, exposed here as a memory field so a
			// script can pick the Selected Item from a computed value.
			return (int16_t)(ng_selected_item_index);
		}
		case 0x03: {
			return (int16_t)(lara.item_number);
			break;
		}
		case 0x04: {
			return (int16_t)(lara.gun_status);
			break;
		}
		case 0x05: {
			return (int16_t)(lara.gun_type);
			break;
		}
		case 0x06: {
			return (int16_t)(lara.request_gun_type);
			break;
		}
		case 0x07: {
			return (int16_t)(lara.last_gun_type);
			break;
		}
		case 0x08: {
			return (int16_t)(lara.water_status);
			break;
		}
		case 0x09: {
			return (int16_t)(lara.climb_status);
			break;
		}
		case 0x0A: {
			return (int16_t)(lara.air);
			break;
		}
		case 0x0B: {
			return (int16_t)(lara.death_count);
			break;
		}
		case 0x0C: {
			return (int16_t)(lara.flare_age);
			break;
		}
		case 0x0D: {
			return (int16_t)(lara.weapon_item);
			break;
		}
		case 0x0E: {
			return (int16_t)(lara.back_gun);
			break;
		}
		case 0x0F: {
			return (int16_t)(lara.poisoned);
			break;
		}
		case 0x10: {
			return (int16_t)(lara.dpoisoned);
			break;
		}
		case 0x11: {
			return NGLaraStatusByte(0);
		}
		case 0x12: {
			return NGLaraStatusByte(1);
		}
		case 0x13: {
			// "System. Item Memory address of enemy aimed by Lara". TRNG hands
			// out the raw 32-bit ITEM_INFO pointer; this build is 64-bit, so it
			// hands out the synthetic handle instead - see NG_ITEM_HANDLE_BASE
			// in the header. Zero when Lara is not aiming at anything, which is
			// the value levels test for ("is a target being aimed at?") and the
			// value flipeffect 351 passes straight through.
			if (!lara.target) {
				return 0;
			}
			return NGItemHandleFromIndex((int32_t)(lara.target - items));
		}
		case 0x14:
		case 0x5C: {
			// "Torch status in Lara's hand" (0x5C "removed", the same address): what Lara's left arm is doing -
			// left_arm.lock, 0x80df7a. With a torch (DoFlameTorch 0x41F650): 0 holding it, 1 throwing, 2 dropping, 3
			// lighting it. Until log 1253 "0 none, 1 unlit, 2 lit", a guess of log 197 - and Movement At The Monastery's
			// TriggerGroup 997 asks "she holds the torch, and 1 or 2", so its effect came with the torch in her hand and not
			// when she let go of it.
			return lara.left_arm.lock;
		}
		case 0x15: {
			// left_arm.flash_gun: 1 while the flare in Lara's hand gives light (and a gun's muzzle flash counts down there).
			return lara.left_arm.flash_gun;
		}
		case 0x16: {
			return lara.right_arm.lock;
		}
		case 0x17: {
			return lara.RopeLastX;
		}
		case 0x18: {
			return (int32_t)lara.RopePtr;   // -1 = none
		}
		case 0x19: {
			return (uint8_t)(lara.pistols_type_carried);
			break;
		}
		case 0x1A: {
			return (uint8_t)(lara.uzis_type_carried);
			break;
		}
		case 0x1B: {
			return (uint8_t)(lara.shotgun_type_carried);
			break;
		}
		case 0x1C: {
			return (uint8_t)(lara.crossbow_type_carried);
			break;
		}
		case 0x1D: {
			return (uint8_t)(lara.grenade_type_carried);
			break;
		}
		case 0x1E: {
			return (uint8_t)(lara.sixshooter_type_carried);
			break;
		}
		case 0x1F: {
			return (uint8_t)(lara.lasersight);
			break;
		}
		case 0x20: {
			return (uint8_t)(lara.binoculars);
			break;
		}
		case 0x21: {
			return (uint8_t)(lara.crowbar);
			break;
		}
		case 0x22: {
			return (uint8_t)(lara.mechanical_scarab);
			break;
		}
		case 0x23: {
			return (uint8_t)(lara.small_water_skin);
			break;
		}
		case 0x24: {
			return (uint8_t)(lara.big_water_skin);
			break;
		}
		case 0x25: {
			return (uint8_t)(lara.examine1);
			break;
		}
		case 0x26: {
			return (uint8_t)(lara.examine2);
			break;
		}
		case 0x27: {
			return (uint8_t)(lara.examine3);
			break;
		}
		case 0x28: {
			return (uint8_t)(lara.puzzleitems[0]);
			break;
		}
		case 0x29: {
			return (uint8_t)(lara.puzzleitems[1]);
			break;
		}
		case 0x2A: {
			return (uint8_t)(lara.puzzleitems[2]);
			break;
		}
		case 0x2B: {
			return (uint8_t)(lara.puzzleitems[3]);
			break;
		}
		case 0x2C: {
			return (uint8_t)(lara.puzzleitems[4]);
			break;
		}
		case 0x2D: {
			return (uint8_t)(lara.puzzleitems[5]);
			break;
		}
		case 0x2E: {
			return (uint8_t)(lara.puzzleitems[6]);
			break;
		}
		case 0x2F: {
			return (uint8_t)(lara.puzzleitems[7]);
			break;
		}
		case 0x30: {
			return (uint8_t)(lara.puzzleitems[8]);
			break;
		}
		case 0x31: {
			return (uint8_t)(lara.puzzleitems[9]);
			break;
		}
		case 0x32: {
			return (uint8_t)(lara.puzzleitems[10]);
			break;
		}
		case 0x33: {
			return (uint8_t)(lara.puzzleitems[11]);
			break;
		}
		case 0x34: {
			return (uint8_t)(lara.puzzleitemscombo & 0xff);
		}
		case 0x35: {
			return (lara.puzzleitemscombo & 0xff00) >> 8;
		}
		case 0x36: {
			return (uint8_t)(lara.keyitems & 0xff);
		}
		case 0x37: {
			return (lara.keyitems & 0xff00) >> 8;
		}
		case 0x38: {
			return (lara.pickupitems & 0xff);
		}
		case 0x39: {
			return (lara.questitems & 0xff);
		}
		case 0x3A: {
			return (int16_t)(lara.num_small_medipack);
		}
		case 0x3B: {
			return (int16_t)(lara.num_large_medipack);
		}
		case 0x3C: {
			return (int16_t)(lara.num_flares);
		}
		case 0x3D: {
			return (int16_t)(lara.num_pistols_ammo);
		}
		case 0x3E: {
			return (int16_t)(lara.num_uzi_ammo);
		}
		case 0x3F: {
			return (int16_t)(lara.num_revolver_ammo);
		}
		case 0x40: {
			return (int16_t)(lara.num_shotgun_ammo1);
		}
		case 0x41: {
			return (int16_t)(lara.num_shotgun_ammo2);
		}
		case 0x42: {
			return (int16_t)(lara.num_grenade_ammo1);
		}
		case 0x43: {
			return (int16_t)(lara.num_grenade_ammo2);
		}
		case 0x44: {
			return (int16_t)(lara.num_grenade_ammo3);
		}
		case 0x45: {
			return (int16_t)(lara.num_crossbow_ammo1);
		}
		case 0x46: {
			return (int16_t)(lara.num_crossbow_ammo2);
		}
		case 0x47: {
			return (int16_t)(lara.num_crossbow_ammo3);
		}
		case 0x48: {
			// A 16-bit field in TRNG's table over an 8-bit one: the high byte is
			// the field behind it, the flash-grenade blind timer.
			return (int16_t)((uint8_t)lara.beetle_uses | ((uint8_t)lara.blindTimer << 8));
		}
		case 0x49: {
			// "Number of current Level". TRNG reads the savegame's copy (0x7f7730), which only a save and a load bring up to
			// date: 0 in a new game. Corrected by the port's ruling (log 1253), and so is the next one, the play time.
			return (uint8_t)gfCurrentLevel;
		}
		case 0x4A: {
			return (int32_t)GameTimer;
		}
		case 0x4B: {
			return savegame.Game.Distance;
		}
		case 0x4C: {
			return (int16_t)(savegame.Game.AmmoUsed);
		}
		case 0x4D: {
			return (uint8_t)(savegame.Game.Secrets);
		}
		case 0x4E: {
			return (uint8_t)(savegame.Game.HealthUsed);
		}
		case 0x4F: {
			return savegame.Level.Timer;
		}
		case 0x50: {
			return (int16_t)(savegame.Level.Kills);
		}
		case 0x51: {
			// "Fog Color", b g r a: the last one a fog trigger or a save set (0x7f7764).
			return (int32_t)((uint32_t)(uint8_t)savegame.fog_colour.b | (uint32_t)(uint8_t)savegame.fog_colour.g << 8 |
			                 (uint32_t)(uint8_t)savegame.fog_colour.r << 16 | (uint32_t)(uint8_t)savegame.fog_colour.a << 24);
		}
		case 0x52: {
			// "Auto-Aiming for Enemy" is a byte of three switches (0x7f7768): 1 the engine's own note that Lara's data are
			// already in the hub, 2 automatic aiming, 4 the motorbike's nitro.
			return savegame.HubSavedLara | savegame.AutoTarget << 1 | savegame.HaveBikeBooster << 2;
		}
		case 0x53: {
			return GLOBAL_lastinvitem;   // the inventory's own number of the item, -1 = none
		}
		case 0x54: {
			// "TRNG Index. Slot Index for Selected Slot Memory" - the selector
			// for the slot memory zone (NGGetSelectedSlotMemory).
			return (int16_t)(ng_selected_slot_index);
		}
		case 0x55: {
			// "TRNG Index. Animation Index for Selected Animation Memory" (log 1187).
			return (int16_t)(ng_selected_animation_index);
		}
		case 0x56: {
			return (int32_t)ng_game_counter;
		}
		case 0x57: {
			return NGGetItemIndexUsedByLara();
		}
		case 0x58: {
			return lara.right_arm.frame_number;
		}
		case 0x59: {
			return lara.right_arm.anim_number;
		}
		case 0x5A: {
			return lara.left_arm.frame_number;
		}
		case 0x5B: {
			return lara.left_arm.anim_number;
		}
		case 0x5D: {
			return NGGetItemIndexEnabledTrigger();
		}
		case 0x5E: {
			return ng_last_static_found;   // TRNG 1.3.1.0: the NGLE number
		}
		case 0x5F: {
			// "System. Camera turning degrees", TRNG 1.3.1.0 (log 1250).
			return NGGetCameraTurn();
		}
		default: {
			NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGNumericGetSavegameValue: Unimplemented savegame value: %u", variable);
			break;
		}
	}

	return -1;
}

void NGNumericSetSavegameValue(uint32_t variable, int32_t value) {
	if (T4P_GETENV("T4P_DEBUG_PISTOL_TRACE") && (variable == 0x3D || variable == 0x19)) {
		fprintf(stderr, "PISTOL_TRACE: NGNumericSetSavegameValue(var=%#x) value=%d gc=%u\n", variable, value, (uint32_t)GlobalCounter);
		fflush(stderr);
	}
	switch (variable) {
		case 0x00: {
			if (NGSavegameIndexValid(variable, value))
				NGStoreItemIndexConditional((int16_t)value);
			break;
		}
		case 0x01: {
			if (NGSavegameIndexValid(variable, value))
				NGStoreItemIndexAnimCommand((int16_t)value);
			break;
		}
		case 0x02: {
			// "TRNG Index. Item Index for Selected Item Memory". Same selector
			// ACTION 54 writes; a script that computes an item index (typically
			// via flipeffect 351 from an item address) selects it through here.
			if (!NGItemIndexInUse(value)) {
				NGLog(NG_LOG_TYPE_ERROR, "NGNumericSetSavegameValue: selected item %d is out of range", value);
				break;
			}
			ng_selected_item_index = value;
			break;
		}
		case 0x03: {
			lara.item_number = (int16_t)(value & 0xffff);
			break;
		}
		case 0x04: {
			lara.gun_status = (int16_t)(value & 0xffff);
			break;
		}
		case 0x05: {
			lara.gun_type = (int16_t)(value & 0xffff);
			break;
		}
		case 0x06: {
			lara.request_gun_type = (int16_t)(value & 0xffff);
			break;
		}
		case 0x07: {
			lara.last_gun_type = (int16_t)(value & 0xffff);
			break;
		}
		case 0x08: {
			lara.water_status = (int16_t)(value & 0xffff);
			break;
		}
		case 0x09: {
			lara.climb_status = (int16_t)(value & 0xffff);
			break;
		}
		case 0x0a: {
			lara.air = (int16_t)(value & 0xffff);
			break;
		}
		case 0x0b: {
			lara.death_count = (int16_t)(value & 0xffff);
			break;
		}
		case 0x0c: {
			lara.flare_age = (int16_t)(value & 0xffff);
			break;
		}
		case 0x0d: {
			lara.weapon_item = (int16_t)(value & 0xffff);
			break;
		}
		case 0x0e: {
			lara.back_gun = (int16_t)(value & 0xffff);
			break;
		}
		case 0x0f: {
			lara.poisoned = (int16_t)(value & 0xffff);
			break;
		}
		case 0x10: {
			lara.dpoisoned = (int16_t)(value & 0xffff);
			break;
		}
		case 0x11: {
			NGSetLaraStatusByte(0, (uint8_t)value);
			break;
		}
		case 0x12: {
			NGSetLaraStatusByte(1, (uint8_t)value);
			break;
		}
		case 0x13: {
			// An item's handle (see the reader), or 0: she aims at nothing.
			if (!value) {
				lara.target = NULL;
				break;
			}
			const int32_t index = NGItemIndexFromHandle(value);
			if (NGItemHandleFromIndex(index) == value)
				lara.target = &items[index];
			else
				NGLog(NG_LOG_TYPE_ERROR, "NGNumericSetSavegameValue: %#x is no object Lara could aim at", value);
			break;
		}
		case 0x14:
		case 0x5C: {
			lara.left_arm.lock = (int16_t)value;
			break;
		}
		case 0x15: {
			lara.left_arm.flash_gun = (int16_t)value;
			break;
		}
		case 0x16: {
			lara.right_arm.lock = (int16_t)value;
			break;
		}
		case 0x17: {
			lara.RopeLastX = (int16_t)value;
			break;
		}
		case 0x18: {
			if (value == -1 || (value >= 0 && value < nRope))
				lara.RopePtr = (uint32_t)value;
			else
				NGLog(NG_LOG_TYPE_ERROR, "NGNumericSetSavegameValue: the level has no rope %d", value);
			break;
		}
		case 0x19: {
			lara.pistols_type_carried = (int8_t)(value & 0xff);
			break;
		}
		case 0x1A: {
			lara.uzis_type_carried = (int8_t)(value & 0xff);
			break;
		}
		case 0x1B: {
			lara.shotgun_type_carried = (int8_t)(value & 0xff);
			break;
		}
		case 0x1C: {
			lara.crossbow_type_carried = (int8_t)(value & 0xff);
			break;
		}
		case 0x1D: {
			lara.grenade_type_carried = (int8_t)(value & 0xff);
			break;
		}
		case 0x1E: {
			lara.sixshooter_type_carried = (int8_t)(value & 0xff);
			break;
		}
		case 0x1F: {
			lara.lasersight = (int8_t)(value & 0xff);
			break;
		}
		case 0x20: {
			lara.binoculars = (int8_t)(value & 0xff);
			break;
		}
		case 0x21: {
			lara.crowbar = (int8_t)(value & 0xff);
			break;
		}
		case 0x22: {
			lara.mechanical_scarab = (int8_t)(value & 0xff);
			break;
		}
		case 0x23: {
			lara.small_water_skin = (int8_t)(value & 0xff);
			break;
		}
		case 0x24: {
			lara.big_water_skin = (int8_t)(value & 0xff);
			break;
		}
		case 0x25: {
			lara.examine1 = (int8_t)(value & 0xff);
			break;
		}
		case 0x26: {
			lara.examine2 = (int8_t)(value & 0xff);
			break;
		}
		case 0x27: {
			lara.examine3 = (int8_t)(value & 0xff);
			break;
		}
		case 0x28: {
			lara.puzzleitems[0] = (int8_t)(value & 0xff);
			break;
		}
		case 0x29: {
			lara.puzzleitems[1] = (int8_t)(value & 0xff);
			break;
		}
		case 0x2A: {
			lara.puzzleitems[2] = (int8_t)(value & 0xff);
			break;
		}
		case 0x2B: {
			lara.puzzleitems[3] = (int8_t)(value & 0xff);
			break;
		}
		case 0x2C: {
			lara.puzzleitems[4] = (int8_t)(value & 0xff);
			break;
		}
		case 0x2D: {
			lara.puzzleitems[5] = (int8_t)(value & 0xff);
			break;
		}
		case 0x2E: {
			lara.puzzleitems[6] = (int8_t)(value & 0xff);
			break;
		}
		case 0x2F: {
			lara.puzzleitems[7] = (int8_t)(value & 0xff);
			break;
		}
		case 0x30: {
			lara.puzzleitems[8] = (int8_t)(value & 0xff);
			break;
		}
		case 0x31: {
			lara.puzzleitems[9] = (int8_t)(value & 0xff);
			break;
		}
		case 0x32: {
			lara.puzzleitems[10] = (int8_t)(value & 0xff);
			break;
		}
		case 0x33: {
			lara.puzzleitems[11] = (int8_t)(value & 0xff);
			break;
		}
		case 0x34: { // "Combo items 1 - 4": the low byte of the mask
			lara.puzzleitemscombo = (uint16_t)((lara.puzzleitemscombo & 0xff00) | (value & 0xff));
			break;
		}
		case 0x35: { // "Combo item 5 - 8": its high byte
			lara.puzzleitemscombo = (uint16_t)((lara.puzzleitemscombo & 0x00ff) | ((value & 0xff) << 8));
			break;
		}
		case 0x36: { // "Keys 1 - 8"
			lara.keyitems = (uint16_t)((lara.keyitems & 0xff00) | (value & 0xff));
			break;
		}
		case 0x37: { // "Keys 9 - 12"
			lara.keyitems = (uint16_t)((lara.keyitems & 0x00ff) | ((value & 0xff) << 8));
			break;
		}
		case 0x38: { // "Pickup Items 1 - 8": one byte, the high byte stays
			lara.pickupitems = (uint16_t)((lara.pickupitems & 0xff00) | (value & 0xff));
			break;
		}
		case 0x39: { // "Quest items 1-8": one byte, the high byte stays
			lara.questitems = (int16_t)((lara.questitems & 0xff00) | (value & 0xff));
			break;
		}
		case 0x3A: {
			lara.num_small_medipack = (int16_t)(value & 0xffff);
			break;
		}
		case 0x3B: {
			lara.num_large_medipack = (int16_t)(value & 0xffff);
			break;
		}
		case 0x3C: {
			lara.num_flares = (int16_t)(value & 0xffff);
			break;
		}
		case 0x3D: {
			lara.num_pistols_ammo = (int16_t)(value & 0xffff);
			break;
		}
		case 0x3E: {
			lara.num_uzi_ammo = (int16_t)(value & 0xffff);
			break;
		}
		case 0x3F: {
			lara.num_revolver_ammo = (int16_t)(value & 0xffff);
			break;
		}
		case 0x40: {
			lara.num_shotgun_ammo1 = (int16_t)(value & 0xffff);
			break;
		}
		case 0x41: {
			lara.num_shotgun_ammo2 = (int16_t)(value & 0xffff);
			break;
		}
		case 0x42: {
			lara.num_grenade_ammo1 = (int16_t)(value & 0xffff);
			break;
		}
		case 0x43: {
			lara.num_grenade_ammo2 = (int16_t)(value & 0xffff);
			break;
		}
		case 0x44: {
			lara.num_grenade_ammo3 = (int16_t)(value & 0xffff);
			break;
		}
		case 0x45: {
			lara.num_crossbow_ammo1 = (int16_t)(value & 0xffff);
			break;
		}
		case 0x46: {
			lara.num_crossbow_ammo2 = (int16_t)(value & 0xffff);
			break;
		}
		case 0x47: {
			lara.num_crossbow_ammo3 = (int16_t)(value & 0xffff);
			break;
		}
		case 0x48: {
			// 16 bits over two byte fields (see the reader).
			lara.beetle_uses = (int8_t)(value & 0xff);
			lara.blindTimer = (int8_t)((value >> 8) & 0xff);
			break;
		}
		case 0x49: {
			break;   // the level is changed by its own triggers; TRNG writes a copy the next save replaces
		}
		case 0x4A: {
			GameTimer = (uint32_t)value;
			break;
		}
		case 0x4B: {
			savegame.Game.Distance = (int32_t)(value & 0xffffffff);
			break;
		}
		case 0x4C: {
			// "Used Ammos" is 16 bits of a 32-bit counter: the high half stays.
			savegame.Game.AmmoUsed = (savegame.Game.AmmoUsed & 0xffff0000) | (uint32_t)(value & 0xffff);
			break;
		}
		case 0x4D: {
			savegame.Game.Secrets = (int8_t)(value & 0xff);
			break;
		}
		case 0x4E: {
			savegame.Game.HealthUsed = (int8_t)(value & 0xff);
			break;
		}
		case 0x4F: {
			savegame.Level.Timer = (int32_t)(value & 0xffffffff);
			break;
		}
		case 0x50: {
			savegame.Level.Kills = (int16_t)(value & 0xffff);
			break;
		}
		case 0x51: {
			savegame.fog_colour.b = (int8_t)(value & 0xff);
			savegame.fog_colour.g = (int8_t)((value >> 8) & 0xff);
			savegame.fog_colour.r = (int8_t)((value >> 16) & 0xff);
			savegame.fog_colour.a = (int8_t)((value >> 24) & 0xff);
			break;
		}
		case 0x52: {
			// Not bit 1 (see the reader): the next save would be written without Lara's data.
			savegame.AutoTarget = (value >> 1) & 1;
			savegame.HaveBikeBooster = (value >> 2) & 1;
			break;
		}
		case 0x53: {
			GLOBAL_lastinvitem = value;   // the item the inventory opens on
			break;
		}
		case 0x54: {
			// "TRNG Index. Slot Index for Selected Slot Memory". Writing it is
			// how a script picks the slot NGGetSelectedSlotMemory reads, and
			// the usual source is the Selected Item's own Slot Id. Stored as
			// the DLL stores it (a short, unchecked - log 1187); the slot
			// zone's reader and writer check it and say so. Before log 1187 an
			// out-of-range value was refused here, which left the OLD slot
			// selected - so the next write went to the wrong slot.
			ng_selected_slot_index = (int16_t)value;
			break;
		}
		case 0x55: {
			// "TRNG Index. Animation Index for Selected Animation Memory" (log
			// 1187) - the same as 0x54, for the animation zone.
			ng_selected_animation_index = (int16_t)value;
			break;
		}
		case 0x56: {
			NGSetGameClock((uint32_t)value);
			break;
		}
		case 0x57: {
			if (NGSavegameIndexValid(variable, value))
				NGStoreItemIndexUsedByLara((int16_t)value);
			break;
		}
		case 0x58: {
			NGSetArmAnimation(&lara.right_arm, lara.right_arm.anim_number, (int16_t)value);
			break;
		}
		case 0x59: {
			NGSetArmAnimation(&lara.right_arm, (int16_t)value, lara.right_arm.frame_number);
			break;
		}
		case 0x5A: {
			NGSetArmAnimation(&lara.left_arm, lara.left_arm.anim_number, (int16_t)value);
			break;
		}
		case 0x5B: {
			NGSetArmAnimation(&lara.left_arm, (int16_t)value, lara.left_arm.frame_number);
			break;
		}
		case 0x5D: {
			if (NGSavegameIndexValid(variable, value))
				NGStoreItemIndexEnabledTrigger((int16_t)value);
			break;
		}
		case 0x5E: {
			ng_last_static_found = (int16_t)value;
			break;
		}
		case 0x5F: {
			// "System. Camera turning degrees. Ranges: -32768 / +32767" (log 1250).
			NGSetCameraTurn((int16_t)value);
			break;
		}
		default: {
			NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGNumericSetSavegameValue: Unimplemented savegame value: %u", variable);
			break;
		}
	}
}
// TRNG memory zone 0x200, the "Code Memory": 24 globals of tomb4.exe itself,
// addressed by FIELD INDEX (flipeffects 277-283 and 342, conditions 49-53).
// Table decoded from Tomb_NextGeneration.dll 1.3.0.7 (base 0x1014cc40, the
// same 9-byte {u32 address, u8 type, u32 name-pointer} records as the other
// zones - the DLL's own name for every field is in the comment). The reader
// (0x10020945) and writer (0x1009baa4) use the entry's address as an ABSOLUTE
// exe address for this zone, so each row here is that exe global's equivalent
// in this build, resolved through Tomb4Data.txt's name for the address:
//
//   0x7fe720 ModeCameraNext = camera.type      0x7fe724 ModeCameraNow = camera.old_type
//   0x7fe738 EarthQuake     = camera.bounce    0x4ac060 ItemSlotRichiesto = GLOBAL_enterinventory
//   0x4ac064 OggettoInventarioInMano = GLOBAL_inventoryitemchosen
//   0x7e70cc FrameCounter (the text-blink counter) = GnFrameCounter
//   0x7fd138 ContatorePerTimerSchermo = GameTimer     0x4bf5bc TestFlybyInProgress = bUseSpotCam
//   0x4bf248 TestDisableFogBulbs = GlobalFogOff (SetFog writes it 1 for timer 100)
//   0x535780 InputExtGameCommands = input (S_UpdateInput builds it, 0x475ac2)
//   0x80dee8 VehicleIndex = lara.vehicle       0x80e01a LaraSpeed = DashTimer
//   0x4ad439 TestLoadOrNewLevel: the manual's own gloss is "New level=0; From savegame=4"
//
// Field 2, "Script Dat. Option Flags", is recorded in the DLL with address 0 -
// a read of it faults on the original - so it is reported, not invented. The
// two screen sizes and the two audio-track fields are documented read-only and
// a write to them is reported the same way.
int32_t NGGetCodeMemory(uint32_t field) {
	switch (field) {
		case 0:  return S_CDGetTrackID(0);                    // Audio Track Number on Channel 1 (only for read)
		case 1:  return S_CDGetTrackID(1);                    // Audio Track Number on Channel 2 (only for read)
		case 3:  return gfCurrentLevel;                       // Current Level number
		case 4:  return gfLevelFlags;                         // Script Dat. Level Flags
		case 5:  return camera.bounce;                        // Earthquake intensity
		case 6:  return (int16_t)phd_winwidth;                // Screen. Width game screen in pixel (only for read)
		case 7:  return (int16_t)phd_winheight;               // Screen. Height game screen in pixel (only for read)
		case 8:  return input;                                // KeyBoard Game Command hit (KEY1_ constants)
		case 9:  return DashTimer;                            // Dash Bar Value (0 - 120)
		case 10: return GLOBAL_enterinventory;                // Inventory Item required in game
		case 11: return GLOBAL_inventoryitemchosen;           // Inventory Item just chosen from inventory
		case 12: return GnFrameCounter;                       // Frame System Counter (always)
		case 13: return bUseSpotCam ? 1 : 0;                  // Test. There is a Flyby in progress
		case 14: return ng_loaded_savegame ? 4 : 0;           // Test. How entered in current game (New level=0; From savegame=4)
		case 15: return MusicVolume;                          // Music volume (max = 100)
		case 16: return SFXVolume;                            // Sound SFX volume (max = 100)
		case 17: return (int32_t)camera.old_type;             // Camera Mode Now
		case 18: return (int32_t)camera.type;                 // Camera Mode Next
		case 19: return (uint8_t)gfLayer1Vel;                 // Speed Layer1
		case 20: return (uint8_t)gfLayer2Vel;                 // Speed Layer2
		case 21: return GlobalFogOff ? 1 : 0;                 // Test. Disable Fog Bulbs (1 = disable)
		case 22: return (int32_t)GameTimer;                   // Frame 3d Counter (game and inventory, not pause)
		case 23: return lara.vehicle;                         // Index of current vehicle or -1
		default:
			NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
			      "NGGetCodeMemory: code-memory field %u not mapped (0-1, 3-23 are; 2 has no address even in TRNG)", field);
			return 0;
	}
}

// The two volumes a trigger sets (code memory 15 / 16: TRNG's own triggers, AkyVMix01's flipeffect 537) are the options'
// sliders themselves, in the exe too - which saves them when the game is quit, so a level that turned the music down had
// turned it down in the player's settings. CORRECTED (log 1307): what the player had is kept beside it - it is what
// SaveSettings writes - until the player moves the slider; the title and a savegame made before give it back.
static int32_t ng_players_volume[2] = {-1, -1};   // music, sounds; -1: the volume is the player's

int32_t NGPlayersVolume(int32_t which) {
	return ng_players_volume[which] >= 0 ? ng_players_volume[which] : which == 0 ? MusicVolume : SFXVolume;
}

int32_t NGGetLevelVolume(int32_t which) {
	return ng_players_volume[which] < 0 ? -1 : which == 0 ? MusicVolume : SFXVolume;
}

void NGPlayerMovedVolume(int32_t which) {
	ng_players_volume[which] = -1;
}

static void NGNoteLevelVolume(int32_t which) {
	if (ng_players_volume[which] < 0)
		ng_players_volume[which] = which == 0 ? MusicVolume : SFXVolume;
}

void NGGiveBackVolumes() {
	if (ng_players_volume[0] >= 0) {
		MusicVolume = ng_players_volume[0];
		S_NGMusicOptionsVolume();
	}
	if (ng_players_volume[1] >= 0)
		SFXVolume = ng_players_volume[1];
	ng_players_volume[0] = ng_players_volume[1] = -1;
}

void NGSetCodeMemory(uint32_t field, int32_t value) {
	switch (field) {
		case 3:  gfCurrentLevel = (uint8_t)value; break;
		case 4:  gfLevelFlags = (uint16_t)value; break;
		case 5:  camera.bounce = value; break;
		case 8:  input = value; break;
		case 9:  DashTimer = (int16_t)value; break;
		case 10: GLOBAL_enterinventory = value; break;
		case 11: GLOBAL_inventoryitemchosen = value; break;
		case 12: GnFrameCounter = value; break;
		case 13: bUseSpotCam = value; break;
		case 14: ng_loaded_savegame = (uint8_t)value != 0; break;
		case 15:
			NGNoteLevelVolume(0);
			MusicVolume = value;
			S_NGMusicOptionsVolume();   // the DLL's write of 0x4B1710 updates bass.dll (0x1009bd44; log 1168)
			break;
		case 16:
			NGNoteLevelVolume(1);
			SFXVolume = value;
			break;
		case 17: camera.old_type = (camera_type)value; break;
		case 18: camera.type = (camera_type)value; break;
		case 19: gfLayer1Vel = (int8_t)value; break;
		case 20: gfLayer2Vel = (int8_t)value; break;
		case 21: GlobalFogOff = value; break;
		case 22: GameTimer = (uint32_t)value; break;
		case 23: lara.vehicle = (int16_t)value; break;
		case 0: case 1: case 6: case 7:
			NGLog(NG_LOG_TYPE_NOTE,
			      "NGSetCodeMemory: code-memory field %u is read-only (audio track / screen size); write of %d ignored", field, value);
			break;
		default:
			NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
			      "NGSetCodeMemory: code-memory field %u not mapped (3-5, 8-23 are writable; 2 has no address even in TRNG)", field);
			break;
	}

	if (T4P_GETENV("T4P_DEBUG_NG_MEMORY")) {
		fprintf(stderr, "NG_MEMORY: code memory field %u <- %d (reads back %d)\n", field, value, NGGetCodeMemory(field));
		fflush(stderr);
	}
}

// TRNG "Store" variables (flipeffects 236/237, the #VAR_STORES# list). The DLL's
// variable reader (0x10021182, the `& 0x100` branch at 0x10021228) views the
// 64-byte store block at variable-block offset 0x150 through the id's width
// bits: `id & 0x3f` is the index and `id & 0xc0` the width - 0x40 a byte at
// [0x150 + i], 0x80 a short at [0x150 + 2i], 0xc0 a long at [0x150 + 4i]. A
// width of 0 reads nothing (the DLL returns an uninitialised local); it is
// reported here. Our ng_store_variables[16] IS that block - 16 longs, viewed
// byte-wise on this little-endian build exactly as the exe views it - so the
// savegame chunk 0x8038 image stays identical.
static bool NGStoreVariableSlot(uint32_t id, uint8_t **out_ptr, uint32_t *out_width) {
	id &= 0xff;   // the trigger's <&> byte; callers hand it over sign-extended
	uint32_t index = id & 0x3f;
	uint32_t width = 0;
	switch (id & 0xc0) {
		case 0x40: width = 1; break;
		case 0x80: width = 2; break;
		case 0xc0: width = 4; break;
		default:
			NGLog(NG_LOG_TYPE_ERROR, "Store variable id %#x has no width bits (0x40/0x80/0xc0) - TRNG reads garbage here; treated as 0", id);
			return false;
	}
	if (index * width >= sizeof(ng_store_variables)) {
		NGLog(NG_LOG_TYPE_ERROR, "Store variable id %#x indexes past the 64-byte store block", id);
		return false;
	}
	*out_ptr = (uint8_t *)ng_store_variables + index * width;
	*out_width = width;
	return true;
}

int32_t NGStoreVariableGet(uint32_t id) {
	uint8_t *p; uint32_t w;
	if (!NGStoreVariableSlot(id, &p, &w)) return 0;
	switch (w) {
		case 1: return *p;                                  // movzx: the byte view is unsigned
		case 2: { int16_t v; memcpy(&v, p, 2); return v; }  // movsx
		default: { int32_t v; memcpy(&v, p, 4); return v; }
	}
}

void NGStoreVariableSet(uint32_t id, int32_t value) {
	uint8_t *p; uint32_t w;
	if (!NGStoreVariableSlot(id, &p, &w)) return;
	switch (w) {
		case 1: *p = (uint8_t)value; break;
		case 2: { int16_t v = (int16_t)value; memcpy(p, &v, 2); break; }
		default: memcpy(p, &value, 4); break;
	}
}
