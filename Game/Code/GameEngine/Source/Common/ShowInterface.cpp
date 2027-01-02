// Definitive Edition: Goes through the parts of the interface in a match with a real player (own view, fog of war) and takes a
// picture of each. Option "interface" of -lanSelfTest, "sideN" chooses the side (0 America, 1 China, 2 GLA).
// Role "menus" with the map "all" does the same with the menus. The map "weak" presses the button for weak computers on the page
// "Graphics" and accepts, the map "defaults" looks at what was stored, presses "Defaults" and accepts.
// The maps "update" and "updatestop" press the button for a new version, see Tests/Setup/update.ps1, "updatestop" stops the download once.
// Called by Tests/Lan/interface.ps1.

#include "PreRTS.h"

#include "Common/GlobalData.h"
#include "Common/LanSelfTest.h"
#include "Common/MessageStream.h"
#include "Common/NameKeyGenerator.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/Radar.h"
#include "Common/Team.h"
#include "Common/ThingFactory.h"
#include "Common/ThingTemplate.h"
#include "GameClient/ControlBar.h"
#include "GameClient/Display.h"
#include "GameClient/Drawable.h"
#include "GameClient/GadgetCheckBox.h"
#include "GameClient/GadgetComboBox.h"
#include "GameClient/GadgetSlider.h"
#include "GameClient/GameWindow.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/GUICallbacks.h"
#include "GameClient/InGameUI.h"
#include "GameClient/MessageBox.h"
#include "GameClient/Shell.h"
#include "GameClient/View.h"
#include "GameClient/WindowLayout.h"
#include "GameLogic/Damage.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Module/ProductionUpdate.h"
#include "GameLogic/Object.h"
#include "GameLogic/PartitionManager.h"
#include "GameLogic/TerrainLogic.h"
#include "GameNetwork/GameInfo.h"
#include "Platform/Update.h"

#include <vector>

