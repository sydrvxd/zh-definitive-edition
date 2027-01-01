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

// Computer players whose scripts come from another pack and not from this game, to compare with. They play like the three
// levels of the game, only with the scripts, build lists and settings in Data\Guest. Without such a pack nobody can choose them.

#pragma once

#include "Definitive/AI/AIStrategyRegistry.h"

namespace Definitive
{
namespace AI
{

constexpr const char *GUEST_SCRIPTS = "Data\\Guest\\SkirmishScripts.scb";
constexpr const char *GUEST_SETTINGS = "Data\\Guest\\AIData.ini";
constexpr const char *GUEST_PREFIX = "Guest "; // of the skirmish sides that belong to them

Bool areGuestsThere();

const AIStrategyDescriptor &getGuestEasyDescriptor();
const AIStrategyDescriptor &getGuestMediumDescriptor();
const AIStrategyDescriptor &getGuestHardDescriptor();

} // namespace AI
} // namespace Definitive
