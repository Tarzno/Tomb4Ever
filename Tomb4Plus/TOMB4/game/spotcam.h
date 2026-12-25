#pragma once
#include "../global/types.h"

// TRLE - bumped from 8 to 64, then to 1024 (2026-08-21): SpotRemap/CameraCnt are
// indexed directly by a floordata TO_FLYBY trigger's raw sequence number, which
// is a 10-bit field (`value = trigger & 0x3FF`, control.cpp) - i.e. levels can
// legitimately author sequence numbers up to 1023. Delca's Kitten Adventure
// (Kitten1.tr4, the top-of-ladder reveal near room 42/16) uses sequences 69/70;
// at 64 those overflowed SpotRemap/CameraCnt (undefined/stale data), leaving
// bUseSpotCam stuck on with garbage spline state - the camera froze forever in
// whatever room that stale state resolved to, well after Lara moved on.
#define CAMERA_COUNT 1024
#define MAXIMUM_SPOTCAMS CAMERA_COUNT * 4

void SetSplineData(int32_t num, int32_t cam);
void InitialiseSpotCam(int16_t Sequence);
void InitSpotCamSequences();
int32_t Spline(int32_t x, int32_t* knots, int32_t nk);
void CalculateSpotCams();

// Medipacks and a fly-by's hold on Lara's hit points (log 1020, a deviation by
// the port's ruling) - see spotcam.cpp.
bool SpotCamHoldsLaraHealth();
void SpotCamKeepMedipack(bool air = false);
void SpotcamResetFOV();
void SpotcamForgetFOV();
void SpotcamStopNow();   // T4Larson's FLYBY_STOP (log 1299)

// The cut back to Lara at a fly-by's end waits until its last frame is drawn (log
// 1213) - see spotcam.cpp.
void SpotCamFinishCut();
bool SpotCamCutPending();

extern SPOTCAM SpotCam[];
extern int32_t bTrackCamInit;

// T4P_DEBUG_SPOTCAM_STOP - see spotcam.cpp. Call immediately before any
// bUseSpotCam = 0, naming the site.
void NGDebugSpotCamStop(const char* where);
extern int16_t LastSequence;
extern int16_t CurrentFov;
extern int16_t number_spotcams;
extern int32_t bUseSpotCam;
extern int32_t bDisableLaraControl;

enum spotcam_flags {
	SP_SNAPCAMERA = (1 << 0),	//snaps the camera to the first spline
	SP_VIGNETTE = (1 << 1),	//?
	SP_LOOPCAMERA = (1 << 2),	//loops the sequence (if past last camera -> go back to first)
	SP_TRACKCAMERA = (1 << 3),	//?
	SP_NODRAWLARA = (1 << 4),	//disable drawing lara
	SP_TARGETLARA = (1 << 5),	//overrides the camera target to lara's position
	SP_SNAPBACK = (1 << 6),	//?
	SP_JUMPTO = (1 << 7),	//cuts to another camera in the same sequence
	SP_HOLD = (1 << 8),	//stops moving, or, "holds" the camera for a given time, the "timer" field
	SP_NOBREAK = (1 << 9),	//don't allow breaking the sequence with the look button
	SP_NOLARACONTROL = (1 << 10),	//disable lara control
	SP_ENABLELARACONTROL = (1 << 11),	//enable lara control
	SP_FADEINSCREEN = (1 << 12),	//do screen fadein
	SP_FADEOUTSCREEN = (1 << 13),	//do screen fadeout
	SP_TESTTRIGGER = (1 << 14),	//test heavy triggers
	SP_FLYBYONESHOT = (1 << 15)	//used in TestTriggers to force the flyby trigger to be one shot
};
