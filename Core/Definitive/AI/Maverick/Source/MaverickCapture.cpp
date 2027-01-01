/*
**	Definitive Edition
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

#include "Common/ActionManager.h"
#include "Common/BuildAssistant.h"
#include "Common/ThingTemplate.h"
#include "Common/Player.h"
#include "Common/SpecialPower.h"
#include "Common/Team.h"
#include "Common/Upgrade.h"
#include "Common/Xfer.h"
#include "GameLogic/AIPlayer.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Module/SpecialPowerModule.h"
#include "GameLogic/Object.h"
#include "GameClient/ControlBar.h"
#include "Definitive/AI/Maverick/MaverickCapture.h"
#include "Definitive/AI/Maverick/MaverickResearch.h"
#include "Definitive/AI/Maverick/MaverickTools.h"

namespace Definitive
{
namespace AI
{

// A soldier that can capture buildings, the cheapest there is
static void orderSoldier( Player &player )
{
	Object *from = nullptr;
	const ThingTemplate *best = nullptr;
	forEachFactory( player, [&]( Object &factory, ProductionUpdateInterface &production )
	{
		const CommandSet *commands = factory.isKindOf( KINDOF_FS_BARRACKS ) && production.getProductionCount() < 2 ? TheControlBar->findCommandSet( factory.getCommandSetString() ) : nullptr;
		for( Int i = 0; commands && i < MAX_COMMANDS_PER_SET; ++i )
		{
			const CommandButton *button = commands->getCommandButton( i );
			const ThingTemplate *kind = button && button->getCommandType() == GUI_COMMAND_UNIT_BUILD ? button->getThingTemplate() : nullptr;
			if( kind == nullptr || kind->isKindOf( KINDOF_HERO ) || (best && kind->friend_getBuildCost() >= best->friend_getBuildCost()) )
				continue;
			const ModuleInfo &modules = kind->getBehaviorModuleInfo();
			for( Int m = 0; m < modules.getCount(); ++m )
				if( const SpecialPowerModuleData *power = dynamic_cast<const SpecialPowerModuleData *>( modules.getNthData( m ) ); power && power->m_specialPowerTemplate && power->m_specialPowerTemplate->getSpecialPowerType() == SPECIAL_INFANTRY_CAPTURE_BUILDING )
				{
					best = kind;
					from = &factory;
				}
			if( from && best == kind && from->getProductionUpdateInterface()->countUnitTypeInQueue( kind ) > 0 )
				return; // is on its way
		}
	} );
	if( from == nullptr || from->getProductionUpdateInterface()->countUnitTypeInQueue( best ) > 0 )
		return;
	if( TheBuildAssistant->canMakeUnit( from, best ) == CANMAKE_OK )
		from->getProductionUpdateInterface()->queueCreateUnit( best, from->getProductionUpdateInterface()->requestUniqueUnitID() );
}

void MaverickCapture::update( Player &player, const Coord3D &home, Bool ownBase )
{
	if( !isTurn( m_next, 5 * LOGICFRAMES_PER_SECOND, player, Part::Capture ) )
		return;

	// The nearest one that is known and does not belong to us
	Object *target = nullptr;
	for( Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject() )
	{
		if( !obj->isKindOf( KINDOF_TECH_BUILDING ) || obj->isKindOf( KINDOF_IMMUNE_TO_CAPTURE ) || obj->isEffectivelyDead() || obj->getControllingPlayer() == &player ||
			player.getRelationship( obj->getTeam() ) == ALLIES || !(isKnown( obj, player.getPlayerIndex() ) || (ownBase && player.getRelationship( obj->getTeam() ) == NEUTRAL)) )
			continue;
		if( target == nullptr || distance( *obj->getPosition(), home ) < distance( *target->getPosition(), home ) )
			target = obj;
	}

	Object *soldier = TheGameLogic->findObjectByID( m_soldier );
	if( target == nullptr || soldier == nullptr || soldier->isEffectivelyDead() || soldier->getControllingPlayer() != &player )
	{
		m_soldier = INVALID_ID; // back to the army
		soldier = nullptr;
	}
	if( target == nullptr )
		return;
	for( DLINK_ITERATOR<Object> it = player.getDefaultTeam()->iterate_TeamMemberList(); !it.done() && soldier == nullptr; it.advance() )
	{
		Object *obj = it.cur();
		if( !obj->isEffectivelyDead() && obj->getAI() && (obj->getAI()->getMoodMatrixValue() & MM_Mood_Sleep) == 0 && obj->findSpecialPowerModuleInterface( SPECIAL_INFANTRY_CAPTURE_BUILDING ) )
		{
			soldier = obj;
			m_soldier = obj->getID();
		}
	}
	if( soldier == nullptr && ownBase )
		orderSoldier( player );
	if( soldier == nullptr || !soldier->getAI()->isIdle() || soldier->testStatus( OBJECT_STATUS_IS_USING_ABILITY ) )
		return;

	static const AsciiString upgradeName( "Upgrade_InfantryCaptureBuilding" );
	const UpgradeTemplate *upgrade = TheUpgradeCenter->findUpgrade( upgradeName );
	SpecialPowerModuleInterface *power = soldier->findSpecialPowerModuleInterface( SPECIAL_INFANTRY_CAPTURE_BUILDING );
	if( power && upgrade && power->getPercentReady() < 1.0f && !player.hasUpgradeComplete( upgrade ) )
		orderUpgrade( player, *upgrade );
	else if( power && TheActionManager->canCaptureBuilding( soldier, target, CMD_FROM_AI ) )
		power->doSpecialPowerAtObject( target, 0 );
	else
		soldier->getAI()->aiMoveToObject( target, CMD_FROM_AI );
}

void MaverickCapture::xfer( Xfer *xfer )
{
	xfer->xferObjectID( &m_soldier );
	xfer->xferUnsignedInt( &m_next );
}

} // namespace AI
} // namespace Definitive
