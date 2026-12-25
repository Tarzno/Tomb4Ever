#pragma once
#include "../../tomb4/legacy_saves.h"

void NGExecuteOrganizer(int32_t organizer_id);
void NGProcessOrganizers();

// The wait (in ticks) still owed by the appointment an organizer is currently
// pointing at. Flipeffect 377 needs it to make that appointment due immediately.
struct NG_ORGANIZER;
int32_t NGOrganizerWaitForNextAppointment(int32_t record_id, const NG_ORGANIZER* organizer);

#if T4P_LEGACY_SAVES
// Savegame compatibility for chunk 0x844D entries written without the index.
void NGRestoreLegacyOrganizerTick(int32_t record_id, int32_t legacy_tick);
#endif
