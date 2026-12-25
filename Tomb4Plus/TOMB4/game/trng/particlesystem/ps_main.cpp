// Tomb4Plus port of Plugin_ParticleSystem (log 790): the plugin's main file.
//
// Plugin_ParticleSystem.cpp registers TRNG callbacks and patches two calls in
// tomb4.exe; this file is the same sequence of events, called by the engine:
//
//   plugin                                   here
//   cbCustomizeMine -> CustomizeLevel        NGParticleSystemCustomize (script parse, per level)
//   cbInitLoadNewLevel -> CloseLevel,        NGParticleSystemLevelStart
//     InitialiseLevel; cbInitLevel ->
//     LoadLevelScripts
//   Patch_00 @0x4491D1 (UpdateLightning,     NGParticleSystemControl
//     then ControlParticles)
//   Patch_01 @0x44E863 (S_DrawSparks,        NGParticleSystemDraw
//     then DrawParticles)
//   cbFlipEffectMine case 1                  NGParticleSystemFlipeffect
//   cbSaveMyData / cbLoadMyData              NGParticleSystemSave / Load
//
// The plugin stores its game tick and particles in TRNG's per-plugin savegame
// block (chunk 0x8046, AddNGToken records 2..7); since log 1109 so does this port
// (NGParticlePluginDataWords / NGReadParticlePluginData, below). Its private chunk
// 0x8468 (log 790) is still read, for older saves.
#include "ps_tomb4.h"
#include "particle.h"
#include "utilities.h"
#include "logger.h"
#include "../trng_particlesystem.h"
#include "../trng_cinv_savedata.h"   // NGTrngPluginNumber, the plugins' token helpers
#include <cstddef>
#include <list>
#include <vector>

namespace PSPort
{
	bool GlobalScriptIntegrityDefined, GlobalScriptIntegrity, LocalScriptIntegrityDefined, LocalScriptIntegrity;

	static TrngVars trngVars;
}

namespace
{
	struct LevelCustomize
	{
		int scriptCount;
		int16_t scripts[MAX_LEVEL_SCRIPTS];
		bool integrityDefined;
		bool integrity;
	};

	LevelCustomize levelCustomize[MAX_NG_LEVELS];
	bool stateOpen;
	bool levelActive;

	const char* LevelScriptNames[MAX_LEVEL_SCRIPTS];
	int LevelScriptNamesCount;

	bool PluginShipped()
	{
		static int shipped = -1;
		if (shipped < 0)
			shipped = T4PFileExists("Plugin_ParticleSystem.dll") ? 1 : 0;
		return shipped == 1;
	}

	// ---- Plugin_ParticleSystem.cpp: InitialiseLevel / CustomizeLevel / LoadLevelScripts / CloseLevel

	void InitialiseLevel()
	{
		PSPort::gameTick = 0;
		LevelScriptNamesCount = 0;

		if (!gfCurrentLevel)
			PSPort::GlobalScriptIntegrityDefined = false;

		PSPort::LocalScriptIntegrityDefined = false;

		Script::NewState();
		Particles::ClearParts();
		Particles::ClearPartGroups();
		Particles::ClearModules();
		Particles::ClearFunctionRefs();
	}

	void CustomizeLevel(const LevelCustomize& cust)
	{
		LevelScriptNamesCount = cust.scriptCount <= MAX_LEVEL_SCRIPTS ? cust.scriptCount : MAX_LEVEL_SCRIPTS;

		for (int i = 0; i < LevelScriptNamesCount; i++)
			LevelScriptNames[i] = NGGetString((int16_t)(0x8000 | cust.scripts[i])); // GetString(STRING_NG | id)

		if (cust.integrityDefined)
		{
			if (!gfCurrentLevel)
			{
				PSPort::GlobalScriptIntegrityDefined = true;
				PSPort::GlobalScriptIntegrity = cust.integrity;
			}

			PSPort::LocalScriptIntegrityDefined = true;
			PSPort::LocalScriptIntegrity = cust.integrity;
		}
	}

	void LoadLevelScripts()
	{
		if (LevelScriptNamesCount)
			Logger::Information(Utilities::FormatString("Loading scripts of level %d", (int)gfCurrentLevel));

		for (int i = 0; i < LevelScriptNamesCount; i++)
		{
			if (LevelScriptNames[i])
				Particles::InitLevelScript(LevelScriptNames[i]);
		}
	}

	void CloseLevel()
	{
		Script::Close();
	}

	// ---- the particles' data tables (ReadData / AssignData of the plugin)

