/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2025 Electronic Arts Inc.
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

// FILE: DefinitiveMenu.cpp /////////////////////////////////////////////////////////////////////////
// GeneralsX @feature fbraz3 14/10/2026 Definitive configuration options menu
// GeneralsX @refactor Mr. Meeseeks 12/06/2026 Organize options into tabs with vertical scroll and Audio Driver selector
// GeneralsX @feature Captain97r 12/12/2026 Add a Gameplay tab for the simulation rate of new single-player games.
///////////////////////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"

#include "AudioDriver/AudioDriver.h"
#include "GraphicsDriver/GraphicsDriver.h"
#include "GraphicsDriver/SceneShared.h"
#include "Common/GlobalData.h"
#include "Common/NameKeyGenerator.h"
#include "Common/OptionPreferences.h"
#include "GameClient/GameClient.h"
#include "GameClient/GUICallbacks.h"
#include "GameClient/GameWindow.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/Gadget.h"
#include "GameClient/GadgetComboBox.h"
#include "GameClient/GadgetSlider.h"
#include "GameClient/GadgetCheckBox.h"
#include "GameClient/GadgetStaticText.h"
#include "GameClient/GadgetPushButton.h"
#include "GameClient/GameText.h"
#include "GameClient/KeyDefs.h"
#include "GameClient/MessageBox.h"
#include "GameClient/Shell.h"
#include "GameClient/View.h"
#include "GameClient/WindowLayout.h"
#include "GameLogic/GameLogic.h"

#include <vector>

namespace
{

enum TabIndex
{
	TAB_CAMERA = 0,
	TAB_GRAPHICS,
	TAB_AUDIO,
	TAB_CONTROLS,
	TAB_GAMEPLAY,
	TAB_COUNT
};

struct TabChildEntry
{
	GameWindow *window = nullptr;
	Int baseX = 0;
	Int baseY = 0;
	Int height = 0;
	Bool logicalVisible = TRUE;
};

constexpr Int TAB_VIEWPORT_PADDING_TOP = 6;
constexpr Int TAB_VIEWPORT_PADDING_BOTTOM = 12;
constexpr Int TAB_SCROLL_STEP = 28;

} // namespace

static NameKeyType parentDefinitiveMenuID = NAMEKEY_INVALID;
static GameWindow *parentDefinitiveMenu = nullptr;

static NameKeyType tabButtonIDs[TAB_COUNT] = {};
static GameWindow *tabButtons[TAB_COUNT] = {};
static GameWindow *tabPanels[TAB_COUNT] = {};
static std::vector<TabChildEntry> tabChildren[TAB_COUNT];
static Int tabScrollOffsets[TAB_COUNT] = {};
static TabIndex currentTab = TAB_CAMERA;
static Int currentMaxScroll = 0;

static NameKeyType sliderTabScrollID = NAMEKEY_INVALID;
static GameWindow *sliderTabScroll = nullptr;

static NameKeyType sliderDrawDistanceID = NAMEKEY_INVALID;
static NameKeyType sliderMaxCameraHeightID = NAMEKEY_INVALID;
static NameKeyType checkAdvancedShadowsID = NAMEKEY_INVALID;
static NameKeyType checkAdvancedLightingID = NAMEKEY_INVALID;
static NameKeyType checkEnablePostProcessingID = NAMEKEY_INVALID;
static NameKeyType checkShowFPSID = NAMEKEY_INVALID;
static NameKeyType buttonPerformancePresetID = NAMEKEY_INVALID;
// GeneralsX @feature fbraz3 20/11/2026 macOS Command+Left-Click-Drag map panning toggle
static NameKeyType checkCommandDragScrollID = NAMEKEY_INVALID;
// GeneralsX @feature ClaudeCode 22/11/2026 Ultrawide Hor+ camera and centred 16:9 UI options
static NameKeyType checkUltrawideHorPlusID = NAMEKEY_INVALID;
static NameKeyType sliderUltrawideMaxFOVID = NAMEKEY_INVALID;
static NameKeyType checkUltrawideUIID = NAMEKEY_INVALID;
static NameKeyType comboGraphicsDriverID = NAMEKEY_INVALID;
static NameKeyType comboAudioDriverID = NAMEKEY_INVALID;

static NameKeyType buttonDefaultsID = NAMEKEY_INVALID;
static NameKeyType buttonAcceptID = NAMEKEY_INVALID;
static NameKeyType buttonCloseID = NAMEKEY_INVALID;

static GameWindow *sliderDrawDistance = nullptr;
static GameWindow *sliderMaxCameraHeight = nullptr;
static GameWindow *checkAdvancedShadows = nullptr;
static GameWindow *checkAdvancedLighting = nullptr;
static GameWindow *checkEnablePostProcessing = nullptr;
static GameWindow *checkShowFPS = nullptr;
static GameWindow *buttonPerformancePreset = nullptr;
static GameWindow *checkCommandDragScroll = nullptr;
static GameWindow *checkUltrawideHorPlus = nullptr;
static GameWindow *sliderUltrawideMaxFOV = nullptr;
static GameWindow *checkUltrawideUI = nullptr;
static GameWindow *checkLookForUpdates = nullptr;
static GameWindow *comboGraphicsDriver = nullptr;
static GameWindow *labelGraphicsDriverActive = nullptr;
static GameWindow *comboAudioDriver = nullptr;
static GameWindow *labelAudioDriverActive = nullptr;
static GameWindow *labelControlsEmpty = nullptr;
static GameWindow *comboSimulationRate = nullptr;

static GameWindow *buttonDefaults = nullptr;
static GameWindow *buttonAccept = nullptr;
static GameWindow *buttonClose = nullptr;

static OptionPreferences *pref = nullptr;

// Definitive Edition: steps of the picture, see W3DRealLight.cpp. They are read from Options.ini there.
struct PictureOption
{
	const char *window, *text, *key, *off;
	Bool standard, fast;	// fast = value for weak computers
	GameWindow *check;
};
static PictureOption pictureOptions[] = {
	{ "DefinitiveMenu.wnd:CheckShadowSize", "GUI:ShadowSize", "SunShadows", "1", TRUE, FALSE, nullptr },
	{ "DefinitiveMenu.wnd:CheckCornerShade", "GUI:CornerShade", "CornerShade", "no", TRUE, FALSE, nullptr },
	{ "DefinitiveMenu.wnd:CheckReflections", "GUI:Reflections", "Reflections", "no", TRUE, FALSE, nullptr },
	{ "DefinitiveMenu.wnd:CheckExtraWeather", "GUI:ExtraWeather", "ExtraWeather", "no", FALSE, FALSE, nullptr },
};

