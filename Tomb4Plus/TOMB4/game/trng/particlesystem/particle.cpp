#include "ps_tomb4.h"
#include "../trng_flep_patches.h"   // Tomb4Plus: FLEP vertex shader, below
#include "particle.h"
#include "utilities.h"
#include "logger.h"

using namespace Utilities;

namespace Diagnostics
{
	double performanceMultiplier;
	int activeSpriteParticles;
	int activeMeshParticles;
	double initTime;
	double updateTime;
	double drawTime;
	double initTimePeak;
	double updateTimePeak;
	double drawTimePeak;
}

// Tomb4Plus: the plugin's DIAGNOSTICS build times its three phases with the
// Windows performance counter and prints them on screen; that build is not
// the released one. The counters stay, the timing does not.
double Diagnostics::Time(void (*targetFunction)())
{
	targetFunction();
	return 0;
}

void Diagnostics::SetPeaks()
{
}

void Diagnostics::Print()
{
}

void Diagnostics::Initialise()
{
	Diagnostics::performanceMultiplier = 0;
}

void Diagnostics::ResetFrame()
{
	activeSpriteParticles = 0;
	activeMeshParticles = 0;
	initTime = 0;
	updateTime = 0;
	drawTime = 0;
}

void Diagnostics::ResetLevel()
{
	initTimePeak = 0;
	updateTimePeak = 0;
	drawTimePeak = 0;
}


// ************  namespace ParticleFactory  ****************

namespace Particles
{

	int nextSpritePart;
	SpriteParticle spriteParts[MAX_SPRITEPARTS];
	int nextMeshPart;
	MeshParticle meshParts[MAX_MESHPARTS];
	int nextPartGroup;
	ParticleGroup partGroups[MAX_PARTGROUPS];
	int nextModule;
	Module modules[MAX_MODULES];
	
	BoundFunction functionRefs[MAX_FUNCREFS];

	FunctionType GetCaller()
	{
		auto ptr = reinterpret_cast<FunctionType*>(Script::GetExtraSpace());
		return *ptr;
	}

	void SetCaller(FunctionType caller)
	{
		auto ptr = reinterpret_cast<FunctionType*>(Script::GetExtraSpace());
		*ptr = caller;
	}

	CallerGuard::CallerGuard(FunctionType caller)
	{
		previousCaller = GetCaller();
		SetCaller(caller);
	}

	CallerGuard::~CallerGuard()
	{
		SetCaller(previousCaller);
	}

	int GetFreeSpritePart()
	{
		int i, free;
		SpriteParticle* part;
	
		for (part = &spriteParts[nextSpritePart], free = nextSpritePart, i = 0; i < MAX_SPRITEPARTS; ++i)
		{
			if (part->lifeCounter <= 0)
			{
				nextSpritePart = (free + 1) % MAX_SPRITEPARTS;

				spriteParts[free] = SpriteParticle();
				spriteParts[free].emitterIndex = NO_ITEM;
				spriteParts[free].emitterNode = NO_MESH;
				spriteParts[free].data.table = Script::StoreNewTable();
				return free;
			}

			if (free == MAX_SPRITEPARTS - 1)
			{
				part = &spriteParts[0];
				free = 0;
			}
			else
			{
				part++;
				free++;
			}
		}
	
		int eldest = INT32_MAX;
		free = 0;
		part = &spriteParts[0];

		for (i = 0; i < MAX_SPRITEPARTS; ++i, ++part)
		{
			if (part->lifeCounter < eldest)
			{
				free = i;
				eldest = part->lifeCounter;
			}
		}

		nextSpritePart = (free + 1) % MAX_SPRITEPARTS;

		Script::DeleteTable(spriteParts[free].data.table);
		spriteParts[free] = SpriteParticle();
		spriteParts[free].emitterIndex = NO_ITEM;
		spriteParts[free].emitterNode = NO_MESH;
		spriteParts[free].data.table = Script::StoreNewTable();
		return free;
	}


	int GetFreeMeshPart()
	{
		int i, free;
		MeshParticle* part;

		for (part = &meshParts[nextMeshPart], free = nextMeshPart, i = 0; i < MAX_MESHPARTS; ++i)
		{
			if (part->lifeCounter <= 0)
			{
				nextMeshPart = (free + 1) % MAX_MESHPARTS;

				meshParts[free] = MeshParticle();
				meshParts[free].emitterIndex = NO_ITEM;
				meshParts[free].emitterNode = NO_MESH;
				meshParts[free].data.table = Script::StoreNewTable();
				return free;
			}

			if (free == MAX_MESHPARTS - 1)
			{
				part = &meshParts[0];
				free = 0;
			}
			else
			{
				part++;
				free++;
			}
		}

		int eldest = INT32_MAX;
		free = 0;
		part = &meshParts[0];

		for (i = 0; i < MAX_MESHPARTS; ++i, ++part)
		{
			if (part->lifeCounter < eldest)
			{
				free = i;
				eldest = part->lifeCounter;
			}
		}

		nextMeshPart = (free + 1) % MAX_MESHPARTS;

		Script::DeleteTable(meshParts[free].data.table);
		meshParts[free] = MeshParticle();
		meshParts[free].emitterIndex = NO_ITEM;
		meshParts[free].emitterNode = NO_MESH;
		meshParts[free].data.table = Script::StoreNewTable();
		return free;
	}


	int GetFreeParticleGroup()
	{
		int free;

		free = nextPartGroup;
		if (free < MAX_PARTGROUPS)
		{
			nextPartGroup++;
			partGroups[free] = ParticleGroup();
			partGroups[free].groupIndex = free;
			partGroups[free].blendMode = BlendMode::BLEND_COLORADD;
			partGroups[free].spriteSlot = SLOT_DEFAULT_SPRITES;
			partGroups[free].autoTrigger = true;
			return free;
		}
		return -1;
	}

	int GetFreeModule()
	{
		int free;

		free = nextModule;
		if (free < MAX_MODULES)
		{
			nextModule++;
			modules[free] = Module();
			modules[free].groups.table = Script::StoreNewTable();
			modules[free].parameters.table = Script::StoreNewTable();
			return free;
		}
		return -1;
	}

	int GetLastModule()
	{
		return nextModule - 1;
	}

	void ClearParts()
	{
		for (int i = 0; i < MAX_SPRITEPARTS; i++)
			spriteParts[i] = SpriteParticle();
		nextSpritePart = 0;

		for (int i = 0; i < MAX_MESHPARTS; i++)
			meshParts[i] = MeshParticle();
		nextMeshPart = 0;
	}