namespace
{
ObjectID s_center = INVALID_ID, s_worker = INVALID_ID, s_barracks = INVALID_ID;
std::vector<ObjectID> s_units;
Coord3D s_base;
ICoord2D s_mouse = { 5, 5 };

const char* const s_names[3][4] =
{
	{ "AmericaBarracks", "AmericaInfantryRanger", "AmericaTankCrusader", "AmericaVehicleHumvee" },
	{ "ChinaBarracks", "ChinaInfantryRedguard", "ChinaTankBattleMaster", "ChinaTankGattling" },
	{ "GLABarracks", "GLAInfantryRebel", "GLATankScorpion", "GLAVehicleTechnical" },
};

Object* make(const char* name, Real x, Real y)
{
	const ThingTemplate* tmpl = TheThingFactory->findTemplate(AsciiString(name), FALSE);
	if (!tmpl)
		return nullptr;
	Object* obj = TheThingFactory->newObject(tmpl, ThePlayerList->getLocalPlayer()->getDefaultTeam());
	const Coord3D pos = { s_base.x + x, s_base.y + y, TheTerrainLogic->getGroundHeight(s_base.x + x, s_base.y + y) };
	obj->setPosition(&pos);
	return obj;
}

void select(ObjectID id)
{
	TheInGameUI->deselectAllDrawables();
	if (Object* obj = TheGameLogic->findObjectByID(id))
		TheInGameUI->selectDrawable(obj->getDrawable());
}

void mouseTo(const char* window)
{
	if (GameWindow* button = TheWindowManager->winGetWindowFromId(nullptr, TheNameKeyGenerator->nameToKey(AsciiString(window))))
	{
		ICoord2D size;
		button->winGetScreenPosition(&s_mouse.x, &s_mouse.y);
		button->winGetSize(&size.x, &size.y);
		s_mouse.x += size.x / 2;
		s_mouse.y += size.y / 2;
	}
}

void moveHint(Real x, Real y)
{
	GameMessage* msg = newInstance(GameMessage)(GameMessage::MSG_DO_MOVETO);
	msg->appendLocationArgument({ s_base.x + x, s_base.y + y, TheTerrainLogic->getGroundHeight(s_base.x + x, s_base.y + y) });
	TheInGameUI->createMoveHint(msg);
	deleteInstance(msg);
}

struct Scene { const char* name; UnsignedInt time; void (*begin)(Int side); };
const Scene s_scenes[] =
{
	{ "start", 1500, [](Int)
		{
			TheRadar->forceOn(ThePlayerList->getLocalPlayer()->getPlayerIndex(), TRUE);
			select(s_center);
		} },
	{ "worker", 900, [](Int) { select(s_worker); } },
	{ "hover", 1500, [](Int) { mouseTo("ControlBar.wnd:ButtonCommand01"); } },
	{ "press", 300, [](Int) { TheWindowManager->winProcessMouseEvent(GWM_LEFT_DOWN, &s_mouse, nullptr); } },
	{ "queue", 1200, [](Int side)
		{
			s_mouse = { 5, 5 };
			TheWindowManager->winProcessMouseEvent(GWM_NONE, &s_mouse, nullptr); // first away from the button, so that nothing is done
			TheWindowManager->winProcessMouseEvent(GWM_LEFT_UP, &s_mouse, nullptr);
			TheInGameUI->placeBuildAvailable(nullptr, nullptr);
			ThePlayerList->getLocalPlayer()->getMoney()->deposit(20000, FALSE);
			if (Object* obj = make(s_names[side][0], 160.0f, -140.0f))
			{
				s_barracks = obj->getID();
				if (ProductionUpdateInterface* production = obj->getProductionUpdateInterface())
					for (Int i = 0; i < 4; ++i)
						production->queueCreateUnit(TheThingFactory->findTemplate(AsciiString(s_names[side][1])), production->requestUniqueUnitID());
			}
			select(s_barracks);
		} },
	{ "units", 900, [](Int side)
		{
			for (Int i = 0; i < 9; ++i)
				if (Object* obj = make(s_names[side][1 + i / 3], -110.0f + 38.0f * (i % 3), -210.0f + 34.0f * (i / 3)))
				{
					s_units.push_back(obj->getID());
					DamageInfo damage;
					damage.in.m_damageType = DAMAGE_UNRESISTABLE;
					damage.in.m_deathType = DEATH_NORMAL;
					damage.in.m_sourceID = obj->getID();
					damage.in.m_amount = obj->getBodyModule()->getMaxHealth() * (0.12f * (i % 8));
					obj->attemptDamage(&damage);
				}
			GameMessage* msg = newInstance(GameMessage)(GameMessage::MSG_CREATE_TEAM1);
			for (ObjectID id : s_units)
				msg->appendObjectIDArgument(id);
			ThePlayerList->getLocalPlayer()->processCreateTeamGameMessage(1, msg);
			deleteInstance(msg);
			TheInGameUI->deselectAllDrawables();
			for (ObjectID id : s_units)
				TheInGameUI->selectDrawable(TheGameLogic->findObjectByID(id)->getDrawable());
			const Coord3D place = { s_base.x - 60.0f, s_base.y - 170.0f, 0.0f };
			TheTacticalView->lookAt(&place);
		} },
	{ "move", 220, [](Int) { moveHint(-20.0f, -120.0f); } },
	{ "tank", 900, [](Int) { select(s_units.empty() ? s_center : s_units.back()); } },
	{ "events", 700, [](Int)
		{
			const RadarEventType types[] = { RADAR_EVENT_UNDER_ATTACK, RADAR_EVENT_CONSTRUCTION, RADAR_EVENT_UPGRADE, RADAR_EVENT_INFORMATION };
			for (Int i = 0; i < ARRAY_SIZE(types); ++i)
			{
				const Coord3D pos = { s_base.x + 350.0f * (i % 2 ? 1 : -1), s_base.y + 350.0f * (i / 2 ? 1 : -1), 0.0f };
				TheRadar->createEvent(&pos, types[i]);
			}
		} },
	{ "message", 700, [](Int)
		{
			TheInGameUI->message(UnicodeString(L"TestA: The quick brown fox jumps over the lazy dog 0123456789"));
			TheInGameUI->message(UnicodeString(L"Gr\u00F6\u00DFe, \u00DCbung, \u00C4rger \u2013 die Basis wird angegriffen!"));
			ShowInGameChat(TRUE);
			SetInGameChatType(INGAME_CHAT_ALLIES);
		} },
	{ "powers", 1500, [](Int)
		{
			HideInGameChat(TRUE);
			ThePlayerList->getLocalPlayer()->setRankLevel(3);
			ThePlayerList->getLocalPlayer()->addSciencePurchasePoints(4);
			TheControlBar->showPurchaseScience();
		} },
	{ "powershover", 700, [](Int) { mouseTo("GeneralsExpPoints.wnd:ButtonRank1Number0"); } },
	{ "diplomacy", 1200, [](Int)
		{
			s_mouse = { 5, 5 };
			TheControlBar->hidePurchaseScience();
			ToggleDiplomacy(TRUE);
		} },
	{ "map", 1500, [](Int)
		{
			HideDiplomacy(TRUE);
			ThePartitionManager->revealMapForPlayer(ThePlayerList->getLocalPlayer()->getPlayerIndex());
		} },
	{ "power", 1500, [](Int side)
		{
			const char* const plants[] = { "AmericaPowerPlant", "ChinaPowerPlant", nullptr };
			if (plants[side])
				make(plants[side], -160.0f, -140.0f);
		} },
	{ "minimap", 1500, [](Int) // a click near the upper right corner of the minimap, the view has to go there
		{
			TheInGameUI->deselectAllDrawables();
			if (GameWindow* map = TheWindowManager->winGetWindowFromId(nullptr, NAMEKEY("ControlBar.wnd:LeftHUD")))
			{
				ICoord2D size;
				map->winGetScreenPosition(&s_mouse.x, &s_mouse.y);
				map->winGetSize(&size.x, &size.y);
				s_mouse.x += size.x * 8 / 10;
				s_mouse.y += size.y * 2 / 10;
				TheWindowManager->winProcessMouseEvent(GWM_LEFT_DOWN, &s_mouse, nullptr);
				TheWindowManager->winProcessMouseEvent(GWM_LEFT_UP, &s_mouse, nullptr);
			}
		} },
	{ "lowered", 900, [](Int) { TheControlBar->toggleControlBarStage(); } },
	{ "raised", 900, [](Int) { TheControlBar->toggleControlBarStage(); } },
	{ "quit", 1200, [](Int)
		{
			HideDiplomacy(TRUE);
			ToggleQuitMenu();
		} },
};
}

