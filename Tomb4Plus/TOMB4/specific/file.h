#pragma once
#include "../global/types.h"

int32_t LoadLevel(void* name);
int32_t S_LoadLevelFile(int32_t num);
void FreeLevel();
FILE* T4PFileOpen(const char* name);

// True if `name` resolves to a readable file beside the level, WITHOUT logging a
// "Component not found" line when it does not. T4PFileOpen treats a miss as an
// error worth reporting, which is right for level data the engine requires and
// wrong for asking "is this optional plugin here?" - a question whose answer is
// normally no, for every level that is not the one plugin's own.
bool T4PFileExists(const char* name);
void FileClose(FILE* file);
int32_t FileSize(FILE* file);
size_t T4PLoadFileAtRelativePath(const char* name, char** dest);
bool LoadTextures(int32_t RTPages, int32_t OTPages, int32_t BTPages);
// Is tomb4's bump mapping on? The player's setting (config.ini [System]
// BumpMapping, the "Bump Mapping" box of the original's setup dialog, default
// on as there), unless the game's script fixes it: TRNG's ForceBumpMapping=
// (-1 = the script does not say, 0 = DISABLED, 1 = ENABLED; DLL 0x100bdd7a
// writes the exe's Setting_BumpMap for the session and restores it on exit).
extern int32_t ng_force_bump_mapping;
bool BumpMappingOn();
bool LoadRooms();
bool LoadObjects();
bool LoadSprites();
bool LoadCameras();
bool LoadSoundEffects();
bool LoadBoxes();
bool LoadAnimatedTextures();
bool LoadTextureInfos();
bool LoadItems();
bool LoadCinematic();
bool LoadAIInfo();
bool LoadSamples();
void S_GetUVRotateTextures();
void AdjustUV(int32_t num);
bool Decompress(char* pDest, char* pCompressed, int32_t compressedSize, int32_t size);

extern TEXTURESTRUCT* textinfo;
extern int32_t num_textinfo;
extern SPRITESTRUCT* spriteinfo;
extern int32_t spriteinfo_count;

// The level's 32-bit texture chunk, alive only between LoadTextures and the
// font read just after LoadSprites (see the note at the end of LoadTextures).
extern uint8_t* ng_retained_texture_pages;
extern int32_t ng_retained_texture_page_count;
void NGReleaseRetainedTexturePages();
extern THREAD LevelLoadingThread;

extern TEXTURESTRUCT* AnimatingWaterfalls[3];
extern int32_t AnimatingWaterfallsV[3];

extern int32_t num_meshes;
extern int32_t num_anims;
extern int32_t num_frame_words;
extern int32_t num_command_words;
extern int32_t num_overlaps;

extern CHANGE_STRUCT* changes;
extern RANGE_STRUCT* ranges;
extern AIOBJECT* AIObjects;
extern int16_t* aranges;
extern int32_t num_anim_range_words;   // how many words aranges holds
extern int16_t* frames;
extern int16_t* commands;
extern int16_t* floor_data;
extern int32_t num_floor_data;   // how many words floor_data holds
extern int16_t* mesh_base;
extern int32_t nAnimUVRanges;
extern int32_t number_cameras;
extern int16_t nAIObjects;

// T4Plus: Helper table for mapping mesh_ptrs between 64-bit and 32-bit offsets
extern size_t mesh_mapping_table_count;
extern MESH_MAP_TABLE_ENTRY* mesh_mapping_table;