	void ClearPartGroups()
	{
		for (int i = 0; i < MAX_PARTGROUPS; i++)
			partGroups[i] = ParticleGroup();
		nextPartGroup = 0;
	}

	void ClearModules()
	{
		for (int i = 0; i < MAX_MODULES; i++)
			modules[i] = Module();
		nextModule = 0;
	}

	void ClearFunctionRefs()
	{
		for (int i = 0; i < MAX_FUNCREFS; i++)
			functionRefs[i] = BoundFunction();
	}

	void UpdateParts()
	{
		UpdateSprites();
		UpdateMeshes();
		PostUpdateLoop();

		PSPort::gameTick++;
	}

	static ulong randomHashInt(ulong i0)
	{
		ulong z0 = (i0 * 1831267127) ^ i0;
		ulong z1 = (z0 * 3915839201) ^ (z0 >> 20);
		ulong z2 = (z1 * 1561867961) ^ (z1 >> 24);
		return z2;
	}

	void UpdateSprites()
	{
		SpriteParticle* part = &spriteParts[0];

		Particles::CallerGuard guard(FUNCTION_UPDATE);

		Script::PreFunctionLoop();
		for (int i = 0; i < MAX_SPRITEPARTS; ++i, ++part)
		{
			if (part->lifeCounter <= 0 || part->createdInCurrentLoop)
				continue;

			auto& pgroup = partGroups[part->groupIndex];

			if (part->emitterIndex >= 0 && !pgroup.screenSpace)
			{
				int cutoff = 0;

				if (pgroup.attach.cutoff > 0)
					cutoff = pgroup.attach.cutoff;
				if (pgroup.attach.random > 1)
					cutoff += (randomHashInt(825364519 + i) % pgroup.attach.random);
					
				if ((part->lifeSpan - part->lifeCounter) >= cutoff)
					part->Detach();
			}

			int fadetime = part->lifeSpan;
			int lifefactor = (part->lifeSpan - part->lifeCounter);

			if (part->colorFadeTime)
			{
				if (part->colorFadeTime < 0 && part->lifeSpan >(-part->colorFadeTime))
				{
					fadetime = -part->colorFadeTime;
					lifefactor = -(part->lifeCounter + part->colorFadeTime);
				}
				else if (part->lifeSpan > part->colorFadeTime)
					fadetime = part->colorFadeTime;
			}

			float t = Clamp(lifefactor / float(fadetime), 0.0f, 1.0f);
			part->colCust = Lerp(part->colStart, part->colEnd, t);

			t = part->Parameter();
			part->sizeCust = SaturateRound<ushort>(Lerp(float(part->sizeStart), float(part->sizeEnd), t));

			if (!Script::ExecuteFunction(pgroup.updateIndex, part))
				Script::DeleteFunction(&pgroup.updateIndex);

			if (pgroup.screenSpace)
				part->vel.z = part->accel.z = 0;

			part->vel += part->accel;
			part->pos += part->vel;
			part->rot += part->rotVel;

			--part->lifeCounter;
			if (!part->lifeCounter)
			{
				if (pgroup.immortal)
					part->lifeCounter = part->lifeSpan;
				else
					Script::DeleteTable(part->data.table);
			}
		}

		Script::PostFunctionLoop();
	}


	void UpdateMeshes()
	{
		auto part = &meshParts[0];

		Particles::CallerGuard guard(FUNCTION_UPDATE);
		Script::PreFunctionLoop();
		for (int i = 0; i < MAX_MESHPARTS; ++i, ++part)
		{
			if (part->lifeCounter <= 0 || part->createdInCurrentLoop)
				continue;

			auto& pgroup = partGroups[part->groupIndex];

			if (part->emitterIndex >= 0 && !pgroup.screenSpace)
			{
				int cutoff = 0;

				if (pgroup.attach.cutoff > 0)
					cutoff = pgroup.attach.cutoff;
				if (pgroup.attach.random > 1)
					cutoff += (randomHashInt(825364519 + i) % pgroup.attach.random);

				if ((part->lifeSpan - part->lifeCounter) >= cutoff)
					part->Detach();
			}

			if (!Script::ExecuteFunction(pgroup.updateIndex, part))
				Script::DeleteFunction(&pgroup.updateIndex);

			if (pgroup.screenSpace)
				part->vel.z = part->accel.z = 0;

			part->vel += part->accel;
			part->pos += part->vel;
			part->rot.x += part->rotVel.x;
			part->rot.y += part->rotVel.y;
			part->rot.z += part->rotVel.z;

			--part->lifeCounter;
			if (!part->lifeCounter)
			{
				if (pgroup.immortal)
					part->lifeCounter = part->lifeSpan;
				else
					Script::DeleteTable(part->data.table);
			}
		}

		Script::PostFunctionLoop();
	}


	void PostUpdateLoop()
	{
		SpriteParticle* sprite = &spriteParts[0];
		for (int i = 0; i < MAX_SPRITEPARTS; ++i, ++sprite)
			sprite->createdInCurrentLoop = false;

		MeshParticle* mesh = &meshParts[0];
		for (int i = 0; i < MAX_MESHPARTS; ++i, ++mesh)
			mesh->createdInCurrentLoop = false;
	}


	void DrawParts()
	{
		DrawSprites();
		DrawMeshes();
	}