	void ReadData(void* opaque)
	{
		auto& dataList = *reinterpret_cast<std::list<std::vector<char>>*>(opaque);

		auto key = Script::ToString(-2);
		auto dataKey = dataList.emplace_back(strlen(key) + 1).data();
		strcpy(dataKey, key);

		if (Script::IsBoolean(-1))
		{
			auto dataType = dataList.emplace_back(sizeof(char) + sizeof(bool)).data();
			*dataType = DATA_BOOLEAN;
			*(dataType + sizeof(char)) = Script::ToBoolean(-1) ? 1 : 0;
		}
		else if (Script::IsNumber(-1))
		{
			auto dataType = dataList.emplace_back(sizeof(char) + sizeof(float)).data();
			*dataType = DATA_NUMBER;
			float value = Script::ToNumber(-1);
			memcpy(dataType + sizeof(char), &value, sizeof(float));
		}
		else if (Script::IsInteger(-1))
		{
			auto dataType = dataList.emplace_back(sizeof(char) + sizeof(int)).data();
			*dataType = DATA_INTEGER;
			int value = Script::ToInteger(-1);
			memcpy(dataType + sizeof(char), &value, sizeof(int));
		}
	}

	struct DataCursor
	{
		const char* ptr;
		const char* end;
	};

	void AssignData(void* opaque)
	{
		auto& cur = *reinterpret_cast<DataCursor*>(opaque);

		// A truncated block ends the walk with nil values rather than a read
		// past the chunk - the count is the file's.
		size_t left = cur.ptr < cur.end ? (size_t)(cur.end - cur.ptr) : 0;
		size_t keyLength = strnlen(cur.ptr, left);
		if (keyLength >= left)
		{
			Script::PushString("");
			Script::PushNil();
			cur.ptr = cur.end;
			return;
		}

		Script::PushString(cur.ptr);
		cur.ptr += keyLength + 1;
		left = (size_t)(cur.end - cur.ptr);

		if (left >= sizeof(char) + sizeof(bool) && *cur.ptr == DATA_BOOLEAN)
		{
			Script::PushBoolean(*(cur.ptr + sizeof(char)) != 0);
			cur.ptr += sizeof(char) + sizeof(bool);
		}
		else if (left >= sizeof(char) + sizeof(float) && *cur.ptr == DATA_NUMBER)
		{
			float value;
			memcpy(&value, cur.ptr + sizeof(char), sizeof(float));
			Script::PushNumber(value);
			cur.ptr += sizeof(char) + sizeof(float);
		}
		else if (left >= sizeof(char) + sizeof(int) && *cur.ptr == DATA_INTEGER)
		{
			int value;
			memcpy(&value, cur.ptr + sizeof(char), sizeof(int));
			Script::PushInteger(value);
			cur.ptr += sizeof(char) + sizeof(int);
		}
		else
		{
			Script::PushNil();
			cur.ptr = cur.end;
		}
	}

	template<class T>
	void Put(std::vector<uint8_t>& out, const T& value)
	{
		const uint8_t* p = reinterpret_cast<const uint8_t*>(&value);
		out.insert(out.end(), p, p + sizeof(T));
	}

	template<class T>
	bool Get(const uint8_t*& p, const uint8_t* end, T* value)
	{
		if ((size_t)(end - p) < sizeof(T))
			return false;
		memcpy(value, p, sizeof(T));
		p += sizeof(T);
		return true;
	}

	// The records are the plugin's own structs, which the shipped DLL (Cleopatra's, revision
	// d08f170) lays out with MSVC's natural alignment - AddNGToken pushes 0x48 and 0x50 for them
	// (0x1004a6e7, 0x1004a3ca); its bookkeeping (MyData) is #pragma pack(1), these are not. clang
	// gives the same offsets on this target; the asserts hold the port to them, as both chunk forms
	// copy the records whole. One pad byte after emitterNode, and the mesh record's last byte.
	static_assert(sizeof(Particles::SpriteParticleSave) == 72, "the plugin's sprite record is 72 bytes");
	static_assert(offsetof(Particles::SpriteParticleSave, groupIndex) == 36 &&
	              offsetof(Particles::SpriteParticleSave, emitterNode) == 46 &&
	              offsetof(Particles::SpriteParticleSave, spriteIndex) == 48 &&
	              offsetof(Particles::SpriteParticleSave, colorFadeTime) == 64 &&
	              offsetof(Particles::SpriteParticleSave, colEndB) == 71, "the plugin's sprite record layout");
	static_assert(sizeof(Particles::MeshParticleSave) == 80, "the plugin's mesh record is 80 bytes");
	static_assert(offsetof(Particles::MeshParticleSave, groupIndex) == 36 &&
	              offsetof(Particles::MeshParticleSave, emitterNode) == 46 &&
	              offsetof(Particles::MeshParticleSave, rotX) == 48 &&
	              offsetof(Particles::MeshParticleSave, scaleX) == 60 &&
	              offsetof(Particles::MeshParticleSave, object) == 72 &&
	              offsetof(Particles::MeshParticleSave, tintB) == 78, "the plugin's mesh record layout");

