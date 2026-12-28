#include "../tomb4/pch.h"

#include <vector>

#include <zlib.h>

#include "../specific/gamemain.h"
#include "file.h"
#include "../game/trep/esse.h"
#include "function_stubs.h"
#include "texture.h"
#include "lighting.h"
#include "dxsound.h"
#include "drawbars.h"
#include "dxshell.h"
#include "drawroom.h"
#include "../game/setup.h"
#include "../game/objects.h"
#include "../game/laraskin.h"
#include "../game/items.h"
#include "specificfx.h"
#include "../game/trng/trng_font.h"
#include "../game/trng/trng_level_crypt.h"
#include "../game/tomb4fx.h"
#include "audio.h"
#include "../game/spotcam.h"
#include "../game/control.h"
#include "../game/camera.h"
#include "polyinsert.h"
#include "../game/box.h"
#include "../game/draw.h"
#include "../game/effect2.h"
#include "../game/effects.h"
#include "../game/sound.h"
#include "winmain.h"
#include "../game/lara.h"
#include "output.h"
#include "../game/gameflow.h"

#include "../game/trng/trng.h"
#include "../game/trng/trng_flipeffect.h"
#include "../game/trng/trng_anim_texture.h"
#include "../game/trng/trng_script_parser.h"
#include "../tomb4/tomb4plus/t4plus_weather.h"
#include "../tomb4/mod_config.h"
#include "cmdline.h"
#include "platform.h"
#include "../tomb4/compass_sense.h"   // log 1351

#include "dirent.h"

TEXTURESTRUCT* textinfo;
int32_t num_textinfo = 0;
int32_t num_anim_range_words = 0;
SPRITESTRUCT* spriteinfo;
int32_t spriteinfo_count;
THREAD LevelLoadingThread;

// The level's 32-bit texture chunk, held from LoadTextures until just after
// LoadSprites so the TRNG font's glyph table can be read out of it. See the
// long note at the end of LoadTextures.
uint8_t* ng_retained_texture_pages = NULL;
int32_t ng_retained_texture_page_count = 0;

void NGReleaseRetainedTexturePages() {
	if (ng_retained_texture_pages) {
		SYSTEM_FREE(ng_retained_texture_pages);
		ng_retained_texture_pages = NULL;
	}
	ng_retained_texture_page_count = 0;
}

TEXTURESTRUCT* AnimatingWaterfalls[3];
int32_t AnimatingWaterfallsV[3];

int32_t num_meshes = 0;
int32_t num_anims = 0;
int32_t num_frame_words = 0;   // size of `frames` in 16-bit words (a frame number past its animation must stay inside it)

int32_t num_command_words = 0; // size of `commands` in 16-bit words
int32_t num_overlaps = 0;      // size of `overlap` (box.cpp)

CHANGE_STRUCT* changes;
RANGE_STRUCT* ranges;
AIOBJECT* AIObjects;
int16_t* aranges;
int16_t* frames;
int16_t* commands;
int16_t* floor_data;
int32_t num_floor_data = 0;
int16_t* mesh_base;
int32_t nAnimUVRanges;
int32_t number_cameras;
int16_t nAIObjects;

size_t mesh_mapping_table_count = 0;
MESH_MAP_TABLE_ENTRY* mesh_mapping_table = nullptr;

static FILE* level_fp = nullptr;
static char* FileData = nullptr;
static char* UncompressedData = nullptr;
static char* CompressedData = nullptr;
static int32_t num_items = 0;
static bool file_loading_failed = false;

void RGB_Swizzle(uint8_t* r, uint8_t* g, uint8_t* b) {
	uint8_t r2 = *r;
	uint8_t g2 = *g;
	uint8_t b2 = *b;

	*r = b2;
	*g = g2;
	*b = r2;
}

int32_t LoadLevel(void* name) {
	OBJECT_INFO* obj;
	TEXTURESTRUCT* tex;
	char* pData;
	int32_t version, size, compressedSize;
	int16_t RTPages, OTPages, BTPages;

	Log(2, "LoadLevel");
	FreeLevel();
	memset(malloc_ptr, 0, MALLOC_SIZE);
	memset(&lara, 0, sizeof(LARA_INFO));

	Textures = (TEXTURE*)AddStruct(Textures, nTextures, sizeof(TEXTURE));
	nTextures = 1;
	Textures[0].tex = BGFX_INVALID_HANDLE;
	Textures[0].width = 0;
	Textures[0].height = 0;
	Textures[0].bump = 0;

	S_InitLoadBar(20);
	S_LoadBar();

	CompressedData = nullptr;
	UncompressedData = nullptr;
	FileData = nullptr;

	level_fp = T4PFileOpen((const char*)name);

	if (level_fp) {
		NGLoadLevelInfo(level_fp);

		fseek(level_fp, 0, SEEK_SET);

		fread(&version, 1, 4, level_fp);
		// `TR4c` is NG_Center's "crypted" level: same container, the head of
		// every zlib stream scrambled (log 593). The blocks are decoded as
		// they are read, so nothing else in the loader has to know.
		NGLevelCryptSetEncrypted(version == 0x63345254);
		if (version != 0x345254 && version != 0x63345254) {
			platform_fatal_error("Level %s has an invalid ident and failed to load", name);
			return -1;
		}
		if (NGLevelCryptIsEncrypted())
			Log(2, "S_LoadLevelFile: TR4c crypted level, decoding block heads");

		fread(&RTPages, 1, 2, level_fp);
		fread(&OTPages, 1, 2, level_fp);
		fread(&BTPages, 1, 2, level_fp);

		Log(7, "Process Level Data");
		LoadTextures(RTPages, OTPages, BTPages);
		fread(&size, 1, 4, level_fp);
		fread(&compressedSize, 1, 4, level_fp);

		if (compressedSize <= 0 || size <= 0) {
			platform_fatal_error("Level %s format is invalid.", name);
			return -1;
		}

		CompressedData = (char*)SYSTEM_MALLOC(compressedSize);
		UncompressedData = (char*)SYSTEM_MALLOC(size);

		if (!CompressedData || !UncompressedData) {
			platform_fatal_error("Failed to allocate memory for level %s.", name);
			return -1;
		}

		FileData = UncompressedData;

		fread(CompressedData, compressedSize, 1u, level_fp);
		NGLevelDecryptBlock(CompressedData, (uint32_t)compressedSize, 4);   // geometry = 4th block
		Decompress(FileData, CompressedData, compressedSize, size);
		SYSTEM_FREE(CompressedData);

		pData = FileData;
		S_LoadBar();

		if (!LoadRooms()) {
			platform_fatal_error("Failed to load rooms for level %s.", name);
			return -1;
		}
		S_LoadBar();

		if (!LoadObjects()) {
			platform_fatal_error("Failed to load objects for level %s.", name);
			return -1;
		}
		S_LoadBar();

		if (!LoadSprites()) {
			platform_fatal_error("Failed to load sprites for level %s.", name);
			return -1;
		}

		// Sprites are what say WHERE the TRNG font's glyph table is hidden, so
		// this is the first moment the block can be read - and the last, since
		// the texture chunk it lives in is released on the next line.
		NGFontLoadFromTextures(ng_retained_texture_pages, ng_retained_texture_page_count);
		NGTextLogGlyphColour();
		NGReleaseRetainedTexturePages();

		// Drop any print-text still on screen from the previous level.
		//
		// The gameflow does clear them, but only in CMD_LEVEL *after* DoLevel()
		// returns - i.e. when a level ends by running to completion. Entering a
		// level any other way skips it, and loading a savegame from the title is
		// exactly that: the title's own permanent overlays ("Version 1.2",
		// "Press 'F1' to swich view.") survive straight into the game. Clearing
		// here covers every entry path, since every one of them loads a level.
		NGHideAllSubtitles();

		S_LoadBar();

		if (!LoadCameras()) {
			platform_fatal_error("Failed to load cameras for level %s.", name);
			return -1;
		}
		S_LoadBar();

		if (!LoadSoundEffects()) {
			platform_fatal_error("Failed to load sound effects for level %s.", name);
			return -1;
		}
		S_LoadBar();

		if (!LoadBoxes()) {
			platform_fatal_error("Failed to load boxes for level %s.", name);
			return -1;
		}
		S_LoadBar();

		if (!LoadAnimatedTextures()) {
			platform_fatal_error("Failed to load animated textures for level %s.", name);
			return -1;
		}
		S_LoadBar();

		if (!LoadTextureInfos()) {
			platform_fatal_error("Failed to load texture infos for level %s.", name);
			return -1;
		}
		S_LoadBar();

		if (!LoadItems()) {
			platform_fatal_error("Failed to load items for level %s.", name);
			return -1;
		}
		S_LoadBar();

		if (!LoadAIInfo()) {
			platform_fatal_error("Failed to load AI info for level %s.", name);
			return -1;
		}
		S_LoadBar();

		if (!LoadCinematic()) {
			platform_fatal_error("Failed to load cinematic for level %s.", name);
			return -1;
		}
		S_LoadBar();

		if (acm_ready && !App.SoundDisabled)
			LoadSamples();
		SYSTEM_FREE(UncompressedData);
		S_LoadBar();

		for (int32_t i = 0; i < 3; i++) {
			obj = &objects[WATERFALL1 + i];

			if (obj->loaded) {
				tex = &textinfo[mesh_vtxbuf[obj->mesh_index]->gt4[4] & 0x7FFF];
				AnimatingWaterfalls[i] = tex;
				AnimatingWaterfallsV[i] = (int32_t)tex->v1;
			}
		}

		S_LoadBar();
		if (!NGBuildAnimatedTextures())   // TRNG's animated textures; false = not a TRNG game
			S_GetUVRotateTextures();

		InitTarget_2();
		S_LoadBar();

		SetupGame();
		S_LoadBar();

		SetFadeClip(0, 1);
		reset_cutseq_vars();
		FileClose(level_fp);
	} else {
		file_loading_failed = true;
	}

	LevelLoadingThread.active = 0;

#ifdef _WIN32
	_endthreadex(1);
#else
	SDL_DetachThread(MainThread.handle);
#endif

	return true;
}