/// Writes down what is switched on at the page "Graphics".
static void logGraphics(const char* when)
{
	static const char* const checks[] = { "CheckAdvancedShadows", "CheckAdvancedLighting", "CheckEnablePostProcessing", "CheckShadowSize", "CheckCornerShade", "CheckReflections" };
	AsciiString line, text;
	line.format("GRAPHICS %s", when);
	const auto find = [](const char* name) -> GameWindow*
	{
		AsciiString full("DefinitiveMenu.wnd:");
		full.concat(name);
		return TheWindowManager->winGetWindowFromId(nullptr, TheNameKeyGenerator->nameToKey(full));
	};
	for (const char* name : checks)
	{
		GameWindow* window = find(name);
		text.format(" %s=%d", name + 5, window ? (Int)GadgetCheckBoxIsChecked(window) : -1);
		line.concat(text);
	}
	if (GameWindow* slider = find("SliderDrawDistance"))
	{
		text.format(" DrawDistance=%d", GadgetSliderGetPosition(slider));
		line.concat(text);
	}
	LanSelfTest_log(line.str());
}

/// Chooses a line in a list with the mouse, as a person does it.
static void choose(const char* name, Int line)
{
	GameWindow* combo = TheWindowManager->winGetWindowFromId(nullptr, TheNameKeyGenerator->nameToKey(AsciiString(name)));
	GameWindow* list = combo ? GadgetComboBoxGetListBox(combo) : nullptr;
	if (!list)
		return;
	ICoord2D size;
	list->winGetScreenPosition(&s_mouse.x, &s_mouse.y);
	list->winGetSize(&size.x, &size.y);
	s_mouse.x += size.x / 3;
	s_mouse.y += size.y * (2 * line + 1) / (2 * GadgetComboBoxGetLength(combo));
	TheWindowManager->winProcessMouseEvent(GWM_NONE, &s_mouse, nullptr);
	TheWindowManager->winProcessMouseEvent(GWM_LEFT_DOWN, &s_mouse, nullptr);
	TheWindowManager->winProcessMouseEvent(GWM_LEFT_UP, &s_mouse, nullptr);
}

/// Writes down who plays in the skirmish that is being set up.
static void logSlots()
{
	AsciiString line("SLOTS"), text;
	for (Int i = 1; i < 4; ++i)
	{
		text.format(" %d", TheSkirmishGameInfo ? (Int)TheSkirmishGameInfo->getSlot(i)->getState() : -1);
		line.concat(text);
	}
	LanSelfTest_log(line.str());
}