// Definitive Edition: levels of the landscape, 0 = as in the original, see W3DLandscape.cpp, W3DPlants.cpp, W3DWeather.cpp and W3DGrass.cpp
struct PictureLevel
{
	const char *window, *label, *text, *key;
	Int standard, fast;	// fast = value for weak computers
	GameWindow *combo;
};
static PictureLevel pictureLevels[] = {
	{ "DefinitiveMenu.wnd:ComboGround", "DefinitiveMenu.wnd:LabelGround", "GUI:GroundDetail", "Ground", 3, 1, nullptr },
	{ "DefinitiveMenu.wnd:ComboTrees", "DefinitiveMenu.wnd:LabelTrees", "GUI:TreesDetail", "Trees", 3, 1, nullptr },
	{ "DefinitiveMenu.wnd:ComboWeather", "DefinitiveMenu.wnd:LabelWeather", "GUI:WeatherDetail", "Weather", 3, 1, nullptr },
	{ "DefinitiveMenu.wnd:ComboGrass", "DefinitiveMenu.wnd:LabelGrass", "GUI:GrassDetail", "Grass", 3, 0, nullptr },
};
static const char *pictureLevelNames[] = { "GUI:LevelOff", "GUI:LevelLow", "GUI:LevelMedium", "GUI:LevelHigh" };

//-------------------------------------------------------------------------------------------------
static void setStaticTextSafe(const char *nameKeyStr, const char *labelKey)
{
	GameWindow *w = TheWindowManager->winGetWindowFromId(nullptr, TheNameKeyGenerator->nameToKey(nameKeyStr));
	if (w)
	{
		UnicodeString ustr = TheGameText->fetch(labelKey);
		GadgetStaticTextSetText(w, ustr);
	}
}

//-------------------------------------------------------------------------------------------------
static void setButtonTextSafe(const char *nameKeyStr, const char *labelKey)
{
	GameWindow *w = TheWindowManager->winGetWindowFromId(nullptr, TheNameKeyGenerator->nameToKey(nameKeyStr));
	if (w)
	{
		UnicodeString ustr = TheGameText->fetch(labelKey);
		GadgetButtonSetText(w, ustr);
	}
}

//-------------------------------------------------------------------------------------------------
static void setCheckBoxTextSafe(const char *nameKeyStr, const char *labelKey)
{
	GameWindow *w = TheWindowManager->winGetWindowFromId(nullptr, TheNameKeyGenerator->nameToKey(nameKeyStr));
	if (w)
	{
		UnicodeString ustr = TheGameText->fetch(labelKey);
		GadgetCheckBoxSetText(w, ustr);
	}
}

//-------------------------------------------------------------------------------------------------
// GeneralsX @feature ClaudeCode 22/11/2026 Show the selected fov limit in degrees next to its label.
static void updateUltrawideMaxFOVLabel()
{
	if (!sliderUltrawideMaxFOV)
		return;

	GameWindow *label = TheWindowManager->winGetWindowFromId(nullptr, TheNameKeyGenerator->nameToKey("DefinitiveMenu.wnd:LabelUltrawideMaxFOV"));
	if (!label)
		return;

	UnicodeString text;
	text.format(L"%ls: %d", TheGameText->fetch("GUI:UltrawideMaxFOV").str(), GadgetSliderGetPosition(sliderUltrawideMaxFOV));
	GadgetStaticTextSetText(label, text);
}

//-------------------------------------------------------------------------------------------------
// Definitive Edition: the labels of the camera sliders show their value, too
static void updateCameraLabels()
{
	const auto show = [](const char *name, const char *labelKey, GameWindow *slider, const WideChar *format)
	{
		GameWindow *label = TheWindowManager->winGetWindowFromId(nullptr, TheNameKeyGenerator->nameToKey(name));
		if (!label || !slider)
			return;
		UnicodeString text;
		text.format(format, TheGameText->fetch(labelKey).str(), GadgetSliderGetPosition(slider));
		GadgetStaticTextSetText(label, text);
	};
	show("DefinitiveMenu.wnd:LabelDrawDistance", "GUI:DrawDistance", sliderDrawDistance, L"%ls: %d %%");
	show("DefinitiveMenu.wnd:LabelMaxCameraHeight", "GUI:MaxCameraHeight", sliderMaxCameraHeight, L"%ls: %d");
}

//-------------------------------------------------------------------------------------------------
static void updateGraphicsDriverActiveLabel()
{
	if (!labelGraphicsDriverActive)
		return;

	UnicodeString activePrefix = TheGameText->fetch("GUI:GraphicsDriverActive");
	UnicodeString activeName;
	activeName.translate(AsciiString(Definitive::Graphics::getGraphicsDriverDisplayName(Definitive::Graphics::getActiveGraphicsDriverName())));

	UnicodeString text;
	text.format(L"%ls: %ls", activePrefix.str(), activeName.str());
	GadgetStaticTextSetText(labelGraphicsDriverActive, text);
}

//-------------------------------------------------------------------------------------------------
static void updateAudioDriverActiveLabel()
{
	if (!labelAudioDriverActive)
		return;

	UnicodeString activePrefix = TheGameText->fetch("GUI:AudioDriverActive");
	UnicodeString activeName;
	activeName.translate(AsciiString(Definitive::Audio::getAudioDriverDisplayName(Definitive::Audio::getActiveAudioDriverName())));

	UnicodeString text;
	text.format(L"%ls: %ls", activePrefix.str(), activeName.str());
	GadgetStaticTextSetText(labelAudioDriverActive, text);
}

//-------------------------------------------------------------------------------------------------
static void captureTabChildren()
{
	for (Int t = 0; t < TAB_COUNT; ++t)
	{
		tabChildren[t].clear();
		if (!tabPanels[t])
			continue;

		for (GameWindow *child = tabPanels[t]->winGetChild(); child != nullptr; child = child->winGetNext())
		{
			TabChildEntry entry;
			entry.window = child;
			child->winGetPosition(&entry.baseX, &entry.baseY);
			Int w = 0;
			child->winGetSize(&w, &entry.height);
			entry.logicalVisible = !child->winIsHidden();
			tabChildren[t].push_back(entry);
		}
	}
}

//-------------------------------------------------------------------------------------------------
static void applyTabScroll(TabIndex tab, Int scrollOffset)
{
	if (tab < 0 || tab >= TAB_COUNT || !tabPanels[tab])
		return;

	Int panelW = 0;
	Int panelH = 0;
	tabPanels[tab]->winGetSize(&panelW, &panelH);

	for (size_t i = 0; i < tabChildren[tab].size(); ++i)
	{
		const TabChildEntry &entry = tabChildren[tab][i];
		if (!entry.window)
			continue;

		if (!entry.logicalVisible)
		{
			entry.window->winHide(TRUE);
			continue;
		}

		const Int newY = entry.baseY - scrollOffset;
		entry.window->winSetPosition(entry.baseX, newY);

		const Bool clipped = (newY < TAB_VIEWPORT_PADDING_TOP) || (newY + entry.height > panelH - TAB_VIEWPORT_PADDING_TOP);
		entry.window->winHide(clipped);
	}
}