int32_t S_LoadLevelFile(int32_t num) {
	char name[80];

	Log(2, "S_LoadLevelFile");
	EsseLevelLoad(num);   // TREP's per-level settings (exe 0x474B23, log 785)
	NGResetLaraSkinSlots();   // before CreateSkinningData reads the skin slot ids (log 721)
	strcpy(name, &gfFilenameWad[gfFilenameOffset[num]]);
	strcat(name, ".TR4");

	// TEMP DEBUG (sleigh/teleporter repro): ground-truth level-index -> filename map.
	if (T4P_GETENV("T4P_DEBUG_LEVEL_INDEX")) {
		fprintf(stderr, "S_LoadLevelFile: num=%d -> %s\n", num, name);
		fflush(stderr);
	}

	for (int32_t i = 0; i < strlen(name); i++) {
		if (name[i] == '\\') {
			name[i] = '/';
		} else {
			name[i] = tolower((uint8_t)name[i]);
		}
	}

	NGShowLoadingPicture(gfCurrentLevel);

	LevelLoadingThread.active = 1;
	LevelLoadingThread.ended = 0;
	LevelLoadingThread.handle = SDL_CreateThread(LoadLevel, "LoadLevel", name);
	if (LevelLoadingThread.handle == NULL) {
		printf("SDL_CreateThread failed: %s\n", SDL_GetError());
		return -1;
	}

	while (LevelLoadingThread.active) {};

	if (file_loading_failed) {
		platform_fatal_error("Level %s could not be loaded.", name);
	}

	return true;
}

void FreeLevel() {
	MESH_DATA** vbuf;
	MESH_DATA* mesh;
	ROOM_INFO* r;

	Log(2, "FreeLevel");

	for (int32_t i = 0; i < num_level_meshes; i++) {
		vbuf = &mesh_vtxbuf[i];
		mesh = *vbuf;

		if (mesh->Buffer) {
			Log(4, "Released %s @ %x", "Mesh VB", mesh->Buffer);
			SYSTEM_FREE(mesh->Buffer);
			mesh->Buffer = nullptr;
		}
	}

	if (room) {
		for (int32_t i = 0; i < number_rooms; i++) {
			r = &room[i];

			if (r->Buffer) {
				Log(4, "Released %s @ %x", "Source VB", r->Buffer);
				SYSTEM_FREE(r->Buffer);
				r->Buffer = nullptr;
			} else if (r->nVerts) {
				// Only a room that HAS vertices and still has no buffer is
				// anomalous. A zero-vertex room legitimately has none:
				// ProcessRoomData allocates `nVerts * sizeof(GFXVERTEX)`, and
				// SYSTEM_MALLOC(0) yields null. Every level has a few - eight
				// in both Movement At The Monastery and its title level - so
				// the old unconditional "Source VB Attempt To Release NULL Ptr"
				// fired 8 times per teardown at error volume while describing
				// entirely correct behaviour: nothing was ever allocated, so
				// nothing was leaked and nothing was freed twice.
				Log(1, "Source VB: room %d has %d verts but no buffer", i, r->nVerts);
			}
		}
	}

	Log(5, "Free Textures");
	FreeTextures();
	Log(5, "Free Lights");
	DXFreeSounds();
	if (OutsideRoomTable)
		SYSTEM_FREE(OutsideRoomTable);
	if (OutsideRoomOffsets)
		SYSTEM_FREE(OutsideRoomOffsets);
	malloc_ptr = malloc_buffer;
	malloc_free = malloc_size;
	reset_virtual_game_malloc_offset();
}

void to_lowercase(char *str) {
	for (int32_t i = 0; str[i]; i++) {
		str[i] = tolower((uint8_t)str[i]);
	}
}

static FILE* T4PFileOpenInternal(const char* name, bool quiet) {
#ifdef _WIN32
	std::string full_path = working_dir_path;
	full_path += name;

	// Convert forward slashes to backslashes on Windows
	for (char& c : full_path) {
		if (c == '/') {
			c = '\\';
		}
	}

	Log(5, "FileOpen - %s", full_path.c_str());
	FILE *file = platform_fopen(full_path.c_str(), "rb");

	if (!file && !quiet)
		Log(1, "Unable To Open %s", full_path.c_str());

	return file;
#else
	// Split path into components
	std::vector<std::string> components;
	const char* start = name;
	while (*start != '\0') {
		// Skip leading slashes
		while (*start == '/') ++start;
		if (*start == '\0') break;

		const char* end = start;
		while (*end != '\0' && *end != '/') ++end;

		components.emplace_back(start, end - start);
		start = end;
	}

	if (components.empty()) {
		if (!quiet) Log(1, "Empty path provided: %s", name);
		return nullptr;
	}

	std::string current_path = working_dir_path;
	// Ensure working directory ends with slash
	if (!current_path.empty() && current_path.back() != '/') {
		current_path += '/';
	}

	// Process each path component
	for (size_t i = 0; i < components.size(); ++i) {
		const std::string& target = components[i];
		bool is_last = (i == components.size() - 1);

		// Convert target component to lowercase
		std::string target_lower = target;
		for (char& c : target_lower) c = tolower(c);

		DIR* dir = opendir(current_path.c_str());
		if (!dir) {
			if (!quiet) Log(1, "Cannot open directory: %s", current_path.c_str());
			return nullptr;
		}

		std::string found_name;
		bool found = false;

		struct dirent* entry;
		while ((entry = readdir(dir)) != nullptr) {
			// Convert directory entry name to lowercase
			std::string entry_name = entry->d_name;
			std::string entry_lower = entry_name;
			for (char& c : entry_lower) c = tolower(c);

			if (entry_lower == target_lower) {
				// For non-last components, verify it's a directory
				if (!is_last) {
					std::string test_path = current_path + entry_name;
					struct stat st;
					if (stat(test_path.c_str(), &st) != 0 || !S_ISDIR(st.st_mode)) {
						continue;
					}
				}

				found = true;
				found_name = entry_name;
				break;
			}
		}
		closedir(dir);

		if (!found) {
			if (!quiet) Log(1, "Component not found: %s in %s", target.c_str(), current_path.c_str());
			return nullptr;
		}

		current_path += found_name;
		if (!is_last) {
			current_path += '/';
		}
	}

	Log(5, "T4PFileOpen - %s", current_path.c_str());
	FILE* file = platform_fopen(current_path.c_str(), "rb");
	if (!file && !quiet) {
		Log(1, "Unable to open %s", current_path.c_str());
	}
	return file;
#endif
}

FILE* T4PFileOpen(const char* name) {
	return T4PFileOpenInternal(name, false);
}

bool T4PFileExists(const char* name) {
	FILE* file = T4PFileOpenInternal(name, true);
	if (!file) {
		return false;
	}
	fclose(file);
	return true;
}

void FileClose(FILE* file) {
	Log(2, "FileClose");
	fclose(file);
}

int32_t FileSize(FILE* file) {
	int32_t size;

	fseek(file, 0, SEEK_END);
	size = ftell(file);
	fseek(file, 0, SEEK_SET);
	return size;
}

size_t T4PLoadFileAtRelativePath(const char* name, char** dest) {
	FILE* file;
	size_t size, count;

	Log(2, "T4PLoadFileAtRelativePath");
	Log(5, "File - %s", name);
	file = T4PFileOpen(name);

	if (!file)
		return false;

	size = FileSize(file);
	// One byte past the file's own length, always written to '\0'. Several
	// callers hand the result straight to a C-string API - game_mod_config.json
	// goes to tiny-json's json_create(), which takes a char* and scans for a
	// terminator - and the allocation used to be exactly FileSize, so those
	// parses read past the end of the block. It never bit only because every
	// config seen so far ends on the root object's '}', where the parser stops.
	// Only the buffer WE allocate gets the extra byte; a caller-supplied one is
	// sized by the caller and must not be written past.
	bool owns_buffer = (*dest == NULL);
	if (owns_buffer)
		*dest = (char*)SYSTEM_MALLOC(size + 1);

	count = fread(*dest, 1, size, file);
	if (owns_buffer)
		(*dest)[count] = '\0';
	Log(5, "Read - %d FileSize - %d", count, size);

	if (count != size) {
		Log(1, "Error Reading File");
		FileClose(file);
		SYSTEM_FREE(*dest);
		return false;
	}

	FileClose(file);

	return size;
}

// Bleed the glyph colour outwards into the transparent padding of a glyph
// atlas, WITHOUT touching alpha. Prerequisite for sampling the page bilinearly.
//
// Measured with T4P_DEBUG_FONT_ATLAS: the classic font page has strictly binary
// alpha (0 or 255, not one intermediate texel) while its RGB spans the full
// luminance range - a hard silhouette with a soft border baked into COLOUR
// inside it. Its transparent texels are alpha 0 with BLACK rgb.
//
// Sampling that bilinearly drags glyph edges toward black while their alpha
// ramps - the classic unpremultiplied-alpha dark fringe, one atlas texel wide.
// It is invisible on ~30px HUD text and glaring on the ~120px title-screen menu,
// where one texel covers several screen pixels; a first attempt at bilinear was
// reverted for exactly that. Filling the padding with the neighbouring glyph
// colour makes the boundary blend colour-with-matching-colour, so only the
// alpha ramps and the edge comes out clean at every size.
//
// Alpha is deliberately left alone: the silhouette must not change.
static void BleedAtlasEdges(uint8_t *pixels, int32_t width, int32_t height, int32_t passes) {
	const size_t count = (size_t)width * (size_t)height;
	std::vector<uint8_t> opaque(count);
	for (size_t i = 0; i < count; i++) {
		opaque[i] = pixels[i * 4 + 3] != 0 ? 1 : 0;
	}

	for (int32_t pass = 0; pass < passes; pass++) {
		std::vector<uint8_t> grown = opaque;
		for (int32_t y = 0; y < height; y++) {
			for (int32_t x = 0; x < width; x++) {
				const size_t i = (size_t)y * width + x;
				if (opaque[i]) {
					continue;
				}
				int32_t r = 0, g = 0, b = 0, n = 0;
				for (int32_t dy = -1; dy <= 1; dy++) {
					for (int32_t dx = -1; dx <= 1; dx++) {
						const int32_t sx = x + dx;
						const int32_t sy = y + dy;
						if (sx < 0 || sy < 0 || sx >= width || sy >= height) {
							continue;
						}
						const size_t j = (size_t)sy * width + sx;
						if (!opaque[j]) {
							continue;
						}
						r += pixels[j * 4 + 0];
						g += pixels[j * 4 + 1];
						b += pixels[j * 4 + 2];
						n++;
					}
				}
				if (!n) {
					continue;
				}
				pixels[i * 4 + 0] = (uint8_t)(r / n);
				pixels[i * 4 + 1] = (uint8_t)(g / n);
				pixels[i * 4 + 2] = (uint8_t)(b / n);
				grown[i] = 1;
			}
		}
		opaque.swap(grown);
	}
}

