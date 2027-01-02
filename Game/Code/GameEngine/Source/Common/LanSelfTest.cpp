// Definitive Edition: Automated network test, see LanSelfTest.h
// -lanSelfTest role,map,numAI,frames,seed,logfile,options
//   role: simhost | simjoin (fixed setup, works with -headless), lobbyhost | lobbyjoin (real lobby and join request)
//     messages (long and damaged network messages, without a match, see TestMessages.cpp)
//     options: any of
//     action (the camera follows the fights and the drawn way of one unit is logged)
//     hoststate (with reloadN: all computers load the state of the host)
//     oldsave (with reloadN: saves nothing, loads what an older program has saved in such a test)
//     oldretry (sends lost packets again after two seconds like the original)
//     reloadN (saves at frame N, loads that state again and continues the match with it)
//     lossN (loses N percent of the received packets)
//     cutN (no packets for N seconds, beginning at frame 1500)
//     fast
//     badini
//     observers
//     desync (draws one extra random number, must be detected)
//     desyncN (from frame N on)
//     againN (repeats that every N frames)
//     harddesync (destroys some objects instead)
//     norepair (a mismatch ends the test)
//     view (shows every player the map for a moment, looks at an enemy building in the fog and selects own objects, to compare that with the view after a repair)
//     gallery (shows the buttons of all kinds of objects of the computer players one after the other)
//     dump (writes all objects into a file when a mismatch was found)
//     everyframe (compares the checksums in every logic frame)
//     killstageN (ends the process during the repair: 1 half of the state is sent, 2 the state is loaded)
//     humansN (N computers, the role is simhost, simjoin or simthird)
//     score (leaves the match and shows the score screen)
//     base (takes pictures of the bases of the computer players in fixed frames)
//     powers (gives all general's powers, shows the whole map and zooms out, only to look at the interface)
//     netN
//     fpsN (runs without pictures until frame N and measures the time of the pictures then)
//     wreck (with fpsN: destroys one object after another in the last two parts, for much debris)
//     roundsN (with beforeN: that many other matches before the real one, the memory is logged after each)
//     glaN (the first N computer players are GLA)
//     interface (goes through the parts of the interface and takes pictures)
//     sideN (side of the player: 0 America, 1 China, 2 GLA)
//     slots...  (three characters for every computer player: grade E, M, H, X and F for Maverick or P, Q, R for the guests, side a-l as in s_sides, team 0-3 or - for none, for example slotsHa0Me1Ei-)
//     crowdN (N figures in one place)
//     places (shows given places of the map, see ShowPlaces.cpp)
//     logN (logs the checksum every N frames instead of 300)
//     tally (logs every two minutes and at the end what each computer player has built, lost and destroyed, see Tests/Lan/duel.ps1)
//     dumpatN (writes all objects into a file at frame N)
//     orders (this computer plays like a person, see TestOrders.cpp)
//     cashN (money at the beginning)
//     armyX (side a-l of the persons, else it is drawn)
//     riders (combat bikes with all riders, some hidden)
//     mob (the first player has an angry mob, and one of its men is selected: then the game selects the others, see Tests/Share/mob.ps1)
//     clicks (clicks with both buttons of the mouse on a unit and on the ground and logs what happens, needs a picture, see Tests/Lan/mouse.ps1)
//     drive (a vehicle drives a small course, see ShowDrive.cpp)
//   With humans1 one computer plays alone, that is enough to compare two versions of the game (Tests/Lan/regression.ps1).

#include "PreRTS.h"

#include "Common/LanSelfTest.h"
#include "Common/SpreadFrame.h"
#include "Common/LanReturn.h"
#include "Common/GameEngine.h"
#include "Common/GameLOD.h"
#include "Common/GameState.h"
#include "Common/GlobalData.h"
#include "Common/MessageStream.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/PlayerTemplate.h"
#include "Common/RandomValue.h"
#include "Common/Science.h"
#include "Common/ScoreKeeper.h"
#include "Common/ThingTemplate.h"
#include "Common/ThingFactory.h"
#include "Common/Team.h"
#include "Common/XferCRC.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Module/BodyModule.h"
#include "GameLogic/Module/ContainModule.h"
#include "GameClient/ClientInstance.h"
#include "GameClient/MapUtil.h"
#include "GameClient/MessageBox.h"
#include "GameClient/Gadget.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/Shell.h"
#include "GameClient/Display.h"
#include "GameClient/WindowLayout.h"
#include "GameClient/View.h"
#include "GameClient/ControlBar.h"
#include "GameClient/GameClient.h"
#include "GameClient/InGameUI.h"
#include "GameClient/Drawable.h"
#include "GameClient/Mouse.h"
#include "GameLogic/Object.h"
#include "GameLogic/Module/PhysicsUpdate.h"
#include "GameLogic/Module/StealthUpdate.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/PartitionManager.h"
#include "GameLogic/TerrainLogic.h"
#include "GameLogic/VictoryConditions.h"
#include "GameNetwork/LANAPI.h"
#include "GameNetwork/LANAPICallbacks.h"
#include "GameNetwork/LANGameInfo.h"
#include "GameNetwork/NetworkInterface.h"
#include "GraphicsDriver/ReloadableTexture.h"
#include "Definitive/Diagnostics/Stalls.h"

UnsignedInt TestOrders_update(UnsignedInt frame, UnsignedInt seed); // TestOrders.cpp
bool TestMessages_run(FILE* log); // TestMessages.cpp

