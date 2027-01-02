// Definitive Edition: Tells about a new version in the main menu, see UpdateNotice.h

#include "PreRTS.h"

#include "GameClient/UpdateNotice.h"

#include "Common/NameKeyGenerator.h"
#include "Common/OptionPreferences.h"
#include "GameClient/Display.h"
#include "GameClient/GadgetPushButton.h"
#include "GameClient/GadgetStaticText.h"
#include "GameClient/GameText.h"
#include "GameClient/GameWindow.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/MessageBox.h"
#include "Platform/Update.h"
#include "ProductInfo.h"

using Definitive::Platform::UpdateNews;
using Definitive::Platform::UpdateState;

namespace
{
GameWindow *s_parent = nullptr, *s_button = nullptr, *s_box = nullptr; // the box shows how much is loaded
bool s_isWanted = false;
Int s_percent = -1;

UnicodeString getTitle()
{
	return TheGameText->FETCH_OR_SUBSTITUTE("GUI:Update", L"NEW VERSION");
}

GameWindow *findInBox(GameWindow *box, const char *name)
{
	return box ? TheWindowManager->winGetWindowFromId(box, TheNameKeyGenerator->nameToKey(name)) : nullptr;
}

void closeBox()
{
	if (s_box)
		TheWindowManager->winDestroy(s_box);
	s_box = nullptr;
}

void stop() // the box closes itself
{
	s_box = nullptr;
	Definitive::Platform::stopUpdate();
}

UnicodeString getProgress(Int percent)
{
	UpdateNews news;
	Int unused = 0;
	Definitive::Platform::getUpdate(news, unused);
	UnicodeString text;
	text.format(TheGameText->FETCH_OR_SUBSTITUTE("GUI:UpdateLoading", L"Version %hs is being loaded: %d %%\n\nThen the game closes, the setup replaces it and starts it again.").str(), news.version.c_str(), percent);
	return text;
}

void load()
{
	Definitive::Platform::loadUpdate();
	s_percent = 0;
	s_box = MessageBoxCancel(getTitle(), getProgress(0), stop);
}

void ask()
{
	UpdateNews news;
	Int percent = 0;
	if (Definitive::Platform::getUpdate(news, percent) == UpdateState::None)
		return;
	UnicodeString text;
	text.format(TheGameText->FETCH_OR_SUBSTITUTE("GUI:UpdateAsk",
		L"Version %hs is available. You have version %hs.\n\nDo you want to install it now? The setup has %d MB. If models or pictures have changed, it loads them as well. Saved games and settings are kept.\n\nIn a local network all players need the same version.").str(),
		news.version.c_str(), PRODUCT_VERSION, (Int)(news.size >> 20));
	GameWindow *const box = MessageBoxOkCancel(getTitle(), text, load, nullptr);
	if (GameWindow *const ok = findInBox(box, "MessageBox.wnd:ButtonOk"))
		GadgetButtonSetText(ok, TheGameText->FETCH_OR_SUBSTITUTE("GUI:UpdateInstall", L"UPDATE"));
	if (GameWindow *const cancel = findInBox(box, "MessageBox.wnd:ButtonCancel"))
		GadgetButtonSetText(cancel, TheGameText->FETCH_OR_SUBSTITUTE("GUI:UpdateLater", L"LATER"));
}

/// The button looks like the others. It is on the left, as high as the first one.
void showButton(const UpdateNews &news)
{
	GameWindow *const first = TheWindowManager->winGetWindowFromId(nullptr, TheNameKeyGenerator->nameToKey("MainMenu.wnd:ButtonSinglePlayer"));
	if (!first)
		return;
	ICoord2D place, size, corner;
	first->winGetScreenPosition(&place.x, &place.y);
	first->winGetSize(&size.x, &size.y);
	s_parent->winGetScreenPosition(&corner.x, &corner.y);
	WinInstanceData data;
	data.init();
	data = *first->winGetInstanceData();
	data.m_text = data.m_tooltip = nullptr; // these belong to the other button
	data.m_videoBuffer = nullptr;
	data.m_tooltipString.clear();
	data.m_id = TheNameKeyGenerator->nameToKey("MainMenu.wnd:ButtonUpdate");
	data.m_decoratedNameString = "MainMenu.wnd:ButtonUpdate";
	data.m_textLabelString = "UpdateNotice";
	s_button = TheWindowManager->gogoGadgetPushButton(s_parent, WIN_STATUS_ENABLED | WIN_STATUS_IMAGE, TheDisplay->getWidth() - place.x - size.x - corner.x, place.y - corner.y, size.x, size.y, &data, nullptr, FALSE);
	if (!s_button)
		return;
	s_button->winSetFont(first->winGetFont());
	s_button->winSetEnabledTextColors(GameMakeColor(255, 220, 60, 255), GameMakeColor(0, 0, 0, 255));
	UnicodeString text;
	text.format(L"%ls %hs", getTitle().str(), news.version.substr(0, news.version.find('-')).c_str());
	GadgetButtonSetText(s_button, text);
}
} // namespace