int32_t ng_force_bump_mapping = -1;

bool BumpMappingOn() {
	// T4P_DEBUG_BUMP_MAPPING=0|1 overrides both, for an A/B of one scene.
	const char* dbg = T4P_GETENV("T4P_DEBUG_BUMP_MAPPING");

	if (dbg && *dbg)
		return atoi(dbg) != 0;

	if (ng_force_bump_mapping >= 0)
		return ng_force_bump_mapping != 0;

	return App.BumpMapping;
}

bool LoadTextures(int32_t RTPages, int32_t OTPages, int32_t BTPages) {
	bgfx::TextureHandle tSurf;
	uint8_t* TextureData;
	int32_t* d;
	char* pData;
	char* pComp;
	char* s;
	int32_t format, skip, nTex, c;
	size_t compressedSize = 0;
	size_t size = 0;
	uint8_t r, g, b, a;

	Log(2, "LoadTextures");
	nTextures = 1;
	format = 0;
	skip = 4;
	format = 1;

	if (format <= 1) {
		compressedSize = size = 0;
		fread(&size, sizeof(uint32_t), 1, level_fp);
		fread(&compressedSize, sizeof(uint32_t), 1, level_fp);

		CompressedData = (char*)SYSTEM_MALLOC(compressedSize);
		if (!CompressedData) {
			platform_fatal_error("Failed to allocate memory!");
			return false;
		}
		FileData = (char*)SYSTEM_MALLOC(size);
		if (!FileData) {
			platform_fatal_error("Failed to allocate memory!");
			return false;
		}

		fread(CompressedData, compressedSize, 1, level_fp);
		NGLevelDecryptBlock(CompressedData, uint32_t(compressedSize), 1);   // 32-bit textures = 1st block
		Decompress(FileData, CompressedData, uint32_t(compressedSize), uint32_t(size));

		// The 16-bit textures are the 2nd block; skipped, but it still counts.
		compressedSize = size = 0;
		fread(&size, sizeof(uint32_t), 1, level_fp);
		fread(&compressedSize, sizeof(uint32_t), 1, level_fp);
		fseek(level_fp, uint32_t(compressedSize), SEEK_CUR);
		SYSTEM_FREE(CompressedData);
	} else {
		compressedSize = size = 0;
		fread(&size, sizeof(uint32_t), 1, level_fp);
		fread(&compressedSize, sizeof(uint32_t), 1, level_fp);
		fseek(level_fp, uint32_t(compressedSize), SEEK_CUR);

		compressedSize = size = 0;
		fread(&size, sizeof(uint32_t), 1, level_fp);
		fread(&compressedSize, sizeof(uint32_t), 1, level_fp);

		CompressedData = (char*)SYSTEM_MALLOC(compressedSize);
		FileData = (char*)SYSTEM_MALLOC(size);
		fread(CompressedData, compressedSize, 1, level_fp);
		Decompress(FileData, CompressedData, uint32_t(compressedSize), uint32_t(size));
		SYSTEM_FREE(CompressedData);
	}

	pData = FileData;
	T4PCompassKeepPages((const uint8_t*)FileData, (size_t)(RTPages + OTPages + BTPages) * skip * 0x10000);

	Log(5, "RTPages %d", RTPages);
	size = RTPages * skip * 0x10000;
	TextureData = (uint8_t*)SYSTEM_MALLOC(size);
	memcpy(TextureData, FileData, size);
	FileData += size;
	S_LoadBar();

	for (int32_t i = 0; i < RTPages; i++) {
		Textures = (TEXTURE*)AddStruct(Textures, nTextures, sizeof(TEXTURE));
		nTex = nTextures;
		nTextures++;
		tSurf = CreateTexturePage(App.TextureSize, App.TextureSize, 0, (int32_t*)(TextureData + (i * skip * 0x10000)), 0, format);
		Textures[nTex].tex = tSurf;
		Textures[nTex].width = App.TextureSize;
		Textures[nTex].height = App.TextureSize;
		Textures[nTex].bump = 0;
	}

	SYSTEM_FREE(TextureData);

	Log(5, "OTPages %d", OTPages);
	size = OTPages * skip * 0x10000;
	TextureData = (uint8_t*)SYSTEM_MALLOC(size);
	memcpy(TextureData, FileData, size);
	FileData += size;
	S_LoadBar();

	for (int32_t i = 0; i < OTPages; i++) {
		Textures = (TEXTURE*)AddStruct(Textures, nTextures, sizeof(TEXTURE));
		nTex = nTextures;
		nTextures++;
		tSurf = CreateTexturePage(App.TextureSize, App.TextureSize, 0, (int32_t*)(TextureData + (i * skip * 0x10000)), 0, format);
		Textures[nTex].tex = tSurf;
		Textures[nTex].width = App.TextureSize;
		Textures[nTex].height = App.TextureSize;
		Textures[nTex].bump = 0;
	}

	SYSTEM_FREE(TextureData);
	S_LoadBar();

	Log(5, "BTPages %d", BTPages);

	if (BTPages) {
		size = BTPages * skip * 0x10000;
		TextureData = (uint8_t*)SYSTEM_MALLOC(size);
		memcpy(TextureData, FileData, size);
		FileData += size;

		for (int32_t i = 0; i < BTPages; i++) {
			if (i < (BTPages >> 1))
				tSurf = CreateTexturePage(App.TextureSize, App.TextureSize, 0, (int32_t*)(TextureData + (i * skip * 0x10000)), 0, format);
			else {
				if (!BumpMappingOn())
					break;

				tSurf = CreateTexturePage(App.BumpMapSize, App.BumpMapSize, 0, (int32_t*)(TextureData + (i * skip * 0x10000)), 0, format);
			}

			Textures = (TEXTURE*)AddStruct(Textures, nTextures, sizeof(TEXTURE));
			nTex = nTextures;
			nTextures++;

			Textures[nTex].tex = tSurf;

			if (i < (BTPages >> 1)) {
				Textures[nTex].width = App.TextureSize;
				Textures[nTex].height = App.TextureSize;
			} else {
				Textures[nTex].width = App.BumpMapSize;
				Textures[nTex].height = App.BumpMapSize;
			}

			Textures[nTex].bump = 1;
			Textures[nTex].bumptpage = nTex + (BTPages >> 1);
		}

		SYSTEM_FREE(TextureData);

		Log(2, "LoadTextures: %d bump-mapped texture pages; bump mapping is %s (%s)", BTPages >> 1,
		    BumpMappingOn() ? "on" : "off",
		    T4P_GETENV("T4P_DEBUG_BUMP_MAPPING") ? "T4P_DEBUG_BUMP_MAPPING" :
		    ng_force_bump_mapping >= 0 ? "the script's ForceBumpMapping=" : "the BumpMapping setting");
	}

	// DO NOT free pData here. It is the whole decompressed 32-bit texture chunk
	// (room pages, then object pages, 0x40000 bytes each), and a TRNG level can
	// hide its font's glyph table in one of those pages - see
	// game/trng/trng_font.cpp. We cannot extract it yet: the block's address
	// comes from the FONT_GRAPHICS sprite, and sprites are not loaded until
	// LoadSprites, well after this. The real engine has the same problem and
	// solves it the same way, by keeping a copy of texture memory
	// (GlobTomb4.pMemoriaTexture).
	//
	// So hand ownership to the globals below; LoadLevel frees them immediately
	// after LoadSprites. Nothing is copied - this only delays a free - but it
	// does hold the chunk (~32 MB on a big level) across room and object
	// loading, which is why it is released as soon as the font is read rather
	// than at the end of the level load.
	NGReleaseRetainedTexturePages();
	ng_retained_texture_pages = (uint8_t*)pData;
	ng_retained_texture_page_count = RTPages + OTPages + BTPages;

	compressedSize = size = 0;
	fread(&size, sizeof(uint32_t), 1, level_fp);
	fread(&compressedSize, sizeof(uint32_t), 1, level_fp);

	CompressedData = (char*)SYSTEM_MALLOC(compressedSize);
	FileData = (char*)SYSTEM_MALLOC(size);
	fread(CompressedData, compressedSize, 1, level_fp);
	NGLevelDecryptBlock(CompressedData, uint32_t(compressedSize), 3);   // font/sky pages = 3rd block
	Decompress(FileData, CompressedData, uint32_t(compressedSize), uint32_t(size));
	SYSTEM_FREE(CompressedData);

	pData = FileData;
	TextureData = (uint8_t*)SYSTEM_MALLOC(0x40000);

	if (!gfCurrentLevel) {	//main menu logo
		const char *logo_pak_path = nullptr;

		pComp = 0;
		CompressedData = 0;

		if (Gameflow->Language == US)
			logo_pak_path = "data/uslogo.pak";
		else if (Gameflow->Language == GERMAN)
			logo_pak_path = "data/grlogo.pak";
		else if (Gameflow->Language == FRENCH)
			logo_pak_path = "data/frlogo.pak";
		else
			logo_pak_path = "data/uklogo.pak";

		size = T4PLoadFileAtRelativePath(logo_pak_path, &CompressedData);
		if (size == 0 || size >= UINT32_MAX) {
			logo_pak_path = "data/uklogo.pak";
			// Fallback to uklogo.pak if the corresponding logo failed to load.
			size = T4PLoadFileAtRelativePath(logo_pak_path, &CompressedData);
			if (size == 0 || size >= UINT32_MAX) {
				platform_fatal_error("Failed to load %s", logo_pak_path);
				return false;
			}
		}

		pComp = (char*)SYSTEM_MALLOC(*(int32_t*)CompressedData);
		Decompress(pComp, CompressedData + 4, uint32_t((size - 4) & 0xffffffff), *(int32_t*)CompressedData);
		SYSTEM_FREE(CompressedData);

		for (int32_t i = 0; i < 2; i++) {
			s = pComp + (i * 768);
			d = (int32_t*)TextureData;

			for (int32_t y = 0; y < 256; y++) {
				for (int32_t x = 0; x < 256; x++) {
					b = *(s + (x * 3) + (y * 0x600));
					g = *(s + (x * 3) + (y * 0x600) + 1);
					r = *(s + (x * 3) + (y * 0x600) + 2);
					a = -1;

					if (!r && !b && !g)
						a = 0;

					c = RGBA(r, g, b, a);
					*d++ = c;
				}
			}

			Textures = (TEXTURE*)AddStruct(Textures, nTextures, sizeof(TEXTURE));
			nTex = nTextures;
			nTextures++;
			tSurf = CreateTexturePage(256, 256, 0, (int32_t*)TextureData, 0, 0);
			Textures[nTex].tex = tSurf;
			Textures[nTex].width = 256;
			Textures[nTex].height = 256;
			Textures[nTex].bump = 0;
		}

		SYSTEM_FREE(pComp);
	}

	//font
	memcpy(TextureData, FileData, 0x40000);
	FileData += 0x40000;

	// The colour of this page's letters, through the table the classic path
	// draws them with (InitFont has already run for this level) - what a
	// neutral CL_WHITE text shows in the original when the level has no
	// FONT_GRAPHICS font (game/trng/trng_font.h, log 976).
	NGTextMeasureFontPageGlyphColour((const uint8_t *)TextureData,
	                                 get_game_mod_level_font_info(gfCurrentLevel)->custom_font_table);


	// T4P_DEBUG_FONT_ATLAS - what is actually in the glyph atlas? Decides
	// whether text can be smoothed at all by filtering: an atlas whose alpha is
	// binary has hard glyph edges by construction and only filtering can soften
	// them, whereas antialiased alpha means the softness is already in the asset
	// and something in our pipeline is discarding it.
	if (T4P_GETENV("T4P_DEBUG_FONT_ATLAS")) {
		const uint8_t *px = (const uint8_t *)TextureData;
		int32_t a_zero = 0, a_full = 0, a_mid = 0;
		int32_t rgb_levels[8] = {};
		for (int32_t i = 0; i < 256 * 256; i++) {
			uint8_t a = px[i * 4 + 3];
			if (a == 0)        a_zero++;
			else if (a == 255) a_full++;
			else               a_mid++;
			// luminance spread of the OPAQUE texels: a binary-alpha font can
			// still be antialiased in COLOUR (dark border baked into rgb).
			if (a != 0) {
				int32_t lum = (px[i * 4 + 0] + px[i * 4 + 1] + px[i * 4 + 2]) / 3;
				rgb_levels[lum >> 5]++;
			}
		}
		fprintf(stderr, "FONT_ATLAS: 256x256  alpha: zero=%d full=%d INTERMEDIATE=%d\n", a_zero, a_full, a_mid);
		fprintf(stderr, "FONT_ATLAS: opaque-texel luminance buckets (0-31,32-63,...): %d %d %d %d %d %d %d %d\n",
		        rgb_levels[0], rgb_levels[1], rgb_levels[2], rgb_levels[3],
		        rgb_levels[4], rgb_levels[5], rgb_levels[6], rgb_levels[7]);

		// Also dump the page itself. "Is our text jagged?" and "are we even
		// drawing the same glyphs the original does?" are different questions,
		// and only looking at the atlas answers the second.
		if (const char *dump_path = T4P_GETENV("T4P_DEBUG_FONT_ATLAS_DUMP")) {
			FILE *f = fopen(dump_path, "wb");
			if (f) {
				fwrite(TextureData, 1, 256 * 256 * 4, f);
				fclose(f);
				fprintf(stderr, "FONT_ATLAS: raw BGRA8 256x256 written to %s\n", dump_path);
			}
		}
		fflush(stderr);
	}

	Textures = (TEXTURE*)AddStruct(Textures, nTextures, sizeof(TEXTURE));
	nTex = nTextures;
	nTextures++;

	// Bleed first, THEN sample bilinearly - the two go together. Bilinear alone
	// was tried and reverted: it smoothed HUD text but put a chunky dark fringe
	// on the title-screen menu, because the padding this bleed fills was black.
	// See BleedAtlasEdges for the measurement behind it.
	//
	// ONE pass, not two. Bilinear's footprint is a single texel, so one is all
	// it can sample; a second pass only pushes the glyph's dark border colour
	// further into the padding, which the filter then smears into a wider, more
	// obvious dark halo - visible as a chunkier drop shadow on the big menu
	// text. More bleed is not better.
	BleedAtlasEdges((uint8_t*)TextureData, 256, 256, 1);
	tSurf = CreateTexturePage(256, 256, 0, (int32_t*)TextureData, RGB_Swizzle, 0, true);

	Textures[nTex].tex = tSurf;
	Textures[nTex].width = 256;
	Textures[nTex].height = 256;
	Textures[nTex].bump = 0;

	//sky
	memcpy(TextureData, FileData, 0x40000);
	FileData += 0x40000;

	Textures = (TEXTURE*)AddStruct(Textures, nTextures, sizeof(TEXTURE));
	nTex = nTextures;
	nTextures++;

	tSurf = CreateTexturePage(256, 256, 0, (int32_t*)TextureData, RGB_Swizzle, 0);

	Textures[nTex].tex = tSurf;
	Textures[nTex].width = 256;
	Textures[nTex].height = 256;
	Textures[nTex].bump = 0;

	if (T4P_GETENV("T4P_DEBUG_PRINT_NTEXTURES")) {
		fprintf(stderr, "T4P_DEBUG_PRINT_NTEXTURES: nTextures=%d (font=%d, sky=%d)\n", nTextures, nTextures - 2, nTextures - 1);
		fflush(stderr);
	}

	SYSTEM_FREE(TextureData);
	SYSTEM_FREE(pData);
	return true;
}