	void DrawSprites()
	{
		phd_PushMatrix();
		phd_TranslateAbs(lara_item->pos.x_pos, lara_item->pos.y_pos, lara_item->pos.z_pos);

		SpriteParticle* part = &spriteParts[0];

		int x1 = 0, y1 = 0, z1 = 0;
		for (int i = 0; i < MAX_SPRITEPARTS; ++i, ++part)
		{
			if (part->lifeCounter <= 0)
				continue;

			Diagnostics::activeSpriteParticles++;

			const auto& pgroup = partGroups[part->groupIndex];

			if (pgroup.drawMode == DrawMode::DRAW_NONE)
				continue;

			int32_t viewCoords[6] = { 0,0,0,0,0,0 };

			if (pgroup.screenSpace)
			{
				if (part->pos.x < -1.0f || part->pos.x > 2.0f || part->pos.y < -1.0f || part->pos.y > 2.0f)
				{
					part->lifeCounter = 0;
					continue;
				}

				viewCoords[0] = SaturateRound<int32_t>(part->pos.x * phd_winxmax);
				viewCoords[1] = SaturateRound<int32_t>(part->pos.y * phd_winxmax);
				viewCoords[2] = SaturateRound<int32_t>(part->pos.z + f_mznear);

				if (pgroup.drawMode > DrawMode::DRAW_SQUARE)
				{
					float size = part->sizeCust;
					auto vel = part->vel;

					size *= (1.0f / 32.0f);

					if (pgroup.lineIgnoreVel)
						vel = vel.normalized() * (1.0f / 32.0f);

					vel *= size;

					float xf = (part->pos.x - vel.x) * phd_winxmax;
					float yf = (part->pos.y - vel.y) * phd_winxmax;

					viewCoords[3] = SaturateRound<int32_t>(xf);
					viewCoords[4] = SaturateRound<int32_t>(yf);
					viewCoords[5] = viewCoords[2];
				}
			}
			else
			{
				auto partPos = part->AbsPos();

				x1 = SaturateRound<int>(partPos.x);
				y1 = SaturateRound<int>(partPos.y);
				z1 = SaturateRound<int>(partPos.z);

				if (pgroup.lightMode == LIGHT_DYNAMIC)
				{
					const auto col = CalculateVertexDynamicLighting(x1, y1, z1);
					part->colCust.R = Clamp(part->colCust.R + col.R, 0, 255);
					part->colCust.G = Clamp(part->colCust.G + col.G, 0, 255);
					part->colCust.B = Clamp(part->colCust.B + col.B, 0, 255);
				}

				x1 -= lara_item->pos.x_pos;
				y1 -= lara_item->pos.y_pos;
				z1 -= lara_item->pos.z_pos;

				if (x1 < -MAX_DRAWDIST || x1 > MAX_DRAWDIST ||
					y1 < -MAX_DRAWDIST || y1 > MAX_DRAWDIST ||
					z1 < -MAX_DRAWDIST || z1 > MAX_DRAWDIST)
				{
					part->lifeCounter = 0;
					continue;
				}

				// convert from world coordinates to screen coordinates
				// Tomb4Plus: the plugin multiplies by the exe's integer matrix
				// (phd_mxptr, 14 fraction bits) and shifts the depth down by
				// 14. The engine projects its own sparks with the float matrix
				// (mMXPtr, world units), which is the same transform without
				// the 32-bit products; the depth needs no shift.
				float result[3] = { 0, 0, 0 };

				result[0] = (mMXPtr[M00] * x1 + mMXPtr[M01] * y1 + mMXPtr[M02] * z1 + mMXPtr[M03]);
				result[1] = (mMXPtr[M10] * x1 + mMXPtr[M11] * y1 + mMXPtr[M12] * z1 + mMXPtr[M13]);
				result[2] = (mMXPtr[M20] * x1 + mMXPtr[M21] * y1 + mMXPtr[M22] * z1 + mMXPtr[M23]);

				float zv = f_persp / result[2];
				viewCoords[0] = SaturateRound<int32_t>(result[0] * zv + f_centerx);
				viewCoords[1] = SaturateRound<int32_t>(result[1] * zv + f_centery);
				viewCoords[2] = (int32_t)result[2];

				// if particle is a line do world to screen transform for second vertex
				if (pgroup.drawMode > DrawMode::DRAW_SQUARE)
				{
					float size = part->sizeCust;
					auto vel = part->vel;

					if (pgroup.lineIgnoreVel)
						vel = vel.normalized(); // ignore speed contribution to particle's size
					else
						size *= (1.0f / 32.0f); // else scale down size

					vel *= size;

					if (part->emitterIndex >= 0)
					{
						if (pgroup.attach.tether == TETHER_ROTATING)
						{
							auto item = lara_item;
							if (part->emitterIndex >= 0 && part->emitterIndex < level_items)
								item = &items[part->emitterIndex];

							if (part->emitterNode >= 0) // if attached to specific mesh node of item
							{
								vel = GetJointPos(item, part->emitterNode, SaturateRound<int>(vel.x), SaturateRound<int>(vel.y), SaturateRound<int>(vel.z)) - GetJointPos(item, part->emitterNode, 0, 0, 0);
							}
							else // no mesh node, use item's pos
							{
								vel = RotatePoint3D(vel, item->pos.x_rot, item->pos.y_rot, item->pos.z_rot);
							}
						}
					}

					x1 = SaturateRound<int>(x1 - vel.x);
					y1 = SaturateRound<int>(y1 - vel.y);
					z1 = SaturateRound<int>(z1 - vel.z);

					result[0] = (mMXPtr[M00] * x1 + mMXPtr[M01] * y1 + mMXPtr[M02] * z1 + mMXPtr[M03]);
					result[1] = (mMXPtr[M10] * x1 + mMXPtr[M11] * y1 + mMXPtr[M12] * z1 + mMXPtr[M13]);
					result[2] = (mMXPtr[M20] * x1 + mMXPtr[M21] * y1 + mMXPtr[M22] * z1 + mMXPtr[M23]);

					zv = f_persp / result[2];
					viewCoords[3] = SaturateRound<int32_t>(result[0] * zv + f_centerx);
					viewCoords[4] = SaturateRound<int32_t>(result[1] * zv + f_centery);
					viewCoords[5] = (int32_t)result[2];
				}
			}

			int32_t minSize = 4;

			// draw the particle to the given screen coordinates
			part->DrawSpritePart(pgroup, viewCoords, minSize);
		}

		phd_PopMatrix();
	}


	void DrawMeshes()
	{
		auto part = &meshParts[0];

		for (int i = 0; i < MAX_MESHPARTS; ++i, ++part)
		{
			if (part->lifeCounter > 0)
			{
				Diagnostics::activeMeshParticles++;

				if (part->object >= 0 && objects[part->object].loaded)
					part->DrawMeshPart();
			}
		}
	}


	void InitParts()
	{
		Particles::CallerGuard guard(FUNCTION_INIT);
		Script::PreFunctionLoop();
		for (int i = 0; i < nextPartGroup; i++)
		{
			if (partGroups[i].autoTrigger && !Script::ExecuteFunction(partGroups[i].initIndex, nullptr))
				Script::DeleteFunction(&partGroups[i].initIndex);
		}
		Script::PostFunctionLoop();
	}


	void InitLevelScript(const char* base)
	{
		char name[100];

		snprintf(name, sizeof(name), "levelscripts\\%s", base);
		Particles::CallerGuard guard(FUNCTION_LEVEL);
		Script::PreFunctionLoop();
		if (!Script::LoadFunctions(name))
		{
			if (!LuaHelpers::GetScriptIntegrity())
				Script::EmitFailure(FormatString("cannot load '%s' level script", base), Logger::Error);
			else
				LuaHelpers::ExitSystem(FormatString("Level script '%s' cannot be found.", base));
		}
		Script::PostFunctionLoop();
	}


