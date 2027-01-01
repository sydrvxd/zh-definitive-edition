/*
**	Definitive Edition: Loads the models that a match will need before they appear for the first time.
*/
#pragma once

namespace W3DLoadAhead
{

void startMatch(); // the players and the time of the day are known: lists the models of everything that these players can build
void update();     // once per picture: creates a few of the models that the other threads have prepared (modelahead.h)
void stop();

} // namespace W3DLoadAhead
