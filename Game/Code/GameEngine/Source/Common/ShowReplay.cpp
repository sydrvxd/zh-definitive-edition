// Definitive Edition: plays a recorded match quickly and takes pictures of its soldiers, to look into faults that only appear in a real match.
//   ZHDefinitive.exe -loadreplay <file> with the environment variable DEFINITIVE_REPLAY_SHOTS = frame,frame,...[;zoom]
// Every picture looks at another soldier of the first human player; frame,frame,...;zoom;Name looks at the first object with Name in its name instead.
//   DEFINITIVE_REPLAY_WATCH = part of a name: writes a line whenever the model conditions or the countdown state of such an object change (works without pictures too, -headless -replay). The names go to standard error. The program ends after the last picture.

#include "PreRTS.h"

#include "Common/GlobalData.h"
#include "Common/LanSelfTest.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/ThingTemplate.h"
#include "GameClient/Display.h"
#include "GameClient/Drawable.h"
#include "GameClient/View.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Module/BehaviorModule.h"
#include "GameLogic/Module/BodyModule.h"
#include "GameLogic/Module/SpecialPowerModule.h"
#include "GameLogic/Object.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

void ShowReplay_watch(const char* part)
{
	static std::map<ObjectID, std::string> known;
	if (!TheGameLogic->isInReplayGame())
		return;
	const UnsignedInt frame = TheGameLogic->getFrame();
	static UnsignedInt last = 0;
	if (frame == last)
		return;
	last = frame;
	for (Object* obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (!strstr(obj->getTemplate()->getName().str(), part) || !obj->getDrawable())
			continue;
		std::string now;
		for (Int bit = 0; bit < MODELCONDITION_COUNT; ++bit)
			if (obj->getDrawable()->getModelConditionFlags().test(bit))
				now += std::string(" ") + ModelConditionFlags::getNameFromSingleBit(bit);
		for (BehaviorModule** m = obj->getBehaviorModules(); *m; ++m)
			if (SpecialPowerModuleInterface* power = (*m)->getSpecialPower())
				now += power->isReady() ? " | ready" : " | counting";
		if (obj->isDisabled())
			now += " | disabled";
		if (obj->testStatus(OBJECT_STATUS_UNDER_CONSTRUCTION))
			now += " | under construction";
		std::string& before = known[obj->getID()];
		if (before == now)
			continue;
		before = now;
		const Coord3D& at = *obj->getPosition();
		fprintf(stderr, "WATCH %u %s %u player %d at %.0f %.0f health %.0f%%:%s\n", frame, obj->getTemplate()->getName().str(), (UnsignedInt)obj->getID(),
			obj->getControllingPlayer() ? obj->getControllingPlayer()->getPlayerIndex() : -1, at.x, at.y, 100.0f * obj->getBodyModule()->getHealth() / obj->getBodyModule()->getMaxHealth(), now.c_str());
		fflush(stderr);
	}
}

void ShowReplay_update(const char* wanted)
{
	static std::vector<UnsignedInt> frames;
	static Real zoom = 0.25f;
	static size_t shot = 0;
	static bool aimed = false;
	static std::string name;
	if (frames.empty())
	{
		char* end = nullptr;
		const char* at = wanted;
		for (unsigned long frame = strtoul(at, &end, 10); end != at; frame = strtoul(at, &end, 10))
		{
			frames.push_back((UnsignedInt)frame);
			at = *end == ',' ? end + 1 : end;
		}
		if (*at == ';')
		{
			zoom = (Real)atof(at + 1);
			if (const char* second = strchr(at + 1, ';'))
				name = second + 1;
		}
		if (frames.empty())
			return;
	}
	if (!TheGameLogic->isInReplayGame())
		return;
	const UnsignedInt frame = TheGameLogic->getFrame();
	if (shot >= frames.size())
	{
		if (frame > frames.back() + 60)
			_exit(0);
		return;
	}
	TheWritableGlobalData->m_TiVOFastMode = frame + 45 < frames[shot];
	if (frame + 30 >= frames[shot] && !aimed)
	{
		std::vector<Object*> soldiers;
		for (Object* obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
			if (!name.empty() ? strstr(obj->getTemplate()->getName().str(), name.c_str()) != nullptr : obj->isKindOf(KINDOF_INFANTRY) && !obj->isContained() && obj->getControllingPlayer() && obj->getControllingPlayer()->getPlayerType() == PLAYER_HUMAN)
				soldiers.push_back(obj);
		fprintf(stderr, "REPLAY frame %u: %u soldiers\n", frame, (UnsignedInt)soldiers.size());
		if (!soldiers.empty())
		{
			Object* obj = soldiers[name.empty() ? shot % soldiers.size() : 0];
			fprintf(stderr, "REPLAY looks at %s\n", obj->getTemplate()->getName().str());
			TheTacticalView->setZoom(zoom);
			TheTacticalView->lookAt(obj->getPosition());
		}
		aimed = true;
	}
	if (frame >= frames[shot])
	{
		TheDisplay->takeScreenShot(SCREENSHOT_PNG, 100);
		fprintf(stderr, "REPLAY picture %u at %u\n", (UnsignedInt)shot, frame);
		aimed = false;
		++shot;
	}
	fflush(stderr);
}