	void ExecuteBoundFunction(int index)
	{
		auto function = LuaHelpers::GetBoundFunction(index);
		if (!function)
			return;

		Particles::CallerGuard guard(function->type);
		Script::PreFunctionLoop();
		int ref = function->ref;
		if (!Script::ExecuteFunction(ref, nullptr))
			Script::DeleteFunction(&ref);
		Script::PostFunctionLoop();
	}


	// ************ BaseParticle methods ************ //

	float BaseParticle::Parameter()
	{
		return (lifeSpan - lifeCounter) / float(lifeSpan);
	}


	void BaseParticle::LimitSpeed(float speedMax)
	{
		float speed = vel.magnitude();
		if (speed > speedMax)
			vel *= (speedMax / speed);
	}


	Vector3f BaseParticle::AbsPos()
	{
		auto absPos = pos;
		const auto& tether = partGroups[groupIndex].attach.tether;

		if (tether != TetherType::TETHER_NONE && emitterIndex >= 0 && emitterIndex < level_items)
		{
			auto item = &items[emitterIndex];

			auto relPos = pos;

			if (emitterNode >= 0) // if attached to specific mesh node of item
			{
				if (tether == TetherType::TETHER_ROTATING)
					relPos = GetJointPos(item, emitterNode, SaturateRound<int>(relPos.x), SaturateRound<int>(relPos.y), SaturateRound<int>(relPos.z));
				else
					relPos += GetJointPos(item, emitterNode, 0, 0, 0);
			}
			else // no mesh node, use item's pos
			{
				if (tether == TetherType::TETHER_ROTATING)
					relPos = RotatePoint3D(relPos, item->pos.x_rot, item->pos.y_rot, item->pos.z_rot);

				relPos.x += item->pos.x_pos;
				relPos.y += item->pos.y_pos;
				relPos.z += item->pos.z_pos;
			}

			absPos = relPos;
		}

		return absPos;
	}


	void BaseParticle::Attach(int itemIndex, int node)
	{
		if (itemIndex < 0 || itemIndex >= level_items)
			return;

		auto item = &items[itemIndex];
		const auto& tether = partGroups[groupIndex].attach.tether;
		Vector3f relPos;

		if (tether != TetherType::TETHER_NONE)
		{
			if (node >= 0)
			{
				if (tether == TetherType::TETHER_ROTATING)
					relPos = GetJointPos(item, node, SaturateRound<int>(relPos.x), SaturateRound<int>(relPos.y), SaturateRound<int>(relPos.z));
				else
					relPos += GetJointPos(item, node, 0, 0, 0);
			}
			else if (itemIndex >= 0)
			{
				if (tether == TetherType::TETHER_ROTATING)
					relPos = RotatePoint3D(relPos, item->pos.x_rot, item->pos.y_rot, item->pos.z_rot);

				relPos.x += item->pos.x_pos;
				relPos.y += item->pos.y_pos;
				relPos.z += item->pos.z_pos;

				node = NO_MESH;
			}
		}

		pos = (AbsPos() - relPos);
		emitterIndex = (short)itemIndex;
		emitterNode = (char)node;
	}


	void BaseParticle::Detach()
	{
		pos = AbsPos();

		emitterIndex = NO_ITEM;
		emitterNode = NO_MESH;
	}


	bool BaseParticle::CollideWalls(bool bounce, float rebound)
	{
		const auto& tether = partGroups[groupIndex].attach.tether;

		if (tether == TetherType::TETHER_NONE || emitterIndex < 0)
		{
			auto testp = RoundPos(pos + vel);
			auto p = RoundPos(pos);

			if ((p.x >> 10) != (testp.x >> 10) || (p.z >> 10) != (testp.z >> 10))
			{
				short tRoom = roomIndex;
				int wallCurrentPos = TestForWall(p.x, p.y, p.z, &tRoom);

				if (roomIndex != tRoom)
					roomIndex = tRoom;

				if (!wallCurrentPos)
				{
					bool wallCollision = false;

					if (TestForWall(p.x, p.y, testp.z, &tRoom))
					{
						if (bounce)
							vel.z = -(vel.z * rebound);
						wallCollision = true;
					}
					if (TestForWall(testp.x, p.y, p.z, &tRoom))
					{
						if (bounce)
							vel.x = -(vel.x * rebound);
						wallCollision = true;
					}

					return wallCollision;
				}
			}
		}

		return false;
	}


	bool BaseParticle::CollideFloors(bool bounce, float rebound, float minBounce, int collMargin, bool accurate)
	{
		const auto& tether = partGroups[groupIndex].attach.tether;

		if (tether == TetherType::TETHER_NONE || emitterIndex < 0)
		{
			if (minBounce < 0)
				minBounce = 0.0f;

			auto testp = RoundPos(pos + vel);
			short tRoom = roomIndex;

			Tr4FloorInfo* floor = (Tr4FloorInfo*)GetFloor(testp.x, testp.y, testp.z, &tRoom);

			if (roomIndex != tRoom)
				roomIndex = tRoom;

			int height = GetHeight(floor, testp.x, testp.y, testp.z);
			int fh = height - collMargin;
			int ch = GetCeiling(floor, testp.x, testp.y, testp.z);

			if (height != NO_HEIGHT && (testp.y >= fh || testp.y <= ch))
			{
				if (bounce)
				{
					if (abs(vel.y) > minBounce)
					{
						if (testp.y > fh && accurate)
						{
							auto n = GetSlopeNormal(floor, testp.x, testp.y, testp.z);

							// get reflection vector off slope surface
							auto reflected = vel - (n * vel.dot(n) * 2);
							vel = reflected * rebound;
						}
						else
							vel.y = -(vel.y * rebound);

					}
					else if (testp.y >= fh)
					{
						pos.y = (float)fh;
						vel.y = 0;
					}
				

					if (pos.y > fh)
						pos.y = (float)fh;
					else if (pos.y < ch)
						pos.y = (float)ch;
				}

				return true;
			}
		}

		return false;
	}