bool LoadRooms() {
	ROOM_INFO* r;
	int32_t size, nDoors;

	Log(2, "LoadRooms");
	wibble = 0;
	NumLevelFogBulbs = 0;
	FileData += sizeof(int32_t);
	number_rooms = *(int16_t*)FileData;
	FileData += sizeof(int16_t);
	Log(7, "Number Of Rooms %d", number_rooms);

	if (number_rooms < 0 || number_rooms > 1024) {
		Log(1, "Incorrect Number Of Rooms");
		return false;
	}

	room = (ROOM_INFO*)game_malloc(number_rooms * sizeof(ROOM_INFO));
	increment_virtual_game_malloc_offset(number_rooms * 148);

	if (!room) {
		return false;
	}

	for (int32_t i = 0; i < number_rooms; i++) {
		r = &room[i];

		r->x = *(int32_t*)FileData;
		FileData += sizeof(int32_t);

		r->y = 0;

		r->z = *(int32_t*)FileData;
		FileData += sizeof(int32_t);

		r->minfloor = *(int32_t*)FileData;
		FileData += sizeof(int32_t);

		r->maxceiling = *(int32_t*)FileData;
		FileData += sizeof(int32_t);

		size = *(int32_t*)FileData;
		FileData += sizeof(int32_t);
		r->data = (int16_t*)game_malloc(size * sizeof(int16_t));
		increment_virtual_game_malloc_offset(size * sizeof(int16_t));

		memcpy(r->data, FileData, size * sizeof(int16_t));
		FileData += size * sizeof(int16_t);

		nDoors = *(int16_t*)FileData;
		FileData += sizeof(int16_t);

		if (nDoors) {
			r->door = (int16_t*)game_malloc((16 * nDoors + 1) * sizeof(int16_t));
			increment_virtual_game_malloc_offset((16 * nDoors + 1) * sizeof(int16_t));

			r->door[0] = (int16_t)nDoors;
			memcpy(r->door + 1, FileData, 16 * nDoors * sizeof(int16_t));
			FileData += 16 * nDoors * sizeof(int16_t);
		} else {
			r->door = 0;
		}

		r->x_size = *(int16_t*)FileData;
		FileData += sizeof(int16_t);

		r->y_size = *(int16_t*)FileData;
		FileData += sizeof(int16_t);

		size = r->x_size * r->y_size * sizeof(FLOOR_INFO);
		r->floor = (FLOOR_INFO*)game_malloc(size);
		increment_virtual_game_malloc_offset(r->x_size * r->y_size * 8);

		memcpy(r->floor, FileData, size);
		FileData += size;

		r->ambient = *(int32_t*)FileData;
		FileData += sizeof(int32_t);

		r->num_lights = *(int16_t*)FileData;
		FileData += sizeof(int16_t);

		if (r->num_lights) {
			size = sizeof(LIGHTINFO) * r->num_lights;
			r->light = (LIGHTINFO*)game_malloc(size);
			increment_virtual_game_malloc_offset(46 * r->num_lights);

			memcpy(r->light, FileData, size);
			FileData += size;
		} else {
			r->light = 0;
		}

		r->num_meshes = *(int16_t*)FileData;
		FileData += sizeof(int16_t);

		if (r->num_meshes) {
			size = sizeof(MESH_INFO) * r->num_meshes;
			r->mesh = (MESH_INFO*)game_malloc(size);
			// 20 bytes a static in the exe (0x472EFA: n * 5 * 4); this said 22 (log 1134).
			increment_virtual_game_malloc_offset(20 * r->num_meshes);
			memcpy(r->mesh, FileData, size);
			FileData += size;

			if (ng_level_info[gfCurrentLevel].is_ngle_level) {
				for (int32_t j = 0; j < r->num_meshes; j++) {
					r->mesh[j].Flags |= 1;
				}
			} else {
				for (int32_t j = 0; j < r->num_meshes; j++) {
					r->mesh[j].Flags = 1;
				}
			}

			// T4P_DEBUG_STATIC_OCB="<level>:<room>:<mesh>:<flags>" - that static of
			// that level gets those OCB flags (hex or decimal; bit 0, "visible", is
			// kept on), as if the author had set them: a mine (0x80) in a water
			// room, which no installed level has (log 1179).
			if (const char* spec = T4P_GETENV("T4P_DEBUG_STATIC_OCB")) {
				int32_t lv = -1, rn = -1, mi = -1;
				uint32_t fl = 0;

				if (sscanf(spec, "%d:%d:%d:%i", &lv, &rn, &mi, (int32_t*)&fl) == 4 && lv == gfCurrentLevel &&
				        rn == i && mi >= 0 && mi < r->num_meshes) {
					r->mesh[mi].Flags = (int16_t)(fl | 1);
					fprintf(stderr, "T4P_DEBUG_STATIC_OCB: level %d room %d mesh %d slot %d flags 0x%04x\n", lv, rn, mi,
					        (int32_t)r->mesh[mi].static_number, (uint32_t)(uint16_t)r->mesh[mi].Flags);
				}
			}
		} else {
			r->mesh = 0;
		}

		r->flipped_room = *(int16_t*)FileData;
		FileData += sizeof(int16_t);

		r->flags = *(int16_t*)FileData;
		FileData += sizeof(int16_t);

		r->MeshEffect = *(int8_t*)FileData;
		FileData += sizeof(int8_t);

		r->ReverbType = *(int8_t*)FileData;
		FileData += sizeof(int8_t);

		r->FlipNumber = *(int8_t*)FileData;
		FileData += sizeof(int8_t);

		r->left = 0x7FFF;
		r->top = 0x7FFF;
		r->bound_active = 0;
		r->right = 0;
		r->bottom = 0;
		r->item_number = NO_ITEM;
		r->fx_number = NO_ITEM;
		// What tomb4.exe's ProcessRoomData (0x46F8D0, with 0x471370) takes from
		// game_malloc for this room, for the simulated offset of the item array
		// (log 1134). Nothing for a room without vertices; else 12 bytes a vertex,
		// 12 a face (quads and triangles), 12 a vertex, twice 4 a vertex, and 86 a
		// light. The counts as the file has them: data[0] vertices of 6 words, a
		// quad count, quads of 5 words, a triangle count.
		if (r->data[0]) {
			const int32_t nv = r->data[0];
			const int32_t nq = r->data[1 + 6 * nv];
			const int32_t nt = r->data[2 + 6 * nv + 5 * nq];

			increment_virtual_game_malloc_offset((size_t)nv * 12);
			increment_virtual_game_malloc_offset((size_t)(nq + nt) * 12);
			increment_virtual_game_malloc_offset((size_t)nv * 12);
			increment_virtual_game_malloc_offset((size_t)nv * 4);
			increment_virtual_game_malloc_offset((size_t)nv * 4);

			if (r->num_lights)
				increment_virtual_game_malloc_offset((size_t)r->num_lights * 86);
		}
		ProcessRoomData(r, using_multi_color_fog_bulbs);
	}

	BuildOutsideTable();
	size = *(int32_t*)FileData;
	FileData += sizeof(int32_t);
	floor_data = (int16_t*)game_malloc(2 * size);
	num_floor_data = size;
	increment_virtual_game_malloc_offset(2 * size);
	memcpy(floor_data, FileData, 2 * size);
	FileData += sizeof(int16_t) * size;
	Log(0, "Floor Data Size %d @ %x", size, floor_data);
	return true;
}

