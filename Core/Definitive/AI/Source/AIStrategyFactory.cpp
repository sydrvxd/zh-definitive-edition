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

// GeneralsX @refactor fbraz3 17/12/2026 Factory and descriptor registry for modular AI strategies

#include "PreRTS.h"
#include <cstdint>
#include <cstring>
#include "Common/GameType.h"
#include "Common/UnicodeString.h"
#include "Common/Xfer.h"
#include "GameClient/GadgetComboBox.h"
#include "Definitive/AI/AIStrategyFactory.h"
#include "Definitive/AI/AIStrategyRegistry.h"
#include "Definitive/AI/GuestAIStrategy.h"
#include "Definitive/AI/Maverick/HelpedAIStrategy.h"
#include "Definitive/AI/Maverick/MaverickAIStrategy.h"

namespace Definitive
{
namespace AI
{

const AIStrategyDescriptor *const *getRegisteredAIStrategies( Int &outCount )
{
	static const AIStrategyDescriptor *const kStrategies[] = {
		&getMaverickFairDescriptor(), // the order in the menus
		&getMaverickDescriptor(),
		&getHelpedDescriptor(),
		&getGuestEasyDescriptor(),
		&getGuestMediumDescriptor(),
		&getGuestHardDescriptor(),
	};
	constexpr Int GUESTS = 3;
	outCount = (Int)(sizeof( kStrategies ) / sizeof( kStrategies[0] )) - (areGuestsThere() ? 0 : GUESTS);
	return kStrategies;
}

const AIStrategyDescriptor *findAIStrategyByType( AIStrategyType type )
{
	Int count = 0;
	const AIStrategyDescriptor *const *list = getRegisteredAIStrategies( count );
	for( Int i = 0; i < count; ++i )
	{
		if( list[i] && list[i]->type == type )
			return list[i];
	}
	return nullptr;
}

const AIStrategyDescriptor *findAIStrategyById( const char *id )
{
	if( id == nullptr || id[0] == '\0' )
		return nullptr;
	Int count = 0;
	const AIStrategyDescriptor *const *list = getRegisteredAIStrategies( count );
	for( Int i = 0; i < count; ++i )
	{
		if( list[i] && list[i]->id && strcmp( list[i]->id, id ) == 0 )
			return list[i];
	}
	return nullptr;
}

const AIStrategyDescriptor *findAIStrategyBySlotState( Int slotState )
{
	if( slotState == kNoAISlotState )
		return nullptr;
	Int count = 0;
	const AIStrategyDescriptor *const *list = getRegisteredAIStrategies( count );
	for( Int i = 0; i < count; ++i )
	{
		if( list[i] && list[i]->slotState != kNoAISlotState && list[i]->slotState == slotState )
			return list[i];
	}
	return nullptr;
}

const AIStrategyDescriptor *findAIStrategyByWireCode( char wireCode )
{
	if( wireCode == '\0' )
		return nullptr;
	Int count = 0;
	const AIStrategyDescriptor *const *list = getRegisteredAIStrategies( count );
	for( Int i = 0; i < count; ++i )
	{
		if( list[i] && list[i]->wireCode == wireCode )
			return list[i];
	}
	return nullptr;
}

Bool isAIStrategyEnabledForMode( const AIStrategyDescriptor &desc, AIGameMode mode )
{
	switch( mode )
	{
		case AIGameMode::Skirmish:  return desc.skirmishEnabled;
		case AIGameMode::LAN:       return desc.lanEnabled;
		case AIGameMode::Online:    return desc.onlineEnabled;
		case AIGameMode::Challenge: return desc.challengeEnabled;
		default:                    return FALSE;
	}
}

Bool isCustomAISlotState( Int slotState )
{
	return findAIStrategyBySlotState( slotState ) != nullptr;
}

void populateAIStrategyComboBox( GameWindow *comboBox, Color textColor, AIGameMode mode )
{
	if( comboBox == nullptr )
		return;
	Int count = 0;
	const AIStrategyDescriptor *const *list = getRegisteredAIStrategies( count );
	for( Int i = 0; i < count; ++i )
	{
		const AIStrategyDescriptor *desc = list[i];
		if( desc == nullptr || desc->slotState == kNoAISlotState || !isAIStrategyEnabledForMode( *desc, mode ) || desc->displayName == nullptr )
			continue;
		const Int idx = GadgetComboBoxAddEntry( comboBox, UnicodeString( desc->displayName ), textColor );
		if( idx >= 0 )
		{
			GadgetComboBoxSetItemData( comboBox, idx, (void *)(intptr_t)desc->slotState );
		}
	}
	GadgetComboBoxSetMaxDisplay( comboBox, GadgetComboBoxGetLength( comboBox ) ); // all of them without scrolling, nobody looks for more behind the last line
}

IAIStrategy *createStrategy( AIStrategyType type )
{
	if( type == AIStrategyType::Retail )
		return nullptr;
	if( const AIStrategyDescriptor *desc = findAIStrategyByType( type ) )
	{
		if( desc->create )
			return desc->create();
	}
	return nullptr;
}

UnsignedInt xferOldPlayerState( Xfer *xfer, XferVersion version )
{
	UnsignedInt number = 0, challengeOffenseReadyFrame = 1; // 1: is found out in the first update
	Real real = 0.0f;
	Bool flag = FALSE;
	Coord3D place;
	if( version >= 2 )
	{
		for( Int i = 0; i < 9 + 2 * 2; ++i ) // timers, scouts and where they were going
			xfer->xferUnsignedInt( &number );
		for( Int i = 0; i < MAX_PLAYER_COUNT; ++i ) // start positions
		{
			xfer->xferUnsignedInt( &number );
			xfer->xferBool( &flag );
			xfer->xferBool( &flag );
			xfer->xferUnsignedInt( &number );
		}
		Int columns = 0, rows = 0; // map of strengths
		for( Int i = 0; i < 3; ++i )
			xfer->xferReal( &real );
		xfer->xferInt( &columns );
		xfer->xferInt( &rows );
		xfer->xferBool( &flag );
		xfer->xferUnsignedInt( &number );
		for( Int64 i = 0; i < (Int64)columns * rows * 3; ++i )
			xfer->xferReal( &real );
	}
	if( version >= 3 )
	{
		xfer->xferCoord3D( &place );
		xfer->xferUnsignedInt( &number );
		xfer->xferUnsignedInt( &number );
	}
	if( version >= 5 )
		xfer->xferUnsignedInt( &challengeOffenseReadyFrame );
	return challengeOffenseReadyFrame;
}

void xferDefaultPlayerState( Xfer *xfer, XferVersion version )
{
	if( version < 6 )
		xferOldPlayerState( xfer, version );
}

void xferDefaultSkirmishState( Xfer *xfer, XferVersion version )
{
	if( version >= 2 )
	{
		UnsignedInt hopelessSinceFrame = 0;
		UnsignedInt surrenderFrame = 0;
		xfer->xferUnsignedInt( &hopelessSinceFrame );
		xfer->xferUnsignedInt( &surrenderFrame );
	}
}

} // namespace AI
} // namespace Definitive