	// The particles of groups a script marked `saved` (SaveSpriteParticles / SaveMeshParticles):
	// their records, the pad bytes zeroed (the plugin's hold whatever its heap did); and per
	// particle a short count of its data table's values, then the values (ReadData).
	template<class Part, class Save>
	uint32_t CollectParts(Part* parts, int count, std::vector<uint8_t>& records, std::vector<char>& data)
	{
		std::list<std::vector<char>> dataList;
		uint32_t n = 0;

		records.clear();
		data.clear();
		for (int i = 0; i < count; i++)
		{
			if (parts[i].lifeCounter > 0 && Particles::partGroups[parts[i].groupIndex].saved)
			{
				Save s(parts[i]);
				uint8_t raw[sizeof(Save)];
				memcpy(raw, &s, sizeof(Save));
				raw[offsetof(Save, emitterNode) + 1] = 0;
				if (sizeof(Save) == sizeof(Particles::MeshParticleSave))
					raw[sizeof(Save) - 1] = 0;
				records.insert(records.end(), raw, raw + sizeof(Save));

				// the count of this particle's values, then the values
				auto countIt = dataList.emplace(dataList.end(), sizeof(short));
				short dataCount = (short)Script::TraverseReadTable(parts[i].data.table, &dataList, ReadData);
				memcpy(countIt->data(), &dataCount, sizeof(short));
				n++;
			}
		}

		for (auto& block : dataList)
			data.insert(data.end(), block.begin(), block.end());
		return n;
	}

	// LoadSpriteParticles / LoadMeshParticles: record i into particle i.
	template<class Part, class Save>
	void ApplyRecords(const uint8_t* p, uint32_t count, Part* parts)
	{
		for (uint32_t i = 0; i < count; i++)
		{
			Save s;
			memcpy(&s, p, sizeof(Save));
			p += sizeof(Save);
			// a group index the level's scripts did not create names nothing
			if (s.groupIndex >= MAX_PARTGROUPS)
				s.groupIndex = 0;
			parts[i].LoadParticle(&s);
		}
	}

	// LoadSpriteParticlesData / LoadMeshParticlesData: particle i's data table from the values.
	template<class Part>
	void ApplyData(const char* p, const char* end, uint32_t count, Part* parts)
	{
		DataCursor cur = { p, end };
		for (uint32_t i = 0; i < count; i++)
		{
			short dataCount;
			if ((size_t)(cur.end - cur.ptr) < sizeof(short))
				break;
			memcpy(&dataCount, cur.ptr, sizeof(short));
			cur.ptr += sizeof(short);
			if (dataCount > 0)
				Script::TraverseAssignTable(parts[i].data.table, dataCount, &cur, AssignData);
		}
	}

	// The port's chunk 0x8468 (log 790): count, record size, records, data bytes, data.
	template<class Part, class Save>
	void SaveParts(std::vector<uint8_t>& out, Part* parts, int count)
	{
		std::vector<uint8_t> records;
		std::vector<char> data;
		const uint32_t n = CollectParts<Part, Save>(parts, count, records, data);

		Put(out, n);
		Put(out, (uint32_t)sizeof(Save));
		out.insert(out.end(), records.begin(), records.end());
		Put(out, (uint32_t)data.size());
		out.insert(out.end(), data.begin(), data.end());
	}

	template<class Part, class Save>
	bool LoadParts(const uint8_t*& p, const uint8_t* end, Part* parts, int maxCount)
	{
		uint32_t count, saveSize, dataSize;

		if (!Get(p, end, &count) || !Get(p, end, &saveSize))
			return false;
		if (saveSize != sizeof(Save) || count > (uint32_t)maxCount || (size_t)(end - p) < (size_t)count * saveSize)
			return false;

		ApplyRecords<Part, Save>(p, count, parts);
		p += (size_t)count * sizeof(Save);

		if (!Get(p, end, &dataSize) || (size_t)(end - p) < dataSize)
			return false;

		ApplyData(reinterpret_cast<const char*>(p), reinterpret_cast<const char*>(p) + dataSize, count, parts);
		p += dataSize;
		return true;
	}

	// ---- TRNG's chunk 0x8046 (log 1109): cbSaveMyData's tokens, AddNGToken's form

	const char* const PS_DLL = "Plugin_ParticleSystem.dll";
	enum { TAG_ACTIONS = 1, TAG_LOCAL = 2, TAG_GLOBAL = 3, TAG_SPRITE_PARTS = 4, TAG_MESH_PARTS = 5,
	       TAG_SPRITE_PARTS_DATA = 6, TAG_MESH_PARTS_DATA = 7 };
	int psChunkState = -1;   // -1 unread, 0 not written, 1 written

	void PutSize(std::vector<uint16_t>& w, uint32_t words)
	{
		// past 0x7FFF words the size takes two words, and counts the second one
		if (words > 0x7fff)
		{
			words++;
			w.push_back((uint16_t)(0x8000 | (words >> 16)));
			w.push_back((uint16_t)(words & 0xffff));
		}
		else
			w.push_back((uint16_t)words);
	}

