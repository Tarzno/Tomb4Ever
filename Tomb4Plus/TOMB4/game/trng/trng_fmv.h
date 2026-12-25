#pragma once
#include <stdint.h>

// TRNG's videos (logs 1268, 1269): the script's FMV= records, Customize=CUST_TITLE_FMV and CUST_FMV_CUTSCENE, the
// floor trigger and flipeffect 405. The player itself is specific/video_player.cpp. Transcribed from Paolone's source (Oggetti.cpp: ElaboraTriggerFMV,
// PreparaLancioFilmato, EseguiOutGame, TerminaDopoFilmato) and checked in the DLL the games ship (1.3.0.7,
// 0x10025f13, 0x10025d9d, 0x10026125, 0x10025b12).

// A level's FMV= line, as the classic script holds it: the number, and 0x80 when Escape may end the video.
// TRNG keeps them all, from every level entered since the program started.
void NGFmvScriptRecord(uint8_t value);

// Customize=CUST_TITLE_FMV of the [Title] section.
void NGFmvSetTitleVideo(int32_t number, bool every_time);

// Customize=CUST_FMV_CUTSCENE: the FMV_ flags of a level, [Title]'s for all of them.
void NGFmvSetOptions(int32_t level, uint16_t flags);

// Which videos have been shown: in a savegame and with Lara through a hub (TRNG's chunk 0x8004), and
// flipeffect 417, which lets one play again.
bool NGFmvWasShown(int32_t number);
void NGFmvSetShown(int32_t number, bool shown);
// From the order to the video's end: no key counts (a lock of its own, so one of the level's that ends or
// begins meanwhile stays the level's), and a hidden screen stays hidden. TRNG writes -1 into the one mask and
// the old value back at the end: a timed lock that ended in between came back for good (log 1269).
bool NGFmvOnItsWay();
// A Windows save made on the way holds that -1.
void NGFmvAfterLoad(bool save_is_ports);

// Every level start, the title's included: no video has been shown yet, none is on its way.
void NGFmvLevelStart();

// "Play video <number>" (the floor trigger, flipeffect 405, the title's video): once, and only a video the script names.
void NGFmvTrigger(int32_t number);

// The end of a frame, at its head: the title's own video, and an order that came with a savegame.
void NGFmvFrame();
// The progressive action AZ_PREPARE_MOVIE has run out: false while the screen still fades out.
bool NGFmvMayStart();
// It may start: the video starts after the next picture. From then on
// the frame ends early (NGFmvIsDue) and the game's loop calls NGFmvOutGame.
void NGFmvSetDue(int32_t value);
bool NGFmvIsDue();
void NGFmvOutGame();

// Does the game's folder hold a video under the name TRNG looks for?
bool NGFmvGameHasVideos();

// TREP's own video player (0xC43840; The Jerusalem Project, log 1299): fmv/fmv<two digits>.bik, once until a new game
// or a savegame says otherwise (FmvSceneTriggered), Escape ends it, the music is over. FURR's PLAY_FMV; number 0 at the
// program's start (0x450DB0 -> 0xC43DA0). 1: it was shown before.
int32_t TrepPlayVideo(int32_t number);