	bool BaseParticle::CollidedWithItem(Tr4ItemInfo* item, int radius)
	{
		if (item)
		{
			// Tomb4Plus: the bounds are six words - min / max x, y, z.
			const int16_t* bounds = GetBoundsAccurate(item);
			auto p = RoundPos(AbsPos());

			int y = p.y - item->pos.y_pos;
			if (y >= bounds[2] - radius && y <= bounds[3] + radius)
			{
				int dx = p.x - item->pos.x_pos;
				int dz = p.z - item->pos.z_pos;
				float s = sin(ShortToRad(item->pos.y_rot));
				float c = cos(ShortToRad(item->pos.y_rot));
				int x = int(dx * c - dz * s);
				int z = int(dx * s + dz * c);

				if (x >= bounds[0] - radius &&
					x <= radius + bounds[1] &&
					z >= bounds[4] - radius &&
					z <= radius + bounds[5]) { return true;}
			}
		}

		return false;
	}


	Vector3f BaseParticle::FollowTarget(const Vector3f& v, float maxSpeed, float distInner, float distOuter)
	{
		Vector3f vec;

		auto dirVect = v - pos;

		float dist = dirVect.magnitude();

		if (dist && dist > distInner)
			vec = dirVect * (InverseLerp(distInner, distOuter, dist) * maxSpeed / dist);

		return vec;
	}


	Vector3f BaseParticle::WindVelocities(float factor)
	{
		factor = Clamp(factor, 0.0f, 1.0f);

		return Vector3f(SmokeWindX * factor, 0, SmokeWindZ * factor);
	}


	bool BaseParticle::TargetHoming(Tr4ItemInfo* item, int targetNode, float homingFactor, float homingAccel, bool predict)
	{
		if (!item)
			return false;

		auto targetPos = GetJointPos(item, targetNode, 0, 0, 0);

		if (predict)
		{
			float s = sin(ShortToRad(item->pos.y_rot));
			float c = cos(ShortToRad(item->pos.y_rot));

			Vector3f heading(item->speed * s, item->fallspeed, item->speed * c);

			float time = RealDist(pos, targetPos) / vel.magnitude();

			targetPos += (heading * time);
		}

		auto dir = (targetPos - pos).normalized();

		if (homingFactor < 0)
		{
			dir = -dir;
			homingFactor = -homingFactor;
		}

		auto slerpVel = vel.normalized().slerp(dir, homingFactor);
		vel = slerpVel * (vel.magnitude() + homingAccel);

		return true;
	}


	Vector3f BaseParticle::AvoidRoomGeometry(int wallMargin, int floorMargin, float factor)
	{
		Vector3f v;
		auto p = RoundPos(pos);

		short room = roomIndex;

		if (TestForWall(p.x + wallMargin, p.y, p.z, &room))
			v.x -= factor;

		if (TestForWall(p.x - wallMargin, p.y, p.z, &(room = roomIndex)))
			v.x += factor;

		if (TestForWall(p.x, p.y, p.z + wallMargin, &(room = roomIndex)))
			v.z -= factor;

		if (TestForWall(p.x, p.y, p.z - wallMargin, &(room = roomIndex)))
			v.z += factor;

		Tr4FloorInfo* floor = (Tr4FloorInfo*)GetFloor(p.x, p.y, p.z, &roomIndex);

		int h = GetHeight(floor, p.x, p.y, p.z) - p.y;
		if (h < floorMargin)
			v.y -= factor;

		int c = p.y - GetCeiling(floor, p.x, p.y, p.z);
		if (c < floorMargin)
			v.y += factor;

		return v;
	}


	Vector3f BaseParticle::AttractToItem(Tr4ItemInfo* item, float radius, float factor)
	{
		Vector3f v;

		Vector3f ipos((float)item->pos.x_pos, (float)item->pos.y_pos, (float)item->pos.z_pos);

		if (SimpleDist(ipos, pos) < radius)
		{
			float dist = RealDist(ipos, pos);

			if (dist < radius)
				v = (ipos - pos) * (1 / dist) * factor;
		}

		return v;
	}


	// ************ SpriteParticle methods ************ //

	void SpriteParticle::Animate(int startSprite, int endSprite, int frameRate)
	{
		int length = endSprite - startSprite;
		if (!frameRate || length <= 0)
			return;

		int usedSprite = startSprite;

		if (frameRate > 0)
			usedSprite += ((lifeSpan - lifeCounter) / frameRate) % (length + 1);
		else
		{
			// repeat animation cycle (-framerate) times through particle lifespan
			int numCycles = -frameRate;
			usedSprite = int(Lerp(float(usedSprite), float(usedSprite + length), fmod(numCycles * Parameter(), 1.0f)));
		}

		spriteIndex = (ushort)(usedSprite);
	}


	Vector3f SpriteParticle::BoidSeparationRule(float radius, float factor)
	{
		Vector3f v;

		for (int i = 0; i < MAX_SPRITEPARTS; ++i)
		{
			auto part = &spriteParts[i];
			if (part->lifeCounter <= 0 || part == this)
				continue;

			if (part->groupIndex != groupIndex)
				continue;

			if (SimpleDist(pos, part->pos) < radius)
			{
				if (CheckDistFast(pos, part->pos, radius) < 0)
					v -= (part->pos - pos);
			}
		}

		return v * factor;
	}


	Vector3f SpriteParticle::BoidCohesionRule(float radius, float factor)
	{
		Vector3f v;

		int neighbors = 0;
		for (int i = 0; i < MAX_SPRITEPARTS; ++i)
		{
			auto part = &spriteParts[i];
			if (part->lifeCounter <= 0 || part == this)
				continue;

			if (part->groupIndex != groupIndex)
				continue;

			if (SimpleDist(pos, part->pos) < radius)
			{
				if (CheckDistFast(pos, part->pos, radius) < 0)
				{
					v += part->pos;
					++neighbors;
				}
			}
		}

		if (neighbors)
		{
			v *= (1.0f / neighbors);
			v = (v - pos) * factor;
		}

		return v;
	}


	Vector3f SpriteParticle::BoidAlignmentRule(float radius, float factor)
	{
		Vector3f v;

		int neighbors = 0;
		for (int i = 0; i < MAX_SPRITEPARTS; ++i)
		{
			auto part = &spriteParts[i];
			if (part->lifeCounter <= 0 || part == this)
				continue;

			if (part->groupIndex != groupIndex)
				continue;

			if (SimpleDist(pos, part->pos) < radius)
			{
				if (CheckDistFast(pos, part->pos, radius) < 0)
				{
					v += part->vel;
					++neighbors;
				}
			}
		}

		if (neighbors)
		{
			v *= (1.0f / neighbors);
			v = (v - vel) * factor;
		}

		return v;
	}