//-------------------------------------------------------------------------------------------------
static void refreshActiveTabScroll()
{
	if (currentTab < 0 || currentTab >= TAB_COUNT || !tabPanels[currentTab])
		return;

	Int panelW = 0;
	Int panelH = 0;
	tabPanels[currentTab]->winGetSize(&panelW, &panelH);

	Int maxBottom = 0;
	for (size_t i = 0; i < tabChildren[currentTab].size(); ++i)
	{
		const TabChildEntry &entry = tabChildren[currentTab][i];
		if (!entry.logicalVisible)
			continue;

		const Int bottom = entry.baseY + entry.height;
		if (bottom > maxBottom)
			maxBottom = bottom;
	}

	const Int viewportBottom = panelH - TAB_VIEWPORT_PADDING_BOTTOM;
	currentMaxScroll = (maxBottom > viewportBottom) ? (maxBottom - viewportBottom) : 0;

	if (tabScrollOffsets[currentTab] < 0)
		tabScrollOffsets[currentTab] = 0;
	else if (tabScrollOffsets[currentTab] > currentMaxScroll)
		tabScrollOffsets[currentTab] = currentMaxScroll;

	if (sliderTabScroll)
	{
		if (currentMaxScroll <= 0)
		{
			sliderTabScroll->winHide(TRUE);
		}
		else
		{
			sliderTabScroll->winHide(FALSE);
			GadgetSliderSetMinMax(sliderTabScroll, 0, currentMaxScroll);
			GadgetSliderSetPosition(sliderTabScroll, currentMaxScroll - tabScrollOffsets[currentTab]);
		}
	}

	applyTabScroll(currentTab, tabScrollOffsets[currentTab]);
}

//-------------------------------------------------------------------------------------------------
static void selectTab(TabIndex tab)
{
	if (tab < 0 || tab >= TAB_COUNT)
		return;

	currentTab = tab;

	const Color activeTextColor = GameMakeColor(255, 220, 64, 255);
	const Color inactiveTextColor = GameMakeColor(255, 255, 255, 255);
	const Color borderColor = GameMakeColor(0, 0, 0, 255);

	for (Int i = 0; i < TAB_COUNT; ++i)
	{
		const Bool isActive = (i == tab);
		if (tabPanels[i])
			tabPanels[i]->winHide(!isActive);

		if (tabButtons[i])
		{
			GadgetCheckLikeButtonSetVisualCheck(tabButtons[i], isActive);
			tabButtons[i]->winSetEnabledTextColors(isActive ? activeTextColor : inactiveTextColor, borderColor);
		}
	}

	refreshActiveTabScroll();
}

//-------------------------------------------------------------------------------------------------
static void populateGraphicsDriverCombo()
{
	if (!comboGraphicsDriver)
		return;

	GadgetComboBoxReset(comboGraphicsDriver);

	const std::vector<const char *> drivers = Definitive::Graphics::getAvailableGraphicsDrivers();
	const AsciiString rawSavedDriver = pref ? pref->getGraphicsDriver() : AsciiString("auto");
	const AsciiString savedDriver = (stricmp(rawSavedDriver.str(), "none") == 0)
		? AsciiString("null")
		: rawSavedDriver;
	const Color itemColor = GameMakeColor(255, 255, 255, 255);

	Int selectedIndex = 0;
	for (size_t i = 0; i < drivers.size(); ++i)
	{
		const char *driverId = drivers[i];
		UnicodeString displayLabel;
		displayLabel.translate(AsciiString(Definitive::Graphics::getGraphicsDriverDisplayName(driverId)));

		const Int entryIdx = GadgetComboBoxAddEntry(comboGraphicsDriver, displayLabel, itemColor);
		if (entryIdx >= 0)
		{
			GadgetComboBoxSetItemData(comboGraphicsDriver, entryIdx, const_cast<char *>(driverId));
			if (stricmp(savedDriver.str(), driverId) == 0)
				selectedIndex = entryIdx;
		}
	}

	GadgetComboBoxSetSelectedPos(comboGraphicsDriver, selectedIndex);
}

//-------------------------------------------------------------------------------------------------
static void populateAudioDriverCombo()
{
	if (!comboAudioDriver)
		return;

	GadgetComboBoxReset(comboAudioDriver);

	const std::vector<const char *> drivers = Definitive::Audio::getAvailableAudioDrivers();
	const AsciiString rawSavedDriver = pref ? pref->getAudioDriver() : AsciiString("auto");
	const AsciiString savedDriver = (stricmp(rawSavedDriver.str(), "none") == 0)
		? AsciiString("null")
		: rawSavedDriver;
	const Color itemColor = GameMakeColor(255, 255, 255, 255);

	Int selectedIndex = 0;
	for (size_t i = 0; i < drivers.size(); ++i)
	{
		const char *driverId = drivers[i];
		UnicodeString displayLabel;
		displayLabel.translate(AsciiString(Definitive::Audio::getAudioDriverDisplayName(driverId)));

		const Int entryIdx = GadgetComboBoxAddEntry(comboAudioDriver, displayLabel, itemColor);
		if (entryIdx >= 0)
		{
			GadgetComboBoxSetItemData(comboAudioDriver, entryIdx, const_cast<char *>(driverId));
			if (stricmp(savedDriver.str(), driverId) == 0)
				selectedIndex = entryIdx;
		}
	}

	GadgetComboBoxSetSelectedPos(comboAudioDriver, selectedIndex);
}