/// Writes down every change of the update. Returns true while it is being loaded.
static bool logUpdate()
{
	static const char* const names[] = { "none", "available", "loading", "ready", "offline", "damaged", "nospace" };
	static Int last = -1;
	Definitive::Platform::UpdateNews news;
	Int percent = 0;
	const Int state = (Int)Definitive::Platform::getUpdate(news, percent);
	if (state != last)
	{
		AsciiString line;
		line.format("UPDATE %s %d %s", names[state], percent, news.version.c_str());
		LanSelfTest_log(line.str());
		last = state;
	}
	return state == (Int)Definitive::Platform::UpdateState::Loading;
}

/// Goes through the menus. Returns false as soon as everything was shown.
bool ShowMenus_update(UnsignedInt milliseconds, const char* map)
{
	struct Menu { const char* name; UnsignedInt time; void (*begin)(); };
	const auto click = [](const char* window)
	{
		mouseTo(window);
		TheWindowManager->winProcessMouseEvent(GWM_NONE, &s_mouse, nullptr);
		TheWindowManager->winProcessMouseEvent(GWM_LEFT_DOWN, &s_mouse, nullptr);
		TheWindowManager->winProcessMouseEvent(GWM_LEFT_UP, &s_mouse, nullptr);
	};
	static const auto press = click;
	const auto away = []() { s_mouse = { 5, 5 }; };
	static const auto leave = away;
	static const Menu menus[] =
	{
		{ "main", 11000, []() {} },
		{ "mainhover", 600, []() { mouseTo("MainMenu.wnd:ButtonMultiplayer"); } },
		{ "skirmish", 3500, []() { leave(); TheShell->push("Menus/SkirmishGameOptionsMenu.wnd"); } },
		{ "skirmishcombo", 700, []() { press("SkirmishGameOptionsMenu.wnd:ComboBoxPlayerTemplate0"); leave(); } },
		{ "mapselect", 2500, []() { press("SkirmishGameOptionsMenu.wnd:ButtonSelectMap"); leave(); } },
		{ "", 2500, []() { press("SkirmishMapSelectMenu.wnd:ButtonBack"); leave(); } },
		{ "", 2500, []() { TheShell->pop(); } },
		{ "camera", 3500, []() { TheShell->push("Menus/DefinitiveMenu.wnd"); } },
		{ "graphics", 700, []() { press("DefinitiveMenu.wnd:ButtonTabGraphics"); leave(); } },
		{ "audio", 700, []() { press("DefinitiveMenu.wnd:ButtonTabAudio"); leave(); } },
		{ "interface", 700, []() { press("DefinitiveMenu.wnd:ButtonTabControls"); leave(); } },
		{ "gameplay", 700, []() { press("DefinitiveMenu.wnd:ButtonTabGameplay"); leave(); } },
		{ "", 2500, []() { TheShell->pop(); } },
		{ "replay", 3500, []() { TheShell->push("Menus/ReplayMenu.wnd"); } },
		{ "", 2500, []() { TheShell->pop(); } },
		{ "challenge", 4500, []() { TheShell->push("Menus/ChallengeMenu.wnd"); } },
		{ "", 2500, []() { TheShell->pop(); } },
		{ "options", 1500, []()
			{
				WindowLayout* layout = TheShell->getOptionsLayout(TRUE);
				layout->runInit();
				layout->hide(FALSE);
				layout->bringForward();
			} },
		{ "message", 1500, []() { TheShell->getOptionsLayout(FALSE)->hide(TRUE); MessageBoxYesNo(UnicodeString(L"Gr\u00F6\u00DFe"), UnicodeString(L"The quick brown fox jumps over the lazy dog. \u00DCbung, \u00C4rger?"), nullptr, nullptr); } },
		{ "", 1500, []() {} }, // time to write the last picture
	};
	static const auto wheel = []()
	{
		mouseTo("DefinitiveMenu.wnd:PanelTabGraphics");
		for (Int i = 0; i < 12; ++i)
			TheWindowManager->winProcessMouseEvent(GWM_WHEEL_DOWN, &s_mouse, nullptr);
	};
	static const Menu weak[] =
	{
		{ "", 11000, []() {} }, // until the main menu is there
		{ "", 3500, []() { TheShell->push("Menus/DefinitiveMenu.wnd"); } },
		{ "top", 900, []() { press("DefinitiveMenu.wnd:ButtonTabGraphics"); leave(); logGraphics("before"); } },
		{ "bottom", 900, []() { wheel(); } },
		{ "pressed", 900, []() { press("DefinitiveMenu.wnd:ButtonPerformancePreset"); leave(); logGraphics("pressed"); } },
		{ "", 3500, []() { press("DefinitiveMenu.wnd:ButtonAccept"); leave(); } },
	};
	static const Menu defaults[] =
	{
		{ "", 11000, []() {} }, // until the main menu is there
		{ "", 3500, []() { TheShell->push("Menus/DefinitiveMenu.wnd"); } },
		{ "stored", 900, []() { press("DefinitiveMenu.wnd:ButtonTabGraphics"); leave(); logGraphics("stored"); } },
		{ "defaults", 900, []() { press("DefinitiveMenu.wnd:ButtonDefaults"); leave(); logGraphics("defaults"); } },
		{ "", 3500, []() { press("DefinitiveMenu.wnd:ButtonAccept"); leave(); } },
	};
	static const Menu mouse[] = // the other button of the mouse gives orders
	{
		{ "", 11000, []() {} }, // until the main menu is there
		{ "", 1500, []()
			{
				WindowLayout* layout = TheShell->getOptionsLayout(TRUE);
				layout->runInit();
				layout->hide(FALSE);
				layout->bringForward();
			} },
		{ "mouse", 900, []() { press("OptionsMenu.wnd:CheckAlternateMouse"); leave(); } },
		{ "", 1500, []() { press("OptionsMenu.wnd:ButtonAccept"); leave(); } },
	};
	static const Menu grades[] = // the two grades of Maverick, lines 5 and 6 of the list
	{
		{ "", 11000, []() {} }, // until the main menu is there
		{ "", 3500, []() { TheShell->push("Menus/SkirmishGameOptionsMenu.wnd"); } },
		{ "list", 700, []() { press("SkirmishGameOptionsMenu.wnd:ComboBoxPlayer1"); } },
		{ "", 700, []() { choose("SkirmishGameOptionsMenu.wnd:ComboBoxPlayer1", 5); } },
		{ "", 700, []() { press("SkirmishGameOptionsMenu.wnd:ComboBoxPlayer2"); } },
		{ "", 700, []() { choose("SkirmishGameOptionsMenu.wnd:ComboBoxPlayer2", 6); } },
		{ "", 700, []() { press("SkirmishGameOptionsMenu.wnd:ComboBoxPlayer3"); } },
		{ "chosen", 700, []() { choose("SkirmishGameOptionsMenu.wnd:ComboBoxPlayer3", 4); logSlots(); } },
		{ "fair", 700, []() { press("SkirmishGameOptionsMenu.wnd:ComboBoxPlayer1"); logSlots(); } },
		{ "", 700, []() { choose("SkirmishGameOptionsMenu.wnd:ComboBoxPlayer1", 5); } },
		{ "last", 700, []() { press("SkirmishGameOptionsMenu.wnd:ComboBoxPlayer7"); } },
		{ "", 3500, []() { TheShell->pop(); } },
		{ "", 2500, []() { press("MainMenu.wnd:ButtonSinglePlayer"); leave(); } },
		{ "challenge", 3500, []() { press("MainMenu.wnd:ButtonChallenge"); leave(); } },
		{ "", 700, []() { leave(); } },
	};
	static const Menu share[] = // a minute of a real skirmish, then the button for its log, see MatchLog.h
	{
		{ "", 11000, []() {} }, // until the main menu is there
		{ "", 3500, []() { TheShell->push("Menus/SkirmishGameOptionsMenu.wnd"); } },
		{ "match", 80000, []() { press("SkirmishGameOptionsMenu.wnd:ButtonStart"); leave(); } },
		{ "score", 9000, []() { TheGameLogic->exitGame(); } },
		{ "share", 2500, []() { press("ScoreScreen.wnd:ButtonBuddy"); leave(); } },
		{ "send", 4000, []() { press("MessageBox.wnd:ButtonOk"); leave(); } },
		{ "shared", 1500, []() { press("MessageBox.wnd:ButtonOk"); leave(); } },
		{ "main", 5000, []() { press("ScoreScreen.wnd:ButtonOk"); leave(); } },
	};
	static const Menu update[] =
	{
		{ "notice", 12000, []() {} },
		{ "ask", 900, []() { press("MainMenu.wnd:ButtonUpdate"); leave(); } },
		{ "loading", 900, []() { press("MessageBox.wnd:ButtonOk"); leave(); } },
		{ "result", 1500, []() {} }, // the game closes itself when everything is right
		{ "", 1500, []() {} },
	};
	static const Menu updatestop[] =
	{
		{ "", 12000, []() {} },
		{ "", 900, []() { press("MainMenu.wnd:ButtonUpdate"); leave(); } },
		{ "", 1500, []() { press("MessageBox.wnd:ButtonOk"); leave(); } },
		{ "stopped", 1500, []() { press("MessageBox.wnd:ButtonCancel"); leave(); } },
		{ "", 900, []() { press("MainMenu.wnd:ButtonUpdate"); leave(); } },
		{ "again", 900, []() { press("MessageBox.wnd:ButtonOk"); leave(); } },
		{ "", 1500, []() {} },
	};
	const Menu* list = menus;
	size_t count = ARRAY_SIZE(menus);
	if (strcmp(map, "weak") == 0)
	{
		list = weak;
		count = ARRAY_SIZE(weak);
	}
	else if (strcmp(map, "mouse") == 0)
	{
		list = mouse;
		count = ARRAY_SIZE(mouse);
	}
	else if (strcmp(map, "grades") == 0)
	{
		list = grades;
		count = ARRAY_SIZE(grades);
	}
	else if (strcmp(map, "share") == 0)
	{
		list = share;
		count = ARRAY_SIZE(share);
	}
	else if (strcmp(map, "update") == 0)
	{
		list = update;
		count = ARRAY_SIZE(update);
	}
	else if (strcmp(map, "updatestop") == 0)
	{
		list = updatestop;
		count = ARRAY_SIZE(updatestop);
	}
	else if (strcmp(map, "defaults") == 0)
	{
		list = defaults;
		count = ARRAY_SIZE(defaults);
	}
	static size_t menu = 0;
	static UnsignedInt begin = 0;
	static bool isBegun = false, isShot = false;

	TheWindowManager->winProcessMouseEvent(GWM_NONE, &s_mouse, nullptr);
	if (menu >= count)
		return false;
	if (list == update || list == updatestop)
	{
		const bool isLoading = logUpdate();
		if (isLoading && menu + 2 >= count) // the last but one picture waits for the end of the download
			begin = milliseconds;
	}
	if (!isBegun)
	{
		list[menu].begin();
		isBegun = true;
		begin = milliseconds;
	}
	else if (!isShot && milliseconds - begin >= list[menu].time)
	{
		if (list[menu].name[0] != 0)
		{
			TheDisplay->takeScreenShot(SCREENSHOT_PNG, 100);
			char text[128];
			snprintf(text, ARRAY_SIZE(text), "SHOT %u %s", (UnsignedInt)menu, list[menu].name);
			LanSelfTest_log(text);
		}
		isShot = true;
		begin = milliseconds;
	}
	else if (isShot && milliseconds - begin >= 250)
	{
		isBegun = isShot = false;
		++menu;
	}
	return true;
}