	void PutBytes(std::vector<uint16_t>& w, const uint8_t* p, size_t bytes)
	{
		for (size_t i = 0; i < bytes; i += 2)
			w.push_back((uint16_t)(p[i] | (i + 1 < bytes ? p[i + 1] << 8 : 0)));   // an odd block's pad byte: 0
	}

	// AddNGToken(tag, NO_ARRAY, bytes, ...): size, tag, the bytes (one more word for an odd byte).
	void PutToken(std::vector<uint16_t>& w, uint16_t tag, const void* data, size_t bytes)
	{
		PutSize(w, 2 + (uint32_t)(bytes / 2) + (uint32_t)(bytes & 1));
		w.push_back(tag);
		PutBytes(w, static_cast<const uint8_t*>(data), bytes);
	}

	// AddNGToken(tag, count, record size, ...): size, tag, count, the records.
	void PutArrayToken(std::vector<uint16_t>& w, uint16_t tag, uint32_t count, const std::vector<uint8_t>& records)
	{
		PutSize(w, 3 + (uint32_t)((records.size() + 1) / 2));
		w.push_back(tag);
		w.push_back((uint16_t)count);
		PutBytes(w, records.data(), records.size());
	}

	// SaveSpriteParticles / SaveMeshParticles: the records' token and the data token behind it,
	// whose bytes start with the count of particles; neither when no particle is saved.
	template<class Part, class Save>
	uint32_t PutParts(std::vector<uint16_t>& w, uint16_t tag, uint16_t dataTag, Part* parts, int count)
	{
		std::vector<uint8_t> records;
		std::vector<char> data;
		const uint32_t n = CollectParts<Part, Save>(parts, count, records, data);
		if (!n)
			return 0;
		PutArrayToken(w, tag, n, records);
		std::vector<uint8_t> bytes(sizeof(short) + data.size());
		const short total = (short)n;
		memcpy(bytes.data(), &total, sizeof(short));
		memcpy(bytes.data() + sizeof(short), data.data(), data.size());
		PutToken(w, dataTag, bytes.data(), bytes.size());
		return n;
	}

	bool DebugSaveData()
	{
		return T4P_GETENV("T4P_DEBUG_PARTICLES_SAVEDATA") != nullptr;
	}

	// For the debug lines: FNV-1a over the data of the particle tokens (4..7) - the same value at
	// the write and at the read means the reader took the bytes the writer wrote.
	uint32_t PartsHash(const std::vector<NGPluginTokenRef>& toks)
	{
		uint32_t h = 2166136261u;
		for (const NGPluginTokenRef& t : toks)
		{
			if (t.tag < TAG_SPRITE_PARTS || t.tag > TAG_MESH_PARTS_DATA)
				continue;
			const uint8_t* b = reinterpret_cast<const uint8_t*>(t.data);
			for (int32_t i = 0; i < t.bytes; i++)
				h = (h ^ b[i]) * 16777619u;
		}
		return h;
	}
}

// ---- TRNG's variables, in the plugin's layout

PSPort::TrngVars* PSPort::TrngVarsLoad()
{
	auto& v = trngVars;

	v.Globals.NumWar.VetNumeriLong[0] = ng_global_alfa;
	v.Globals.NumWar.VetNumeriLong[1] = ng_global_beta;
	v.Globals.NumWar.VetNumeriLong[2] = ng_global_delta;
	v.Globals.NumWar.VetNumeriLong[3] = ng_global_timer;
	v.Locals.VetNumeriLong[0] = ng_local_alfa;
	v.Locals.VetNumeriLong[1] = ng_local_beta;
	v.Locals.VetNumeriLong[2] = ng_local_delta;
	v.Locals.VetNumeriLong[3] = ng_local_timer;
	for (int i = 0; i < 16; i++)
		v.Globals.VetStoreLong[i] = ng_store_variables[i];
	memcpy(v.Globals.VetTextVar[0].Text, ng_string1, 80);
	memcpy(v.Globals.VetTextVar[1].Text, ng_string2, 80);
	memcpy(v.Globals.VetTextVar[2].Text, ng_string3, 80);
	memcpy(v.Globals.VetTextVar[3].Text, ng_string4, 80);
	memcpy(v.Globals.LastInputText, ng_last_text_input, 80);
	memcpy(v.Globals.TextBig, ng_text_big, 320);
	v.Globals.LastInputNumber = ng_last_input_number;
	v.Globals.CurrentValue = ng_current_value;
	return &v;
}