namespace
{
UnsignedInt HOST_IP = 0x7F000001; // 127.0.0.1, or 127.0.N.1 with the option netN
UnsignedInt JOIN_IP = 0x7F000002; // 127.0.0.2
Int s_humans = 2, s_player = 0, s_killStage = 0;
bool s_view = false, s_gallery = false, s_dump = false, s_everyFrame = false, s_noRepair = false, s_hardDesync = false, s_base = false, s_states = false, s_dirt = false, s_drones = false, s_riders = false, s_mob = false, s_clicks = false;
Int s_crowd = 0;
UnsignedInt s_desyncFrame = 1000, s_desyncAgain = 0;
bool s_demo = false, s_show = false, s_places = false, s_interface = false, s_drive = false;
bool s_battle = false;
Int s_side = -1;
char s_slots[3 * MAX_SLOTS + 1] = "", s_army = 0;
UnsignedInt s_logEvery = 300, s_dumpAt = 0, s_cash = 0;
bool s_orders = false, s_tally = false;
UnsignedInt s_before = 0; // frames of another match in the same program before the real one
Int s_rounds = 1; // so many of these matches, one after the other
const char* const s_sides[] = { "FactionAmerica", "FactionAmericaSuperWeaponGeneral", "FactionAmericaLaserGeneral", "FactionAmericaAirForceGeneral",
	"FactionChina", "FactionChinaTankGeneral", "FactionChinaInfantryGeneral", "FactionChinaNukeGeneral",
	"FactionGLA", "FactionGLAToxinGeneral", "FactionGLADemolitionGeneral", "FactionGLAStealthGeneral" };

bool s_action = false, s_oldRetry = false, s_active = false, s_isHost = false, s_lobby = false, s_fast = false, s_badIni = false, s_observers = false, s_desync = false, s_gameOver = false, s_menus = false, s_messages = false, s_score = false, s_powers = false;
struct RandomCall { const char* file; Int line; UnsignedInt frame; } s_calls[8192];
UnsignedInt s_numCalls = 0;
char s_map[128], s_logName[260] = "";
bool s_reloadHost = false, s_oldSave = false;
int s_loss = 0, s_cut = 0, s_reload = 0, s_resize = 0;
UnsignedInt s_reloadedAt = 0, s_cutBegin = 0, s_lastFrame = 0, s_lastFrameTime = 0, s_longestWait = 0, s_waits = 0;
int s_numAI = 0, s_frames = 0, s_seed = 0, s_stage = 0, s_joinResult = -1;
FILE* s_log = nullptr;
UnsignedInt s_time = 0, s_begin = 0, s_lastLogged = 0xFFFFFFFF, s_done = 0;

class SelfTestLAN : public LANAPI
{
public:
	void useGame(LANGameInfo* game) { m_currentGame = game; m_inLobby = FALSE; m_isInLANMenu = FALSE; }
};

// Only looks at the game: shows fights and logs how a driving unit moves on the screen.
void followAction(UnsignedInt now)
{
	static UnsignedInt lastLook = 0, logged = 0;
	static ObjectID watched = INVALID_ID;
	if ((Int)(now - lastLook) > 2500)
	{
		lastLook = now;
		Object* best = nullptr;
		Int bestCount = 0;
		for (Object* obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
		{
			if (!obj->testStatus(OBJECT_STATUS_IS_FIRING_WEAPON))
				continue;
			Int count = 0;
			for (Object* other = TheGameLogic->getFirstObject(); other; other = other->getNextObject())
				if (other->testStatus(OBJECT_STATUS_IS_FIRING_WEAPON) && fabsf(other->getPosition()->x - obj->getPosition()->x) + fabsf(other->getPosition()->y - obj->getPosition()->y) < 300.0f)
					++count;
			if (count > bestCount)
			{
				best = obj;
				bestCount = count;
			}
		}
		if (best)
			TheTacticalView->lookAt(best->getPosition());
	}
	if (logged < 400 && TheGameLogic->getFrame() > 900)
	{
		Object* obj = TheGameLogic->findObjectByID(watched);
		if (obj == nullptr)
			for (obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
				if (obj->isKindOf(KINDOF_VEHICLE) && obj->getPhysics() && obj->getPhysics()->getVelocityMagnitude() > 0.8f && obj->getDrawable())
				{
					watched = obj->getID();
					lastLook = now + 8000; // it has to be on the screen
					break;
				}
		if (obj && obj->getDrawable())
		{
			if (logged == 0)
				TheTacticalView->lookAt(obj->getPosition());
			Coord3D p = *obj->getPosition();
			obj->getDrawable()->addDrawOffset(p);
			fprintf(s_log, "MOVE %u %u %.3f %.3f %.3f %.3f\n", now, TheGameLogic->getFrame(), obj->getPosition()->x, obj->getPosition()->y, p.x, p.y);
			++logged;
		}
	}
}

void updateView(UnsignedInt frame)
{
	static bool isRevealed = false, isSet = false;
	static UnsignedInt lastLog = 0;
	if (!isRevealed && frame >= 1200)
	{
		isRevealed = true;
		for (Int p = 0; p < ThePlayerList->getPlayerCount(); ++p) // the same on all computers
			ThePartitionManager->revealMapForPlayer(ThePlayerList->getNthPlayer(p)->getPlayerIndex());
	}
	if (!isSet && frame >= 1500)
	{
		isSet = true;
		Object* building = nullptr;
		for (Object* obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
		{
			if (obj->isLocallyControlled() && obj->isSelectable() && obj->getDrawable())
				TheInGameUI->selectDrawable(obj->getDrawable());
			if (obj->isKindOf(KINDOF_COMMANDCENTER) && obj->getControllingPlayer()->getPlayerType() == PLAYER_COMPUTER
				&& ThePlayerList->getLocalPlayer()->getRelationship(obj->getTeam()) == ENEMIES)
				building = obj;
		}
		TheTacticalView->setAngle(0.6f);
		TheTacticalView->setZoom(TheTacticalView->getZoom() * 0.9f);
		if (building)
			TheTacticalView->lookAt(building->getPosition());
	}
	if (isSet && frame >= lastLog + 100)
	{
		lastLog = frame;
		Int hidden = 0, obscured = 0, drawables = 0;
		for (Drawable* draw = TheGameClient->firstDrawable(); draw; draw = draw->getNextDrawable())
		{
			++drawables;
			hidden += draw->isDrawableEffectivelyHidden();
			obscured += draw->getFullyObscuredByShroud();
		}
		const Coord3D p = TheTacticalView->getPosition();
		fprintf(s_log, "VIEW %u player=%d pos=%.1f,%.1f angle=%.3f zoom=%.3f selected=%d drawables=%d hidden=%d obscured=%d\n", frame, ThePlayerList->getLocalPlayer()->getPlayerIndex(), p.x, p.y,
			TheTacticalView->getAngle(), TheTacticalView->getZoom(), TheInGameUI->getSelectCount(), drawables, hidden, obscured);
	}
}

/// Shows the command buttons of every kind of object that the computer players own, one after the other. Only to look at.
void updateGallery(UnsignedInt frame)
{
	static std::vector<AsciiString> shown;
	static UnsignedInt next = 1800;
	if (frame < next)
		return;
	next = frame + 90;
	for (Object* obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		Player* owner = obj->getControllingPlayer();
		if (!owner || owner->getPlayerType() != PLAYER_COMPUTER || !obj->isSelectable() || !obj->getDrawable() || obj->isEffectivelyDead() || obj->testStatus(OBJECT_STATUS_UNDER_CONSTRUCTION))
			continue;
		const AsciiString set = obj->getCommandSetString();
		if (set.isEmpty() || std::find(shown.begin(), shown.end(), set) != shown.end())
			continue;
		shown.push_back(set);
		TheInGameUI->deselectAllDrawables();
		ThePlayerList->setLocalPlayer(owner);
		TheControlBar->setControlBarSchemeByPlayer(owner);
		TheTacticalView->lookAt(obj->getPosition());
		TheInGameUI->selectDrawable(obj->getDrawable());
		fprintf(s_log, "GALLERY %u %s %s\n", frame, obj->getTemplate()->getName().str(), set.str());
		return;
	}
}

/// Switches the resolution in the middle of the match and back 60 frames later: every texture has to come back.
/// The options menu allows this only outside of a match, there it builds the control bar again, too.
void updateResize(UnsignedInt frame)
{
	static UnsignedInt width = 0, height = 0;
	if (s_resize <= 0 || TheGlobalData->m_headless || frame < (UnsignedInt)s_resize)
		return;
	const Bool back = width != 0;
	if (back && frame < (UnsignedInt)s_resize + 60)
		return;
	const UnsignedInt newWidth = back ? width : 1280, newHeight = back ? height : 720;
	width = TheDisplay->getWidth();
	height = TheDisplay->getHeight();
	const Bool done = TheDisplay->setDisplayMode(newWidth, newHeight, TheDisplay->getBitDepth(), TheDisplay->getWindowed());
	if (done)
	{
		TheWritableGlobalData->m_xResolution = newWidth;
		TheWritableGlobalData->m_yResolution = newHeight;
		TheMouse->onResolutionChanged();
	}
	fprintf(s_log, "RESIZE frame=%u %ux%u -> %ux%u done=%d\n", frame, width, height, newWidth, newHeight, (Int)done);
	if (back)
		s_resize = 0;
}

/// Takes pictures of the bases of the computer players in fixed logic frames, to compare two versions of the game.
void updateBase(UnsignedInt frame)
{
	const UnsignedInt first = 3000, step = 60;
	static UnsignedInt last = 0;
	if (frame == last || frame < first - 60)
		return;
	last = frame;
	if (frame == first - 60)
		for (Int p = 0; p < ThePlayerList->getPlayerCount(); ++p) // the same on all computers
			ThePartitionManager->revealMapForPlayerPermanently(ThePlayerList->getNthPlayer(p)->getPlayerIndex());
	if (frame < first)
		return;
	static std::vector<Coord3D> places;
	if (places.empty())
		for (Object* obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
			if (obj->isKindOf(KINDOF_COMMANDCENTER) && obj->getControllingPlayer()->getPlayerType() == PLAYER_COMPUTER)
			{
				places.push_back(*obj->getPosition());
				fprintf(s_log, "BASE %u %s\n", (UnsignedInt)places.size(), obj->getTemplate()->getName().str());
			}
	const UnsignedInt shot = (frame - first) / step;
	if (shot >= places.size() * 2)
		return;
	if ((frame - first) % step == 0)
	{
		TheInGameUI->deselectAllDrawables();
		TheTacticalView->setAngle(0.0f);
		TheTacticalView->setZoom(shot % 2 ? 0.55f : 1.0f);
		TheTacticalView->lookAt(&places[shot / 2]);
	}
	if ((s_isHost || !TheGlobalData->m_headless) && (frame - first) % step == step - 6) // every side with a window, they may draw differently
	{
		TheDisplay->takeScreenShot(SCREENSHOT_PNG, 100);
		fprintf(s_log, "SHOT %u frame=%u\n", shot, frame);
	}
}

/// Shows one command center of the GLA in all its states, one after the other. Only the pictures change.
void updateStates(UnsignedInt frame)
{
	const UnsignedInt first = 3000, step = 45;
	const UnsignedInt DMG = 1, REALLY = 2, NIGHT = 4, SNOW = 8, FORT = 16;
	static const UnsignedInt states[] = { 0, DMG, REALLY, NIGHT, NIGHT | DMG, NIGHT | REALLY, SNOW, SNOW | DMG, SNOW | REALLY, NIGHT | SNOW, FORT, FORT | REALLY };
	static UnsignedInt last = 0;
	if (frame == last || frame < first - 60)
		return;
	last = frame;
	if (frame == first - 60)
		for (Int p = 0; p < ThePlayerList->getPlayerCount(); ++p)
			ThePartitionManager->revealMapForPlayerPermanently(ThePlayerList->getNthPlayer(p)->getPlayerIndex());
	const UnsignedInt shot = frame < first ? 0 : (frame - first) / step;
	if (frame < first || shot >= ARRAY_SIZE(states))
		return;
	Object* base = nullptr;
	for (Object* obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
		if (obj->isKindOf(KINDOF_COMMANDCENTER) && strstr(obj->getTemplate()->getName().str(), "GLA") && obj->getDrawable())
			base = obj; // the last one stands free
	if (!base)
		return;
	const UnsignedInt state = states[shot];
	static const TimeOfDay normal = TheGlobalData->m_timeOfDay;
	if ((frame - first) % step == 0)
	{
		fprintf(s_log, "STATE %u flags=%u %s\n", shot, state, base->getTemplate()->getName().str());
		if (TheWritableGlobalData->setTimeOfDay(state & NIGHT ? TIME_OF_DAY_NIGHT : normal))
			TheGameClient->setTimeOfDay(TheGlobalData->m_timeOfDay);
		TheInGameUI->deselectAllDrawables();
		TheTacticalView->setAngle(0.0f);
		TheTacticalView->setZoom(0.5f);
		TheTacticalView->lookAt(base->getPosition());
	}
	ModelConditionFlags clear, set;
	clear.set(MODELCONDITION_DAMAGED); clear.set(MODELCONDITION_REALLY_DAMAGED); clear.set(MODELCONDITION_NIGHT); clear.set(MODELCONDITION_SNOW); clear.set(MODELCONDITION_GARRISONED);
	set.set(MODELCONDITION_DAMAGED, (state & DMG) != 0);
	set.set(MODELCONDITION_REALLY_DAMAGED, (state & REALLY) != 0);
	set.set(MODELCONDITION_NIGHT, (state & NIGHT) != 0);
	set.set(MODELCONDITION_SNOW, (state & SNOW) != 0);
	set.set(MODELCONDITION_GARRISONED, (state & FORT) != 0);
	base->getDrawable()->clearAndSetModelConditionFlags(clear, set);
	if (s_isHost && (frame - first) % step == step - 6)
	{
		TheDisplay->takeScreenShot(SCREENSHOT_PNG, 100);
		fprintf(s_log, "SHOT %u frame=%u\n", shot, frame);
	}
}

// An angry mob of the first player in the middle of the map. His computer selects one man of it, the others follow by themselves.
void updateMob(UnsignedInt frame)
{
	static Int step = 0;
	Player* player = ThePlayerList->findPlayerWithNameKey(TheNameKeyGenerator->nameToKey("player0"));
	const ThingTemplate* tmpl = TheThingFactory->findTemplate("GLAInfantryAngryMobNexus");
	if (!player || !tmpl || step > 1 || frame < 100u + 200 * step)
		return;
	if (step++ == 0)
	{
		Region3D area;
		TheTerrainLogic->getExtent(&area);
		Coord3D pos;
		pos.x = (area.lo.x + area.hi.x) / 2;
		pos.y = (area.lo.y + area.hi.y) / 2;
		pos.z = TheTerrainLogic->getGroundHeight(pos.x, pos.y);
		Object* mob = TheGameLogic->asPartOfUpdate([&] { return TheThingFactory->newObject(tmpl, player->getDefaultTeam()); });
		mob->setPosition(&pos);
		return;
	}
	if (player != ThePlayerList->getLocalPlayer())
		return;
	for (Object* obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
		if (obj->getControllingPlayer() == player && obj->getDrawable() && obj->getTemplate() != tmpl && strstr(obj->getTemplate()->getName().str(), "AngryMob"))
		{
			TheInGameUI->deselectAllDrawables();
			TheInGameUI->selectDrawable(obj->getDrawable());
			GameMessage* msg = TheMessageStream->appendMessage(GameMessage::MSG_CREATE_SELECTED_GROUP);
			msg->appendBooleanArgument(TRUE);
			msg->appendObjectIDArgument(obj->getID());
			fprintf(s_log, "MOB one man is selected\n");
			return;
		}
}

// The same messages the mouse sends. Selects a unit, clicks on the ground with one button, selects it again and clicks with the other one:
// one of them gives the order to move, the other one only ends the selection. Which one it is depends on the setting.
void updateClicks(UnsignedInt frame)
{
	static ObjectID id = INVALID_ID;
	static Int step = 0;
	static Coord3D from;
	static ICoord2D ground;
	Object* unit = TheGameLogic->findObjectByID(id);
	if (step > 8 || frame < 60u + 30 * step)
		return;
	const auto click = [](const ICoord2D& at, Bool right)
	{
		for (const GameMessage::Type type : { right ? GameMessage::MSG_RAW_MOUSE_RIGHT_BUTTON_DOWN : GameMessage::MSG_RAW_MOUSE_LEFT_BUTTON_DOWN, right ? GameMessage::MSG_RAW_MOUSE_RIGHT_BUTTON_UP : GameMessage::MSG_RAW_MOUSE_LEFT_BUTTON_UP })
		{
			GameMessage* msg = TheMessageStream->appendMessage(type);
			msg->appendPixelArgument(at);
			msg->appendIntegerArgument(0);
			msg->appendIntegerArgument(timeGetTime());
		}
	};
	const auto clickUnit = [&]()
	{
		ICoord2D at;
		Coord3D middle = *unit->getPosition();
		middle.z += unit->getGeometryInfo().getMaxHeightAbovePosition() / 2;
		if (TheTacticalView->worldToScreen(&middle, &at))
			click(at, FALSE);
		from = *unit->getPosition();
	};
	const auto log = [&](const char* what)
	{
		fprintf(s_log, "CLICK %s selected=%d moved=%.0f\n", what, TheInGameUI->getSelectCount(), sqrtf(sqr(unit->getPosition()->x - from.x) + sqr(unit->getPosition()->y - from.y)));
	};
	if (step > 0 && !unit)
		return;
	switch (step++)
	{
		case 0:
			for (Object* obj = TheGameLogic->getFirstObject(); obj && id == INVALID_ID; obj = obj->getNextObject())
				if (obj->isLocallyControlled() && obj->isKindOf(KINDOF_DOZER) && obj->getDrawable())
				{
					id = obj->getID();
					TheTacticalView->lookAt(obj->getPosition());
				}
			fprintf(s_log, "CLICK setting right=%d\n", TheGlobalData->m_useAlternateMouse);
			break;
		case 1:
			for (Int i = 0; i < 16; ++i) // a free place beside it
			{
				Coord3D pos = *unit->getPosition();
				pos.x += 110.0f * cosf(i * PI / 8);
				pos.y += 110.0f * sinf(i * PI / 8);
				pos.z = TheTerrainLogic->getGroundHeight(pos.x, pos.y);
				if (TheTacticalView->worldToScreen(&pos, &ground) && !TheTacticalView->pickDrawable(&ground, FALSE, PICK_TYPE_SELECTABLE) && !TheTerrainLogic->isCliffCell(pos.x, pos.y))
					break;
			}
			clickUnit();
			break;
		case 2:
			log("unit");
			click(ground, !TheGlobalData->m_useAlternateMouse);
			break;
		case 4:
			log("other button");
			clickUnit();
			break;
		case 5:
			log("unit");
			click(ground, TheGlobalData->m_useAlternateMouse);
			break;
		case 8:
			log("order button");
			break;
	}
}

// Combat bikes with every kind of rider in the middle of the map, half of them hidden, and detectors of the other side beside them.
// The rules for hiding come from the rider, and most of them have none.
void updateRiders(UnsignedInt frame)
{
	static std::vector<std::pair<ObjectID, ObjectID>> pairs;
	static Int step = 0;
	if (frame < 100u + 10 * step || step > 1)
		return;
	if (step++ == 1) // the bikes have their own first rider now, he makes room
	{
		Int hidden = 0;
		for (size_t i = 0; i < pairs.size(); ++i)
		{
			Object* bike = TheGameLogic->findObjectByID(pairs[i].first);
			Object* rider = TheGameLogic->findObjectByID(pairs[i].second);
			if (!bike || !rider || !bike->getContain())
				continue;
			bike->getContain()->addToContain(rider);
			if (i % 2 && bike->getStealth())
				bike->getStealth()->receiveGrant(TRUE), ++hidden;
		}
		fprintf(s_log, "RIDERS %u bikes, %d hidden\n", (UnsignedInt)pairs.size(), hidden);
		return;
	}
	static const char* const riders[] = { "GLAInfantryWorker", "GLAInfantryRebel", "GLAInfantryTunnelDefender", "GLAInfantryJarmenKell", "GLAInfantryTerrorist" };
	Region3D area;
	TheTerrainLogic->getExtent(&area);
	for (Int side = 0; side < 2; ++side)
	{
		Player* player = ThePlayerList->findPlayerWithNameKey(TheNameKeyGenerator->nameToKey(side ? "player1" : "player0"));
		if (!player)
			continue;
		const auto make = [&](const char* name, Real x, Real y) -> Object*
		{
			const ThingTemplate* tmpl = TheThingFactory->findTemplate(name);
			if (!tmpl)
				return nullptr;
			Coord3D pos;
			pos.x = (area.lo.x + area.hi.x) / 2 + x;
			pos.y = (area.lo.y + area.hi.y) / 2 + (side ? y : -y);
			pos.z = TheTerrainLogic->getGroundHeight(pos.x, pos.y);
			Object* obj = TheGameLogic->asPartOfUpdate([&] { return TheThingFactory->newObject(tmpl, player->getDefaultTeam()); });
			obj->setPosition(&pos);
			return obj;
		};
		for (Int i = 0; i < 2 * (Int)ARRAY_SIZE(riders); ++i)
		{
			Object* bike = make("GLAVehicleCombatBike", 40.0f * i - 180.0f, 60.0f);
			Object* rider = make(riders[i / 2], 40.0f * i - 180.0f, 90.0f);
			if (bike && rider)
				pairs.push_back(std::make_pair(bike->getID(), rider->getID()));
		}
		for (Int i = 0; i < 4; ++i)
			make("AmericaVehicleSentryDrone", 100.0f * i - 150.0f, 130.0f);
	}
}

/// Many figures in one place that push each other, the same on all computers. Every 300 frames they get the order to go to the middle again.
void updateCrowd(UnsignedInt frame)
{
	static UnsignedInt last = 0;
	static std::vector<ObjectID> crowd;
	if (frame == last || frame < 100)
		return;
	last = frame;
	Region3D area;
	TheTerrainLogic->getExtent(&area);
	Coord3D middle;
	middle.x = (area.lo.x + area.hi.x) / 2;
	middle.y = (area.lo.y + area.hi.y) / 2;
	middle.z = TheTerrainLogic->getGroundHeight(middle.x, middle.y);
	if (crowd.empty())
	{
		static const char* const kinds[] = { "GLAInfantryRebel", "ChinaInfantryRedguard", "AmericaInfantryRanger", "GLAInfantryWorker" };
		Player* neutral = ThePlayerList->getNeutralPlayer();
		const Int side = REAL_TO_INT_CEIL(Sqrt(INT_TO_REAL(s_crowd)));
		for (Int i = 0; i < s_crowd; ++i)
		{
			const ThingTemplate* tmpl = TheThingFactory->findTemplate(kinds[i % ARRAY_SIZE(kinds)]);
			if (!tmpl)
				continue;
			Coord3D pos = middle;
			pos.x += 6.0f * (i % side - side / 2);
			pos.y += 6.0f * (i / side - side / 2);
			pos.z = TheTerrainLogic->getGroundHeight(pos.x, pos.y);
			Object* obj = TheGameLogic->asPartOfUpdate([&] { return TheThingFactory->newObject(tmpl, neutral->getDefaultTeam()); });
			obj->setPosition(&pos);
			crowd.push_back(obj->getID());
		}
		fprintf(s_log, "CROWD %u\n", (UnsignedInt)crowd.size());
	}
	if (frame % 300 != 0)
		return;
	for (size_t i = 0; i < crowd.size(); ++i)
	{
		Object* obj = TheGameLogic->findObjectByID(crowd[i]);
		if (obj && obj->getAI())
			obj->getAI()->aiMoveToPosition(&middle, CMD_FROM_AI);
	}
}

/// Lets many Sentry Drones drive around, the same way on all computers.
void updateDrones(UnsignedInt frame)
{
	static UnsignedInt last = 0;
	static std::vector<ObjectID> drones;
	if (frame == last || frame < 100)
		return;
	last = frame;
	Region3D area;
	TheTerrainLogic->getExtent(&area);
	const Real width = area.hi.x - area.lo.x, height = area.hi.y - area.lo.y;
	if (drones.empty())
	{
		const ThingTemplate* tmpl = TheThingFactory->findTemplate("AmericaVehicleSentryDrone");
		Player* neutral = ThePlayerList->getNeutralPlayer();
		for (Int i = 0; tmpl && i < 60; ++i)
		{
			Coord3D pos;
			pos.x = area.lo.x + width * (0.35f + 0.03f * (i % 10));
			pos.y = area.lo.y + height * (0.35f + 0.05f * (i / 10));
			pos.z = TheTerrainLogic->getGroundHeight(pos.x, pos.y);
			Object* obj = TheGameLogic->asPartOfUpdate([&] { return TheThingFactory->newObject(tmpl, neutral->getDefaultTeam()); });
			obj->setPosition(&pos);
			drones.push_back(obj->getID());
		}
		fprintf(s_log, "DRONES %u\n", (UnsignedInt)drones.size());
	}
	for (size_t i = 0; i < drones.size(); ++i)
	{
		Object* obj = TheGameLogic->findObjectByID(drones[i]);
		if (!obj || !obj->getAI() || (frame + i * 7) % 90 != 0)
			continue;
		Coord3D goal = *obj->getPosition();
		const Real angle = (Real)((frame / 90 * 37 + i * 61) % 360) * PI / 180.0f, far_ = 20.0f + (frame / 90 * 13 + i * 29) % 90;
		goal.x += Cos(angle) * far_;
		goal.y += Sin(angle) * far_;
		obj->getAI()->aiMoveToPosition(&goal, CMD_FROM_AI);
	}
}

void finish(const char* result)
{
	Definitive::Diagnostics::Stalls::end();
	fprintf(s_log, "WAITS over150ms=%u longest=%ums\n", s_waits, s_longestWait);
	fprintf(s_log, "RESTS in the middle of a call=%u\n", SpreadFrame::g_numRests);
	const auto& card = Definitive::Graphics::textureFetchesFromCard;
	const auto& file = Definitive::Graphics::textureFetchesFromFile;
	fprintf(s_log, "FPS FETCHED fromcard=%u ms=%.1f longest=%.1f fromfile=%u ms=%.1f longest=%.1f\n", card.count, card.ms, card.longestMs, file.count, file.ms, file.longestMs);
	fprintf(s_log, "FETCHED FROM CARD %s\nFETCHED FROM FILE %s\n", card.names.c_str(), file.names.c_str());
	fprintf(s_log, "RESULT %s frame=%u seconds=%u\n", result, TheGameLogic->getFrame(), (timeGetTime() - s_begin) / 1000);
	fclose(s_log);
	TerminateProcess(GetCurrentProcess(), 0);
}

// Measures the time of every picture. The match runs without pictures until the wanted frame, stops there and is looked at from
// some places. After that it goes on in normal speed. Waits for the file <log>.go, so that nothing else uses the graphics card.
Int s_fpsFrame = 0, s_numGLA = 0, s_triangles = 0, s_drawCalls = 0;
double s_drawSum = 0;
UnsignedInt s_drawPictures = 0;
Real s_lookZoom = 0.0f;
bool s_measuring = false, s_frozen = false, s_waitForGo = false, s_wreck = false;

struct FpsPhase { const char* name; Int place; Real zoom; bool frozen, shadows; Real seconds; };
const FpsPhase s_phases[] =
{
	{ "visit", 2, 1.0f, true, true, 0.3f }, { "visit", 3, 1.0f, true, true, 0.3f }, { "visit", 4, 1.0f, true, true, 0.3f }, { "visit", 5, 1.0f, true, true, 0.3f }, // loads the textures of all bases
	{ "visit", 6, 1.0f, true, true, 0.3f }, { "visit", 7, 1.0f, true, true, 0.3f }, { "visit", 8, 1.0f, true, true, 0.3f }, { "visit", 1, 1.0f, true, true, 0.3f },
	{ "base", 0, 1.0f, true, true, 4.0f },
	{ "base_near", 0, 0.55f, true, true, 4.0f },
	{ "fight", 1, 1.0f, true, true, 4.0f },
	{ "base_noshadow", 0, 1.0f, true, false, 3.0f },
	{ "fight_noshadow", 1, 1.0f, true, false, 3.0f },
	{ "base_live", 0, 1.0f, false, true, 9.0f },
	{ "fight_live", 1, 1.0f, false, true, 9.0f },
};

void logMemory(const char* name)
{
	MEMORYSTATUSEX memory = { sizeof(memory) };
	GlobalMemoryStatusEx(&memory);
	size_t largest = 0;
	MEMORY_BASIC_INFORMATION info;
	for (char* p = nullptr; VirtualQuery(p, &info, sizeof(info)) == sizeof(info) && (size_t)p + info.RegionSize > (size_t)p; p += info.RegionSize)
		if (info.State == MEM_FREE)
			largest = std::max(largest, (size_t)info.RegionSize);
	fprintf(s_log, "MEMORY %s free=%u largest=%u\n", name, (UnsignedInt)(memory.ullAvailVirtual >> 20), (UnsignedInt)(largest >> 20));
}

void finish(const char* result);

// Destroys what stands or drives nearest to the place that is measured, for as much debris as possible.
void wreckNearest(const Coord3D& place, UnsignedInt frame)
{
	static UnsignedInt last = 0;
	if (frame < last + 6)
		return;
	last = frame;
	Object* nearest = nullptr;
	Real least = 400.0f * 400.0f;
	for (Object* obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (obj->isEffectivelyDead() || !(obj->isKindOf(KINDOF_STRUCTURE) || obj->isKindOf(KINDOF_VEHICLE)))
			continue;
		const Real x = obj->getPosition()->x - place.x, y = obj->getPosition()->y - place.y;
		if (x * x + y * y < least)
		{
			least = x * x + y * y;
			nearest = obj;
		}
	}
	if (nearest)
		nearest->kill();
}

void updateFps(UnsignedInt frame, UnsignedInt time)
{
	static LARGE_INTEGER frequency, last, begin;
	static Int phase = -1;
	static bool isWarm = false;
	static Coord3D places[9];
	static std::vector<Real> times;
	static UnsignedInt beginFrame = 0;

	if (s_fpsFrame != 0 && (Int)frame < s_fpsFrame && frame % 300 == 0) // to find a frame with much action
	{
		Int firing = 0, most = 0, units = 0;
		for (Object* obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
		{
			units += (obj->isKindOf(KINDOF_VEHICLE) || obj->isKindOf(KINDOF_INFANTRY) || obj->isKindOf(KINDOF_AIRCRAFT)) && !obj->isEffectivelyDead();
			if (!obj->testStatus(OBJECT_STATUS_IS_FIRING_WEAPON))
				continue;
			++firing;
			Int count = 0;
			for (Object* other = TheGameLogic->getFirstObject(); other; other = other->getNextObject())
				count += other->testStatus(OBJECT_STATUS_IS_FIRING_WEAPON) && fabsf(other->getPosition()->x - obj->getPosition()->x) + fabsf(other->getPosition()->y - obj->getPosition()->y) < 350.0f;
			most = std::max(most, count);
		}
		fprintf(s_log, "ACTION %u units=%d firing=%d together=%d\n", frame, units, firing, most);
	}
	static bool isRevealed = false;
	if (s_fpsFrame != 0 && !isRevealed && (Int)frame >= s_fpsFrame - 90) // the terrain gets visible some logic frames later
	{
		isRevealed = true;
		for (Int p = 0; p < ThePlayerList->getPlayerCount(); ++p)
			ThePartitionManager->revealMapForPlayerPermanently(ThePlayerList->getNthPlayer(p)->getPlayerIndex());
	}
	if (s_fpsFrame == 0 || (Int)frame < s_fpsFrame)
		return;
	LARGE_INTEGER now;
	QueryPerformanceCounter(&now);
	if (!s_measuring)
	{
		QueryPerformanceFrequency(&frequency);
		s_measuring = s_frozen = s_waitForGo = true;
		s_fast = false;
		TheWritableGlobalData->m_enableDynamicLOD = FALSE;
		TheInGameUI->deselectAllDrawables();
		Int most[2] = { -1, -1 }, numUnits = 0, numStructures = 0, numBases = 0;
		for (Int p = 0; p < ThePlayerList->getPlayerCount(); ++p)
			for (Object* obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
				if (obj->isKindOf(KINDOF_STRUCTURE) && obj->getControllingPlayer() == ThePlayerList->getNthPlayer(p) && obj->getControllingPlayer()->getPlayerType() == PLAYER_COMPUTER && obj->getControllingPlayer()->getPlayerTemplate() && obj->getControllingPlayer()->getPlayerTemplate()->isPlayableSide() && numBases < 7)
				{
					fprintf(s_log, "BASE %s\n", obj->getControllingPlayer()->getPlayerTemplate()->getName().str());
					places[2 + numBases++] = *obj->getPosition();
					break;
				}
		for (Object* obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
		{
			if (obj->isEffectivelyDead() || !obj->getControllingPlayer() || obj->getControllingPlayer()->getPlayerType() != PLAYER_COMPUTER)
				continue;
			numUnits += obj->isKindOf(KINDOF_VEHICLE) || obj->isKindOf(KINDOF_INFANTRY) || obj->isKindOf(KINDOF_AIRCRAFT);
			numStructures += obj->isKindOf(KINDOF_STRUCTURE);
			const bool isBase = obj->isKindOf(KINDOF_COMMANDCENTER) && strstr(obj->getTemplate()->getName().str(), "GLA");
			const bool isFight = obj->testStatus(OBJECT_STATUS_IS_FIRING_WEAPON);
			for (Int i = 0; i < 2; ++i)
			{
				if (!(i == 0 ? isBase : isFight))
					continue;
				Int count = 0;
				for (Object* other = TheGameLogic->getFirstObject(); other; other = other->getNextObject())
					if (fabsf(other->getPosition()->x - obj->getPosition()->x) + fabsf(other->getPosition()->y - obj->getPosition()->y) < 350.0f)
						count += i == 0 ? other->isKindOf(KINDOF_STRUCTURE) && other->getControllingPlayer() == obj->getControllingPlayer()
							: other->testStatus(OBJECT_STATUS_IS_FIRING_WEAPON) ? 4 : other->isKindOf(KINDOF_VEHICLE) || other->isKindOf(KINDOF_INFANTRY);
				if (count > most[i])
				{
					most[i] = count;
					places[i] = *obj->getPosition();
				}
			}
		}
		// DEFINITIVE_FPS_LOOK=Technical:0.2  the fight is a vehicle of this name instead, from this distance
		if (const char* wanted = getenv("DEFINITIVE_FPS_LOOK"))
		{
			const std::string text(wanted), name = text.substr(0, text.find(':'));
			s_lookZoom = text.find(':') != std::string::npos ? (Real)atof(text.c_str() + text.find(':') + 1) : 1.0f;
			for (Object* obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
				if (!obj->isEffectivelyDead() && obj->isKindOf(KINDOF_VEHICLE) && strstr(obj->getTemplate()->getName().str(), name.c_str()))
				{
					places[1] = *obj->getPosition();
					fprintf(s_log, "FPS LOOK %s at %.0f,%.0f moving=%d\n", obj->getTemplate()->getName().str(), places[1].x, places[1].y, obj->getAI() && obj->getAI()->isMoving() ? 1 : 0);
					if (obj->getAI() && !obj->getAI()->isMoving())
						break;
				}
		}
		fprintf(s_log, "FPS READY frame=%u crc=%08X objects=%u units=%d structures=%d base=%d at %.0f,%.0f fight=%d at %.0f,%.0f seconds=%u\n", frame, TheGameLogic->getCRC(CRC_CACHED), TheGameLogic->getObjectCount(), numUnits, numStructures,
			most[0], places[0].x, places[0].y, most[1], places[1].x, places[1].y, (timeGetTime() - s_begin) / 1000);
		return;
	}
	if (s_waitForGo)
	{
		char name[270];
		sprintf(name, "%s.go", s_logName);
		s_time = time;
		if (GetFileAttributes(name) == INVALID_FILE_ATTRIBUTES)
		{
			static const DWORD waitsSince = timeGetTime();
			if (timeGetTime() - waitsSince > 10 * 60 * 1000) // its script is gone
				finish("NO_GO");
			Sleep(50);
			return;
		}
		s_waitForGo = false;
		phase = 0;
		isWarm = false;
		begin = now;
	}
	s_time = time; // not stalled

	const FpsPhase& p = s_phases[phase];
	if (!isWarm)
	{
		s_frozen = p.frozen;
		TheWritableGlobalData->m_useShadowVolumes = p.shadows;
		TheTacticalView->setAngle(0.0f);
		TheTacticalView->setZoom(p.place == 1 && s_lookZoom > 0.0f ? s_lookZoom : p.zoom);
		TheTacticalView->lookAt(&places[p.place]);
		if ((now.QuadPart - begin.QuadPart) > frequency.QuadPart)
		{
			isWarm = true;
			times.clear();
			s_drawSum = s_drawPictures = 0;
			last = begin = now;
			beginFrame = frame;
		}
		return;
	}
	if (s_wreck && !p.frozen)
		wreckNearest(places[p.place], frame);
	times.push_back((Real)((now.QuadPart - last.QuadPart) * 1000.0 / frequency.QuadPart));
	last = now;
	if (now.QuadPart - begin.QuadPart < (Int64)(p.seconds * frequency.QuadPart))
		return;

	if (strcmp(p.name, "visit") != 0)
	{
		SYSTEMTIME clock;
		GetLocalTime(&clock);
		char name[270];
		sprintf(name, "%s.%s.txt", s_logName, p.name);
		if (FILE* file = fopen(name, "w"))
		{
			for (size_t i = 0; i < times.size(); ++i)
				fprintf(file, "%.3f\n", times[i]);
			fclose(file);
		}
		std::sort(times.begin(), times.end());
		double sum = 0, slow = 0;
		const size_t numSlow = std::max<size_t>(1, times.size() / 100);
		for (size_t i = 0; i < times.size(); ++i)
		{
			sum += times[i];
			slow += i >= times.size() - numSlow ? times[i] : 0;
		}
		fprintf(s_log, "FPS %s pictures=%u fps=%.1f average=%.2fms median=%.2fms slow1=%.2fms worst=%.2fms triangles=%d draws=%d draws_average=%.0f logicframes=%u end=%02d:%02d:%02d.%03d\n", p.name, (UnsignedInt)times.size(), times.size() * 1000.0 / sum, sum / times.size(),
			times[times.size() / 2], slow / numSlow, times.back(), s_triangles, s_drawCalls, s_drawPictures > 0 ? s_drawSum / s_drawPictures : 0.0, frame - beginFrame, clock.wHour, clock.wMinute, clock.wSecond, clock.wMilliseconds);
		logMemory(p.name);
		TheDisplay->takeScreenShot(SCREENSHOT_PNG, 100);
	}
	if (++phase == ARRAY_SIZE(s_phases))
	{
		--phase;
		s_done = 1;
		TheDisplay->update();
		Sleep(1500); // the last picture is still being written
		finish("OK");
	}
	isWarm = false;
	begin = now;
}

// Plays a whole match as a player sees it and measures every picture: the first seconds, then again at some later frames. In
// between the match runs fast with a picture now and then, so that everything that a player would have seen is loaded.
// Option smooth<frame>-<frame>-..., the causes of slow pictures are in the file DEFINITIVE_STALLS (Tests/Lan/smooth.ps1).
bool s_smooth = false;
std::vector<UnsignedInt> s_smoothFrames;
enum { TOUR_PLACES = 8 }; // of every measured part
const UnsignedInt TOUR_TIME = 2500, TOUR_SCROLL = 900; // milliseconds at a place, the last part of it the view moves

// The bases of the computer players one after another and, every third time, the place where most units are shooting.
Coord3D findTourPlace(Int number)
{
	Coord3D place = { 0.0f, 0.0f, 0.0f };
	Int most = 0;
	if (number % 3 == 2)
		for (Object* obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
		{
			if (!obj->testStatus(OBJECT_STATUS_IS_FIRING_WEAPON))
				continue;
			Int count = 0;
			for (Object* other = TheGameLogic->getFirstObject(); other; other = other->getNextObject())
				count += other->testStatus(OBJECT_STATUS_IS_FIRING_WEAPON) && fabsf(other->getPosition()->x - obj->getPosition()->x) + fabsf(other->getPosition()->y - obj->getPosition()->y) < 350.0f;
			if (count > most)
			{
				most = count;
				place = *obj->getPosition();
			}
		}
	if (most > 0)
		return place;
	std::vector<Coord3D> bases;
	for (Int p = 0; p < ThePlayerList->getPlayerCount(); ++p)
		for (Object* obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
			if (obj->isKindOf(KINDOF_STRUCTURE) && obj->getControllingPlayer() == ThePlayerList->getNthPlayer(p) && obj->getControllingPlayer()->getPlayerType() == PLAYER_COMPUTER && !obj->isEffectivelyDead())
			{
				bases.push_back(*obj->getPosition());
				break;
			}
	return bases.empty() ? place : bases[number % bases.size()];
}

void lookAtTour(Int number, UnsignedInt since)
{
	static Int last = -1;
	static Coord3D place;
	if (number != last)
	{
		last = number;
		place = findTourPlace(number);
		TheTacticalView->setAngle(0.0f);
		TheTacticalView->setZoom(number % 4 == 3 ? 0.55f : 1.0f);
		TheTacticalView->lookAt(&place);
	}
	else if (since > TOUR_TIME - TOUR_SCROLL) // like a player who moves the view to the side
	{
		Coord3D pos = place;
		pos.x += (since - (TOUR_TIME - TOUR_SCROLL)) * (number % 2 ? 0.6f : -0.6f);
		pos.y += (since - (TOUR_TIME - TOUR_SCROLL)) * 0.4f;
		TheTacticalView->lookAt(&pos);
	}
}

void updateSmooth(UnsignedInt frame, UnsignedInt time)
{
	namespace Stalls = Definitive::Diagnostics::Stalls;
	enum Part { LOADING, FIRST, LIVE, FAST, SETTLE };
	static Part part = LOADING;
	static UnsignedInt begin = 0;
	static size_t next = 0;
	static Int tour = 0;
	static char name[32];

	s_time = time; // not stalled
	const UnsignedInt since = time - begin;
	auto change = [&](Part to, const char* phase)
	{
		if (part == FIRST || part == LIVE)
		{
			const Stalls::Summary sum = Stalls::end();
			fprintf(s_log, "SMOOTH %s frame=%u crc=%08X objects=%u pictures=%u fps=%.1f average=%.2f median=%.2f slow1=%.2f worst=%.2f over25=%u over50=%u own=%.2f ownslow1=%.2f ownworst=%.2f own25=%u own50=%u busy=%.2f busyslow1=%.2f busyworst=%.2f busy25=%u busy50=%u\n", name, frame, TheGameLogic->getCRC(CRC_CACHED), TheGameLogic->getObjectCount(),
				sum.pictures, sum.average > 0 ? 1000.0 / sum.average : 0.0, sum.average, sum.median, sum.slow1, sum.worst, sum.over25, sum.over50, sum.ownAverage, sum.ownSlow1, sum.ownWorst, sum.ownOver25, sum.ownOver50, sum.busyAverage, sum.busySlow1, sum.busyWorst, sum.busyOver25, sum.busyOver50);
		}
		part = to;
		begin = time;
		s_fast = to == FAST;
		strcpy(name, phase);
		Stalls::begin(phase);
	};

	switch (part)
	{
	case LOADING:
		TheWritableGlobalData->m_enableDynamicLOD = FALSE;
		s_measuring = true;
		change(FIRST, "first10");
		break;
	case FIRST:
		lookAtTour(tour + since / TOUR_TIME, since % TOUR_TIME);
		if (since >= 10000)
		{
			tour += 4;
			change(LIVE, "start");
		}
		break;
	case LIVE:
		lookAtTour(tour + since / TOUR_TIME, since % TOUR_TIME);
		if (since < TOUR_PLACES * TOUR_TIME)
			break;
		tour += TOUR_PLACES;
		change(FAST, "fast");
		if (next == s_smoothFrames.size())
			s_frames = 0; // the end
		break;
	case FAST:
		lookAtTour(tour + frame / 200, 0);
		if (next < s_smoothFrames.size() && frame >= s_smoothFrames[next])
		{
			tour += frame / 200 + 1;
			change(SETTLE, "settle");
		}
		break;
	case SETTLE: // the first pictures after the fast part are not like in a match
		if (since < 1500)
			break;
		char phase[32];
		sprintf(phase, "frame%u", s_smoothFrames[next++]);
		change(LIVE, phase);
		break;
	}
}

// Only reads. "alive": can the player still win?
void logTally(UnsignedInt frame)
{
	for (Int i = 0; i < ThePlayerList->getPlayerCount(); ++i)
	{
		Player* player = ThePlayerList->getNthPlayer(i);
		if (!player->isSkirmishAIPlayer())
			continue;
		ScoreKeeper* score = player->getScoreKeeper();
		Int army = 0, base = 0; // what the living objects have cost
		Int gatherers = 0, builders = 0, depots = 0, factories = 0, defenses = 0, troops = 0, aircraft = 0;
		for (Object* obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
			if (obj->getControllingPlayer() == player && !obj->isEffectivelyDead())
			{
				(obj->isKindOf(KINDOF_STRUCTURE) ? base : army) += obj->getTemplate()->friend_getBuildCost();
				gatherers += obj->isKindOf(KINDOF_HARVESTER);
				builders += obj->isKindOf(KINDOF_DOZER);
				depots += obj->isKindOf(KINDOF_FS_SUPPLY_CENTER);
				factories += obj->isKindOf(KINDOF_FS_FACTORY);
				defenses += obj->isKindOf(KINDOF_FS_BASE_DEFENSE);
				aircraft += obj->isKindOf(KINDOF_AIRCRAFT) && obj->isKindOf(KINDOF_CAN_ATTACK);
				troops += obj->isKindOf(KINDOF_CAN_ATTACK) && !obj->isKindOf(KINDOF_STRUCTURE) && !obj->isKindOf(KINDOF_AIRCRAFT);
			}
		fprintf(s_log, "TALLY frame=%u player=%d side=%s ai=%c alive=%d built=%d lost=%d destroyed=%d buildings=%d/%d razed=%d earned=%d cash=%u army=%d base=%d gatherers=%d builders=%d depots=%d factories=%d defenses=%d troops=%d aircraft=%d\n", frame, i, player->getPlayerTemplate()->getName().str(),
			player->livesOnItsIncome() ? 'F' : player->isMaverickAIPlayer() ? 'X' : (player->isGuestAIPlayer() ? "PQR" : "EMH")[player->getPlayerDifficulty()],
			TheVictoryConditions->hasSinglePlayerBeenDefeated(player) ? 0 : 1, score->getTotalUnitsBuilt(), score->getTotalUnitsLost(), score->getTotalUnitsDestroyed(),
			score->getTotalBuildingsBuilt(), score->getTotalBuildingsLost(), score->getTotalBuildingsDestroyed(), score->getTotalMoneyEarned(), player->getMoney()->countMoney(), army, base, gatherers, builders, depots, factories, defenses, troops, aircraft);
	}
}

bool skipSmoothDraw() { return s_fast && TheGameLogic->getFrame() % 20 != 0; }

void setAISlots(LANGameInfo* game)
{
	for (Int i = s_humans; i < MAX_SLOTS; ++i)
	{
		LANGameSlot slot;
		slot.setState(i < s_humans + s_numAI ? SLOT_BRUTAL_AI : SLOT_CLOSED);
		slot.setTeamNumber(i % 2);
		static const char* const gla[] = { "FactionGLA", "FactionGLADemolitionGeneral", "FactionGLAToxinGeneral", "FactionGLAStealthGeneral" };
		if (i - s_humans < s_numGLA)
			slot.setPlayerTemplate(ThePlayerTemplateStore->getTemplateNumByName(gla[(i - s_humans) % 4]));
		const Int number = i - s_humans;
		if (number < s_numAI && number * 3 + 2 < (Int)strlen(s_slots))
		{
			const char* wanted = s_slots + number * 3;
			slot.setState(wanted[0] == 'E' ? SLOT_EASY_AI : wanted[0] == 'M' ? SLOT_MED_AI : wanted[0] == 'X' ? SLOT_MAVERICK_AI : wanted[0] == 'F' ? SLOT_MAVERICK_FAIR_AI : wanted[0] == 'P' ? SLOT_GUEST_EASY_AI : wanted[0] == 'Q' ? SLOT_GUEST_MED_AI : wanted[0] == 'R' ? SLOT_GUEST_BRUTAL_AI : SLOT_BRUTAL_AI);
			slot.setPlayerTemplate(ThePlayerTemplateStore->getTemplateNumByName(s_sides[wanted[1] - 'a']));
			slot.setTeamNumber(wanted[2] == '-' ? -1 : wanted[2] - '0');
		}
		if (s_demo && number == 0)
			slot.setColor(ShowDemo_getColor(true));
		game->setSlot(i, slot);
	}
}

void applyMap(LANGameInfo* game)
{
	const MapMetaData* map = TheMapCache->findMap(s_map);
	if (map == nullptr)
		finish("NO_MAP");
	game->setMap(map->m_fileName);
	game->setMapCRC(map->m_CRC);
	game->setMapSize(map->m_filesize);
}

void startSim()
{
	const UnsignedShort port = NETWORK_BASE_PORT_NUMBER + (s_before > 0 ? 40 : 0); // the others may already send something for the real match
	SelfTestLAN* lan = NEW SelfTestLAN;
	TheLAN = lan;
	lan->init();
	if (!lan->SetLocalIP(HOST_IP + s_player))
		finish("NO_SOCKET");

	LANGameInfo* game = NEW LANGameInfo;
	game->enterGame();
	game->setName(L"selftest");
	for (Int i = 0; i < s_humans; ++i)
	{
		LANGameSlot slot;
		slot.setState(SLOT_PLAYER, i == 0 ? L"TestA" : i == 1 ? L"TestB" : L"TestC");
		slot.setIP(HOST_IP + (s_before > 0 ? s_player : i));
		slot.setPort(port);
		slot.setNATBehavior(FirewallHelperClass::FIREWALL_TYPE_SIMPLE);
		slot.setTeamNumber(i % 2);
		if (s_observers)
			slot.setPlayerTemplate(PLAYERTEMPLATE_OBSERVER);
		else if (s_side >= 0)
			slot.setPlayerTemplate(ThePlayerTemplateStore->getTemplateNumByName(s_side == 0 ? "FactionAmerica" : s_side == 1 ? "FactionChina" : "FactionGLA"));
		else if (s_army)
			slot.setPlayerTemplate(ThePlayerTemplateStore->getTemplateNumByName(s_sides[s_army - 'a']));
		if (s_demo)
			slot.setColor(ShowDemo_getColor(false));
		game->setSlot(i, slot);
	}
	setAISlots(game);
	applyMap(game);
	for (Int j = 0; j < s_humans; ++j)
	{
		game->getSlot(j)->setMapAvailability(TRUE);
		game->getSlot(j)->setAccept();
	}
	if (s_cash > 0)
	{
		Money cash;
		cash.setStartingCash(s_cash);
		game->setStartingCash(cash);
	}
	game->setSeed(s_seed);
	game->setCRCInterval(s_everyFrame ? 1 : 10);
	lan->useGame(game);

	TheNetwork = NetworkInterface::createNetwork();
	TheNetwork->init();
	TheNetwork->setLocalAddress(lan->GetLocalIP(), port);
	TheNetwork->initTransport();
	TheNetwork->parseUserList(game);
	if (TheGameLogic->isInGame())
		TheGameLogic->clearGameData();
	game->startGame(0);
	TheWritableGlobalData->m_pendingFile = game->getMap();
	GameMessage* msg = TheMessageStream->appendMessage(GameMessage::MSG_NEW_GAME);
	msg->appendIntegerArgument(GAME_LAN);
	TheWritableGlobalData->m_useFpsLimit = false;
	InitRandom(game->getSeed());
}

// Memory that belongs to this program alone, after a match has been cleared away.
void logPrivateMemory(Int round)
{
	struct Counters { DWORD size, faults; SIZE_T peakWorking, working, peakPaged, paged, peakNonPaged, nonPaged, pagefile, peakPagefile, privateUsage; } counters = {};
	counters.size = sizeof(counters);
	typedef BOOL (WINAPI *GetInfo)(HANDLE, void*, DWORD);
	const GetInfo getInfo = (GetInfo)GetProcAddress(GetModuleHandleA("kernel32.dll"), "K32GetProcessMemoryInfo");
	DWORD handles = 0;
	GetProcessHandleCount(GetCurrentProcess(), &handles);
	if (getInfo != nullptr && getInfo(GetCurrentProcess(), &counters, sizeof(counters)))
		fprintf(s_log, "ROUND %d private=%.1f MB handles=%u\n", round, counters.privateUsage / 1048576.0, (UnsignedInt)handles);
}

// Plays another match with other players on another map first. Nothing of it may be left in the real one.
void updateBefore(UnsignedInt now)
{
	static bool started = false, seen = false, cleared = false;
	static UnsignedInt ended = 0;
	static Int round = 0;
	if (!started)
	{
		started = true;
		char map[sizeof(s_map)], slots[sizeof(s_slots)];
		strcpy(map, s_map);
		strcpy(slots, s_slots);
		const Int humans = s_humans, numAI = s_numAI, seed = s_seed;
		const char army = s_army;
		strcpy(s_map, "maps\\whiteout\\whiteout.map");
		strcpy(s_slots, "Hb0Hl1Hf0Mk1Eg0");
		s_humans = 1;
		s_numAI = 5;
		s_seed += 77 + round;
		s_army = 'j';
		startSim();
		strcpy(s_map, map);
		strcpy(s_slots, slots);
		s_humans = humans;
		s_numAI = numAI;
		s_seed = seed;
		s_army = army;
	}
	if (TheNetwork != nullptr && TheGameLogic->getGameMode() == GAME_LAN)
	{
		const UnsignedInt frame = TheGameLogic->getFrame();
		seen |= frame > 0;
		if (s_action && frame > 0 && !cleared)
			followAction(now);
		if (frame >= s_before && !cleared)
		{
			cleared = true;
			fprintf(s_log, "BEFORE frame=%u objects=%u ms=%u\n", frame, TheGameLogic->getObjectCount(), now - s_begin);
			TheMessageStream->appendMessage(GameMessage::MSG_CLEAR_GAME_DATA);
		}
	}
	else if (seen)
	{
		if (!cleared)
			finish("BEFORE_ENDED");
		if (ended == 0)
			ended = now;
		if (now - ended < 1500)
			return; // like in the lobby: what is left in the message stream does not belong to the next match
		if (s_rounds > 1)
			logPrivateMemory(round + 1);
		if (++round < s_rounds)
		{
			started = seen = cleared = false;
			ended = 0;
			s_begin = now;
			delete TheLAN;
			TheLAN = nullptr;
			return;
		}
		s_before = 0;
		s_numCalls = 0;
		s_begin = now;
		delete TheLAN;
		TheLAN = nullptr;
		startSim();
	}
	if (now - s_begin > 180000)
		finish("BEFORE_TIMEOUT");
}

// Return into the match, see Tests/Lan/return.ps1. Options: killatN ends this process in frame N like a crash, comeback starts it
// again and returns, badkey returns with a wrong key, waitN lets the others wait N seconds longer than in the original game, voteN
// presses the button against a player who is missing for N seconds.
bool s_comeback = false;
UnsignedInt s_killAt = 0, s_waitTime = 0, s_voteAfter = 0;

void configureReturn(const char* options)
{
	s_comeback = strstr(options, "comeback") != nullptr;
	if (const char* kill = strstr(options, "killat"))
		s_killAt = atoi(kill + 6);
	if (const char* wait = strstr(options, "wait"))
		s_waitTime = atoi(wait + 4) * 1000;
	if (const char* vote = strstr(options, "vote"))
		s_voteAfter = atoi(vote + 4) * 1000;
	LanReturn_configureTest(s_comeback && !s_lobby, strstr(options, "badkey") != nullptr, s_waitTime / 1000);
}

// In the real menu: waits until the return is offered and presses the button some seconds later, so that there is time for a picture.
void answerOffer(UnsignedInt now)
{
	static UnsignedInt offeredAt = 0;
	TheWritableGlobalData->m_defaultIP = HOST_IP + s_player;
	GameWindow* yes = TheWindowManager->winGetWindowFromId(nullptr, TheNameKeyGenerator->nameToKey("MessageBox.wnd:ButtonYes"));
	if (yes == nullptr || s_stage != 0)
		return;
	if (offeredAt == 0)
	{
		offeredAt = now;
		fprintf(s_log, "OFFERED seconds=%u\n", (now - s_begin) / 1000);
	}
	if (now - offeredAt < 8000)
		return;
	s_stage = 1;
	TheWindowManager->winSendSystemMsg(yes->winGetParent(), GBM_SELECTED, (WindowMsgData)yes, yes->winGetWindowId());
}

void startComeback()
{
	SelfTestLAN* lan = NEW SelfTestLAN;
	TheLAN = lan;
	lan->init();
	if (!lan->SetLocalIP(HOST_IP + s_player))
		finish("NO_SOCKET");
	TheWritableGlobalData->m_useFpsLimit = false;
}

void updateReturn(UnsignedInt frame)
{
	for (Int slot = 0, button = 0; s_voteAfter > 0 && slot < MAX_SLOTS; ++slot)
	{
		if (slot == s_player)
			continue;
		if (TheNetwork->getMissingTime(slot) > s_voteAfter)
		{
			fprintf(s_log, "VOTE player=%d\n", slot + 1);
			TheNetwork->voteForPlayerDisconnect(button);
			s_voteAfter = 0;
		}
		++button; // the window has no line for the own player
	}
	// Whoever waits for a player who crashed some frames earlier does not reach the frame any more.
	const bool isStuck = frame + 30 >= s_killAt && timeGetTime() - s_lastFrameTime > 1500;
	if (s_killAt == 0 || (frame < s_killAt && !isStuck))
		return;
	fprintf(s_log, "KILLED frame=%u\n", frame);
	TerminateProcess(GetCurrentProcess(), 3);
}

// Experiment for a later resynchronisation: does the match stay the same when all computers load the same state?
void reloadState(UnsignedInt frame)
{
	const AsciiString hostName("zhlan_selftest_host.sav");
	if (s_reloadHost && !s_isHost)
		while (!TheGameState->doesSaveGameExist(hostName)) // the host needs to be first
		{
			TheNetwork->liteupdate(); // the host still needs commands from here to reach this frame
			Sleep(5);
		}
	HANDLE mutex = CreateMutex(nullptr, FALSE, "ZHLanSelfTestReload"); // both instances use the same folder for the map
	WaitForSingleObject(mutex, 60000);
	const UnsignedInt begin = timeGetTime();
	const AsciiString name(s_isHost ? "zhlan_selftest_host.sav" : "zhlan_selftest_join.sav");
	const UnsignedInt before = TheGameLogic->getCRC(CRC_RECALC);
	SaveResult saved(SC_OK);
	if (!s_oldSave)
		saved = TheGameState->saveGame(name, UnicodeString(L"selftest"), SAVE_FILE_TYPE_NORMAL);
	const UnsignedInt between = timeGetTime();
	AvailableGameInfo info;
	info.filename = s_reloadHost ? hostName : name;
	info.next = info.prev = nullptr;
	if (s_oldSave)
		TheGameState->getSaveGameInfoFromFile(info.filename, &info.saveGameInfo);
	else
		info.saveGameInfo = *TheGameState->getSaveGameInfo();
	const SaveCode loaded = TheGameState->loadGame(info, FALSE, TheNetwork);
	InitRandom(4711);
	fprintf(s_log, "RELOAD frame=%u after=%u save=%d load=%d ms_save=%u ms_load=%u objects=%u crc_before=%08X crc_after=%08X\n", frame, TheGameLogic->getFrame(), saved.saveCode, loaded,
		between - begin, timeGetTime() - between, TheGameLogic->getObjectCount(), before, TheGameLogic->getCRC(CRC_RECALC));
	ReleaseMutex(mutex);
}

// Shows some menus one after another, to look at their layout.
void updateMenus(UnsignedInt now)
{
	const UnsignedInt t = now - s_begin;
	if (strcmp(s_map, "all") == 0 || strcmp(s_map, "weak") == 0 || strcmp(s_map, "defaults") == 0 || strcmp(s_map, "grades") == 0 || strcmp(s_map, "mouse") == 0 || strcmp(s_map, "share") == 0 || strncmp(s_map, "update", 6) == 0)
	{
		if (!ShowMenus_update(t, s_map))
			finish("OK");
		return;
	}
	if (s_stage == 0 && t > 12000)
	{
		s_stage = 1;
		if (strncmp(s_map, "graphics", 8) == 0) // the page "Graphics" of the menu "Definitive Edition"
		{
			WindowLayout* layout = TheWindowManager->winCreateLayout("Menus/DefinitiveMenu.wnd");
			layout->runInit();
			layout->hide(FALSE);
			layout->bringForward();
			if (GameWindow* tab = TheWindowManager->winGetWindowFromId(nullptr, TheNameKeyGenerator->nameToKey("DefinitiveMenu.wnd:ButtonTabGraphics")))
				TheWindowManager->winSendSystemMsg(tab->winGetParent(), GBM_SELECTED, (WindowMsgData)tab, tab->winGetWindowId());
			s_stage = 100; // stays until the test ends it
			return;
		}
		TheShell->push(strcmp(s_map, "challenge") == 0 ? "Menus/ChallengeMenu.wnd" : "Menus/SkirmishGameOptionsMenu.wnd");
	}
	else if (s_stage == 1 && t > 20000)
	{
		s_stage = 2;
		TheShell->pop();
	}
	else if (s_stage == 2 && t > 24000)
	{
		s_stage = 3;
		WindowLayout* layout = TheShell->getOptionsLayout(TRUE);
		layout->runInit();
		layout->hide(FALSE);
		layout->bringForward();
	}
	else if (s_stage == 3 && t > 30000)
	{
		s_stage = 4;
		TheShell->getOptionsLayout(FALSE)->hide(TRUE);
		TheShell->push("Menus/CreditsMenu.wnd");
	}
	else if (s_stage == 4 && t > 38000)
	{
		s_stage = 5;
		MessageBoxOk(UnicodeString(L"Test"), UnicodeString(L"Test"), nullptr);
	}
	else if (s_stage == 5 && t > 42000)
		finish("OK");
}

void updateLobby(UnsignedInt now)
{
	LANGameInfo* game = TheLAN ? TheLAN->GetMyGame() : nullptr;
	switch (s_stage)
	{
	case 0: // open the lobby
		if (now - s_begin < 4000)
			return;
		TheWritableGlobalData->m_defaultIP = s_isHost ? HOST_IP : JOIN_IP;
		TheShell->push("Menus/LanLobbyMenu.wnd");
		s_stage = 1;
		s_time = now;
		return;
	case 1: // create or join
		if (now - s_time < (s_isHost ? 3000u : 6000u) || TheLAN == nullptr)
			return;
		TheLAN->SetLocalIP(HOST_IP + s_player); // the menu does not offer the addresses of netN
		TheLAN->RequestSetName(s_isHost ? L"TestA" : L"TestB");
		if (s_isHost)
			TheLAN->RequestGameCreate(L"", FALSE);
		else
			TheLAN->RequestGameJoinDirectConnect(HOST_IP);
		s_stage = 2;
		s_time = now;
		return;
	case 2:
		if (s_joinResult > 0)
		{
			fprintf(s_log, "JOIN_DENIED reason=%d crc_reason=%d\n", s_joinResult, (int)LANAPIInterface::RET_CRC_MISMATCH);
			finish(s_joinResult == LANAPIInterface::RET_CRC_MISMATCH ? "DENIED_CRC" : s_joinResult == LANAPIInterface::RET_PACKS_MISMATCH ? "DENIED_PACKS" : "DENIED_OTHER");
		}
		if (now - s_time > 45000)
			finish("LOBBY_TIMEOUT");
		if (game == nullptr)
			return;
		if (!s_isHost)
		{
			static UnsignedInt lastAccept = 0;
			if (now - lastAccept > 1500)
			{
				lastAccept = now;
				TheLAN->RequestHasMap();
				TheLAN->RequestAccept();
			}
			return;
		}
		if (game->getSlot(1)->isHuman() && now - s_time > 5000)
		{
			fprintf(s_log, "JOINED\n");
			applyMap(game);
			setAISlots(game);
			game->setCRCInterval(10);
			game->resetAccepted();
			TheLAN->RequestGameOptions(GenerateGameOptionsString(), TRUE);
			s_stage = 3;
			s_time = now;
		}
		return;
	case 3: // wait until the other player accepted
		if (now - s_time > 45000)
			finish("ACCEPT_TIMEOUT");
		if (now - s_time > 3000 && game && game->getSlot(1)->isAccepted() && game->getSlot(1)->hasMap())
		{
			TheLAN->RequestGameStart();
			s_stage = 4;
		}
		return;
	}
}
}

void LanSelfTest_configure(const char* spec)
{
	char role[32] = "", logfile[260] = "", options[128] = "";
	if (sscanf(spec, "%31[^,],%127[^,],%d,%d,%d,%259[^,],%127s", role, s_map, &s_numAI, &s_frames, &s_seed, logfile, options) < 6)
		return;
	strcpy(s_logName, logfile);
	s_log = fopen(logfile, "w");
	if (s_log == nullptr)
		return;
	setvbuf(s_log, nullptr, _IONBF, 0);
	s_active = true;
	s_isHost = strstr(role, "host") != nullptr;
	s_lobby = strstr(role, "lobby") != nullptr;
	s_menus = strstr(role, "menus") != nullptr;
	s_messages = strstr(role, "messages") != nullptr;
	s_powers = strstr(options, "powers") != nullptr;
	s_score = strstr(options, "score") != nullptr;
	s_reloadHost = strstr(options, "hoststate") != nullptr;
	s_oldSave = strstr(options, "oldsave") != nullptr;
	s_action = strstr(options, "action") != nullptr;
	s_oldRetry = strstr(options, "oldretry") != nullptr;
	s_fast = strstr(options, "fast") != nullptr;
	s_badIni = strstr(options, "badini") != nullptr;
	s_observers = strstr(options, "observers") != nullptr;
	if (const char* desync = strstr(options, "desync"))
	{
		s_desync = true;
		if (atoi(desync + 6) > 0)
			s_desyncFrame = atoi(desync + 6);
	}
	s_hardDesync = strstr(options, "harddesync") != nullptr;
	s_view = strstr(options, "view") != nullptr;
	s_gallery = strstr(options, "gallery") != nullptr;
	s_wreck = strstr(options, "wreck") != nullptr;
	s_base = strstr(options, "base") != nullptr;
	s_states = strstr(options, "states") != nullptr;
	s_dump = strstr(options, "dump") != nullptr;
	s_tally = strstr(options, "tally") != nullptr;
	s_everyFrame = strstr(options, "everyframe") != nullptr;
	s_dirt = strstr(options, "dirt") != nullptr;
	s_drones = strstr(options, "drones") != nullptr;
	s_riders = strstr(options, "riders") != nullptr;
	s_mob = strstr(options, "mob") != nullptr;
	s_clicks = strstr(options, "clicks") != nullptr;
	if (const char* crowd = strstr(options, "crowd"))
		s_crowd = atoi(crowd + 5);
	s_show = strstr(options, "show") != nullptr;
	s_places = strstr(options, "places") != nullptr;
	s_demo = strstr(options, "demo") != nullptr;
	s_drive = strstr(options, "drive") != nullptr;
	s_battle = strstr(options, "battle") != nullptr;
	s_interface = strstr(options, "interface") != nullptr;
	if (const char* side = strstr(options, "side"))
		s_side = atoi(side + 4);
	if (const char* slots = strstr(options, "slots"))
	{
		slots += 5;
		size_t length = 0;
		while (length + 3 < sizeof(s_slots) && strchr("EMHXFPQR", slots[length]) && slots[length] && slots[length + 1] >= 'a' && slots[length + 1] < 'a' + (Int)ARRAY_SIZE(s_sides)
			&& (slots[length + 2] == '-' || (slots[length + 2] >= '0' && slots[length + 2] <= '3')))
			length += 3;
		memcpy(s_slots, slots, length);
	}
	if (const char* every = strstr(options, "log"))
		s_logEvery = std::max(1, atoi(every + 3));
	if (const char* at = strstr(options, "dumpat"))
		s_dumpAt = atoi(at + 6);
	s_noRepair = strstr(options, "norepair") != nullptr;
	if (const char* again = strstr(options, "again"))
		s_desyncAgain = atoi(again + 5);
	if (const char* stage = strstr(options, "killstage"))
		s_killStage = atoi(stage + 9);
	if (const char* humans = strstr(options, "humans"))
		s_humans = atoi(humans + 6);
	s_player = s_isHost ? 0 : strstr(role, "third") ? 2 : 1;
	if (const char* fps = strstr(options, "fps"))
		s_fpsFrame = atoi(fps + 3);
	if (const char* smooth = strstr(options, "smooth"))
	{
		s_smooth = true;
		for (smooth += 6; atoi(smooth) > 0; smooth += *smooth == '-')
		{
			s_smoothFrames.push_back(atoi(smooth));
			smooth += strspn(smooth, "0123456789");
		}
	}
	if (const char* gla = strstr(options, "gla"))
		s_numGLA = atoi(gla + 3);
	if (const char* loss = strstr(options, "loss"))
		s_loss = atoi(loss + 4);
	if (const char* reload = strstr(options, "reload"))
		s_reload = atoi(reload + 6);
	if (const char* resize = strstr(options, "resize"))
		s_resize = atoi(resize + 6);
	if (const char* cut = strstr(options, "cut"))
		s_cut = atoi(cut + 3);
	if (const char* cash = strstr(options, "cash"))
		s_cash = atoi(cash + 4);
	s_orders = strstr(options, "orders") != nullptr;
	if (const char* before = strstr(options, "before"))
		s_before = atoi(before + 6);
	if (const char* rounds = strstr(options, "rounds"))
		s_rounds = std::max(atoi(rounds + 6), 1);
	if (const char* army = strstr(options, "army"))
		s_army = army[4] >= 'a' && army[4] < 'a' + (Int)ARRAY_SIZE(s_sides) ? army[4] : 0;
	if (const char* net = strstr(options, "net"))
	{
		HOST_IP |= (atoi(net + 3) & 0xFF) << 8;
		JOIN_IP |= (atoi(net + 3) & 0xFF) << 8;
	}
	configureReturn(options);
	rts::ClientInstance::setMultiInstance(TRUE);
}

bool LanSelfTest_isCut()
{
	if (!s_active || s_cut <= 0 || TheGameLogic == nullptr || TheGameLogic->getFrame() < 1500)
		return false;
	if (s_cutBegin == 0)
		s_cutBegin = timeGetTime();
	return timeGetTime() - s_cutBegin < s_cut * 1000u;
}

// Works without the random numbers of the game, those must stay the same on all computers.
bool LanSelfTest_losePacket()
{
	if (!s_active || TheGameLogic == nullptr || TheGameLogic->getFrame() == 0)
		return false;
	if (LanSelfTest_isCut())
		return true;
	static UnsignedInt state = 12345 + GetCurrentProcessId();
	state = state * 1664525u + 1013904223u;
	return s_loss > 0 && (state >> 16) % 100 < (UnsignedInt)s_loss;
}

// Checksums that were sent before the state was loaded again arrive some frames later.
bool LanSelfTest_skipCRCCheck(unsigned int frame) { return s_active && s_reloadedAt != 0 && frame < s_reloadedAt + 40; }
void LanSelfTest_dumpObjects()
{
	if (!s_active || !s_dump)
		return;
	AsciiString path;
	path.format("%s.%u.txt", s_logName, TheGameLogic->getFrame());
	FILE* file = fopen(path.str(), "w");
	if (file == nullptr)
		return;
	fprintf(file, "seed %08X last group %u\n", GetGameLogicRandomSeedCRC(), TheAI->getLastGroupID());
	for (UnsignedInt i = s_numCalls > ARRAY_SIZE(s_calls) ? s_numCalls - ARRAY_SIZE(s_calls) : 0; i < s_numCalls; ++i)
	{
		const RandomCall& call = s_calls[i % ARRAY_SIZE(s_calls)];
		if (call.frame + 12 > TheGameLogic->getFrame())
			fprintf(file, "random %u %s:%d\n", call.frame, call.file, call.line);
	}
	for (Object* obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		XferCRC crc;
		crc.open("object");
		crc.xferSnapshot(obj);
		const Coord3D* pos = obj->getPosition();
		const PhysicsBehavior* physics = obj->getPhysics();
		AIUpdateInterface* ai = obj->getAI();
		fprintf(file, "%d %s player=%d crc=%08X pos=%.9g,%.9g,%.9g angle=%.9g health=%.9g speed=%.9g ai=%d goal=%d\n", obj->getID(), obj->getTemplate()->getName().str(),
			obj->getControllingPlayer() ? obj->getControllingPlayer()->getPlayerIndex() : -1, crc.getCRC(), pos->x, pos->y, pos->z, obj->getOrientation(),
			obj->getBodyModule() ? obj->getBodyModule()->getHealth() : 0.0f, physics ? physics->getVelocityMagnitude() : 0.0f, ai ? (Int)ai->getCurrentStateID() : -1,
			ai && ai->getGoalObject() ? (Int)ai->getGoalObject()->getID() : 0);
		crc.close();
	}
	for (Int i = 0; i < ThePlayerList->getPlayerCount(); ++i)
	{
		XferCRC crc;
		crc.open("player");
		crc.xferSnapshot(ThePlayerList->getNthPlayer(i));
		fprintf(file, "player %d crc=%08X strikes back=%d\n", i, crc.getCRC(), ThePlayerList->getNthPlayer(i)->isLogicalRetaliationModeEnabled());
		crc.close();
	}
	fclose(file);
}
void LanSelfTest_onRandomValue(const char* file, int line)
{
	if (!s_dump)
		return;
	RandomCall& call = s_calls[s_numCalls++ % ARRAY_SIZE(s_calls)];
	call.file = file;
	call.line = line;
	call.frame = TheGameLogic ? TheGameLogic->getFrame() : 0;
}
bool LanSelfTest_allowRepair() { return !s_active || !s_noRepair; }
void LanSelfTest_log(const char* text) { if (s_active) fprintf(s_log, "REPAIR %s\n", text); }
void LanSelfTest_onRepairStage(int stage)
{
	if (s_active && s_killStage == stage)
	{
		fprintf(s_log, "KILLED stage=%d\n", stage);
		TerminateProcess(GetCurrentProcess(), 3);
	}
}
__declspec(noinline) void LanSelfTest_dirtyStack()
{
	if (!s_dirt)
		return;
	volatile UnsignedInt dirt[6000];
	const float value = s_isHost ? 0.001f : 1.0f; // as an angle: hardly any turn or a big one
	for (UnsignedInt i = 0; i < ARRAY_SIZE(dirt); ++i)
		dirt[i] = *reinterpret_cast<const UnsignedInt*>(&value);
}

bool LanSelfTest_useOldRetry() { return s_active && s_oldRetry; }
bool LanSelfTest_isActive() { return s_active; }
unsigned int LanSelfTest_getAddress() { return HOST_IP + s_player; }

bool LanSelfTest_isFast() { return s_active && (s_fast || (s_demo && TheGameLogic->getFrame() > 0 && ShowDemo_isSkipping())); }
bool LanSelfTest_isMeasuring() { return s_active && s_measuring; }
bool LanSelfTest_isFrozen() { return s_active && s_frozen; }
bool LanSelfTest_skipDraw() { return s_active && TheGameLogic->getFrame() > 0 && ((s_fpsFrame > 0 && (!s_measuring || s_waitForGo)) || (s_smooth && skipSmoothDraw()) || (s_demo && ShowDemo_isSkipping())); }
void LanSelfTest_onDrawn(int triangles, int drawCalls)
{
	s_triangles = triangles;
	s_drawCalls = drawCalls;
	s_drawSum += drawCalls;
	++s_drawPictures;
}

static bool isDesyncVictim(const Object* obj)
{
	return !obj->isEffectivelyDead() && (obj->isKindOf(KINDOF_VEHICLE) || obj->isKindOf(KINDOF_STRUCTURE)) && obj->getControllingPlayer() && obj->getControllingPlayer()->getPlayerType() == PLAYER_COMPUTER;
}

void LanSelfTest_onGameJoin(int returnType) { if (s_active) s_joinResult = returnType; }

void LanSelfTest_update()
{
	if (!s_active)
		return;

	const UnsignedInt now = timeGetTime();
	if (s_begin == 0)
	{
		s_begin = now;
		if (s_badIni)
			TheWritableGlobalData->m_iniCRC ^= 1;
		TheMapCache->updateCache();
		fprintf(s_log, "START exe=%08X ini=%08X\n", TheGlobalData->m_exeCRC, TheGlobalData->m_iniCRC);
		fprintf(s_log, "DISPLAY %ux%u\n", TheDisplay->getWidth(), TheDisplay->getHeight());
		fprintf(s_log, "OPTIONS lod=%s trees=%d volumes=%d particles=%d texture=%d retaliation=%d\n", TheGameLODManager->getStaticGameLODLevelName(TheGameLODManager->getStaticLODLevel()), TheGlobalData->m_useTrees,
			TheGlobalData->m_useShadowVolumes, TheGlobalData->m_maxParticleCount, TheGlobalData->m_textureReductionFactor, TheGlobalData->m_clientRetaliationModeEnabled);
		if (s_messages)
			finish(TestMessages_run(s_log) ? "OK" : "WRONG");
		if (s_comeback && !s_lobby)
			startComeback();
		else if (!s_lobby && !s_menus && s_before == 0)
			startSim();
	}
	if (s_before > 0)
	{
		updateBefore(now);
		return;
	}

	if (TheNetwork == nullptr || TheGameLogic->getGameMode() != GAME_LAN || TheGameLogic->getFrame() == 0)
	{
		if (s_lastLogged != 0xFFFFFFFF && s_score && s_done != 0 && now - s_done < 14000)
			return; // shows the score screen
		if (s_lastLogged != 0xFFFFFFFF)
			finish(s_gameOver ? "GAMEOVER" : "ENDED");
		if (s_menus)
			updateMenus(now);
		else if (s_lobby && s_comeback)
			answerOffer(now);
		else if (s_lobby)
			updateLobby(now);
		if (now - s_begin > 180000)
			finish("START_TIMEOUT");
		return;
	}

	const UnsignedInt frame = TheGameLogic->getFrame();
	if (frame < s_lastFrame || s_lastFrame == 0) // counts from the beginning of the match, not while loading
		Definitive::Graphics::textureFetchesFromCard = Definitive::Graphics::textureFetchesFromFile = Definitive::Graphics::TextureFetches();
	if (frame != s_lastFrame)
	{
		if (frame > 30 && s_lastFrameTime != 0)
		{
			s_longestWait = std::max(s_longestWait, now - s_lastFrameTime);
			s_waits += now - s_lastFrameTime > 150;
		}
		s_lastFrame = frame;
		s_lastFrameTime = now;
	}
	if (!ShowRepair_update(frame) && s_action)
		followAction(now);
	if (TheNetwork->sawCRCMismatch())
	{
		fprintf(s_log, "MISMATCH_SEEN frame=%u\n", frame);
		finish("MISMATCH");
	}

	// The scripts leave the match some seconds after it was decided. That is a normal end, not a lost connection.
	if (!s_gameOver && TheVictoryConditions->getEndFrame() != 0)
	{
		s_gameOver = true;
		fprintf(s_log, "DECIDED frame=%u\n", TheVictoryConditions->getEndFrame());
		if (s_tally)
			logTally(frame);
	}
	static UnsignedInt lastTally = 0;
	if (s_tally && !s_gameOver && frame != lastTally && (frame % 3600 == 0 || frame + 1 == (UnsignedInt)s_frames))
		logTally(lastTally = frame);

	updateResize(frame);
	if (s_view)
		updateView(frame);
	if (s_gallery)
		updateGallery(frame);
	if (s_base)
		updateBase(frame);
	if (s_states)
		updateStates(frame);
	const UnsignedInt numOrders = s_orders && !s_gameOver && s_done == 0 ? TestOrders_update(frame, s_seed) : 0;
	if (s_crowd > 0)
		updateCrowd(frame);
	if (s_drones)
		updateDrones(frame);
	if (s_riders)
		updateRiders(frame);
	if (s_mob)
		updateMob(frame);
	if (s_clicks)
		updateClicks(frame);
	if (((s_show && !ShowObject_update(frame)) || (s_places && !ShowPlaces_update(frame)) || (s_demo && !ShowDemo_update(frame)) || (s_drive && !ShowDrive_update(frame)) || (s_interface && !ShowInterface_update(frame, s_side))) && s_done == 0)
		s_frames = std::min(s_frames, (Int)frame + 30); // everything was shown, the last picture is still being written
	if (s_battle)
		ShowEffects_battle(frame);
	updateFps(frame, now);
	if (s_smooth)
		updateSmooth(frame, now);
	updateReturn(frame);

	static const char* const shots = getenv("DEFINITIVE_SHOTS"); // frame of option harddesync: both sides look at the first building that falls, see ShowDrive.cpp
	if (shots && frame + 60 == (UnsignedInt)atoi(shots))
		for (Object* obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
			if (isDesyncVictim(obj) && obj->isKindOf(KINDOF_STRUCTURE))
			{
				ShowRepair_start(*obj->getPosition());
				break;
			}
	if (s_desync && frame >= s_desyncFrame)
	{
		s_desync = s_desyncAgain != 0;
		s_desyncFrame += s_desyncAgain;
		GameLogicRandomValue(0, 10); // one random number more than the other computer
		if (s_hardDesync)
		{
			std::vector<Object*> objects;
			for (Object* obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
				if (isDesyncVictim(obj))
					objects.push_back(obj);
			for (size_t i = 0; i < objects.size() && i < 12; ++i)
				objects[i]->kill();
		}
		fprintf(s_log, "DESYNC_INJECTED frame=%u\n", frame);
	}

	if (s_reload > 0 && frame >= (UnsignedInt)s_reload)
	{
		s_reload = 0;
		s_reloadedAt = frame;
		reloadState(frame);
		return;
	}

	if (s_powers && frame >= 60)
	{
		s_powers = false;
		std::vector<AsciiString> names = TheScienceStore->friend_getScienceNames();
		for (size_t i = 0; i < names.size(); ++i)
			ThePlayerList->getLocalPlayer()->grantScience(TheScienceStore->getScienceFromInternalName(names[i]));
		for (Int p = 0; p < ThePlayerList->getPlayerCount(); ++p) // the same on all computers
			ThePartitionManager->revealMapForPlayerPermanently(ThePlayerList->getNthPlayer(p)->getPlayerIndex());
		TheTacticalView->setHeightAboveGround(TheGlobalData->m_maxCameraHeight);
	}

	if (s_dumpAt != 0 && frame >= s_dumpAt)
	{
		s_dumpAt = 0;
		LanSelfTest_dumpObjects();
	}

	if (frame / s_logEvery != s_lastLogged)
	{
		s_lastLogged = frame / s_logEvery;
		s_time = now;
		// What the players have seen of the buildings is not part of the checksum of the game.
		UnsignedInt seen = 0;
		for (const Object* obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
			if (obj->isKindOf(KINDOF_STRUCTURE) && obj->friend_getConstPartitionData())
				seen = (seen ^ obj->getID() ^ (obj->friend_getConstPartitionData()->friend_getSeenBy() << 12)) * 16777619u;
		fprintf(s_log, "FRAME %u crc=%08X objects=%u players=%d seen=%08X\n", frame, TheGameLogic->getCRC(CRC_CACHED), TheGameLogic->getObjectCount(), TheNetwork->getNumPlayers(), seen);
		if (numOrders > 0)
			fprintf(s_log, "ORDERS %u\n", numOrders);
	}
	if (now - s_time > 90000 + s_waitTime)
		finish("STALLED");
	if (TheNetwork->getNumPlayers() < 2 && s_humans > 1 && s_done == 0)
		finish(s_gameOver ? "GAMEOVER" : "DISCONNECT");
	if (frame >= (UnsignedInt)s_frames)
	{
		if (s_done == 0)
		{
			s_done = now;
			if (s_score)
				TheMessageStream->appendMessage(GameMessage::MSG_CLEAR_GAME_DATA);
		}
		if (now - s_done > 4000 || (s_humans < 2 && !s_score)) // the others still need this computer for some seconds
			finish("OK");
	}
}