/// Returns false as soon as everything was shown.
bool ShowInterface_update(UnsignedInt frame, Int side)
{
	static size_t scene = 0;
	static UnsignedInt begin = 0;
	static bool isBegun = false, isShot = false;
	const UnsignedInt now = timeGetTime();

	if (frame < 45)
		return true;
	if (begin == 0)
	{
		begin = now;
		for (Object* obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
			if (obj->getControllingPlayer() == ThePlayerList->getLocalPlayer())
			{
				if (obj->isKindOf(KINDOF_COMMANDCENTER))
					s_center = obj->getID();
				else if (obj->isKindOf(KINDOF_DOZER))
					s_worker = obj->getID();
			}
		if (Object* obj = TheGameLogic->findObjectByID(s_center))
			s_base = *obj->getPosition();
		TheTacticalView->lookAt(&s_base);
	}
	TheWindowManager->winProcessMouseEvent(GWM_NONE, &s_mouse, nullptr);
	if (scene >= ARRAY_SIZE(s_scenes))
		return now - begin < 1500; // time to write the last picture
	if (!isBegun)
	{
		s_scenes[scene].begin(std::max(0, std::min(side, 2)));
		isBegun = true;
		begin = now;
	}
	else if (!isShot && now - begin >= s_scenes[scene].time)
	{
		TheDisplay->takeScreenShot(SCREENSHOT_PNG, 100);
		char text[128];
		snprintf(text, ARRAY_SIZE(text), "SHOT %u %s", (UnsignedInt)scene, s_scenes[scene].name);
		LanSelfTest_log(text);
		isShot = true;
		begin = now;
	}
	else if (isShot && now - begin >= 250) // the picture is taken when the next one is drawn
	{
		isBegun = isShot = false;
		++scene;
	}
	return true;
}