void PSPort::TrngVarsStore()
{
	auto& v = trngVars;

	ng_global_alfa = v.Globals.NumWar.VetNumeriLong[0];
	ng_global_beta = v.Globals.NumWar.VetNumeriLong[1];
	ng_global_delta = v.Globals.NumWar.VetNumeriLong[2];
	ng_global_timer = v.Globals.NumWar.VetNumeriLong[3];
	ng_local_alfa = v.Locals.VetNumeriLong[0];
	ng_local_beta = v.Locals.VetNumeriLong[1];
	ng_local_delta = v.Locals.VetNumeriLong[2];
	ng_local_timer = v.Locals.VetNumeriLong[3];
	for (int i = 0; i < 16; i++)
		ng_store_variables[i] = v.Globals.VetStoreLong[i];
	memcpy(ng_string1, v.Globals.VetTextVar[0].Text, 80);
	memcpy(ng_string2, v.Globals.VetTextVar[1].Text, 80);
	memcpy(ng_string3, v.Globals.VetTextVar[2].Text, 80);
	memcpy(ng_string4, v.Globals.VetTextVar[3].Text, 80);
	memcpy(ng_last_text_input, v.Globals.LastInputText, 80);
	memcpy(ng_text_big, v.Globals.TextBig, 320);
	ng_last_input_number = v.Globals.LastInputNumber;
	ng_current_value = v.Globals.CurrentValue;
}

// ---- the engine-facing side

void NGParticleSystemResetScript()
{
	memset(levelCustomize, 0, sizeof(levelCustomize));
}

void NGParticleSystemCustomize(int32_t level, int32_t category, int32_t count, const int16_t* args)
{
	if (level < 0 || level >= MAX_NG_LEVELS)
		return;

	auto& cust = levelCustomize[level];

	switch (category)
	{
	case CUST_LEVEL_SCRIPTS:
		cust.scriptCount = count <= MAX_LEVEL_SCRIPTS ? count : MAX_LEVEL_SCRIPTS;
		for (int i = 0; i < cust.scriptCount; i++)
			cust.scripts[i] = args[i];
		break;

	case CUST_SCRIPT_INTEGRITY:
		if (count >= 1)
		{
			cust.integrityDefined = true;
			cust.integrity = args[0] == 1;
		}
		break;
	}
}

bool NGParticleSystemActive()
{
	return levelActive;
}

void NGParticleSystemLevelStart()
{
	levelActive = false;

	if (!PluginShipped())
		return;

	if (stateOpen)
		CloseLevel();

	InitialiseLevel();
	stateOpen = true;

	const int level = gfCurrentLevel;
	if (level >= 0 && level < MAX_NG_LEVELS)
		CustomizeLevel(levelCustomize[level]);

	// T4P_DEBUG_PARTICLES_SCRIPT="<name>" - run levelscripts/<name>.lua in
	// this level as well (a test script in a scratch copy of the game folder).
	if (const char* extra = T4P_GETENV("T4P_DEBUG_PARTICLES_SCRIPT"))
	{
		if (gfCurrentLevel && LevelScriptNamesCount < MAX_LEVEL_SCRIPTS)
			LevelScriptNames[LevelScriptNamesCount++] = extra;
	}

	LoadLevelScripts();
	levelActive = LevelScriptNamesCount > 0;

	if (T4P_GETENV("T4P_DEBUG_PARTICLES"))
	{
		fprintf(stderr, "ParticleSystem: level %d, %d level script(s)\n", level, LevelScriptNamesCount);
		fflush(stderr);
	}

	// T4P_DEBUG_PARTICLES_NG="<ngle id>,..." - where is the item a script
	// names by its NGLE id? (tomb index, slot, position, room)
	if (const char* list = T4P_GETENV("T4P_DEBUG_PARTICLES_NG"))
	{
		for (const char* c = list; c && *c; c = strchr(c, ',') ? strchr(c, ',') + 1 : nullptr)
		{
			int ng = atoi(c);
			int index = NGScriptItemIndex(ng);
			if (index >= 0 && index < level_items)
				fprintf(stderr, "ParticleSystem: NG %d = item %d slot %d at (%d,%d,%d) room %d\n", ng, index, (int)items[index].object_number,
					items[index].pos.x_pos, items[index].pos.y_pos, items[index].pos.z_pos, (int)items[index].room_number);
			else
				fprintf(stderr, "ParticleSystem: NG %d = no item\n", ng);
		}
		fflush(stderr);
	}
}