//-------------------------------------------------------------------------------------------------
// GeneralsX @bugfix Captain97r 20/12/2026 A new game reads its simulation rate from the saved preferences.
static Bool saveOptions()
{
	if (!pref)
		return false;

	if (sliderDrawDistance)
	{
		Int val = GadgetSliderGetPosition(sliderDrawDistance);
		if (val >= 100 && val <= 200)
		{
			TheWritableGlobalData->m_terrainDrawDistanceScale = val / 100.0f;
			pref->setTerrainDrawDistanceScale(val / 100.0f);
		}
	}

	if (sliderMaxCameraHeight)
	{
		Int val = GadgetSliderGetPosition(sliderMaxCameraHeight);
		if (val >= 100 && val <= 1000)
		{
			TheWritableGlobalData->m_maxCameraHeight = (Real)val;
			pref->setMaxCameraHeight((Real)val);
		}
	}

	if (checkAdvancedShadows)
	{
		Bool val = GadgetCheckBoxIsChecked(checkAdvancedShadows);
		TheWritableGlobalData->m_advancedShadows = val;
		pref->setAdvancedShadows(val);
	}

	if (checkAdvancedLighting)
	{
		Bool val = GadgetCheckBoxIsChecked(checkAdvancedLighting);
		TheWritableGlobalData->m_advancedLighting = val;
		pref->setAdvancedLighting(val);
	}

	if (checkEnablePostProcessing)
	{
		Bool val = GadgetCheckBoxIsChecked(checkEnablePostProcessing);
		TheWritableGlobalData->m_enablePostProcessing = val;
		pref->setEnablePostProcessing(val);
	}

	if (checkShowFPS)
	{
		Bool val = GadgetCheckBoxIsChecked(checkShowFPS);
		TheWritableGlobalData->m_showFPS = val;
		pref->setShowFPS(val);
	}

#ifdef __APPLE__
	if (checkCommandDragScroll)
	{
		Bool val = GadgetCheckBoxIsChecked(checkCommandDragScroll);
		TheWritableGlobalData->m_useCommandDragScroll = val;
		pref->setCommandDragScrollEnabled(val);
	}
#endif

	// GeneralsX @feature ClaudeCode 22/11/2026 Hor+ and its fov limit apply right away: rebuild the view plane
	// and the camera height limits, the same refresh the options menu does after a resolution change.
	Bool horPlusChanged = FALSE;

	if (checkUltrawideHorPlus)
	{
		Bool val = GadgetCheckBoxIsChecked(checkUltrawideHorPlus);
		horPlusChanged = horPlusChanged || (val != TheGlobalData->m_ultrawideHorPlus);
		TheWritableGlobalData->m_ultrawideHorPlus = val;
		pref->setUltrawideHorPlusEnabled(val);
	}

	if (sliderUltrawideMaxFOV)
	{
		Int val = GadgetSliderGetPosition(sliderUltrawideMaxFOV);
		if (val >= 50 && val <= 170)
		{
			horPlusChanged = horPlusChanged || ((Real)val != TheGlobalData->m_ultrawideMaxHorizontalFOV);
			TheWritableGlobalData->m_ultrawideMaxHorizontalFOV = (Real)val;
			pref->setUltrawideMaxHorizontalFOV((Real)val);
		}
	}

	if (horPlusChanged && TheTacticalView)
	{
		TheTacticalView->setWidth(TheTacticalView->getWidth());
		TheTacticalView->setCameraHeightAboveGroundLimitsToDefault();
		TheTacticalView->setZoomToMax();
	}

	// The UI layout rect is only read when window layouts are created, so this one is stored for the next
	// start; TheGlobalData keeps the value the running layouts were built with.
	if (checkUltrawideUI)
		pref->setUltrawideUIEnabled(GadgetCheckBoxIsChecked(checkUltrawideUI));
	if (checkLookForUpdates)
		pref->setLookForUpdates(GadgetCheckBoxIsChecked(checkLookForUpdates));

	if (comboGraphicsDriver)
	{
		Int selectedIndex = -1;
		GadgetComboBoxGetSelectedPos(comboGraphicsDriver, &selectedIndex);
		if (selectedIndex >= 0)
		{
			const char *driverId = static_cast<const char *>(GadgetComboBoxGetItemData(comboGraphicsDriver, selectedIndex));
			if (driverId && driverId[0] != '\0')
				pref->setGraphicsDriver(AsciiString(driverId));
		}
	}

	if (comboAudioDriver)
	{
		Int selectedIndex = -1;
		GadgetComboBoxGetSelectedPos(comboAudioDriver, &selectedIndex);
		if (selectedIndex >= 0)
		{
			const char *driverId = static_cast<const char *>(GadgetComboBoxGetItemData(comboAudioDriver, selectedIndex));
			if (driverId && driverId[0] != '\0')
				pref->setAudioDriver(AsciiString(driverId));
		}
	}

	// GeneralsX @feature Captain97r 12/12/2026 Never copy the active match or replay rate into the user's preference.
	if (comboSimulationRate && comboSimulationRate->winGetEnabled())
	{
		Int selectedIndex = -1;
		GadgetComboBoxGetSelectedPos(comboSimulationRate, &selectedIndex);
		if (selectedIndex == 0 || selectedIndex == 1)
			pref->setNativeSimulationRate(selectedIndex == 1 ? 60 : 30);
	}

	for (PictureOption &option : pictureOptions)
		if (option.check)
			(*pref)[option.key] = GadgetCheckBoxIsChecked(option.check) ? (strcmp(option.off, "no") == 0 ? "yes" : "2") : option.off;

	for (PictureLevel &level : pictureLevels)
	{
		Int selectedIndex = -1;
		if (level.combo)
			GadgetComboBoxGetSelectedPos(level.combo, &selectedIndex);
		if (selectedIndex >= 0 && selectedIndex < ARRAY_SIZE(pictureLevelNames))
		{
			AsciiString value;
			value.format("%d", selectedIndex);
			(*pref)[level.key] = value;
		}
	}

	const Bool written = pref->write();
	Definitive::Graphics::pictureOptionsChanged();
	return written;
}

//-------------------------------------------------------------------------------------------------
static void setDefaults()
{
	if (sliderDrawDistance)
		GadgetSliderSetPosition(sliderDrawDistance, 105);

	if (sliderMaxCameraHeight)
		GadgetSliderSetPosition(sliderMaxCameraHeight, 500);

	if (checkAdvancedShadows)
		GadgetCheckBoxSetChecked(checkAdvancedShadows, TRUE);

	if (checkAdvancedLighting)
		GadgetCheckBoxSetChecked(checkAdvancedLighting, TRUE);

	if (checkEnablePostProcessing)
		GadgetCheckBoxSetChecked(checkEnablePostProcessing, TRUE);

	for (PictureOption &option : pictureOptions)
		if (option.check)
			GadgetCheckBoxSetChecked(option.check, option.standard);

	for (PictureLevel &level : pictureLevels)
		if (level.combo)
			GadgetComboBoxSetSelectedPos(level.combo, level.standard);

	if (checkShowFPS)
		GadgetCheckBoxSetChecked(checkShowFPS, FALSE);

#ifdef __APPLE__
	if (checkCommandDragScroll)
		GadgetCheckBoxSetChecked(checkCommandDragScroll, TRUE);
#endif

	if (checkUltrawideHorPlus)
		GadgetCheckBoxSetChecked(checkUltrawideHorPlus, FALSE);

	if (sliderUltrawideMaxFOV)
		GadgetSliderSetPosition(sliderUltrawideMaxFOV, 70);
	updateUltrawideMaxFOVLabel();
	updateCameraLabels();

	if (checkUltrawideUI)
		GadgetCheckBoxSetChecked(checkUltrawideUI, TRUE);
	if (checkLookForUpdates)
		GadgetCheckBoxSetChecked(checkLookForUpdates, TRUE);

	if (comboGraphicsDriver)
		GadgetComboBoxSetSelectedPos(comboGraphicsDriver, 0);

	if (comboAudioDriver)
		GadgetComboBoxSetSelectedPos(comboAudioDriver, 0);

	if (comboSimulationRate && comboSimulationRate->winGetEnabled())
		GadgetComboBoxSetSelectedPos(comboSimulationRate, DefaultSimulationRate == 60 ? 1 : 0);
}