bool LoadObjects() {
	OBJECT_INFO* obj;
	STATIC_INFO* stat;
	int16_t** mesh;
	int16_t** mesh_size;
	int32_t size, num, slot;

	Log(2, "LoadObjects");
	memset(objects, 0, sizeof(objects));
	memset(static_objects, 0, sizeof(STATIC_INFO) * NUMBER_STATIC_OBJECTS);
	memset(static_object_loaded, 0, sizeof(bool) * NUMBER_STATIC_OBJECTS);

	size = *(int32_t*)FileData;
	if (size <= 0) {
		return false;
	}

	FileData += sizeof(int32_t);
	if (size <= 0) {
		return false;
	}

	mesh_base = (int16_t*)game_malloc(size * sizeof(int16_t));
	increment_virtual_game_malloc_offset(size * sizeof(int16_t));

	memcpy(mesh_base, FileData, size * sizeof(int16_t));
	FileData += size * sizeof(int16_t);

	size = *(int32_t*)FileData;
	FileData += sizeof(int32_t);

	meshes = (int16_t**)game_malloc(2 * size * sizeof(int16_t*));
	increment_virtual_game_malloc_offset(2 * size * 4);

#if INTPTR_MAX == INT64_MAX
	{
		int32_t read_amount = 0;
		for (int32_t i = 0; i < size; i++) {
			meshes[i] = (int16_t *)(*(uint32_t*)FileData);
			FileData += sizeof(uint32_t);

			read_amount += sizeof(uint32_t);
		}
	}
#elif INTPTR_MAX == INT32_MAX
	{
		int32_t read_amount = size * sizeof(int16_t*);
		memcpy(meshes, FileData, read_amount);
		FileData += read_amount;
	}
#else
	#error Unknown pointer size or missing size macros!
#endif

	for (int32_t i = 0; i < size; i++) {
		meshes[i] = mesh_base + (size_t)meshes[i] / 2;
	}

	num_meshes = size;

	num_anims = *(int32_t*)FileData;
	FileData += sizeof(int32_t);
	anims = (ANIM_STRUCT*)game_malloc(sizeof(ANIM_STRUCT) * num_anims);
	increment_virtual_game_malloc_offset(40 * num_anims);
#if INTPTR_MAX == INT64_MAX
	size_t remaining_struct_size = sizeof(ANIM_STRUCT) - sizeof(size_t);

	for (int32_t i = 0; i < num_anims; i++) {
		anims[i].frame_ptr = (int16_t *)size_t(*(uint32_t*)FileData);
		FileData += sizeof(uint32_t);

		void *offset_ptr = &anims[i].interpolation;

		memcpy(offset_ptr, FileData, remaining_struct_size);
		FileData += remaining_struct_size;
	}
#elif INTPTR_MAX == INT32_MAX
	memcpy(anims, FileData, sizeof(ANIM_STRUCT) * num_anims);
	FileData += sizeof(ANIM_STRUCT) * num_anims;
#else
	#error Unknown pointer size or missing size macros!
#endif

	size = *(int32_t*)FileData;
	FileData += sizeof(int32_t);
	changes = (CHANGE_STRUCT*)game_malloc(sizeof(CHANGE_STRUCT) * size);
	increment_virtual_game_malloc_offset(6 * size);

	memcpy(changes, FileData, sizeof(CHANGE_STRUCT) * size);
	FileData += sizeof(CHANGE_STRUCT) * size;

	size = *(int32_t*)FileData;
	FileData += sizeof(int32_t);
	ranges = (RANGE_STRUCT*)game_malloc(sizeof(RANGE_STRUCT) * size);
	increment_virtual_game_malloc_offset(8 * size);

	memcpy(ranges, FileData, sizeof(RANGE_STRUCT) * size);
	FileData += sizeof(RANGE_STRUCT) * size;

	size = *(int32_t*)FileData;
	FileData += sizeof(int32_t);
	commands = (int16_t*)game_malloc(sizeof(int16_t) * size);
	num_command_words = size;
	increment_virtual_game_malloc_offset(sizeof(int16_t) * size);

	memcpy(commands, FileData, sizeof(int16_t) * size);
	FileData += sizeof(int16_t) * size;

	size = *(int32_t*)FileData;
	FileData += sizeof(int32_t);
	bones = (int32_t*)game_malloc(sizeof(int32_t) * size);
	num_bones = size;
	increment_virtual_game_malloc_offset(sizeof(int32_t) * size);

	memcpy(bones, FileData, sizeof(int32_t) * size);
	FileData += sizeof(int32_t) * size;

	size = *(int32_t*)FileData;
	FileData += sizeof(int32_t);
	frames = (int16_t*)game_malloc(sizeof(int16_t) * size);
	num_frame_words = size;
	increment_virtual_game_malloc_offset(sizeof(int16_t) * size);

	memcpy(frames, FileData, sizeof(int16_t) * size);
	FileData += sizeof(int16_t) * size;

	for (int32_t i = 0; i < num_anims; i++) {
		anims[i].frame_ptr = (int16_t*)((size_t)anims[i].frame_ptr + (size_t)frames);
	}

	num = *(int32_t*)FileData;
	FileData += sizeof(int32_t);

	for (int32_t i = 0; i < num; i++) {
		slot = *(int32_t*)FileData;
		FileData += sizeof(int32_t);
		obj = &objects[slot];

		obj->nmeshes = *(int16_t*)FileData;
		FileData += sizeof(int16_t);

		obj->mesh_index = *(int16_t*)FileData;
		FileData += sizeof(int16_t);

		obj->bone_index = *(int32_t*)FileData;
		FileData += sizeof(int32_t);

		obj->frame_base = (int16_t*)(*(size_t*)FileData);
		FileData += sizeof(uint32_t);

		obj->anim_index = *(int16_t*)FileData;
		FileData += sizeof(int16_t);

		obj->loaded = 1;
	}

	// T4P_DEBUG_LEND_MODEL="<slot>:<source slot>[,...]" (log 1102): give a slot the
	// level does not carry another slot's model (meshes, skeleton, animations), as if
	// the level had it - before any set-up, so the slot's own routines are set up on
	// it. To run an object no installed level carries (TRNG's mini-sub, 486) on a
	// stand-in body. The skeleton is SHARED with the source: bone flags a set-up adds
	// reach the source's items too. Test runs only.
	if (const char* dbg_lend = T4P_GETENV("T4P_DEBUG_LEND_MODEL")) {
		for (const char* p = dbg_lend; p && *p; p = strchr(p, ',') ? strchr(p, ',') + 1 : NULL) {
			int32_t dst = -1, src = -1;

			if (sscanf(p, "%d:%d", &dst, &src) == 2 && dst >= 0 && dst < NUMBER_OBJECTS && src >= 0 &&
			        src < NUMBER_OBJECTS && objects[src].loaded && !objects[dst].loaded) {
				objects[dst].nmeshes = objects[src].nmeshes;
				objects[dst].mesh_index = objects[src].mesh_index;
				objects[dst].bone_index = objects[src].bone_index;
				objects[dst].frame_base = objects[src].frame_base;
				objects[dst].anim_index = objects[src].anim_index;
				objects[dst].loaded = 1;
				fprintf(stderr, "T4P_DEBUG_LEND_MODEL: slot %d gets slot %d's model (%d meshes, animations from %d)\n", dst,
				        src, (int32_t)objects[src].nmeshes, (int32_t)objects[src].anim_index);
			}
		}
	}

	CreateSkinningData();

	for (int32_t i = 0; i < NUMBER_OBJECTS; i++) {
		obj = &objects[i];
		obj->mesh_index *= 2;
	}

	mesh = meshes;
	mesh_size = &meshes[num_meshes];
	memcpy(mesh_size, mesh, num_meshes * sizeof(int16_t *));

	for (int32_t i = 0; i < num_meshes; i++) {
		*mesh++ = *mesh_size;
		*mesh++ = *mesh_size;
		mesh_size++;
	}

	InitialiseObjects();

	num = *(int32_t*)FileData;	//statics
	FileData += sizeof(int32_t);

	for (int32_t i = 0; i < num; i++) {
		slot = *(int32_t*)FileData;
		FileData += sizeof(int32_t);
		stat = &static_objects[slot];
		static_object_loaded[slot] = true;

		stat->mesh_number = *(int16_t*)FileData;
		FileData += sizeof(int16_t);

		memcpy(&stat->x_minp, FileData, 6 * sizeof(int16_t));
		FileData += 6 * sizeof(int16_t);

		memcpy(&stat->x_minc, FileData, 6 * sizeof(int16_t));
		FileData += 6 * sizeof(int16_t);

		stat->flags = *(int16_t*)FileData;
		FileData += sizeof(int16_t);
	}

	for (int32_t i = 0; i < NUMBER_STATIC_OBJECTS; i++) {
		stat = &static_objects[i];
		stat->mesh_number *= 2;
	}

	ProcessMeshData(num_meshes * 2);
	return true;
}