void NGParticleSystemControl()
{
	// T4P_DEBUG_PARTICLES_TICK="<gc>:<value>" - set the plugin's game tick once, at GlobalCounter
	// <gc>: a save whose tick no level start can produce (the Windows check of log 1109).
	static bool tickForced = false;
	if (!tickForced && stateOpen)
	{
		if (const char* force = T4P_GETENV("T4P_DEBUG_PARTICLES_TICK"))
		{
			int gc = 0;
			unsigned value = 0;
			if (sscanf(force, "%d:%u", &gc, &value) == 2 && GlobalCounter >= gc)
			{
				tickForced = true;
				PSPort::gameTick = value;
				fprintf(stderr, "PARTICLES_TICK_FORCE: the game tick set to %u at gc %d\n", value, (int)GlobalCounter);
				fflush(stderr);
			}
		}
	}

	if (!levelActive)
	{
		// The plugin's patch runs ControlParticles in every level of a game that ships it; with no
		// level script its pools are empty and it only counts the game tick, which the plugin's
		// GLOBAL data carries into the next level (TRNG's hub Lara block; log 1109).
		if (stateOpen)
			PSPort::gameTick++;
		return;
	}

	Particles::InitParts();
	Particles::UpdateParts();

	if (const char* dbg = T4P_GETENV("T4P_DEBUG_PARTICLES"))
	{
		if (atoi(dbg) >= 2 && !(PSPort::gameTick % 30))
		{
			int sprites = 0, meshParts = 0;
			for (int i = 0; i < MAX_SPRITEPARTS; i++)
				sprites += Particles::spriteParts[i].lifeCounter > 0;
			for (int i = 0; i < MAX_MESHPARTS; i++)
				meshParts += Particles::meshParts[i].lifeCounter > 0;
			fprintf(stderr, "ParticleSystem: tick %u, %d sprite and %d mesh particle(s) alive, Lara's health %d\n", PSPort::gameTick, sprites, meshParts, (int)lara_item->hit_points);
			fflush(stderr);
		}
	}
}

void NGParticleSystemDraw()
{
	if (!levelActive)
		return;

	Particles::DrawParts();
}

// cbFlipEffectMine. Reached from a TriggerGroup record or a floordata trigger
// of the plugin (log 844; until then nothing routed it). The plugin has a Lua
// state in every level of a game that ships it, scripts or not, so a level
// without scripts answers an unbound index with the plugin's own error, as the
// original does - hence stateOpen, not levelActive.
void NGParticleSystemFlipeffect(int32_t number, int32_t index)
{
	if (!stateOpen)
		return;

	if (T4P_GETENV("T4P_DEBUG_PARTICLES"))
	{
		fprintf(stderr, "ParticleSystem: flipeffect %d, index %d, tick %u\n", (int)number, (int)index, PSPort::gameTick);
		fflush(stderr);
	}

	switch (number)
	{
	case 1:
		Particles::ExecuteBoundFunction(index);
		break;

	default:
		Logger::Warning(Utilities::FormatString("Flipeffect trigger number %d has not been handled in cbFlipEffectMine() function", (int)number));
		break;
	}
}

void NGParticleSystemSave(std::vector<uint8_t>& out)
{
	out.clear();
	if (!levelActive)
		return;

	Put(out, (uint32_t)PSPort::gameTick);
	SaveParts<Particles::SpriteParticle, Particles::SpriteParticleSave>(out, Particles::spriteParts, MAX_SPRITEPARTS);
	SaveParts<Particles::MeshParticle, Particles::MeshParticleSave>(out, Particles::meshParts, MAX_MESHPARTS);
}

void NGParticleSystemLoad(const uint8_t* data, size_t size)
{
	if (!levelActive || !data)
		return;

	const uint8_t* p = data;
	const uint8_t* end = data + size;
	uint32_t tick;

	if (!Get(p, end, &tick))
		return;
	PSPort::gameTick = tick;

	if (!LoadParts<Particles::SpriteParticle, Particles::SpriteParticleSave>(p, end, Particles::spriteParts, MAX_SPRITEPARTS) ||
		!LoadParts<Particles::MeshParticle, Particles::MeshParticleSave>(p, end, Particles::meshParts, MAX_MESHPARTS))
	{
		Logger::Warning("the savegame's particle block is damaged or from another build - particles not restored");
	}
}

// ---- TRNG's chunk 0x8046 (log 1109; docs/trng_savegame_format.md, "Plugin_ParticleSystem's chunk")

int32_t NGParticlePluginNumber()
{
	return NGTrngPluginNumber(PS_DLL);
}