// GeneralsX @feature Mr. Meeseeks 24/12/2026 Low-end hardware preset disables heavy GPU passes in one click.
static void applyPerformancePreset()
{
	if (checkAdvancedShadows)
		GadgetCheckBoxSetChecked(checkAdvancedShadows, FALSE);

	if (checkAdvancedLighting)
		GadgetCheckBoxSetChecked(checkAdvancedLighting, FALSE);

	if (checkEnablePostProcessing)
		GadgetCheckBoxSetChecked(checkEnablePostProcessing, FALSE);

	for (PictureOption &option : pictureOptions)
		if (option.check)
			GadgetCheckBoxSetChecked(option.check, option.fast);

	for (PictureLevel &level : pictureLevels)
		if (level.combo)
			GadgetComboBoxSetSelectedPos(level.combo, level.fast);

	if (sliderDrawDistance)
		GadgetSliderSetPosition(sliderDrawDistance, 100);
	updateCameraLabels();
}

//-------------------------------------------------------------------------------------------------
void DefinitiveMenuInit(WindowLayout *layout, void *userData)
{
	parentDefinitiveMenuID = TheNameKeyGenerator->nameToKey("DefinitiveMenu.wnd:DefinitiveMenuParent");
	parentDefinitiveMenu = TheWindowManager->winGetWindowFromId(nullptr, parentDefinitiveMenuID);

	tabButtonIDs[TAB_CAMERA] = TheNameKeyGenerator->nameToKey("DefinitiveMenu.wnd:ButtonTabCamera");
	tabButtonIDs[TAB_GRAPHICS] = TheNameKeyGenerator->nameToKey("DefinitiveMenu.wnd:ButtonTabGraphics");
	tabButtonIDs[TAB_AUDIO] = TheNameKeyGenerator->nameToKey("DefinitiveMenu.wnd:ButtonTabAudio");
	tabButtonIDs[TAB_CONTROLS] = TheNameKeyGenerator->nameToKey("DefinitiveMenu.wnd:ButtonTabControls");
	tabButtonIDs[TAB_GAMEPLAY] = TheNameKeyGenerator->nameToKey("DefinitiveMenu.wnd:ButtonTabGameplay");

	tabButtons[TAB_CAMERA] = TheWindowManager->winGetWindowFromId(nullptr, tabButtonIDs[TAB_CAMERA]);
	tabButtons[TAB_GRAPHICS] = TheWindowManager->winGetWindowFromId(nullptr, tabButtonIDs[TAB_GRAPHICS]);
	tabButtons[TAB_AUDIO] = TheWindowManager->winGetWindowFromId(nullptr, tabButtonIDs[TAB_AUDIO]);
	tabButtons[TAB_CONTROLS] = TheWindowManager->winGetWindowFromId(nullptr, tabButtonIDs[TAB_CONTROLS]);
	tabButtons[TAB_GAMEPLAY] = TheWindowManager->winGetWindowFromId(nullptr, tabButtonIDs[TAB_GAMEPLAY]);

	tabPanels[TAB_CAMERA] = TheWindowManager->winGetWindowFromId(nullptr, TheNameKeyGenerator->nameToKey("DefinitiveMenu.wnd:PanelTabCamera"));
	tabPanels[TAB_GRAPHICS] = TheWindowManager->winGetWindowFromId(nullptr, TheNameKeyGenerator->nameToKey("DefinitiveMenu.wnd:PanelTabGraphics"));
	tabPanels[TAB_AUDIO] = TheWindowManager->winGetWindowFromId(nullptr, TheNameKeyGenerator->nameToKey("DefinitiveMenu.wnd:PanelTabAudio"));
	tabPanels[TAB_CONTROLS] = TheWindowManager->winGetWindowFromId(nullptr, TheNameKeyGenerator->nameToKey("DefinitiveMenu.wnd:PanelTabControls"));
	tabPanels[TAB_GAMEPLAY] = TheWindowManager->winGetWindowFromId(nullptr, TheNameKeyGenerator->nameToKey("DefinitiveMenu.wnd:PanelTabGameplay"));

	sliderTabScrollID = TheNameKeyGenerator->nameToKey("DefinitiveMenu.wnd:SliderTabScroll");
	sliderTabScroll = TheWindowManager->winGetWindowFromId(nullptr, sliderTabScrollID);

	sliderDrawDistanceID = TheNameKeyGenerator->nameToKey("DefinitiveMenu.wnd:SliderDrawDistance");
	sliderMaxCameraHeightID = TheNameKeyGenerator->nameToKey("DefinitiveMenu.wnd:SliderMaxCameraHeight");
	checkAdvancedShadowsID = TheNameKeyGenerator->nameToKey("DefinitiveMenu.wnd:CheckAdvancedShadows");
	checkAdvancedLightingID = TheNameKeyGenerator->nameToKey("DefinitiveMenu.wnd:CheckAdvancedLighting");
	checkEnablePostProcessingID = TheNameKeyGenerator->nameToKey("DefinitiveMenu.wnd:CheckEnablePostProcessing");
	checkShowFPSID = TheNameKeyGenerator->nameToKey("DefinitiveMenu.wnd:CheckShowFPS");
	buttonPerformancePresetID = TheNameKeyGenerator->nameToKey("DefinitiveMenu.wnd:ButtonPerformancePreset");
	checkCommandDragScrollID = TheNameKeyGenerator->nameToKey("DefinitiveMenu.wnd:CheckCommandDragScroll");
	checkUltrawideHorPlusID = TheNameKeyGenerator->nameToKey("DefinitiveMenu.wnd:CheckUltrawideHorPlus");
	sliderUltrawideMaxFOVID = TheNameKeyGenerator->nameToKey("DefinitiveMenu.wnd:SliderUltrawideMaxFOV");
	checkUltrawideUIID = TheNameKeyGenerator->nameToKey("DefinitiveMenu.wnd:CheckUltrawideUI");
	comboGraphicsDriverID = TheNameKeyGenerator->nameToKey("DefinitiveMenu.wnd:ComboGraphicsDriver");
	comboAudioDriverID = TheNameKeyGenerator->nameToKey("DefinitiveMenu.wnd:ComboAudioDriver");

	buttonDefaultsID = TheNameKeyGenerator->nameToKey("DefinitiveMenu.wnd:ButtonDefaults");
	buttonAcceptID = TheNameKeyGenerator->nameToKey("DefinitiveMenu.wnd:ButtonAccept");
	buttonCloseID = TheNameKeyGenerator->nameToKey("DefinitiveMenu.wnd:ButtonClose");

	sliderDrawDistance = TheWindowManager->winGetWindowFromId(nullptr, sliderDrawDistanceID);
	sliderMaxCameraHeight = TheWindowManager->winGetWindowFromId(nullptr, sliderMaxCameraHeightID);
	checkAdvancedShadows = TheWindowManager->winGetWindowFromId(nullptr, checkAdvancedShadowsID);
	checkAdvancedLighting = TheWindowManager->winGetWindowFromId(nullptr, checkAdvancedLightingID);
	checkEnablePostProcessing = TheWindowManager->winGetWindowFromId(nullptr, checkEnablePostProcessingID);
	checkShowFPS = TheWindowManager->winGetWindowFromId(nullptr, checkShowFPSID);
	buttonPerformancePreset = TheWindowManager->winGetWindowFromId(nullptr, buttonPerformancePresetID);
	checkCommandDragScroll = TheWindowManager->winGetWindowFromId(nullptr, checkCommandDragScrollID);
	checkUltrawideHorPlus = TheWindowManager->winGetWindowFromId(nullptr, checkUltrawideHorPlusID);
	sliderUltrawideMaxFOV = TheWindowManager->winGetWindowFromId(nullptr, sliderUltrawideMaxFOVID);
	checkUltrawideUI = TheWindowManager->winGetWindowFromId(nullptr, checkUltrawideUIID);
	checkLookForUpdates = TheWindowManager->winGetWindowFromId(nullptr, TheNameKeyGenerator->nameToKey("DefinitiveMenu.wnd:CheckLookForUpdates"));
	comboGraphicsDriver = TheWindowManager->winGetWindowFromId(nullptr, comboGraphicsDriverID);
	labelGraphicsDriverActive = TheWindowManager->winGetWindowFromId(nullptr, TheNameKeyGenerator->nameToKey("DefinitiveMenu.wnd:LabelGraphicsDriverActive"));
	comboAudioDriver = TheWindowManager->winGetWindowFromId(nullptr, comboAudioDriverID);
	labelAudioDriverActive = TheWindowManager->winGetWindowFromId(nullptr, TheNameKeyGenerator->nameToKey("DefinitiveMenu.wnd:LabelAudioDriverActive"));
	labelControlsEmpty = TheWindowManager->winGetWindowFromId(nullptr, TheNameKeyGenerator->nameToKey("DefinitiveMenu.wnd:LabelControlsEmpty"));
	comboSimulationRate = TheWindowManager->winGetWindowFromId(nullptr, TheNameKeyGenerator->nameToKey("DefinitiveMenu.wnd:ComboSimulationRate"));

	buttonDefaults = TheWindowManager->winGetWindowFromId(nullptr, buttonDefaultsID);
	buttonAccept = TheWindowManager->winGetWindowFromId(nullptr, buttonAcceptID);
	buttonClose = TheWindowManager->winGetWindowFromId(nullptr, buttonCloseID);

	if (!pref)
		pref = NEW OptionPreferences;

	for (Int i = 0; i < TAB_COUNT; ++i)
	{
		tabScrollOffsets[i] = 0;
		if (tabButtons[i])
			GadgetButtonEnableCheckLike(tabButtons[i], TRUE, i == TAB_CAMERA);
	}

	// Populate controls from current engine / preferences values
	if (sliderDrawDistance)
	{
		// GeneralsX @bugfix fbraz3 15/10/2026 Clamp finite Real before casting to Int for determinism
		Real rawDist = TheGlobalData->m_terrainDrawDistanceScale;
		if (!isFinite(rawDist) || rawDist < 1.0f)
			rawDist = 1.0f;
		else if (rawDist > 2.0f)
			rawDist = 2.0f;

		Int drawDist = (Int)(rawDist * 100.0f + 0.5f);
		if (drawDist < 100) drawDist = 100;
		if (drawDist > 200) drawDist = 200;
		GadgetSliderSetPosition(sliderDrawDistance, drawDist);
	}

	if (sliderMaxCameraHeight)
	{
		// GeneralsX @bugfix fbraz3 15/10/2026 Clamp finite Real before casting to Int for determinism
		Real rawCam = TheGlobalData->m_maxCameraHeight;
		if (!isFinite(rawCam) || rawCam < 100.0f)
			rawCam = 100.0f;
		else if (rawCam > 1000.0f)
			rawCam = 1000.0f;

		Int maxCam = (Int)(rawCam + 0.5f);
		if (maxCam < 100) maxCam = 100;
		if (maxCam > 1000) maxCam = 1000;
		GadgetSliderSetPosition(sliderMaxCameraHeight, maxCam);
	}

	if (checkAdvancedShadows)
		GadgetCheckBoxSetChecked(checkAdvancedShadows, TheGlobalData->m_advancedShadows);

	if (checkAdvancedLighting)
		GadgetCheckBoxSetChecked(checkAdvancedLighting, TheGlobalData->m_advancedLighting);

	if (checkEnablePostProcessing)
		GadgetCheckBoxSetChecked(checkEnablePostProcessing, TheGlobalData->m_enablePostProcessing);

	for (PictureOption &option : pictureOptions)
	{
		option.check = TheWindowManager->winGetWindowFromId(nullptr, TheNameKeyGenerator->nameToKey(option.window));
		if (option.check)
		{
			OptionPreferences::const_iterator it = pref->find(option.key);
			GadgetCheckBoxSetChecked(option.check, it == pref->end() ? option.standard : it->second.compareNoCase(option.off) != 0);
			setCheckBoxTextSafe(option.window, option.text);
		}
	}

	for (PictureLevel &level : pictureLevels)
	{
		level.combo = TheWindowManager->winGetWindowFromId(nullptr, TheNameKeyGenerator->nameToKey(level.window));
		if (level.combo)
		{
			GadgetComboBoxReset(level.combo);
			for (const char *name : pictureLevelNames)
				GadgetComboBoxAddEntry(level.combo, TheGameText->fetch(name), GameMakeColor(255, 255, 255, 255));
			OptionPreferences::const_iterator it = pref->find(level.key);
			const Int value = it == pref->end() ? level.standard : atoi(it->second.str());
			GadgetComboBoxSetSelectedPos(level.combo, value < 0 ? 0 : value > 3 ? 3 : value);
			setStaticTextSafe(level.label, level.text);
		}
	}

	if (checkShowFPS)
		GadgetCheckBoxSetChecked(checkShowFPS, TheGlobalData->m_showFPS);

#ifdef __APPLE__
	if (checkCommandDragScroll)
		GadgetCheckBoxSetChecked(checkCommandDragScroll, TheGlobalData->m_useCommandDragScroll);
	if (labelControlsEmpty)
		labelControlsEmpty->winHide(TRUE);
#else
	if (checkCommandDragScroll)
		checkCommandDragScroll->winHide(TRUE);
	if (labelControlsEmpty)
		labelControlsEmpty->winHide(FALSE);
#endif

	if (checkUltrawideHorPlus)
		GadgetCheckBoxSetChecked(checkUltrawideHorPlus, TheGlobalData->m_ultrawideHorPlus);

	if (sliderUltrawideMaxFOV)
	{
		Real rawFOV = TheGlobalData->m_ultrawideMaxHorizontalFOV;
		if (!isFinite(rawFOV) || rawFOV < 50.0f)
			rawFOV = 50.0f;
		else if (rawFOV > 170.0f)
			rawFOV = 170.0f;

		GadgetSliderSetPosition(sliderUltrawideMaxFOV, (Int)(rawFOV + 0.5f));
	}

	// Shows the stored choice, which can differ from the running layout until the next start.
	if (checkUltrawideUI)
		GadgetCheckBoxSetChecked(checkUltrawideUI, pref->getUltrawideUIEnabled());
	if (checkLookForUpdates)
		GadgetCheckBoxSetChecked(checkLookForUpdates, pref->getLookForUpdates());

	populateGraphicsDriverCombo();
	populateAudioDriverCombo();

	// GeneralsX @feature Captain97r 12/12/2026 Show the active rate read-only during a match or replay.
	if (comboSimulationRate)
	{
		const Bool inMatch = TheGameLogic->isInInteractiveGame();
		const Int rate = inMatch ? getSimulationRate() : pref->getNativeSimulationRate();
		const Color itemColor = GameMakeColor(255, 255, 255, 255);
		GadgetComboBoxReset(comboSimulationRate);
		GadgetComboBoxAddEntry(comboSimulationRate, L"30 Hz", itemColor);
		GadgetComboBoxAddEntry(comboSimulationRate, L"60 Hz", itemColor);
		GadgetComboBoxSetSelectedPos(comboSimulationRate, rate == 60 ? 1 : 0);
		comboSimulationRate->winEnable(!inMatch);
	}

	// Localized texts
	setStaticTextSafe("DefinitiveMenu.wnd:LabelTitle", "GUI:DefinitiveTitle");
	setButtonTextSafe("DefinitiveMenu.wnd:ButtonTabCamera", "GUI:DefinitiveTabCamera");
	setButtonTextSafe("DefinitiveMenu.wnd:ButtonTabGraphics", "GUI:DefinitiveTabGraphics");
	setButtonTextSafe("DefinitiveMenu.wnd:ButtonTabAudio", "GUI:DefinitiveTabAudio");
	setButtonTextSafe("DefinitiveMenu.wnd:ButtonTabControls", "GUI:DefinitiveTabControls");
	setButtonTextSafe("DefinitiveMenu.wnd:ButtonTabGameplay", "GUI:DefinitiveTabGameplay");

	setStaticTextSafe("DefinitiveMenu.wnd:LabelCameraTitle", "GUI:SagePatchOptions");
	updateCameraLabels();
	updateUltrawideMaxFOVLabel();

	setStaticTextSafe("DefinitiveMenu.wnd:LabelGraphicsTitle", "GUI:EnhancedGraphics");
	setCheckBoxTextSafe("DefinitiveMenu.wnd:CheckAdvancedShadows", "GUI:AdvancedShadows");
	setCheckBoxTextSafe("DefinitiveMenu.wnd:CheckAdvancedLighting", "GUI:AdvancedLighting");
	setCheckBoxTextSafe("DefinitiveMenu.wnd:CheckEnablePostProcessing", "GUI:EnablePostProcessing");
	setCheckBoxTextSafe("DefinitiveMenu.wnd:CheckShowFPS", "GUI:ShowFPS");
	setButtonTextSafe("DefinitiveMenu.wnd:ButtonPerformancePreset", "GUI:PerformancePreset");
	setStaticTextSafe("DefinitiveMenu.wnd:LabelGraphicsDriver", "GUI:GraphicsDriverLabel");
	updateGraphicsDriverActiveLabel();
	setStaticTextSafe("DefinitiveMenu.wnd:LabelGraphicsDriverNote", "GUI:GraphicsDriverRestartNote");

	setStaticTextSafe("DefinitiveMenu.wnd:LabelAudioTitle", "GUI:AudioDriverOptions");
	setStaticTextSafe("DefinitiveMenu.wnd:LabelAudioDriver", "GUI:AudioDriverLabel");
	updateAudioDriverActiveLabel();
	setStaticTextSafe("DefinitiveMenu.wnd:LabelAudioDriverNote", "GUI:AudioDriverRestartNote");

	setStaticTextSafe("DefinitiveMenu.wnd:LabelControlsTitle", "GUI:ControlsOptions");
	setCheckBoxTextSafe("DefinitiveMenu.wnd:CheckCommandDragScroll", "GUI:CommandDragScroll");
	setStaticTextSafe("DefinitiveMenu.wnd:LabelControlsEmpty", "GUI:ControlsNoPlatformOptions");

	setStaticTextSafe("DefinitiveMenu.wnd:LabelGameplayTitle", "GUI:SimulationSettings");
	setStaticTextSafe("DefinitiveMenu.wnd:LabelSimulationRate", "GUI:SimulationRate");
	setStaticTextSafe("DefinitiveMenu.wnd:LabelSimulationRateNote", "GUI:SimulationRateNote");

	setCheckBoxTextSafe("DefinitiveMenu.wnd:CheckUltrawideHorPlus", "GUI:UltrawideHorPlus");
	setCheckBoxTextSafe("DefinitiveMenu.wnd:CheckUltrawideUI", "GUI:UltrawideUI");
	setCheckBoxTextSafe("DefinitiveMenu.wnd:CheckLookForUpdates", "GUI:LookForUpdates");

	setButtonTextSafe("DefinitiveMenu.wnd:ButtonDefaults", "GUI:Defaults");
	setButtonTextSafe("DefinitiveMenu.wnd:ButtonAccept", "GUI:Accept");
	setButtonTextSafe("DefinitiveMenu.wnd:ButtonClose", "GUI:Cancel");

	captureTabChildren();
	selectTab(TAB_CAMERA);

	layout->hide(FALSE);

	if (parentDefinitiveMenu)
		TheWindowManager->winSetFocus(parentDefinitiveMenu);
}

