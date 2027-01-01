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

// GeneralsX @refactor fbraz3 17/12/2026 Factory for modular AI strategies and default xfer helpers

#pragma once

#ifndef _DEFINITIVE_AI_STRATEGY_FACTORY_H_
#define _DEFINITIVE_AI_STRATEGY_FACTORY_H_

#include "Definitive/AI/IAIStrategy.h"

namespace Definitive
{
namespace AI
{

IAIStrategy *createStrategy( AIStrategyType type );

/**
 * Serialize/deserialize default-initialized AI strategy state when m_aiStrategy is nullptr
 * so binary savegame layout remains backward-compatible with V2/V3 AIPlayer/AISkirmishPlayer saves.
 */
void xferDefaultPlayerState( Xfer *xfer, XferVersion version );
void xferDefaultSkirmishState( Xfer *xfer, XferVersion version );

// Reads over what saves before version 6 hold about the old tactics of Maverick. Returns the frame of the first attack in the Challenge.
UnsignedInt xferOldPlayerState( Xfer *xfer, XferVersion version );

} // namespace AI
} // namespace Definitive

#endif // _DEFINITIVE_AI_STRATEGY_FACTORY_H_