bool NGParticlePluginDataWritable()
{
	if (psChunkState >= 0)
		return psChunkState > 0;
	psChunkState = 0;
	if (!ng_script_is_trng || !PluginShipped() || NGParticlePluginNumber() <= 0)
		return false;

	// The build whose cbSaveMyData the port writes: LOCAL 1 byte (an empty struct), GLOBAL 4 (the
	// tick), the progressive actions' 32-byte records (push 20h; push edi; push 1), the sprite and
	// mesh records 0x48 / 0x50 (push size; push eax; push tag; call AddNGToken).
	static const uint8_t sprites[] = {0x6A, 0x48, 0x50, 0x6A, 0x04, 0xE8};
	static const uint8_t meshes[] = {0x6A, 0x50, 0x50, 0x6A, 0x05, 0xE8};
	static const uint8_t actions[] = {0x6A, 0x20, 0x57, 0x6A, 0x01};
	auto has = [](const std::vector<uint8_t>& dll, const uint8_t* pat, size_t n) {
		for (size_t i = 0; i + n <= dll.size(); i++)
			if (!memcmp(&dll[i], pat, n))
				return true;
		return false;
	};
	std::vector<uint8_t> dll;
	int32_t local_sites = 0, global_sites = 0;
	if (!NGPluginReadDll(PS_DLL, dll) || NGPluginTokenSizePush(dll, TAG_LOCAL, &local_sites) != 1 || local_sites != 1 ||
	    NGPluginTokenSizePush(dll, TAG_GLOBAL, &global_sites) != 4 || global_sites != 1 || !has(dll, sprites, sizeof(sprites)) ||
	    !has(dll, meshes, sizeof(meshes)) || !has(dll, actions, sizeof(actions)))
	{
		NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
		      "ParticleSystem: Plugin_ParticleSystem.dll is a build whose save layout the port does not know - its chunk 0x8046 is "
		      "neither written nor read; the port's own chunk 0x8468 carries the particles");
		return false;
	}
	psChunkState = 1;
	NGLog(NG_LOG_TYPE_PRINT, "ParticleSystem: savegame data in TRNG's chunk 0x8046 as plugin %d (the game tick; the particles of "
	      "groups a script saves, %d / %d bytes a sprite / mesh record)", NGParticlePluginNumber(),
	      (int)sizeof(Particles::SpriteParticleSave), (int)sizeof(Particles::MeshParticleSave));
	return true;
}

int32_t NGParticlePluginDataWords(uint16_t* out, int32_t max_words, bool with_local, bool with_global)
{
	if (!NGParticlePluginDataWritable() || !stateOpen)
		return 0;

	std::vector<uint16_t> w;
	uint32_t sprites = 0, meshes = 0;
	w.push_back((uint16_t)NGParticlePluginNumber());
	if (with_local)
	{
		// StrSavegameLocalData has no field: MSVC gives it one byte, which only ClearMemory writes.
		const uint8_t local = 0;
		PutToken(w, TAG_LOCAL, &local, 1);
		w.push_back(3);   // the progressive actions: none (the plugin defines no action)
		w.push_back(TAG_ACTIONS);
		w.push_back(0);
		const size_t before = w.size();
		sprites = PutParts<Particles::SpriteParticle, Particles::SpriteParticleSave>(w, TAG_SPRITE_PARTS, TAG_SPRITE_PARTS_DATA,
		                                                                             Particles::spriteParts, MAX_SPRITEPARTS);
		meshes = PutParts<Particles::MeshParticle, Particles::MeshParticleSave>(w, TAG_MESH_PARTS, TAG_MESH_PARTS_DATA,
		                                                                       Particles::meshParts, MAX_MESHPARTS);
		if ((int32_t)w.size() + 8 > max_words)
		{
			NGLog(NG_LOG_TYPE_ERROR, "ParticleSystem: %u sprite and %u mesh particle(s) do not fit the NG block - saved without them",
			      sprites, meshes);
			w.resize(before);
			sprites = meshes = 0;
		}
	}
	if (with_global)
	{
		const uint32_t tick = PSPort::gameTick;
		const uint8_t bytes[4] = {(uint8_t)tick, (uint8_t)(tick >> 8), (uint8_t)(tick >> 16), (uint8_t)(tick >> 24)};
		PutToken(w, TAG_GLOBAL, bytes, 4);
	}
	w.push_back(0);   // AddTokenFinalSequence
	w.push_back(0);
	if ((int32_t)w.size() > max_words)
		return 0;
	memcpy(out, w.data(), w.size() * sizeof(uint16_t));

	if (DebugSaveData())
	{
		std::vector<NGPluginTokenRef> toks;
		NGPluginParseTokens(w.data(), (int32_t)w.size(), toks);
		fprintf(stderr, "PARTICLES_SAVEDATA: write plugin %u%s%s, %d words; tick %u, %u sprite and %u mesh particle(s), hash %08x\n",
		        (uint32_t)w[0], with_local ? " LOCAL" : "", with_global ? " GLOBAL" : "", (int32_t)w.size(), PSPort::gameTick,
		        sprites, meshes, PartsHash(toks));
		fflush(stderr);
	}
	return (int32_t)w.size();
}