//-------------------------------------------------------------------------------------------------
void DefinitiveMenuUpdate(WindowLayout *layout, void *userData)
{
}

//-------------------------------------------------------------------------------------------------
void DefinitiveMenuShutdown(WindowLayout *layout, void *userData)
{
	layout->hide(TRUE);
	TheShell->shutdownComplete(layout);

	for (Int i = 0; i < TAB_COUNT; ++i)
	{
		tabChildren[i].clear();
		tabButtons[i] = nullptr;
		tabPanels[i] = nullptr;
		tabScrollOffsets[i] = 0;
	}
	currentTab = TAB_CAMERA;
	currentMaxScroll = 0;
	sliderTabScroll = nullptr;

	sliderDrawDistance = nullptr;
	sliderMaxCameraHeight = nullptr;
	checkAdvancedShadows = nullptr;
	checkAdvancedLighting = nullptr;
	checkEnablePostProcessing = nullptr;
	checkShowFPS = nullptr;
	for (PictureOption &option : pictureOptions)
		option.check = nullptr;
	for (PictureLevel &level : pictureLevels)
		level.combo = nullptr;
	buttonPerformancePreset = nullptr;
	checkCommandDragScroll = nullptr;
	checkUltrawideHorPlus = nullptr;
	sliderUltrawideMaxFOV = nullptr;
	checkUltrawideUI = nullptr;
	checkLookForUpdates = nullptr;
	comboGraphicsDriver = nullptr;
	labelGraphicsDriverActive = nullptr;
	comboAudioDriver = nullptr;
	labelAudioDriverActive = nullptr;
	labelControlsEmpty = nullptr;
	comboSimulationRate = nullptr;

	buttonDefaults = nullptr;
	buttonAccept = nullptr;
	buttonClose = nullptr;
	parentDefinitiveMenu = nullptr;

	if (pref)
	{
		delete pref;
		pref = nullptr;
	}
}