	void SpriteParticle::DrawSpritePart(const ParticleGroup& pgroup, int32_t* const view, int32_t smallest_size)
	{
		int32_t z1 = view[2];

		if (z1 <= 0)
			return;
		if (z1 >= 0x5000)
			return;

		int cR = colCust.R;
		int cG = colCust.G;
		int cB = colCust.B;

		if (fadeIn)
		{
			int lifeDif = lifeSpan - lifeCounter;
			if (lifeDif < fadeIn)
			{
				float s = lifeDif / float(fadeIn);
				cR = SaturateRound<uchar>(Lerp(0.0f, (float)cR, s));
				cG = SaturateRound<uchar>(Lerp(0.0f, (float)cG, s));
				cB = SaturateRound<uchar>(Lerp(0.0f, (float)cB, s));
			}
		}

		if (fadeOut)
		{
			if (lifeCounter < fadeOut)
			{
				float s = lifeCounter / float(fadeOut);
				cR = SaturateRound<uchar>(Lerp(0.0f, (float)cR, s));
				cG = SaturateRound<uchar>(Lerp(0.0f, (float)cG, s));
				cB = SaturateRound<uchar>(Lerp(0.0f, (float)cB, s));
			}
		}

		if (pgroup.drawMode > DrawMode::DRAW_SQUARE) // line or arrow
		{
			int32_t x1 = view[0];
			int32_t y1 = view[1];
			int32_t z1 = view[2];
			int32_t x2 = view[3];
			int32_t y2 = view[4];
			int32_t z2 = view[5];

			if (ClipLine(x1, y1, z1, x2, y2, z2, phd_winxmin, phd_winymin, phd_winxmax, phd_winymax))
			{
				D3DTLVERTEX v[2];

				int32_t c1 = RGBA(cR, cG, cB, 0xFF);
				int32_t c2 = RGBA(cR >> 2, cG >> 2, cB >> 2, 0xFF);

				v[0].sx = float(x1);
				v[0].sy = float(y1);
				v[0].rhw = f_mpersp / z1 * f_moneopersp;
				v[0].sz = f_a - v[0].rhw * f_boo;
				v[0].color = c1;
				v[0].specular = 0xFF000000;

				v[1].sx = float(x2);
				v[1].sy = float(y2);
				v[1].rhw = f_mpersp / z2 * f_moneopersp;
				v[1].sz = f_a - v[1].rhw * f_boo;
				v[1].color = c2;
				v[1].specular = 0xFF000000;

				(*AddLineSorted)(&v[0], &v[1], 6);

				if (pgroup.drawMode == DrawMode::DRAW_ARROW)
				{
					float dx = (x2 - x1) * 0.5f;
					float dy = (y2 - y1) * 0.5f;

					float sx = dx * SIN_PI_6;
					float cx = dx * COS_PI_6;
					float sy = dy * SIN_PI_6;
					float cy = dy * COS_PI_6;

					v[1].rhw = (v[0].rhw + v[1].rhw) * 0.5f;
					v[1].sz = (v[0].sz + v[1].sz) * 0.5f;

					v[1].sx = x1 + cx + sy;
					v[1].sy = y1 + cy - sx;

					(*AddLineSorted)(&v[0], &v[1], 6);

					v[1].sx = x1 + cx - sy;
					v[1].sy = y1 + cy + sx;

					(*AddLineSorted)(&v[0], &v[1], 6);
				}
			}
		}
		else
		{
			float size;

			if (pgroup.screenSpace)
				size = sizeCust;
			else
			{
				size = phd_persp * sizeCust / float(z1);

				if (size < smallest_size)
					size = (float)smallest_size;
			}

			float xsize = 0.5f, ysize = 0.5f;

			if (sizeRatio)
			{
				xsize = (sizeRatio + 32768.0f) / 65536.0f;
				ysize = 1 - xsize;
			}

			float s1h = size * xsize;
			float s2h = size * ysize;

			int32_t xmin = view[0] + int(s1h);
			int32_t xmax = view[0] - int(s1h);
			int32_t ymin = view[1] + int(s2h);
			int32_t ymax = view[1] - int(s2h);

			if (xmin >= phd_winxmin && xmax < phd_winxmax && ymin >= phd_winymin && ymax < phd_winymax)
			{
				D3DTLVERTEX v[4];
				int32_t x1, y1, x2, y2, x3, y3, x4, y4;

				if (rot)
				{
					float s = sin(ShortToRad(rot));
					float c = cos(ShortToRad(rot));

					float sx1 = (-s1h * s);
					float sx2 = (s1h * s);

					float sy1 = (-s2h * s);
					float sy2 = (s2h * s);

					float cx1 = (-s1h * c);
					float cx2 = (s1h * c);

					float cy1 = (-s2h * c);
					float cy2 = (s2h * c);

					x1 = SaturateRound<int32_t>(sx1 - cy1 + view[0]);
					x2 = SaturateRound<int32_t>(sx2 - cy1 + view[0]);
					x3 = SaturateRound<int32_t>(sx2 - cy2 + view[0]);
					x4 = SaturateRound<int32_t>(sx1 - cy2 + view[0]);

					y1 = SaturateRound<int32_t>(cx1 + sy1 + view[1]);
					y2 = SaturateRound<int32_t>(cx2 + sy1 + view[1]);
					y3 = SaturateRound<int32_t>(cx2 + sy2 + view[1]);
					y4 = SaturateRound<int32_t>(cx1 + sy2 + view[1]);

					setXY4(v, x1, y1, x2, y2, x3, y3, x4, y4, z1, clipflags);
				}
				else
				{
					x1 = view[0] - SaturateRound<int32_t>(s1h);
					x2 = view[0] + SaturateRound<int32_t>(s1h);

					y1 = view[1] - SaturateRound<int32_t>(s2h);
					y2 = view[1] + SaturateRound<int32_t>(s2h);

					setXY4(v, x1, y1, x2, y1, x2, y2, x1, y2, z1, clipflags);
				}

				int32_t c1 = RGBA(cR, cG, cB, 0xFF);

				v[0].color = c1;
				v[1].color = c1;
				v[2].color = c1;
				v[3].color = c1;
				v[0].specular = 0xFF000000;
				v[1].specular = 0xFF000000;
				v[2].specular = 0xFF000000;
				v[3].specular = 0xFF000000;

				TextureStruct tex;
				tex.drawtype = pgroup.blendMode;

				if (!pgroup.drawMode)
				{
					SpriteStruct* sprite = (spriteinfo + objects[pgroup.spriteSlot].mesh_index + spriteIndex);
					tex.tpage = sprite->tpage;
					tex.u1 = sprite->x1;
					tex.v1 = sprite->y1;
					tex.u2 = sprite->x2;
					tex.v2 = sprite->y1;
					tex.u3 = sprite->x2;
					tex.v3 = sprite->y2;
					tex.u4 = sprite->x1;
					tex.v4 = sprite->y2;
				}
				else
				{
					tex.flag = 0;
					tex.tpage = 0;
				}

				(*AddQuadSorted)(v, 0, 1, 2, 3, &tex, 0);
			}
		}
	}