void UpdateNotice_init(GameWindow *parent)
{
	s_parent = parent;
	s_isWanted = OptionPreferences().getLookForUpdates();
	if (s_isWanted)
		Definitive::Platform::lookForUpdate(PRODUCT_VERSION);
}

bool UpdateNotice_update(bool isMenuShown)
{
	if (!s_isWanted || !s_parent || !TheDisplay)
		return false;
	UpdateNews news;
	Int percent = 0;
	const UpdateState state = Definitive::Platform::getUpdate(news, percent);
	if (state == UpdateState::None)
		return false;
	if (!s_button && isMenuShown)
		showButton(news);
	if (!s_box)
		return false;
	switch (state)
	{
		case UpdateState::Loading:
			if (percent != s_percent)
			{
				s_percent = percent;
				if (GameWindow *const text = findInBox(s_box, "MessageBox.wnd:StaticTextMessage"))
					GadgetStaticTextSetText(text, getProgress(percent));
			}
			return false;
		case UpdateState::Ready:
			closeBox();
			if (Definitive::Platform::startUpdate())
				return true;
			MessageBoxOk(getTitle(), TheGameText->FETCH_OR_SUBSTITUTE("GUI:UpdateNotStarted", L"Windows does not start the setup. Please get it at zh-definitive.de."), nullptr);
			return false;
		case UpdateState::NoConnection:
			closeBox();
			MessageBoxOk(getTitle(), TheGameText->FETCH_OR_SUBSTITUTE("GUI:UpdateOffline", L"The new version cannot be loaded at the moment. Please try it again later. What is already loaded is kept."), nullptr);
			return false;
		case UpdateState::Damaged:
			closeBox();
			MessageBoxOk(getTitle(), TheGameText->FETCH_OR_SUBSTITUTE("GUI:UpdateDamaged", L"The loaded file is not the setup that was announced. It was deleted, and nothing was installed."), nullptr);
			return false;
		case UpdateState::NoSpace:
			closeBox();
			MessageBoxOk(getTitle(), TheGameText->FETCH_OR_SUBSTITUTE("GUI:UpdateNoSpace", L"There is not enough space for the setup on the drive of Windows."), nullptr);
			return false;
		case UpdateState::Available: // stopped and wanted again before the last try had really ended, which takes some seconds when the line is dead
			Definitive::Platform::loadUpdate();
			return false;
		default:
			return false;
	}
}

bool UpdateNotice_press(const GameWindow *control)
{
	if (!s_button || control != s_button)
		return false;
	ask();
	return true;
}

void UpdateNotice_shutdown()
{
	if (s_button)
		TheWindowManager->winDestroy(s_button);
	s_button = s_parent = nullptr;
}