//-------------------------------------------------------------------------------------------------
WindowMsgHandledType DefinitiveMenuSystem(GameWindow *window, UnsignedInt msg,
																				WindowMsgData mData1, WindowMsgData mData2)
{
	switch (msg) {
		case GWM_CREATE:
			tabButtonIDs[TAB_CAMERA] = TheNameKeyGenerator->nameToKey("DefinitiveMenu.wnd:ButtonTabCamera");
			tabButtonIDs[TAB_GRAPHICS] = TheNameKeyGenerator->nameToKey("DefinitiveMenu.wnd:ButtonTabGraphics");
			tabButtonIDs[TAB_AUDIO] = TheNameKeyGenerator->nameToKey("DefinitiveMenu.wnd:ButtonTabAudio");
			tabButtonIDs[TAB_CONTROLS] = TheNameKeyGenerator->nameToKey("DefinitiveMenu.wnd:ButtonTabControls");
			tabButtonIDs[TAB_GAMEPLAY] = TheNameKeyGenerator->nameToKey("DefinitiveMenu.wnd:ButtonTabGameplay");
			sliderTabScrollID = TheNameKeyGenerator->nameToKey("DefinitiveMenu.wnd:SliderTabScroll");
			buttonDefaultsID = TheNameKeyGenerator->nameToKey("DefinitiveMenu.wnd:ButtonDefaults");
			buttonPerformancePresetID = TheNameKeyGenerator->nameToKey("DefinitiveMenu.wnd:ButtonPerformancePreset");
			buttonAcceptID = TheNameKeyGenerator->nameToKey("DefinitiveMenu.wnd:ButtonAccept");
			buttonCloseID = TheNameKeyGenerator->nameToKey("DefinitiveMenu.wnd:ButtonClose");
			break;

		case GWM_DESTROY:
			break;

		case GWM_INPUT_FOCUS:
			if (mData1 == TRUE)
				*(Bool *)mData2 = TRUE;
			return MSG_HANDLED;

		case GSM_SLIDER_TRACK:
		{
			GameWindow *control = (GameWindow *)mData1;
			if (control && control == sliderUltrawideMaxFOV)
			{
				updateUltrawideMaxFOVLabel();
				return MSG_HANDLED;
			}
			if (control && (control == sliderDrawDistance || control == sliderMaxCameraHeight))
			{
				updateCameraLabels();
				return MSG_HANDLED;
			}
			if (control && control == sliderTabScroll && currentMaxScroll > 0)
			{
				Int newOffset = currentMaxScroll - (Int)mData2;
				if (newOffset < 0)
					newOffset = 0;
				else if (newOffset > currentMaxScroll)
					newOffset = currentMaxScroll;
				tabScrollOffsets[currentTab] = newOffset;
				applyTabScroll(currentTab, newOffset);
				return MSG_HANDLED;
			}
			break;
		}

		case GBM_SELECTED:
		{
			GameWindow *control = (GameWindow *)mData1;
			Int controlID = control->winGetWindowId();

			for (Int i = 0; i < TAB_COUNT; ++i)
			{
				if (controlID == tabButtonIDs[i])
				{
					selectTab(static_cast<TabIndex>(i));
					return MSG_HANDLED;
				}
			}

			if (controlID == buttonCloseID)
			{
				TheShell->pop();
				return MSG_HANDLED;
			}
			else if (controlID == buttonAcceptID)
			{
				if (saveOptions())
					TheShell->pop();
				else
					MessageBoxOk(TheGameText->fetch("GUI:Error"), TheGameText->fetch("GUI:ErrorSavingSettings"), nullptr);
				return MSG_HANDLED;
			}
			else if (controlID == buttonDefaultsID)
			{
				setDefaults();
				return MSG_HANDLED;
			}
			else if (controlID == buttonPerformancePresetID)
			{
				applyPerformancePreset();
				return MSG_HANDLED;
			}
			break;
		}

		default:
			break;
	}

	return MSG_IGNORED;
}

