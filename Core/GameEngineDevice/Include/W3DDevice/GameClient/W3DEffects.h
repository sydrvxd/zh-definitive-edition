/*
**	Definitive Edition: Detailed smoke, fire, dust, sparks and debris.
**
**	The particle systems themselves stay exactly those of the original: same definitions, same number, places, sizes, colors and
**	times, same saved states. This layer only decides how each particle gets drawn. Everything it adds lives outside of the particle
**	manager, uses its own random numbers and is never saved, so two computers with and without it can play together.
*/
#pragma once

class ParticleSystem;
class RenderInfoClass;

class W3DEffects
{
public:
	static bool begin(RenderInfoClass &rinfo);             ///< Once per picture. False: Draw everything as in the original.
	static int add(ParticleSystem *system);                ///< Takes over the drawing of this system: number of particles, or -1 if there is no picture for it.
	static void draw(RenderInfoClass &rinfo);              ///< Draws everything that was added.
	static void reset();                                   ///< A new map: forget everything.

	/// Small effects of the picture for other parts of the client, for example for debris of the physics. Never call it from the game logic
	/// for something that decides anything: it is not saved, not sent and does not exist with the old pictures.
	///   "ImpactDust"   something hits the ground; takes the color of the ground there, over water it becomes a splash
	///   "ImpactSparks" metal hits something hard
	///   "TrailSmoke"   smoke behind a flying piece: call it again every time the piece has moved by about its size
	/// size: width of the piece in world units (a tank is about 25). speed: of the piece in units per second, may be null.
	/// Unknown names do nothing and return false.
	static bool play(const char *name, const float *pos, const float *speed, float size);
	static bool isReady(); ///< False: play() shows nothing (Packs/Effects.pack is missing, not loaded yet or switched off). Then use effects of the original.
	static void count(ParticleSystem *system, RenderInfoClass &rinfo); ///< Test help: which systems are seen how much, see DEFINITIVE_EFFECTS_STATS.
};