bool NGReadParticlePluginData(const uint16_t* words, int32_t count, bool hub_block)
{
	if (!NGParticlePluginDataWritable() || count < 1)
		return false;
	std::vector<NGPluginTokenRef> toks;
	if (!NGPluginParseTokens(words, count, toks))
		return false;

	// Every token must be one the plugin writes, in its sizes - nothing is applied before that holds.
	bool local = false, particles = false;
	const uint16_t* global = nullptr;
	uint32_t actions = 0;
	for (const NGPluginTokenRef& t : toks)
	{
		particles |= t.tag == TAG_SPRITE_PARTS || t.tag == TAG_MESH_PARTS || t.tag == TAG_SPRITE_PARTS_DATA ||
		             t.tag == TAG_MESH_PARTS_DATA;
		switch (t.tag)
		{
		case TAG_LOCAL:
			if (t.bytes != 2)
				return false;
			local = true;
			break;
		case TAG_GLOBAL:
			if (t.bytes != 4)
				return false;
			global = t.data;
			break;
		case TAG_ACTIONS:
			if (t.bytes < 2 || t.bytes != 2 + 32 * (int32_t)t.data[0])
				return false;
			actions = t.data[0];
			break;
		case TAG_SPRITE_PARTS:
			if (t.bytes < 2 || t.data[0] > MAX_SPRITEPARTS || t.bytes != 2 + (int32_t)sizeof(Particles::SpriteParticleSave) * t.data[0])
				return false;
			break;
		case TAG_MESH_PARTS:
			if (t.bytes < 2 || t.data[0] > MAX_MESHPARTS || t.bytes != 2 + (int32_t)sizeof(Particles::MeshParticleSave) * t.data[0])
				return false;
			break;
		case TAG_SPRITE_PARTS_DATA:
		case TAG_MESH_PARTS_DATA:
			if (t.bytes < 2)
				return false;
			break;
		default:
			return false;
		}
	}
	if (!local && !global)
		return false;
	if ((!local || (!global && !particles)) && words[0] != NGParticlePluginNumber())
		return false;   // a lone 4-byte GLOBAL token could be another plugin's: ours only by number. So
		                // could a two-byte LOCAL without GLOBAL or particles - a hub level block of every
		                // empty-struct plugin (footprints', Video's, ObjectHelper's; log 1111): it holds
		                // nothing this reader applies, and taking it kept footprints' from its own reader

	if (global && stateOpen)
		PSPort::gameTick = (uint32_t)global[0] | ((uint32_t)global[1] << 16);

	// cbLoadMyData, token by token in the file's order. The particles need the level's Lua state
	// and its groups, which this engine has made before a savegame is read (NGParticleSystemLevelStart).
	uint32_t sprites = 0, meshes = 0;
	bool skipped = false;
	for (const NGPluginTokenRef& t : toks)
	{
		const char* bytes = reinterpret_cast<const char*>(t.data);
		switch (t.tag)
		{
		case TAG_SPRITE_PARTS:
		case TAG_MESH_PARTS:
		case TAG_SPRITE_PARTS_DATA:
		case TAG_MESH_PARTS_DATA:
			if (!levelActive)
			{
				skipped = true;
				break;
			}
			if (t.tag == TAG_SPRITE_PARTS)
				ApplyRecords<Particles::SpriteParticle, Particles::SpriteParticleSave>(
					reinterpret_cast<const uint8_t*>(t.data + 1), sprites = t.data[0], Particles::spriteParts);
			else if (t.tag == TAG_MESH_PARTS)
				ApplyRecords<Particles::MeshParticle, Particles::MeshParticleSave>(
					reinterpret_cast<const uint8_t*>(t.data + 1), meshes = t.data[0], Particles::meshParts);
			else
			{
				// the bytes start with the count of particles the tables belong to (the file's)
				short n;
				memcpy(&n, bytes, sizeof(short));
				const int max = t.tag == TAG_SPRITE_PARTS_DATA ? MAX_SPRITEPARTS : MAX_MESHPARTS;
				const uint32_t tables = n < 0 ? 0 : (uint32_t)(n > max ? max : n);
				if (t.tag == TAG_SPRITE_PARTS_DATA)
					ApplyData(bytes + sizeof(short), bytes + t.bytes, tables, Particles::spriteParts);
				else
					ApplyData(bytes + sizeof(short), bytes + t.bytes, tables, Particles::meshParts);
			}
			break;
		}
	}
	if (skipped)
	{
		NGLog(NG_LOG_TYPE_NOTE, "ParticleSystem: a save holds particles for a level without level scripts here - not restored");
	}
	if (actions)
	{
		NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
		      "ParticleSystem: a save holds %u progressive action(s) of the plugin, which defines none - not read", actions);
	}

	const int32_t here = NGParticlePluginNumber();
	if (words[0] != here || DebugSaveData())
	{
		NGLog(NG_LOG_TYPE_PRINT, "ParticleSystem: its data read from chunk 0x8046%s, plugin %u in the save (%d here)",
		      hub_block ? " of a hub block" : "", (uint32_t)words[0], here);
	}
	if (DebugSaveData())
	{
		fprintf(stderr, "PARTICLES_SAVEDATA: read plugin %u%s:%s%s tick %u, %u sprite and %u mesh particle(s), hash %08x\n",
		        (uint32_t)words[0], hub_block ? " (hub block)" : "", local ? " LOCAL" : "", global ? " GLOBAL" : "", PSPort::gameTick,
		        sprites, meshes, PartsHash(toks));
		fflush(stderr);
	}
	return true;
}