	void SpriteParticle::LoadParticle(const SpriteParticleSave* s)
	{
		pos.x = s->posX;
		pos.y = s->posY;
		pos.z = s->posZ;

		vel.x = s->velX;
		vel.y = s->velY;
		vel.z = s->velZ;

		accel.x = s->accelX;
		accel.y = s->accelY;
		accel.z = s->accelZ;

		groupIndex = s->groupIndex;
		roomIndex = s->roomIndex;
		lifeSpan = s->lifeSpan;
		lifeCounter = s->lifeCounter;
		emitterIndex = s->emitterIndex;
		emitterNode = s->emitterNode;

		spriteIndex = s->spriteIndex;
		sizeStart = s->sizeStart;
		sizeEnd = s->sizeEnd;
		sizeRatio = s->sizeRatio;

		rot = s->rot;
		rotVel = s->rotVel;
		fadeIn = s->fadeIn;
		fadeOut = s->fadeOut;
		colorFadeTime = s->colorFadeTime;

		colStart.R = s->colStartR;
		colStart.G = s->colStartG;
		colStart.B = s->colStartB;

		colEnd.R = s->colEndR;
		colEnd.G = s->colEndG;
		colEnd.B = s->colEndB;

		data.table = Script::StoreNewTable();
	}


	// ************ MeshParticle methods ************ //

	void MeshParticle::Animate(int startMesh, int endMesh, int frameRate)
	{
		int length = endMesh - startMesh;
		if (!frameRate || length <= 0)
			return;

		int usedMesh = startMesh;

		if (frameRate > 0)
			usedMesh += ((lifeSpan - lifeCounter) / frameRate) % (length + 1);
		else
		{
			// repeat animation cycle (-framerate) times through particle lifespan
			int numCycles = -frameRate;
			usedMesh = int(Lerp(float(usedMesh), float(endMesh), fmod(numCycles * Parameter(), 1.0f)));
		}

		mesh = (uchar)(usedMesh);
	}


	void MeshParticle::AlignToVel(float factor, bool invert)
	{
		float correction = float(M_PI_2);

		float phi = -(atan2(vel.z, vel.x) - correction);
		float theta = atan2(sqrt(vel.x * vel.x + vel.z * vel.z), vel.y) - correction;

		if (invert)
		{
			theta = -theta;
			phi += float(M_PI);
		}

		int dy = GetOrientDiff(rot.y, RadToShort(phi));
		int dx = GetOrientDiff(rot.x, RadToShort(theta));

		rot.y += SaturateRound<short>(dy * factor);
		rot.x += SaturateRound<short>(dx * factor);
	}


	void MeshParticle::AlignToTarget(const Vector3f& v, float factor, bool invert)
	{
		float correction = float(M_PI_2);

		auto dir = v - pos;
		float phi = -(atan2(dir.z, dir.x) - correction);
		float theta = atan2(sqrt(dir.x * dir.x + dir.z * dir.z), dir.y) - correction;

		if (invert)
		{
			theta = -theta;
			phi += float(M_PI);
		}

		int dy = GetOrientDiff(rot.y, RadToShort(phi));
		int dx = GetOrientDiff(rot.x, RadToShort(theta));

		factor = Clamp(factor, 0.0f, 1.0f);

		rot.y += SaturateRound<short>(dy * factor);
		rot.x += SaturateRound<short>(dx * factor);
	}


	void MeshParticle::Shatter()
	{
		static Tr4ShatterItem shatter;

		int meshindex = objects[object].mesh_index + (mesh * 2);
		short** meshpp = &meshes[meshindex];
		shatter.meshp = *meshpp;

		auto p = RoundPos(pos);
		shatter.Sphere.x = p.x;
		shatter.Sphere.y = p.y;
		shatter.Sphere.z = p.z;
		shatter.YRot = rot.y;

		shatter.Bit = 0;
		shatter.Flags = 0;
		ShatterObject(&shatter, 0, -32, roomIndex, 0);

		lifeCounter = 1;
	}


	Vector3f MeshParticle::BoidSeparationRule(float radius, float factor)
	{
		Vector3f v;

		for (int i = 0; i < MAX_MESHPARTS; ++i)
		{
			auto part = &meshParts[i];
			if (part->lifeCounter <= 0 || part == this)
				continue;

			if (part->groupIndex != groupIndex)
				continue;

			if (SimpleDist(pos, part->pos) < radius)
			{
				if (CheckDistFast(pos, part->pos, radius) < 0)
					v -= (part->pos - pos);
			}
		}

		return v * factor;
	}


	Vector3f MeshParticle::BoidCohesionRule(float radius, float factor)
	{
		Vector3f v;

		int neighbors = 0;
		for (int i = 0; i < MAX_MESHPARTS; ++i)
		{
			auto part = &meshParts[i];
			if (part->lifeCounter <= 0 || part == this)
				continue;

			if (part->groupIndex != groupIndex)
				continue;

			if (SimpleDist(pos, part->pos) < radius)
			{
				if (CheckDistFast(pos, part->pos, radius) < 0)
				{
					v += part->pos;
					++neighbors;
				}
			}
		}

		if (neighbors)
		{
			v *= (1.0f / neighbors);
			v = (v - pos) * factor;
		}

		return v;
	}


	Vector3f MeshParticle::BoidAlignmentRule(float radius, float factor)
	{
		Vector3f v;

		int neighbors = 0;
		for (int i = 0; i < MAX_MESHPARTS; ++i)
		{
			auto part = &meshParts[i];
			if (part->lifeCounter <= 0 || part == this)
				continue;

			if (part->groupIndex != groupIndex)
				continue;

			if (SimpleDist(pos, part->pos) < radius)
			{
				if (CheckDistFast(pos, part->pos, radius) < 0)
				{
					v += part->vel;
					++neighbors;
				}
			}
		}

		if (neighbors)
		{
			v *= (1.0f / neighbors);
			v = (v - vel) * factor;
		}

		return v;
	}


