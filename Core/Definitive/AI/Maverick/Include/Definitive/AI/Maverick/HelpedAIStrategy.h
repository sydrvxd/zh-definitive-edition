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

// The medium and the hard level of a skirmish. The scripts of the game plan the base, the teams and the powers of the general as before. What they do badly is done by parts
// of Maverick: they order only two builders and leave most of their money lying around at the start, send their small teams one by one into the defences and earn too little later.

#pragma once

#include "Definitive/AI/AIStrategyRegistry.h"
#include "Definitive/AI/PlainAIStrategy.h"
#include "Definitive/AI/Maverick/MaverickArmy.h"
#include "Definitive/AI/Maverick/MaverickBase.h"
#include "Definitive/AI/Maverick/MaverickCapture.h"
#include "Definitive/AI/Maverick/MaverickCare.h"
#include "Definitive/AI/Maverick/MaverickHeroes.h"
#include "Definitive/AI/Maverick/MaverickProduction.h"
#include "Definitive/AI/Maverick/MaverickResearch.h"

class TAiData;

namespace Definitive
{
namespace AI
{

class HelpedAIStrategy : public PlainAIStrategy
{
public:
	HelpedAIStrategy() : PlainAIStrategy( AIStrategyType::Helped ) {}

	virtual const char *getName() const override { return "Helped scripts"; }
	virtual void onUpdate( AIPlayer &ai ) override;
	virtual Bool spares( const Object &building ) const override { return m_capture.spares( building ); }
	virtual void xferPlayerState( Xfer *xfer, XferVersion version ) override;

private:
	void orderBuilders( AIPlayer &ai, Int wanted );

	MaverickBase m_base;
	MaverickResearch m_research;
	MaverickArmy m_army;
	MaverickProduction m_production;
	MaverickHeroes m_heroes;
	MaverickCare m_care;
	MaverickCapture m_capture;
	UnsignedInt m_nextBuilder = 0;
};

// The levels of a skirmish that get this help
constexpr Bool isHelped( GameDifficulty difficulty ) { return difficulty != DIFFICULTY_EASY; }

// Their troops guard a wider area than those of the other computer players and look around more often
void adjustSettings( TAiData &settings );

const AIStrategyDescriptor &getHelpedDescriptor();

} // namespace AI
} // namespace Definitive