bool LoadSprites() {
	STATIC_INFO* stat;
	OBJECT_INFO* obj;
	SPRITESTRUCT* sptr;
	PHDSPRITESTRUCT sprite;
	int32_t num_sprites, num_slots, slot;

	Log(2, "LoadSprites");
	FileData += 3;
	num_sprites = *(int32_t*)FileData;
	FileData += sizeof(int32_t);
	spriteinfo = (SPRITESTRUCT*)game_malloc(sizeof(SPRITESTRUCT) * num_sprites);
	spriteinfo_count = num_sprites;
	increment_virtual_game_malloc_offset(24 * num_sprites);

	for (int32_t i = 0; i < num_sprites; i++) {
		sptr = &spriteinfo[i];
		memcpy(&sprite, FileData, sizeof(PHDSPRITESTRUCT));
		FileData += sizeof(PHDSPRITESTRUCT);
		sptr->height = sprite.height;
		sptr->offset = sprite.offset;
		sptr->tpage = sprite.tpage;
		sptr->width = sprite.width;
		sptr->x1 = float((sprite.x1) * (1.0F / 256.0F));
		sptr->y1 = float((sprite.y1) * (1.0F / 256.0F));
		sptr->x2 = float((sprite.x2) * (1.0F / 256.0F));
		sptr->y2 = float((sprite.y2) * (1.0F / 256.0F));
		sptr->x1 += (1.0F / 256.0F);
		sptr->y1 += (1.0F / 256.0F);
		sptr->x2 -= (1.0F / 256.0F);
		sptr->y2 -= (1.0F / 256.0F);
		sptr->tpage++;
	}

	num_slots = *(int32_t*)FileData;
	FileData += sizeof(int32_t);

	if (num_slots <= 0) {
		return true;
	}

	for (int32_t i = 0; i < num_slots; i++) {
		slot = *(int32_t*)FileData;
		FileData += sizeof(int32_t);

		if (slot >= NUMBER_OBJECTS) {
			slot -= NUMBER_OBJECTS;
			stat = &static_objects[slot];
			static_object_loaded[slot] = true;
			stat->mesh_number = *(int16_t*)FileData;
			FileData += sizeof(int16_t);
			stat->mesh_number = *(int16_t*)FileData;
			FileData += sizeof(int16_t);
		} else {
			obj = &objects[slot];
			obj->nmeshes = *(int16_t*)FileData;
			FileData += sizeof(int16_t);
			obj->mesh_index = *(int16_t*)FileData;
			FileData += sizeof(int16_t);
			obj->loaded = 1;
		}
	}

	return true;
}

bool LoadCameras() {
	Log(2, "LoadCameras");
	number_cameras = *(int32_t*)FileData;
	FileData += sizeof(int32_t);

	// One record more than the level has: the camera Plugin_Drones makes for itself (log 1318).
	camera.fixed = (OBJECT_VECTOR*)game_malloc((number_cameras + 1) * sizeof(OBJECT_VECTOR));
	memset(&camera.fixed[number_cameras], 0, sizeof(OBJECT_VECTOR));

	if (number_cameras) {
		increment_virtual_game_malloc_offset(16 * number_cameras);

		memcpy(camera.fixed, FileData, number_cameras * sizeof(OBJECT_VECTOR));
		FileData += number_cameras * sizeof(OBJECT_VECTOR);
	}

	number_spotcams = *(int16_t*)FileData;
	FileData += sizeof(int32_t);				//<<---- look at me

	if (number_spotcams) {
		memcpy(SpotCam, FileData, number_spotcams * sizeof(SPOTCAM));
		FileData += number_spotcams * sizeof(SPOTCAM);
	}

	return true;
}

bool LoadSoundEffects() {
	Log(2, "LoadSoundEffects");
	number_sound_effects = *(int32_t*)FileData;
	FileData += sizeof(int32_t);
	Log(8, "Number of SFX %d", number_sound_effects);

	if (number_sound_effects) {
		sound_effects = (OBJECT_VECTOR*)game_malloc(number_sound_effects * sizeof(OBJECT_VECTOR));
		increment_virtual_game_malloc_offset(16 * number_sound_effects);
		memcpy(sound_effects, FileData, number_sound_effects * sizeof(OBJECT_VECTOR));
		FileData += number_sound_effects * sizeof(OBJECT_VECTOR);
	}

	return true;
}

bool LoadBoxes() {
	BOX_INFO* box;
	int32_t size;

	Log(2, "LoadBoxes");
	num_boxes = *(int32_t*)FileData;
	FileData += sizeof(int32_t);

	boxes = (BOX_INFO*)game_malloc(sizeof(BOX_INFO) * num_boxes);
	increment_virtual_game_malloc_offset(8 * num_boxes);

	memcpy(boxes, FileData, sizeof(BOX_INFO) * num_boxes);
	FileData += sizeof(BOX_INFO) * num_boxes;

	size = *(int32_t*)FileData;
	FileData += sizeof(int32_t);
	overlap = (uint16_t*)game_malloc(sizeof(uint16_t) * size);
	num_overlaps = size;
	increment_virtual_game_malloc_offset(sizeof(uint16_t) * size);

	memcpy(overlap, FileData, sizeof(uint16_t) * size);
	FileData += sizeof(uint16_t) * size;

	for (int32_t i = 0; i < 2; i++) {
		for (int32_t j = 0; j < 4; j++) {
			ground_zone[j][i] = (int16_t*)game_malloc(sizeof(int16_t) * num_boxes);
			increment_virtual_game_malloc_offset(sizeof(int16_t) * num_boxes);

			memcpy(ground_zone[j][i], FileData, sizeof(int16_t) * num_boxes);
			FileData += sizeof(int16_t) * num_boxes;
		}

		ground_zone[4][i] = (int16_t*)game_malloc(sizeof(int16_t) * num_boxes);
		increment_virtual_game_malloc_offset(sizeof(int16_t) * num_boxes);

		memcpy(ground_zone[4][i], FileData, sizeof(int16_t) * num_boxes);
		FileData += sizeof(int16_t) * num_boxes;
	}

	for (int32_t i = 0; i < num_boxes; i++) {
		box = &boxes[i];

		if (box->overlap_index & BLOCKABLE) {
			box->overlap_index |= BLOCKED;
		} else if (gfLevelFlags & GF_TRAIN && box->height > -CLICK_SIZE) {
			box->overlap_index |= (BLOCKED|BLOCKABLE);
		}
	}

	return true;
}

bool LoadAnimatedTextures() {
	int32_t num_anim_ranges;

	num_anim_ranges = *(int32_t*)FileData;
	FileData += sizeof(int32_t);
	aranges = (int16_t*)game_malloc(num_anim_ranges * 2);
	increment_virtual_game_malloc_offset(num_anim_ranges * 2);

	memcpy(aranges, FileData, num_anim_ranges * 2);
	FileData += num_anim_ranges * sizeof(int16_t);
	num_anim_range_words = num_anim_ranges;
	nAnimUVRanges = *(int8_t*)FileData;
	FileData += sizeof(int8_t);
	return true;
}

