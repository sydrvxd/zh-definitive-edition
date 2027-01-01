// Definitive Edition: Takes series of pictures of effects, to look at new ones and to compare them with those of the original.
// Option "show" of -lanSelfTest with DEFINITIVE_SHOW=fx:name,name;angle:zoom[:pitch];moment,moment,...
//   name = an FXList, a particle system or one of the small effects of W3DEffects::play, moments in logic frames after the start. The same random numbers every time.
// Option "battle": looks at the greatest fight in fixed logic frames, so two versions of the game show the same moments.
// Called by Tests/Lan/effects.ps1.

#include "PreRTS.h"

#include "Common/GlobalData.h"
#include "Common/LanSelfTest.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/RandomValue.h"
#include "GameClient/Display.h"
#include "GameClient/FXList.h"
#include "GameClient/InGameUI.h"
#include "GameClient/ParticleSys.h"
#include "GameClient/View.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Object.h"
#include "GameLogic/PartitionManager.h"

#include <string>
#include <vector>

std::vector<std::string> ShowObject_split(const std::string& text, char at);
Coord3D ShowObject_findPlace(Real radius, bool besideWater);
bool W3DEffects_play(const char* name, const float* pos, const float* speed, float size); // see W3DEffects.h

/// Returns false as soon as everything was shown.
bool ShowEffects_update(UnsignedInt frame, const char* wanted)
{
	static UnsignedInt last = 0, begin = 90;
	static size_t shown = 0, moment = 0;
	static std::vector<std::string> names;
	static std::vector<UnsignedInt> moments;
	static Coord3D place;
	static ParticleSystemID system = INVALID_PARTICLE_SYSTEM_ID;
	if (frame == last || frame < 90)
		return true;
	last = frame;
	if (names.empty())
	{
		TheWritableGlobalData->m_enableDynamicLOD = FALSE; // otherwise a slow computer leaves out particles and two series are not the same
		const std::vector<std::string> parts = ShowObject_split(wanted, ';');
		names = ShowObject_split(parts[0], ',');
		for (const std::string& time : ShowObject_split(parts.size() > 2 ? parts[2] : "5,30", ','))
			moments.push_back(atoi(time.c_str()));
		ThePartitionManager->revealMapForPlayerPermanently(ThePlayerList->getLocalPlayer()->getPlayerIndex());
		place = ShowObject_findPlace(110.0f, false);
		Real angle = 0.0f, zoom = 0.5f, pitch = 0.0f;
		sscanf(parts.size() > 1 ? parts[1].c_str() : "", "%f:%f:%f", &angle, &zoom, &pitch);
		TheInGameUI->deselectAllDrawables();
		TheTacticalView->setAngle(angle * PI / 180.0f);
		if (pitch != 0.0f)
			TheTacticalView->setPitch(pitch * PI / 180.0f);
		TheTacticalView->setZoom(zoom);
		TheTacticalView->lookAt(&place);
		begin = frame + 30;
	}
	if (shown >= names.size())
		return false;
	const std::string& name = names[shown];
	if (frame == begin)
	{
		InitRandom(7);
		const FXList* fx = TheFXListStore->findFXList(name.c_str());
		const ParticleSystemTemplate* type = TheParticleSystemManager->findTemplate(AsciiString(name.c_str()));
		if (fx)
			FXList::doFXPos(fx, &place);
		else if (type)
		{
			ParticleSystem* sys = TheParticleSystemManager->createParticleSystem(type);
			sys->setPosition(&place);
			system = sys->getSystemID();
		}
		else
		{
			const float at[3] = { place.x, place.y, place.z + 1.0f }, speed[3] = { 25.0f, 0.0f, -45.0f };
			if (!W3DEffects_play(name.c_str(), at, speed, 12.0f))
				LanSelfTest_log(("SHOW not found: " + name).c_str());
		}
	}
	if (moment < moments.size() && frame == begin + moments[moment])
	{
		TheDisplay->takeScreenShot(SCREENSHOT_PNG, 100);
		LanSelfTest_log(("SHOT " + name + "_" + std::to_string(moments[moment])).c_str());
		if (++moment == moments.size() && system != INVALID_PARTICLE_SYSTEM_ID)
		{
			TheParticleSystemManager->destroyParticleSystemByID(system);
			system = INVALID_PARTICLE_SYSTEM_ID;
		}
	}
	if (moment >= moments.size() && (TheParticleSystemManager->getParticleCount() == 0 || frame > begin + moments.back() + 240))
	{
		begin = frame + 5;
		moment = 0;
		++shown;
	}
	return true;
}

/// Pictures of the greatest fights.
void ShowEffects_battle(UnsignedInt frame)
{
	const UnsignedInt first = 4200, step = 420, settle = 60;
	static UnsignedInt last = 0, shots = 0;
	if (frame == last || frame < first - 90)
		return;
	last = frame;
	TheWritableGlobalData->m_enableDynamicLOD = FALSE;
	if (frame == first - 90)
		for (Int p = 0; p < ThePlayerList->getPlayerCount(); ++p) // the same on all computers
			ThePartitionManager->revealMapForPlayerPermanently(ThePlayerList->getNthPlayer(p)->getPlayerIndex());
	if (frame < first)
		return;
	const UnsignedInt time = (frame - first) % step;
	if (time == 0)
	{
		const Object* best = nullptr;
		Int most = 0;
		for (Object* obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
		{
			if (!obj->testStatus(OBJECT_STATUS_IS_FIRING_WEAPON))
				continue;
			Int count = 0;
			for (Object* other = TheGameLogic->getFirstObject(); other; other = other->getNextObject())
				count += other->testStatus(OBJECT_STATUS_IS_FIRING_WEAPON) && fabsf(other->getPosition()->x - obj->getPosition()->x) + fabsf(other->getPosition()->y - obj->getPosition()->y) < 260.0f;
			if (count > most)
			{
				most = count;
				best = obj;
			}
		}
		if (best)
		{
			TheInGameUI->deselectAllDrawables();
			TheTacticalView->setAngle(0.0f);
			TheTacticalView->setZoom(1.0f);
			TheTacticalView->lookAt(best->getPosition());
		}
	}
	if (time == settle || time == settle + 12 || time == settle + 40)
	{
		TheDisplay->takeScreenShot(SCREENSHOT_PNG, 100);
		LanSelfTest_log(("SHOT battle" + std::to_string(shots++) + "_" + std::to_string(frame)).c_str());
	}
}