	void MeshParticle::DrawMeshPart()
	{
		phd_vector projPos = RoundPos(AbsPos());

		const auto& pgroup = partGroups[groupIndex];

		int testx = projPos.x - lara_item->pos.x_pos;
		int testy = projPos.y - lara_item->pos.y_pos;
		int testz = projPos.z - lara_item->pos.z_pos;

		if (testx < -MAX_DRAWDIST || testx > MAX_DRAWDIST ||
			testy < -MAX_DRAWDIST || testy > MAX_DRAWDIST ||
			testz < -MAX_DRAWDIST || testz > MAX_DRAWDIST)
		{
			lifeCounter = 0;
			return;
		}

		phd_PushMatrix();
		phd_TranslateAbs(projPos.x, projPos.y, projPos.z);

		if (phd_mxptr[M23] > phd_znear && phd_mxptr[M23] < phd_zfar)
		{
			phd_RotYXZ(rot.y, rot.x, rot.z);

			if (scale.x != 16384 || scale.y != 16384 || scale.z != 16384)
			{
				StrTripla sVect = { scale.x, scale.y, scale.z };

				ScaleCurrentMatrix(&sVect);
			}

			int meshindex = objects[object].mesh_index + (mesh * 2);
			auto meshpp = &meshes[meshindex];

			int32_t oldAlpha = GlobalAlpha;

			if (transparency)
				GlobalAlpha = (255 - transparency) << 24;

			item.pos.x_pos = SaturateRound<int>(pos.x);
			item.pos.y_pos = SaturateRound<int>(pos.y);
			item.pos.z_pos = SaturateRound<int>(pos.z);
			item.pos.x_rot = rot.x;
			item.pos.y_rot = rot.y;
			item.pos.z_rot = rot.z;
			item.room_number = roomIndex;

			Tr4MeshData* meshData = (Tr4MeshData*)*meshpp;

			if (meshData->prelight)
				item.shade = ConvertTo16BitBGR(tint);
			else
				item.shade = -1;

			short frame[6] = { 0, 0, 0, 0, 0, 0 };

			CalculateObjectLighting(&item, frame);

			// Tomb4Plus: the original draws this from the plugin's DLL, so FLEP's
			// vertex shader applies no rule to it (0x816CE0, log 898).
			ng_flep_vs.plugin_draw = true;
			phd_PutPolygons(*meshpp, -1);
			ng_flep_vs.plugin_draw = false;
			GlobalAlpha = oldAlpha;
		}

		phd_PopMatrix();
	}

	void MeshParticle::LoadParticle(const MeshParticleSave* m)
	{
		pos.x = m->posX;
		pos.y = m->posY;
		pos.z = m->posZ;

		vel.x = m->velX;
		vel.y = m->velY;
		vel.z = m->velZ;

		accel.x = m->accelX;
		accel.y = m->accelY;
		accel.z = m->accelZ;

		groupIndex = m->groupIndex;
		roomIndex = m->roomIndex;
		lifeSpan = m->lifeSpan;
		lifeCounter = m->lifeCounter;
		emitterIndex = m->emitterIndex;
		emitterNode = m->emitterNode;

		rot.x = m->rotX;
		rot.y = m->rotY;
		rot.z = m->rotZ;
		rotVel.x = m->rotVelX;
		rotVel.y = m->rotVelY;
		rotVel.z = m->rotVelZ;

		scale.x = m->scaleX;
		scale.y = m->scaleY;
		scale.z = m->scaleZ;

		object = m->object;
		mesh = m->mesh;

		transparency = m->transparency;

		tint.R = m->tintR;
		tint.G = m->tintG;
		tint.B = m->tintB;

		item.il.fcnt = -1;
		item.il.room_number = -1;
		item.il.RoomChange = 0;
		item.il.nCurrentLights = 0;
		item.il.nPrevLights = 0;
		item.il.ambient = -1;
		item.il.pCurrentLights = item.il.CurrentLights;
		item.il.pPrevLights = item.il.PrevLights;

		data.table = Script::StoreNewTable();
	}

	SpriteParticleSave::SpriteParticleSave(const SpriteParticle& s)
	{
		posX = s.pos.x;
		posY = s.pos.y;
		posZ = s.pos.z;

		velX = s.vel.x;
		velY = s.vel.y;
		velZ = s.vel.z;

		accelX = s.accel.x;
		accelY = s.accel.y;
		accelZ = s.accel.z;

		groupIndex = s.groupIndex;
		roomIndex = s.roomIndex;
		lifeSpan = s.lifeSpan;
		lifeCounter = s.lifeCounter;
		emitterIndex = s.emitterIndex;
		emitterNode = s.emitterNode;

		spriteIndex = s.spriteIndex;
		sizeStart = s.sizeStart;
		sizeEnd = s.sizeEnd;
		sizeRatio = s.sizeRatio;

		rot = s.rot;
		rotVel = s.rotVel;
		fadeIn = s.fadeIn;
		fadeOut = s.fadeOut;
		colorFadeTime = s.colorFadeTime;

		colStartR = s.colStart.R;
		colStartG = s.colStart.G;
		colStartB = s.colStart.B;

		colEndR = s.colEnd.R;
		colEndG = s.colEnd.G;
		colEndB = s.colEnd.B;
	}

	MeshParticleSave::MeshParticleSave(const MeshParticle& m)
	{
		posX = m.pos.x;
		posY = m.pos.y;
		posZ = m.pos.z;

		velX = m.vel.x;
		velY = m.vel.y;
		velZ = m.vel.z;

		accelX = m.accel.x;
		accelY = m.accel.y;
		accelZ = m.accel.z;

		groupIndex = m.groupIndex;
		roomIndex = m.roomIndex;
		lifeSpan = m.lifeSpan;
		lifeCounter = m.lifeCounter;
		emitterIndex = m.emitterIndex;
		emitterNode = m.emitterNode;

		rotX = m.rot.x;
		rotY = m.rot.y;
		rotZ = m.rot.z;
		rotVelX = m.rotVel.x;
		rotVelY = m.rotVel.y;
		rotVelZ = m.rotVel.z;

		scaleX = m.scale.x;
		scaleY = m.scale.y;
		scaleZ = m.scale.z;

		object = m.object;
		mesh = m.mesh;

		transparency = m.transparency;

		tintR = m.tint.R;
		tintG = m.tint.G;
		tintB = m.tint.B;
	}
}