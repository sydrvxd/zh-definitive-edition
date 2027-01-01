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
#include "Common/Player.h"
#include "Common/SpecialPower.h"
#include "Common/Team.h"
#include "Common/Upgrade.h"
#include "Common/Xfer.h"
#include "GameLogic/AIPlayer.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Module/SpecialPowerModule.h"
#include "GameLogic/Object.h"
#include "Definitive/AI/Maverick/MaverickCapture.h"
#include "Definitive/AI/Maverick/MaverickTools.h"

namespace Definitive
{
namespace AI
{

void MaverickCapture::update( AIPlayer &ai, Player &player, const Coord3D &home )
{
	if( !isTurn( m_next, 5 * LOGICFRAMES_PER_SECOND, player, Part::Capture ) )
		return;

	// The nearest one that is known and does not belong to us
	Object *target = nullptr;
	for( Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject() )
	{
		if( !obj->isKindOf( KINDOF_TECH_BUILDING ) || obj->isKindOf( KINDOF_IMMUNE_TO_CAPTURE ) || obj->isEffectivelyDead() || obj->getControllingPlayer() == &player ||
			player.getRelationship( obj->getTeam() ) == ALLIES || !isKnown( obj, player.getPlayerIndex() ) )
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
	if( soldier == nullptr || !soldier->getAI()->isIdle() || soldier->testStatus( OBJECT_STATUS_IS_USING_ABILITY ) )
		return;

	static const AsciiString upgradeName( "Upgrade_InfantryCaptureBuilding" );
	const UpgradeTemplate *upgrade = TheUpgradeCenter->findUpgrade( upgradeName );
	SpecialPowerModuleInterface *power = soldier->findSpecialPowerModuleInterface( SPECIAL_INFANTRY_CAPTURE_BUILDING );
	if( power && upgrade && power->getPercentReady() < 1.0f && !player.hasUpgradeComplete( upgrade ) )
		ai.buildUpgrade( upgradeName );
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
