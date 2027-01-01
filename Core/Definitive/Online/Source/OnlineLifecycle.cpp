/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2026 Electronic Arts Inc.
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

////////////////////////////////////////////////////////////////////////////////
//
//  OnlineLifecycle.cpp
//  The places at which an online service can hook in. There is none at the moment.
//  GeneralsX @refactor Mr. Meeseeks 21/12/2026 Isolate engine NGMP hooks
//
////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"

#include "Definitive/Online/OnlineLifecycle.h"
#include "Common/AsciiString.h"
#include "GameLogic/GameMode.h"


namespace Definitive
{
namespace Online
{

void initOnlineServices(bool headless)
{
	(void)headless;
}

void updateOnlineServices(bool headless)
{
	(void)headless;
}

void shutdownOnlineServices()
{
}

GameInfo *getActiveOnlineGameInfo()
{
	return nullptr;
}

void onMapLoadStarted()
{
}

void onMapLoadFinished()
{
}

void onReplayFinished(Int gameMode, const AsciiString &recordingDir, const AsciiString &fileName, const AsciiString &extension)
{
	(void)gameMode;
	(void)recordingDir;
	(void)fileName;
	(void)extension;
}

} // namespace Online
} // namespace Definitive