//-------------------------------------------------------------------------------------------------
WindowMsgHandledType DefinitiveMenuInput(GameWindow *window, UnsignedInt msg,
																			WindowMsgData mData1, WindowMsgData mData2)
{
	switch (msg) {
		case GWM_CHAR:
		{
			UnsignedByte key = mData1;
			UnsignedByte state = mData2;

			if (key == KEY_ESC && BitIsSet(state, KEY_STATE_UP)) {
				TheShell->pop();
				return MSG_HANDLED;
			}
			break;
		}

		case GWM_WHEEL_UP:
		{
			if (currentMaxScroll > 0 && tabScrollOffsets[currentTab] > 0)
			{
				tabScrollOffsets[currentTab] -= TAB_SCROLL_STEP;
				if (tabScrollOffsets[currentTab] < 0)
					tabScrollOffsets[currentTab] = 0;
				if (sliderTabScroll)
					GadgetSliderSetPosition(sliderTabScroll, currentMaxScroll - tabScrollOffsets[currentTab]);
				applyTabScroll(currentTab, tabScrollOffsets[currentTab]);
				return MSG_HANDLED;
			}
			break;
		}

		case GWM_WHEEL_DOWN:
		{
			if (currentMaxScroll > 0 && tabScrollOffsets[currentTab] < currentMaxScroll)
			{
				tabScrollOffsets[currentTab] += TAB_SCROLL_STEP;
				if (tabScrollOffsets[currentTab] > currentMaxScroll)
					tabScrollOffsets[currentTab] = currentMaxScroll;
				if (sliderTabScroll)
					GadgetSliderSetPosition(sliderTabScroll, currentMaxScroll - tabScrollOffsets[currentTab]);
				applyTabScroll(currentTab, tabScrollOffsets[currentTab]);
				return MSG_HANDLED;
			}
			break;
		}

		default:
			break;
	}

	return MSG_IGNORED;
}