bool LoadTextureInfos() {
	TEXTURESTRUCT* t;
	PHDTEXTURESTRUCT tex;
	int32_t val;

	Log(2, "LoadTextureInfos");
	FileData += 3;

	val = *(int32_t*)FileData;
	FileData += sizeof(int32_t);
	Log(5, "Texture Infos : %d", val);
	num_textinfo = val;
	textinfo = (TEXTURESTRUCT*)game_malloc(val * sizeof(TEXTURESTRUCT));
	increment_virtual_game_malloc_offset(val * 38);

	for (int32_t i = 0; i < val; i++) {
		t = &textinfo[i];
		memcpy(&tex, FileData, sizeof(PHDTEXTURESTRUCT));
		FileData += sizeof(PHDTEXTURESTRUCT);
		t->drawtype = tex.drawtype;
		t->tpage = tex.tpage & 0x7FFF;
		t->flag = tex.tpage ^ (tex.tpage ^ tex.flag) & 0x7FFF;
		t->u1 = float(tex.u1) * (1.0F / 65535.0F);
		t->v1 = float(tex.v1) * (1.0f / 65535.0F);
		t->u2 = float(tex.u2) * (1.0f / 65535.0F);
		t->v2 = float(tex.v2) * (1.0f / 65535.0F);
		t->u3 = float(tex.u3) * (1.0f / 65535.0F);
		t->v3 = float(tex.v3) * (1.0f / 65535.0F);
		t->u4 = float(tex.u4) * (1.0f / 65535.0F);
		t->v4 = float(tex.v4) * (1.0f / 65535.0F);
	}

	T4PCompassReadNeedle();
	AdjustUV(val);
	Log(5, "Created %d Texture Pages", nTextures - 1);
	return true;
}

bool LoadItems() {
	ITEM_INFO* item;
	ROOM_INFO* r;
	FLOOR_INFO* floor;
	STATIC_INFO* stat;
	int32_t x, y, z;

	Log(2, "LoadItems");
	num_items = *(int32_t*)FileData;
	FileData += 4;

	// Set before the early return, so a level without items keeps no other level's
	// offset (log 1134).
	vanilla_item_malloc_offset = get_virtual_game_malloc_offset();

	if (!num_items) {
		return true;
	}

	// TRLE: increased item limit
	// T4P_DEBUG_EXE_ITEM_OFFSET (log 1134): where tomb4.exe's item array starts in
	// its level buffer (malloc_buffer) for this level, as simulated above - what an
	// item pointer minus malloc_buffer is in a save the original writes.
	if (T4P_GETENV("T4P_DEBUG_EXE_ITEM_OFFSET")) {
		fprintf(stderr, "EXE_ITEM_OFFSET: level %d items at malloc_buffer + %#zx (%zu), %d items\n", (int32_t)gfCurrentLevel,
		        vanilla_item_malloc_offset, vanilla_item_malloc_offset, num_items);
		fflush(stderr);
	}
	items = (ITEM_INFO*)game_malloc(ITEM_COUNT * sizeof(ITEM_INFO));
	increment_virtual_game_malloc_offset(VANILLA_ITEM_COUNT * TR4_VANILLA_ITEM_STRUCT_SIZE);

	level_items = num_items;
	InitialiseItemArray(ITEM_COUNT); // TRLE

	for (int32_t i = 0; i < num_items; i++) {
		item = &items[i];

		item->object_number = *(int16_t*)FileData;
		FileData += sizeof(int16_t);

		item->room_number = *(int16_t*)FileData;
		FileData += sizeof(int16_t);

		item->pos.x_pos = *(int32_t*)FileData;
		FileData += sizeof(int32_t);

		item->pos.y_pos = *(int32_t*)FileData;
		FileData += sizeof(int32_t);

		item->pos.z_pos = *(int32_t*)FileData;
		FileData += sizeof(int32_t);

		item->pos.y_rot = *(int16_t*)FileData;
		FileData += sizeof(int16_t);

		item->shade = *(int16_t*)FileData;
		FileData += sizeof(int16_t);

		item->trigger_flags = *(int16_t*)FileData;
		FileData += sizeof(int16_t);

		item->flags = *(int16_t*)FileData;
		FileData += sizeof(int16_t);
	}

	// T4P_DEBUG_ITEM_SLOT="<item>:<slot>[,<item>:<slot>...]" (log 861): put a
	// level item on another slot before it is initialised - to run a model the
	// level carries but never places (Kitten level 2's slot 428) as a level item,
	// which the item hooks and the savegame take. Only when the level has that
	// slot's model.
	if (const char* dbg_slot = T4P_GETENV("T4P_DEBUG_ITEM_SLOT")) {
		for (const char* p = dbg_slot; p && *p; p = strchr(p, ',') ? strchr(p, ',') + 1 : NULL) {
			int32_t di = -1, ds = -1;
			if (sscanf(p, "%d:%d", &di, &ds) == 2 && di >= 0 && di < num_items && ds >= 0 && ds < NUMBER_OBJECTS &&
			        objects[ds].loaded) {
				fprintf(stderr, "T4P_DEBUG_ITEM_SLOT: item %d (slot %d) put on slot %d\n", di,
				        (int32_t)items[di].object_number, ds);
				items[di].object_number = (int16_t)ds;
			}
		}
	}

	for (int32_t i = 0; i < num_items; i++) {
		InitialiseItem(i);
	}

	for (int32_t room_idx = 0; room_idx < number_rooms; room_idx++) {
		r = &room[room_idx];

		for (int32_t j = 0; j < r->num_meshes; j++) {
			x = (r->mesh[j].x - r->x) >> 10;
			z = (r->mesh[j].z - r->z) >> 10;

			// A static that stands outside its room (125 in 29 installed levels):
			// the exe indexes the floor all the same and can set the stopper bit in
			// the memory beside it (log 1048).
			if (x < 0 || x >= r->y_size || z < 0 || z >= r->x_size)
				continue;

			floor = &(r->floor[x * r->x_size + z]);

			if (!(boxes[floor->box].overlap_index & 0x4000) && (gfCurrentLevel != 4 || room_idx != 19 && room_idx != 23 && room_idx != 16)) {
				stat = &static_objects[r->mesh[j].static_number];
				y = floor->floor << 8;

				if (y <= (r->mesh[j].y - stat->y_maxc + HALF_BLOCK_SIZE) && y < r->mesh[j].y - stat->y_minc) {
					if (!stat->x_maxc || !stat->x_minc || !stat->z_maxc || !stat->z_minc ||
					        (stat->x_maxc ^ stat->x_minc) & 0x8000 && (stat->z_maxc ^ stat->z_minc) & 0x8000) {
						x = (r->mesh[j].x - r->x) >> 10;
						z = (r->mesh[j].z - r->z) >> 10;
						r->floor[x * r->x_size + z].stopper = 1;
					}
				}
			}
		}
	}

	return true;
}

bool LoadCinematic() {
	// The stock engine steps over this word. TRNG replaces the step (Patch_62,
	// 1.3.0.7 DLL 0x100d5c47) and takes a non-zero word as the level's global
	// sound map of 2048 entries, as chunk 0x800d's bit 1 also says - NGLE
	// writes 2048 here. Every installed level that has one has the other
	// (census of 2026-12-15, log 1139), so this only matters for a level that
	// does not.
	const uint16_t word = *(uint16_t*)FileData;
	FileData += sizeof(int16_t);
	if (ng_script_is_trng && word != 0 && !ng_level_info[gfCurrentLevel].is_using_global_sound_map) {
		NGLevelSetGlobalSoundMap(gfCurrentLevel);
		Log(2, "LoadCinematic: the word before the sound map is %d, chunk 0x800d did not say so - global sound map (TRNG's Patch_62)", word);
	}
	return true;
}

bool LoadAIInfo() {
	int32_t num_ai;

	num_ai = *(int32_t*)FileData;
	FileData += sizeof(int32_t);

	// T4P_DEBUG_ADD_AI_OBJECT="<object>,<x>,<y>,<z>,<room>,<ocb>,<flags>[;...]"
	// (log 875): AI objects added to every level loaded, after the file's -
	// for a creature that reads them where no installed level has any. The
	// virtual allocation offset stays the file's.
	AIOBJECT extra[16];
	int32_t num_extra = 0;
	if (const char* dbg_ai = T4P_GETENV("T4P_DEBUG_ADD_AI_OBJECT")) {
		for (const char* p = dbg_ai; p && *p && num_extra < 16; p = strchr(p, ';') ? strchr(p, ';') + 1 : NULL) {
			int32_t o, x, y, z, rn, ocb, fl;
			if (sscanf(p, "%d,%d,%d,%d,%d,%d,%d", &o, &x, &y, &z, &rn, &ocb, &fl) == 7) {
				AIOBJECT* a = &extra[num_extra++];
				memset(a, 0, sizeof(*a));
				a->object_number = (int16_t)o;
				a->x = x;
				a->y = y;
				a->z = z;
				a->room_number = (int16_t)rn;
				a->trigger_flags = (int16_t)ocb;
				a->flags = (int16_t)fl;
				fprintf(stderr, "T4P_DEBUG_ADD_AI_OBJECT: AI object %d at (%d,%d,%d) room %d OCB %d flags %#x\n", o, x,
				        y, z, rn, ocb, fl);
			}
		}
	}

	if (num_ai || num_extra) {
		nAIObjects = (int16_t)(num_ai + num_extra);
		AIObjects = (AIOBJECT*)game_malloc(sizeof(AIOBJECT) * (num_ai + num_extra));
		increment_virtual_game_malloc_offset(24 * num_ai);

		memcpy(AIObjects, FileData, sizeof(AIOBJECT) * num_ai);
		FileData += sizeof(AIOBJECT) * num_ai;
		if (num_extra) {
			memcpy(AIObjects + num_ai, extra, sizeof(AIOBJECT) * num_extra);
		}
	}

	return true;
}

struct  T4PLUS_RIFF_HEADER {
	int8_t			riff_ident[4];
	uint32_t	chunk_size;
	int8_t			wave_ident[4];
};

struct  T4PLUS_WAV_FORMAT {
	uint16_t	audio_format;
	uint16_t	channels;
	uint32_t	samples_per_second;
	uint32_t	bytes_per_second;
	uint16_t	block_align;
	uint16_t	bits_per_sample;
};

