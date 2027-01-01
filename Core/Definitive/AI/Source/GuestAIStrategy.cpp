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

#include "PreRTS.h"
#include "Definitive/AI/GuestAIStrategy.h"
#include "Definitive/AI/AIStrategyFactory.h"
#include "Definitive/AI/PlainAIStrategy.h"
#include "Common/FileSystem.h"
#include "GameNetwork/GameInfo.h"

namespace Definitive
{
namespace AI
{

namespace
{

template<AIStrategyType type> IAIStrategy *createGuest()
{
	return new PlainAIStrategy( type ); // everything that is different is in the files
}

} // namespace

Bool areGuestsThere()
{
	static const Bool there = TheFileSystem->doesFileExist( GUEST_SCRIPTS );
	return there;
}

const AIStrategyDescriptor &getGuestEasyDescriptor()
{
	static const AIStrategyDescriptor kDescriptor = { AIStrategyType::GuestEasy, "guest_easy", L"Guest Easy", L"GUEST EASY", SLOT_GUEST_EASY_AI, 'P', TRUE, TRUE, TRUE, FALSE, FALSE, &createGuest<AIStrategyType::GuestEasy>, DIFFICULTY_EASY };
	return kDescriptor;
}

const AIStrategyDescriptor &getGuestMediumDescriptor()
{
	static const AIStrategyDescriptor kDescriptor = { AIStrategyType::GuestMedium, "guest_medium", L"Guest Medium", L"GUEST MEDIUM", SLOT_GUEST_MED_AI, 'Q', TRUE, TRUE, TRUE, FALSE, FALSE, &createGuest<AIStrategyType::GuestMedium>, DIFFICULTY_NORMAL };
	return kDescriptor;
}

const AIStrategyDescriptor &getGuestHardDescriptor()
{
	static const AIStrategyDescriptor kDescriptor = { AIStrategyType::GuestHard, "guest_hard", L"Guest Hard", L"GUEST HARD", SLOT_GUEST_BRUTAL_AI, 'R', TRUE, TRUE, TRUE, FALSE, FALSE, &createGuest<AIStrategyType::GuestHard>, DIFFICULTY_HARD };
	return kDescriptor;
}

} // namespace AI
} // namespace Definitive
