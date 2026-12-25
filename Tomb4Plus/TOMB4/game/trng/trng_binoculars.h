#pragma once

#include "../../global/types.h"

// TRNG's instruments on the binoculars' picture (log 1215): Customize=CUST_BINOCULARS (51), a
// compass, a sextant (how steeply the view looks up or down), a light meter, the zoom and a
// lamp button, as numbers, moving scales or bars, on the 1024 x 768 picture of
// Customize=CUST_BACKGROUND type 4 (log 1214); a gradual zoom; sounds for zoom and lamp; the
// super zoom of flipeffect 365 (log 1189). No installed game uses it.
//
// Read in Paolone's source (zPatchesTomb4.cpp 17680-18740) and in the shipped 1.3.0.7, the same
// line for line: the parser 0x10069f67, the drawing 0x100c8760, its texts 0x100c83d5, the light
// 0x100c8290, the zoom shown 0x100c857f, the zoom's step 0x100da441 (patch 0x140). What is drawn
// was compared with the DLL run in Unicorn (tools/dll_twin/binoculars_*.py).
//
// Corrected (the port's rulings, docs/deliberate-deviations.md): the sextant shows the view's
// angle, not Lara's head, which turns half as far; and six smaller errors, named where they are.

void NGResetBinocularRecords();
// BINF_ flags, parameter (unused), compass image file, compass PARAM_RECT + BINT_, sextant image
// file, sextant rect + BINT_, light rect + BINT_, zoom rect + BINT_, lamp rect + BINT_, font id.
// A [Title] record is every level's until the level has its own.
void NGRegisterBinoculars(int32_t level, const uint16_t *words, uint32_t word_count);

// BINF_SUPER_ZOOM: needs no picture.
bool NGBinocularSuperZoom();
// How far one frame of the zoom keys goes: 64, with Walk half of it, as the exe.
int32_t NGBinocularZoomStep(bool walk);

// At the top of a pass, where texture pages may be loaded. False: the record names something
// the level lacks - as in TRNG, the picture is then off and the normal mask back.
bool NGBinocularInstrumentsReady(uint16_t picture_file);
// Draws the picture with its instruments, or returns false: the level has none.
bool NGDrawBinocularInstruments();
// Every frame without the binoculars: the needles and the gradual zoom start afresh.
void NGResetBinocularView();

void NGDebugBinocularsTwin();   // T4P_DEBUG_BINOCULARS_TWIN, see the definition