bool LoadSamples() {
	int32_t num_samples, uncomp_size, comp_size;
	static int32_t num_sample_infos;

	int32_t max_samples = MAX_SAMPLES;
	if (ng_level_info[gfCurrentLevel].is_using_global_sound_map) {
		max_samples = MAX_NGLE_SAMPLES;
	}

	Log(2, "LoadSamples");
	sample_lut = (int16_t*)game_malloc(max_samples * sizeof(int16_t));
	increment_virtual_game_malloc_offset(MAX_SAMPLES * sizeof(int16_t));

	memcpy(sample_lut, FileData, max_samples * sizeof(int16_t));
	sample_lut_size = max_samples;
	FileData += max_samples * sizeof(int16_t);
	num_sample_infos = *(int32_t*)FileData;
	FileData += sizeof(int32_t);
	Log(8, "Number Of Sample Infos %d", num_sample_infos);

	if (!num_sample_infos) {
		Log(1, "No Sample Infos");
		return false;
	}

	sample_infos = (SAMPLE_INFO*)game_malloc(sizeof(SAMPLE_INFO) * num_sample_infos);
	increment_virtual_game_malloc_offset(8 * num_sample_infos);

	memcpy(sample_infos, FileData, sizeof(SAMPLE_INFO) * num_sample_infos);
	sample_info_count = num_sample_infos;
	FileData += sizeof(SAMPLE_INFO) * num_sample_infos;
	num_samples = *(int32_t*)FileData;
	FileData += sizeof(int32_t);

	if (!num_samples) {
		Log(1, "No Samples");
		return false;
	}

	Log(8, "Number Of Samples %d", num_samples);
	fread(&num_samples, sizeof(uint32_t), 1, level_fp);
	InitSampleDecompress();

	if (num_samples <= 0) {
		FreeSampleDecompress();
		return true;
	}

	if (num_samples > MAX_SAMPLE_BUFFERS) {
		num_samples = MAX_SAMPLE_BUFFERS;
		Log(1, "Maximum sample buffers overrun!");
	}

	// The exe (0x4745E4 .. 0x474635) reads each sample whole, comp_size bytes, into its buffer - 256 KB in the TRLE exe and in
	// TRNG's (patch_resizeSoundSfxBuffers, 768 KB, is newer than every DLL a game ships), so a larger sample runs past it - and
	// makes a DirectSound buffer of the size the sample's own header names (0x471B30). Here the buffer grows to the sample
	// (SampleBuffer), and the file is set to the next sample's start after each one, whatever its header says. Until log 1089
	// a sample of 1 MB or more was left out ("Sample buffer overrun!") and its bytes were not stepped over, so every sample
	// after it was read from the wrong place: Beyond the Basics' sounds 372 - 382 - 372 a looped ambience of 28.9 seconds,
	// placed 20 times in Challenge of the Highpriest - were silent in 16 levels of 8 games.
	for (int32_t i = 0; i < num_samples; i++) {
		fread(&uncomp_size, sizeof(uint32_t), 1, level_fp);
		fread(&comp_size, sizeof(uint32_t), 1, level_fp);
		const long sample_start = ftell(level_fp);

		if (get_game_mod_global_info()->tr_use_adpcm_audio) {
			char* buffer = comp_size > 0 ? SampleBuffer((size_t)comp_size) : nullptr;

			if (buffer) {
				fread(buffer, comp_size, 1, level_fp);

				if (!DXCreateSampleADPCM(buffer, comp_size, uncomp_size, i)) {
					FreeSampleDecompress();
					return false;
				}
			} else {
				Log(1, "Sample %d: %d bytes, not read", i, comp_size);
			}
		} else {
			T4PLUS_RIFF_HEADER header;
			int8_t chunk_1_format[4];
			int32_t chunk_1_size;

			int32_t read_bytes = 0;

			fread(&header, sizeof(T4PLUS_RIFF_HEADER), 1, level_fp);
			read_bytes += sizeof(T4PLUS_RIFF_HEADER);

			fread(&chunk_1_format, sizeof(chunk_1_format), 1, level_fp);
			read_bytes += sizeof(chunk_1_format);
			fread(&chunk_1_size, sizeof(chunk_1_size), 1, level_fp);
			read_bytes += sizeof(chunk_1_size);

			T4PLUS_WAV_FORMAT wav_format;
			int32_t chunk_1_remaining_size = chunk_1_size - sizeof(T4PLUS_WAV_FORMAT);
			fread(&wav_format, sizeof(T4PLUS_WAV_FORMAT), 1, level_fp);
			read_bytes += sizeof(T4PLUS_WAV_FORMAT);

			if (chunk_1_remaining_size > 0) {
				fseek(level_fp, chunk_1_remaining_size, SEEK_CUR);
				read_bytes += chunk_1_remaining_size;
			}

			int8_t chunk_2_format[4];
			int32_t chunk_2_size;
			fread(&chunk_2_format, sizeof(chunk_2_format), 1, level_fp);
			read_bytes += sizeof(chunk_2_format);
			fread(&chunk_2_size, sizeof(chunk_2_size), 1, level_fp);
			read_bytes += sizeof(chunk_2_size);

			// The data chunk's own size, as the exe takes it - but no more than the sample has in the file: a header naming
			// more would have the exe copy whatever lay past it in its buffer (no installed game has one; log 1089).
			const int32_t in_file = comp_size - read_bytes;
			const int32_t size = chunk_2_size < in_file ? chunk_2_size : in_file;
			char* buffer = size > 0 ? SampleBuffer((size_t)size) : nullptr;

			if (buffer) {
				fread(buffer, size, 1, level_fp);

				if (!DXCreateSample(buffer, size, wav_format.samples_per_second, i)) {
					FreeSampleDecompress();
					return false;
				}
			} else {
				Log(1, "Sample %d: its data chunk says %d bytes, %d in the file - not read", i, chunk_2_size, in_file);
			}
		}

		fseek(level_fp, sample_start + (long)comp_size, SEEK_SET);
	}

	FreeSampleDecompress();
	return true;
}

void S_GetUVRotateTextures() {
	TEXTURESTRUCT* tex;
	int16_t* pRange;

	pRange = aranges + 1;

	for (int32_t i = 0; i < nAnimUVRanges; i++, pRange++) {
		for (int32_t j = (int32_t)*(pRange++); j >= 0; j--, pRange++) {
			tex = &textinfo[*pRange];
			if (i < 16 && j < 8)   // the table's size; a TRNG game does not come here
				AnimatingTexturesV[i][j][0] = tex->v1;
		}

		pRange--;
	}
}

void AdjustUV(int32_t num) {
	TEXTURESTRUCT* tex;
	float u, v;
	uint16_t type;

	Log(2, "AdjustUV");

	for (int32_t i = 0; i < num; i++) {
		tex = &textinfo[i];
		Textures[tex->tpage].tpage++;
		tex->tpage++;
		u = 1.0F / float(Textures[tex->tpage].width << 1);
		v = 1.0F / float(Textures[tex->tpage].height << 1);
		type = tex->flag & 7;

		if (tex->flag & 0x8000) {
			switch (type) {
				case 0:
					tex->u1 += u;
					tex->v1 += v;
					tex->u2 -= u;
					tex->v2 += v;
					tex->u3 += u;
					tex->v3 -= v;
					break;

				case 1:
					tex->u1 -= u;
					tex->v1 += v;
					tex->u2 -= u;
					tex->v2 -= v;
					tex->u3 += u;
					tex->v3 += v;
					break;

				case 2:
					tex->u1 -= u;
					tex->v1 -= v;
					tex->u2 += u;
					tex->v2 -= v;
					tex->u3 -= u;
					tex->v3 += v;
					break;

				case 3:
					tex->u1 += u;
					tex->v1 -= v;
					tex->u2 += u;
					tex->v2 += v;
					tex->u3 -= u;
					tex->v3 -= v;
					break;

				case 4:
					tex->u1 -= u;
					tex->v1 += v;
					tex->u2 += u;
					tex->v2 += v;
					tex->u3 -= u;
					tex->v3 -= v;
					break;

				case 5:
					tex->u1 += u;
					tex->v1 += v;
					tex->u2 += u;
					tex->v2 -= v;
					tex->u3 -= u;
					tex->v3 += v;
					break;

				case 6:
					tex->u1 += u;
					tex->v1 -= v;
					tex->u2 -= u;
					tex->v2 -= v;
					tex->u3 += u;
					tex->v3 += v;
					break;

				case 7:
					tex->u1 -= u;
					tex->v1 -= v;
					tex->u2 -= u;
					tex->v2 += v;
					tex->u3 += u;
					tex->v3 -= v;
					break;

				default:
					Log(1, "TextureInfo Type %d Not Found", type);
					break;
			}
		} else {
			switch (type) {
				case 0:
					tex->u1 += u;
					tex->v1 += v;
					tex->u2 -= u;
					tex->v2 += v;
					tex->u3 -= u;
					tex->v3 -= v;
					tex->u4 += u;
					tex->v4 -= v;
					break;

				case 1:
					tex->u1 -= u;
					tex->v1 += v;
					tex->u2 += u;
					tex->v2 += v;
					tex->u3 += u;
					tex->v3 -= v;
					tex->u4 -= u;
					tex->v4 -= v;
					break;

				default:
					Log(1, "TextureInfo Type %d Not Found", type);
					break;
			}
		}
	}
}

bool Decompress(char* pDest, char* pCompressed, int32_t compressedSize, int32_t size) {
	z_stream stream;

	Log(2, "Decompress");
	memset(&stream, 0, sizeof(z_stream));
	stream.avail_in = compressedSize;
	stream.avail_out = size;
	stream.next_out = (Bytef*)pDest;
	stream.next_in = (Bytef*)pCompressed;
	inflateInit(&stream);
	inflate(&stream, Z_FINISH);

	if (stream.total_out != size) {
		Log(1, "Error Decompressing Data");
		return false;
	}

	inflateEnd(&stream);
	Log(5, "Decompression OK");
	return true;
}